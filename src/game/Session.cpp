#include "Session.hpp"

#include "../core/Backup.hpp"
#include "../core/Diagnostics.hpp"
#include "Updater.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>

#include "../core/Net.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <random>

using namespace geode::prelude;

namespace {

// One word for the report, so a pasted bug report says which build it is about
// without the player having to look it up.
char const* platformLabel() {
#if defined(GEODE_IS_WINDOWS)
    return "Windows 64-bit";
#elif defined(GEODE_IS_MACOS)
    return "macOS";
#elif defined(GEODE_IS_IOS)
    return "iOS";
#elif defined(GEODE_IS_ANDROID) && defined(GEODE_IS_ARM64)
    return "Android 64-bit";
#elif defined(GEODE_IS_ANDROID)
    return "Android 32-bit";
#else
    return "unknown platform";
#endif
}

}  // namespace

namespace liveedit {

namespace {

constexpr float kScanInterval = 0.15f;    // how often local objects are diffed
constexpr float kDeepInterval = 2.5f;     // full save-string rescan (property edits)
constexpr float kChangeInterval = 0.05f;  // outbound edit batching
constexpr float kCursorInterval = 0.12f;  // cursor broadcast rate
constexpr float kCursorExpiry = 6.f;      // forget a peer's cursor after this long
constexpr float kLocalMoveGrace = 1.f;   // ignore older remote moves for this long
constexpr size_t kSnapshotChunk = 200;    // objects per snapshot message
constexpr size_t kMaxOutbox = 512;

std::string trim(std::string value) {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t' || value.front() == '\n' || value.front() == '\r')) {
        value.erase(value.begin());
    }
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t' || value.back() == '\n' || value.back() == '\r')) {
        value.pop_back();
    }
    return value;
}

std::string toUpper(std::string value) {
    for (auto& c : value) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return value;
}

// The relay explains refusals in an `error` field; use it when there is one so
// the player sees "Wrong password." instead of "HTTP 403".
std::string relayError(web::WebResponse response, std::string fallback) {
    auto json = Json::parse(response.string().unwrapOr(std::string()));
    if (json) {
        if (auto const* error = json->find("error")) {
            auto message = error->asString();
            if (!message.empty()) return message;
        }
    }
    return fallback;
}

std::string randomSuffix() {
    static std::mt19937 rng{std::random_device{}()};
    std::uniform_int_distribution<int> dist(1000, 9999);
    return std::to_string(dist(rng));
}

}  // namespace

/* ------------------------------------------------------------------------- */
/* Lifecycle                                                                  */
/* ------------------------------------------------------------------------- */

Session::Ptr& Session::current() {
    static Ptr instance;
    return instance;
}

Session::Ptr Session::ensure() {
    auto& instance = current();
    if (!instance) {
        instance = std::make_shared<Session>();
        instance->refreshSettings();
    }
    return instance;
}

void Session::shutdown() {
    auto& instance = current();
    if (instance) {
        instance->stopRoom();
        instance.reset();
    }
}

void Session::refreshSettings() {
    auto* mod = Mod::get();
    if (!mod) return;

    Settings next;
    next.serverUrl = mod->getSettingValue<std::string>("server-url");
    next.displayName = mod->getSettingValue<std::string>("display-name");
    next.showCursors = mod->getSettingValue<bool>("show-cursors");
    next.deepSync = mod->getSettingValue<bool>("deep-sync");
    next.editThrottle = static_cast<float>(mod->getSettingValue<double>("edit-throttle"));

    if (next.editThrottle < 0.05f) next.editThrottle = 0.05f;
    if (next.editThrottle > 1.f) next.editThrottle = 1.f;
    m_settings = std::move(next);
}

std::string Session::myName() const {
    if (!m_settings.displayName.empty()) return m_settings.displayName;

    auto* mod = Mod::get();
    if (!mod) return "Player";

    auto saved = mod->getSavedValue<std::string>("display-name", "");
    if (!saved.empty()) return saved;

    auto name = "Builder " + randomSuffix();
    mod->setSavedValue<std::string>("display-name", name);
    return name;
}

void Session::host(RoomOptions options) {
    if (m_state == State::Connecting || m_state == State::WaitingForHost || m_state == State::Active) return;
    if (!hasEditor()) {
        fail("Open a level in the editor first.");
        return;
    }
    requestRoom(true, {}, std::move(options));
}

void Session::join(std::string code, std::string password) {
    if (m_state == State::Connecting || m_state == State::WaitingForHost || m_state == State::Active) return;
    if (!hasEditor()) {
        fail("Open a level in the editor first.");
        return;
    }
    code = toUpper(trim(std::move(code)));
    if (code.size() != 5) {
        fail("Session codes are 5 characters long.");
        return;
    }
    RoomOptions options;
    options.password = std::move(password);
    requestRoom(false, code, std::move(options));
}

void Session::fail(std::string message) {
    ++m_generation;
    m_outboxOverflow = false;
    m_wantsPassword = false;
    m_passwordCode.clear();
    m_roomTitle.clear();
    m_error = std::move(message);
    m_state = State::Failed;
    m_sendFailures = 0;
    m_snapshotActive = false;
    m_status = "Not connected";
    m_token.clear();
    m_code.clear();
    m_polling = false;
    m_sending = false;
    m_clientId = 0;
    m_hostId = 0;
    m_seq = 0;
    m_members.clear();
    m_cursors.clear();
    m_deferred.clear();
    m_outbox.clear();
    m_pendingAdds.clear();
    m_pendingRemoves.clear();
    m_pendingReplaces.clear();
    m_pendingMoves.clear();
    m_needsResync = false;
    m_pendingMismatch = false;
    m_pendingObjects.clear();
    m_mismatchSummary.clear();
    m_pendingHostSettingsKnown = false;
    m_sentSettings = {};
    m_sentSettingsKnown = false;
    log::warn("Live Editor: {}", m_error);
}

void Session::stopRoom() {
    ++m_generation;

    if (!m_token.empty() && !m_code.empty() && !m_baseUrl.empty()) {
        postJson(fmt::format("/api/rooms/{}/leave?token={}", m_code, m_token), Json::object(), nullptr);
    }

    m_state = State::Idle;
    m_status = "Not connected";
    m_error.clear();
    m_roomTitle.clear();
    m_wantsPassword = false;
    m_passwordCode.clear();
    ++m_roomsGeneration;
    m_roomsLoading = false;
    m_code.clear();
    m_token.clear();
    m_baseUrl.clear();
    m_clientId = 0;
    m_hostId = 0;
    m_seq = 0;
    m_members.clear();
    m_polling = false;
    m_sending = false;
    m_sendFailures = 0;
    m_snapshotActive = false;
    m_outboxOverflow = false;
    m_pollCooldown = 0.f;
    m_sendCooldown = 0.f;
    m_pollFailures = 0;
    m_helloCooldown = 0.f;
    m_needsResync = false;
    m_pendingMismatch = false;
    m_pendingObjects.clear();
    m_mismatchSummary.clear();
    m_pendingHostSettingsKnown = false;
    m_sentSettings = {};
    m_sentSettingsKnown = false;
    m_outbox.clear();
    m_pendingAdds.clear();
    m_pendingRemoves.clear();
    m_pendingReplaces.clear();
    m_pendingMoves.clear();
    m_cursors.clear();
    m_deferred.clear();
    resetTracked();
}

void Session::leave() {
    stopRoom();
}

void Session::attach(EditorUI* ui, LevelEditorLayer* level) {
    if (m_state != State::Idle) {
        // A new editor was opened while a session was still around (the old
        // editor was closed without a clean shutdown). The old ids are gone.
        stopRoom();
    }
    m_ui = ui;
    m_level = level;
    refreshSettings();
    resetTracked();
}

void Session::detach() {
    stopRoom();
    m_ui = nullptr;
    m_level = nullptr;
}

/* ------------------------------------------------------------------------- */
/* Networking                                                                 */
/* ------------------------------------------------------------------------- */

void Session::requestRoom(bool create, std::string code, RoomOptions options) {
    refreshSettings();
    auto base = normaliseRelayUrl(m_settings.serverUrl);
    if (base.empty()) {
        fail("Set a relay server URL in the mod's settings first.");
        return;
    }

    stopRoom();
    m_baseUrl = base;
    m_code = create ? std::string() : std::move(code);
    m_state = State::Connecting;
    m_status = create ? "Creating a session..." : "Joining...";
    m_error.clear();

    Json body = create ? proto::makeCreateRoom(myName(), options.title, options.password)
                       : proto::makeJoinRoom(myName(), options.password);

    auto path = create ? std::string("/api/rooms") : fmt::format("/api/rooms/{}/join", m_code);
    std::weak_ptr<Session> weak = weak_from_this();
    postJson(path, body, [weak, create](web::WebResponse response) {
        if (auto self = weak.lock()) {
            self->handleRoomResponse(std::move(response), create);
        }
    });
}

void Session::handleRoomResponse(web::WebResponse response, bool created) {
    if (m_state != State::Connecting) return;

    if (!response.ok()) {
        auto code = response.code();
        if (code == 403 && !created) {
            // A locked room: keep the code so the UI can ask for the password
            // and retry, instead of making the player type the code again.
            auto message = relayError(response, "That room is locked. Ask the host for the password.");
            auto lockedCode = m_code;
            fail(message);
            m_wantsPassword = true;
            m_passwordCode = std::move(lockedCode);
            return;
        }
        if (code <= 0) {
            // Never reached the relay: the code is a transport error, not HTTP.
            fail(relayUnreachable(code));
            return;
        }
        switch (code) {
            case 404:
                fail("No session with that code.");
                break;
            case 409:
                fail("That session is full.");
                break;
            case 429:
                fail("The relay is busy, try again in a moment.");
                break;
            default:
                fail(fmt::format("The relay refused the request (HTTP {}).", response.code()));
                break;
        }
        return;
    }

    auto text = response.string().unwrapOr(std::string());
    auto json = Json::parse(text);
    if (!json) {
        fail("The relay sent a malformed response. Is that really a Live Editor relay?");
        return;
    }

    auto info = proto::parseRoomInfo(*json);
    if (!info.ok) {
        fail(info.error);
        return;
    }

    handleRoomInfo(info, created);
}

void Session::handleRoomInfo(proto::RoomInfo const& info, bool created) {
    m_code = info.code;
    m_token = info.token;
    m_clientId = info.clientId;
    m_hostId = info.hostId != 0 ? info.hostId : info.clientId;
    m_seq = info.seq;
    m_members = info.members;
    m_roomTitle = info.title;
    m_pollFailures = 0;
    m_pollCooldown = 0.f;
    m_helloCooldown = 0.f;
    m_error.clear();
    resetTracked();

    if (Mod::get()) {
        Mod::get()->setSavedValue<std::string>("last-code", m_code);
    }

    if (created) {
        m_state = State::Active;
        m_status = "hosting";
        if (hasEditor()) {
            // Give every object already in the level a session id so it can be
            // sent to players that join later. Those objects travel in the
            // snapshot, not as individual adds.
            scanObjects(false);
            m_pendingAdds.clear();
        }
    } else {
        m_state = State::WaitingForHost;
        m_status = "waiting for host";
        m_needsResync = true;
        // A new room gets its own chance to restore the level from the relay.
        m_relaySnapshotTried = false;
        m_relaySnapshotCooldown = 6.f;
        enqueue(proto::makeHello());
    }

    log::info("Live Editor: {} room {} as client {}", created ? "created" : "joined", m_code, m_clientId);
    maybeAdoptOnPromotion();
}

void Session::clearPasswordRequest() {
    m_wantsPassword = false;
    m_passwordCode.clear();
}

void Session::refreshRooms() {
    refreshSettings();
    auto base = normaliseRelayUrl(m_settings.serverUrl);
    m_roomsLoading = true;
    m_roomsError.clear();
    uint32_t generation = ++m_roomsGeneration;

    if (base.empty()) {
        m_roomsLoading = false;
        m_rooms = {};
        m_roomsError = "Set a relay server first.";
        return;
    }

    std::weak_ptr<Session> weak = weak_from_this();
    async::spawn(
        web::WebRequest().timeout(asp::Duration::fromSecs(12.0)).get(base + "/api/rooms"),
        [weak, generation](web::WebResponse response) {
            auto self = weak.lock();
            if (!self || self->m_roomsGeneration != generation) return;
            self->handleRoomsResponse(std::move(response));
        });
}

void Session::handleRoomsResponse(web::WebResponse response) {
    m_roomsLoading = false;

    if (!response.ok()) {
        m_rooms = {};
        auto code = response.code();
        m_roomsError = code <= 0
            ? relayUnreachable(code)
            : fmt::format("The relay replied HTTP {}.", code);
        return;
    }

    auto json = Json::parse(response.string().unwrapOr(std::string()));
    if (!json) {
        m_rooms = {};
        m_roomsError = "The relay sent a malformed room list.";
        return;
    }

    m_rooms = proto::parseRoomList(*json);
    m_roomsError = m_rooms.ok ? std::string() : m_rooms.error;
}

void Session::maybeAdoptOnPromotion() {
    if (m_state != State::WaitingForHost || !isHost() || !hasEditor()) return;

    // The previous host left before we had its level.
    if (m_members.size() > 1) {
        // Everyone still here is using the old host's object ids. Taking over
        // with a fresh id space would make them see every object again as a
        // new one, so hand the room to a synced member instead.
        log::warn("Live Editor: promoted before syncing, leaving so a synced member can host");
        stopRoom();
        m_state = State::Failed;
        m_error = "The host left before your level was synced. Join the new session to keep building.";
        return;
    }

    // Alone in the room: nobody else holds ids, so this editor becomes the
    // reference and later joiners sync from it.
    m_pendingObjects.clear();
    m_snapshotActive = false;
    m_pendingMismatch = false;
    m_mismatchSummary.clear();
    m_pendingHostSettingsKnown = false;
    m_deferred.clear();
    m_needsResync = false;
    m_sentSettingsKnown = false;
    resetTracked();
    m_state = State::Active;
    m_status = "hosting";
    m_scanCooldown = kScanInterval;
    m_deepCooldown = kDeepInterval;
    scanObjects(false);
    // The level is already in the editor: never broadcast it as new objects.
    m_pendingAdds.clear();
    log::warn("Live Editor: the host left before the level was synced; this editor is now the host");
}

void Session::postJson(std::string const& path, Json const& body, std::function<void(web::WebResponse)> callback) {
    if (m_baseUrl.empty()) return;
    std::string url = m_baseUrl + path;
    std::string payload = body.dump();

    std::weak_ptr<Session> weak = weak_from_this();
    async::spawn(
        web::WebRequest()
            .timeout(asp::Duration::fromSecs(30.0))
            .header("Content-Type", "application/json")
            .bodyString(payload)
            .post(url),
        [weak, callback = std::move(callback)](web::WebResponse response) mutable {
            if (auto self = weak.lock()) {
                if (callback) callback(std::move(response));
            }
        });
}

void Session::enqueue(Json message) {
    if (m_state == State::Failed) return;

    if (m_outbox.size() >= kMaxOutbox) {
        // Drop a cursor update first; losing a cursor is harmless.
        auto it = std::find_if(m_outbox.begin(), m_outbox.end(), [](Json const& queued) {
            auto const* type = queued.find("type");
            return type && type->asString() == "cursor";
        });
        if (it != m_outbox.end()) {
            m_outbox.erase(it);
        } else {
            // Almost a minute of undeliverable edits: continuing would silently
            // diverge the players' levels, so end the session instead. It cannot
            // be closed from here because clear() would break the flush loop
            // that is calling this, so tick() does it once the flush is done.
            log::warn("Live Editor: relay queue full, ending the session");
            m_outboxOverflow = true;
            return;
        }
    }
    m_outbox.push_back(std::move(message));
}

void Session::sendNext() {
    if (m_sending || m_outbox.empty()) return;
    if (m_token.empty() || m_code.empty() || m_baseUrl.empty()) return;
    if (m_state != State::Active && m_state != State::WaitingForHost) return;

    m_sending = true;
    Json message = std::move(m_outbox.front());
    m_outbox.pop_front();

    std::string url = fmt::format("{}/api/rooms/{}/send?token={}", m_baseUrl, m_code, m_token);
    std::string payload = message.dump();

    // A dropped edit never comes back on its own, so everything except a
    // cursor update is put back at the head of the queue and retried. Repeats
    // are safe: the receiver ignores ids it already has.
    auto const* type = message.find("type");
    bool retryable = !type || type->asString() != "cursor";
    uint32_t generation = m_generation;

    std::weak_ptr<Session> weak = weak_from_this();
    async::spawn(
        web::WebRequest()
            .timeout(asp::Duration::fromSecs(30.0))
            .header("Content-Type", "application/json")
            .bodyString(payload)
            .post(url),
        [weak, generation, retryable, message](web::WebResponse response) mutable {
            auto self = weak.lock();
            if (!self || self->m_generation != generation) return;

            self->m_sending = false;
            self->m_sendCooldown = 0.f;
            if (response.ok()) {
                self->m_sendFailures = 0;
                return;
            }

            auto code = response.code();
            if (code == 401 || code == 403 || code == 404 || code == 410) {
                self->fail("The relay ended this session.");
                return;
            }
            if (++self->m_sendFailures >= 6) {
                self->fail("Lost the connection to the relay server.");
                return;
            }

            log::warn("Live Editor: message not delivered ({}), retrying",
                      code <= 0 ? relayUnreachable(code) : fmt::format("HTTP {}", code));
            if (retryable) {
                self->m_outbox.push_front(std::move(message));
            }
            self->m_sendCooldown = std::min(8.f, 0.5f + static_cast<float>(self->m_sendFailures));
        });
}

void Session::pollNow() {
    if (m_polling || m_token.empty() || m_code.empty() || m_baseUrl.empty()) return;
    if (m_state != State::Active && m_state != State::WaitingForHost) return;

    m_polling = true;
    auto url = fmt::format("{}/api/rooms/{}/events?token={}&since={}", m_baseUrl, m_code, m_token, m_seq);

    uint32_t generation = m_generation;
    std::weak_ptr<Session> weak = weak_from_this();
    async::spawn(
        web::WebRequest().timeout(asp::Duration::fromSecs(45.0)).get(url),
        [weak, generation](web::WebResponse response) {
            auto self = weak.lock();
            if (!self || self->m_generation != generation) return;
            self->m_polling = false;
            self->handlePollResponse(std::move(response));
        });
}

void Session::handlePollResponse(web::WebResponse response) {
    if (m_state != State::Active && m_state != State::WaitingForHost) return;

    if (!response.ok()) {
        auto code = response.code();
        if (code == 401 || code == 403 || code == 404 || code == 410) {
            fail("The relay ended this session.");
            return;
        }
        if (++m_pollFailures >= 10) {
            fail("Lost the connection to the relay server.");
            return;
        }
        m_pollCooldown = std::min(8.f, 1.f + static_cast<float>(m_pollFailures) * 1.5f);
        m_status = "reconnecting";
        return;
    }
    m_pollFailures = 0;

    auto text = response.string().unwrapOr(std::string());
    auto json = Json::parse(text);
    if (!json) {
        m_pollCooldown = 0.5f;
        return;
    }

    auto result = proto::parsePoll(*json);
    if (!result.ok) {
        fail(result.error);
        return;
    }

    m_seq = std::max(m_seq, result.seq);
    if (result.hostId != 0) m_hostId = result.hostId;
    m_members = result.members;
    m_pollCooldown = 0.f;

    maybeAdoptOnPromotion();
    if (m_state != State::Active && m_state != State::WaitingForHost) return;

    // Forget objects the player deleted before any remote event is applied, so
    // a remote move/replace/remove can never touch a released GameObject.
    if (m_state == State::Active && hasEditor()) {
        scanObjects(false);
    }

    if (result.reset && !isHost()) {
        // The relay no longer has our backlog: restart from a fresh snapshot.
        m_needsResync = true;
        m_snapshotActive = false;
        m_pendingObjects.clear();
        m_pendingMismatch = false;
        m_helloCooldown = 0.f;
    }

    for (auto const& event : result.events) {
        if (m_state == State::Failed || m_state == State::Idle) break;
        handleEvent(event);
    }
}

/* ------------------------------------------------------------------------- */
/* Events                                                                     */
/* ------------------------------------------------------------------------- */

void Session::handleEvent(proto::Event const& event) {
    if (m_state == State::Failed || m_state == State::Idle) return;
    if (event.to != 0 && event.to != m_clientId) return;
    if (event.from != 0 && event.from == m_clientId) return;

    // While waiting for the initial snapshot, buffer edits instead of applying
    // them to a level we haven't reconciled yet; they are replayed right after
    // the snapshot is adopted.
    if (m_needsResync && m_state != State::Active) {
        switch (event.type) {
            case proto::EventType::Add:
            case proto::EventType::Move:
            case proto::EventType::Replace:
            case proto::EventType::Remove:
                // Bounded: a host that never finishes sending must not grow this
                // without limit. Dropping the oldest only costs a resync.
                if (m_deferred.size() >= 4096) {
                    m_deferred.erase(m_deferred.begin());
                }
                m_deferred.push_back(event);
                return;
            default:
                break;
        }
    }

    switch (event.type) {
        case proto::EventType::MemberJoin:
            onMemberJoined(event.from, event.member);
            break;
        case proto::EventType::Hello:
            if (isHost() && event.from != 0) sendSnapshotTo(event.from);
            break;
        case proto::EventType::MemberLeave:
            // The poll response carries the authoritative member list.
            break;
        case proto::EventType::HostChange:
            if (event.host != 0) m_hostId = event.host;
            maybeAdoptOnPromotion();
            break;
        case proto::EventType::Song:
            if (event.hasSong) applySong(event.songId, event.audioTrack);
            break;
        case proto::EventType::Settings:
            if (event.hasSettings) applySettings(event.settings);
            break;
        case proto::EventType::Snapshot:
            onSnapshotChunk(event);
            break;
        case proto::EventType::Add:
            applyAdds(event.objects);
            break;
        case proto::EventType::Move:
            applyMove(event.transform);
            break;
        case proto::EventType::Replace:
            applyReplace(event.replace);
            break;
        case proto::EventType::Remove:
            applyRemoves(event.ids);
            break;
        case proto::EventType::Claim:
            applyClaim(event.from, event.claimId);
            break;
        case proto::EventType::Cursor: {
            PeerCursor cursor;
            cursor.position = CCPoint(static_cast<float>(event.x), static_cast<float>(event.y));
            cursor.updatedAt = m_clock;
            for (auto const& member : m_members) {
                if (member.id == event.from) {
                    cursor.member = member;
                    break;
                }
            }
            if (cursor.member.id == 0) {
                cursor.member.id = event.from;
                cursor.member.name = fmt::format("Player {}", event.from);
            }
            m_cursors[event.from] = cursor;
            break;
        }
        case proto::EventType::Resync:
            m_needsResync = true;
            m_helloCooldown = 0.f;
            break;
        case proto::EventType::Error:
            fail(event.text.empty() ? "The session ended." : event.text);
            break;
        case proto::EventType::Unknown:
            break;
    }
}

void Session::onMemberJoined(int clientId, proto::Member const& member) {
    if (clientId != 0) {
        bool known = false;
        for (auto& existing : m_members) {
            if (existing.id == clientId) {
                existing = member;
                known = true;
                break;
            }
        }
        if (!known && member.id != 0) m_members.push_back(member);
    }

    if (isHost() && clientId != 0 && clientId != m_clientId) {
        sendSnapshotTo(clientId);
    }
}

void Session::sendSnapshotTo(int clientId) {
    if (!isHost() || m_state != State::Active || !hasEditor() || clientId == 0) return;

    // Make sure objects created since the last scan are tracked first.
    scanObjects(false);

    auto settings = localLevelSettings();

    std::vector<proto::SnapshotEntry> entries;
    entries.reserve(m_tracked.size());
    for (auto& [object, tracked] : m_tracked) {
        if (!object) continue;
        if (tracked.dirty) {
            tracked.data = object->getSaveString(m_level);
            tracked.dirty = false;
            storeTransform(tracked, transformOf(object, tracked.id));
        }
        entries.push_back({tracked.id, tracked.data, static_cast<int>(object->m_editorLayer)});
    }

    const int total = static_cast<int>(entries.size());
    if (entries.empty()) {
        enqueue(proto::makeSnapshot(clientId, {}, 0, true, settings));
        log::info("Live Editor: sent an empty snapshot to client {}", clientId);
        return;
    }

    for (size_t offset = 0; offset < entries.size(); offset += kSnapshotChunk) {
        size_t end = std::min(entries.size(), offset + kSnapshotChunk);
        std::vector<proto::SnapshotEntry> chunk(entries.begin() + static_cast<long>(offset), entries.begin() + static_cast<long>(end));
        enqueue(proto::makeSnapshot(clientId, chunk, total, end == entries.size(), settings));
    }
    log::info("Live Editor: sent {} objects to client {}", total, clientId);
}

void Session::onSnapshotChunk(proto::Event const& event) {
    if (m_state == State::Active && !m_needsResync) return;
    // While the player is answering the mismatch question the captured level
    // must stay exactly as it was received.
    if (m_pendingMismatch) return;

    if (!m_snapshotActive) {
        // A snapshot always starts here: never append to a half-received one.
        m_pendingObjects.clear();
        m_pendingHostSettingsKnown = false;
        m_snapshotActive = true;
    }
    m_snapshotClock = m_clock;
    if (event.hasSettings) {
        m_pendingHostSettings = event.settings;
        m_pendingHostSettingsKnown = true;
    }

    m_pendingObjects.insert(m_pendingObjects.end(), event.objects.begin(), event.objects.end());
    if (!event.snapshotDone) {
        m_status = fmt::format("downloading level ({} objects)", m_pendingObjects.size());
        return;
    }

    m_snapshotActive = false;
    processPendingSnapshot();
}

void Session::processPendingSnapshot() {
    if (!hasEditor()) {
        m_pendingObjects.clear();
        return;
    }

    std::vector<GameObject*> order;
    auto local = collectLocal(order);
    auto result = proto::reconcile(local, m_pendingObjects);

    if (result.ok) {
        // The header (song, colours, background, start settings) is part of the
        // level everyone is building, so it is taken from the host - but only
        // once the levels match, so answering the mismatch prompt with Leave
        // gets the player their untouched level back.
        if (m_pendingHostSettingsKnown) applySettings(m_pendingHostSettings);
        adoptSnapshot(m_pendingObjects, order, local, result);
        return;
    }

    // Keep this level exactly as received: accepting the host's version
    // recreates these objects, and nothing else may be appended in between.
    m_pendingMismatch = true;
    m_snapshotActive = false;
    m_mismatchSummary = proto::summariseReconcileFailure(result);
    m_state = State::WaitingForHost;
    m_status = "level mismatch";
    log::warn("Live Editor: level mismatch ({})", m_mismatchSummary);
}

void Session::adoptSnapshot(std::vector<proto::SnapshotEntry> const& objects,
                            std::vector<GameObject*> const& order,
                            std::vector<std::string> const& data,
                            proto::ReconcileResult const& result) {
    std::unordered_map<proto::ObjectId, int> layers;
    layers.reserve(objects.size());
    for (auto const& entry : objects) layers[entry.id] = entry.layer;

    resetTracked();
    for (auto const& [id, index] : result.pairs) {
        if (index >= order.size() || index >= data.size()) continue;
        GameObject* object = order[index];
        if (!object) continue;

        // The level check matches objects by their save string, which does not
        // carry which editor layer they live in. Take the host's layer so both
        // editors draw the same object in front.
        if (auto layer = layers.find(id); layer != layers.end()) {
            applyLayer(object, layer->second);
        }

        Tracked tracked;
        tracked.id = id;
        tracked.data = data[index];
        tracked.layer = object->m_editorLayer;
        storeTransform(tracked, transformOf(object, id));
        m_tracked[object] = std::move(tracked);
        m_byId[id] = object;
    }

    // New objects must be given ids above every one this client already handed
    // out, including the ones the host has just listed back to us. Starting the
    // counter over would let a move or delete for an old object hit a new one.
    for (auto const& [id, object] : m_byId) {
        if (proto::clientIdOf(id) == m_clientId) {
            m_counter = std::max(m_counter, proto::counterOf(id));
        }
    }

    m_state = State::Active;
    m_status = "live";
    m_needsResync = false;
    m_snapshotActive = false;
    m_pendingMismatch = false;
    m_pendingObjects.clear();
    m_mismatchSummary.clear();
    m_deepCooldown = kDeepInterval;
    m_scanCooldown = kScanInterval;
    m_error.clear();
    replayDeferred();
    log::info("Live Editor: synced {} objects", m_tracked.size());
}

void Session::acceptHostLevel() {
    if (!hasEditor() || !m_pendingMismatch) {
        m_pendingMismatch = false;
        return;
    }

    // The host's level is about to become this one, so its header comes too.
    if (m_pendingHostSettingsKnown) applySettings(m_pendingHostSettings);

    // Take the captured level out first: recreating the objects runs editor
    // code that may deliver more events, and those must not append to it.
    auto objects = std::move(m_pendingObjects);
    m_pendingObjects.clear();
    m_pendingMismatch = false;
    m_snapshotActive = false;

    bool previous = m_applying;
    m_applying = true;
    if (m_ui) m_ui->deselectAll();

    // Take a copy of what is about to be erased. Object save strings are
    // already in hand, so this needs no knowledge of where the level file is.
    if (writeLevelBackup("replace")) {
        Notification::create("Backed up this level to the mod's backups folder",
                             NotificationIcon::Info)->show();
    }

    m_level->removeAllObjects();
    // Every object that history pointed at is gone now; keeping the entries
    // would let undo resurrect or move objects of the level we just replaced.
    if (m_level->m_undoObjects) m_level->m_undoObjects->removeAllObjects();
    if (m_level->m_redoObjects) m_level->m_redoObjects->removeAllObjects();
    resetTracked();

    for (auto const& entry : objects) {
        GameObject* object = createObjectFromData(entry.data);
        if (object) {
            applyLayer(object, entry.layer);
            registerRemote(object, entry.id, entry.data);
        }
    }
    m_applying = previous;

    // New objects must be given ids above every one this client already handed
    // out, including the ones the host has just listed back to us. Starting the
    // counter over would let a move or delete for an old object hit a new one.
    for (auto const& [id, object] : m_byId) {
        if (proto::clientIdOf(id) == m_clientId) {
            m_counter = std::max(m_counter, proto::counterOf(id));
        }
    }

    m_state = State::Active;
    m_status = "live";
    m_mismatchSummary.clear();
    m_needsResync = false;
    m_scanCooldown = kScanInterval;
    m_deepCooldown = kDeepInterval;
    replayDeferred();
    log::info("Live Editor: replaced the local level with the host's ({} objects)", m_tracked.size());
}

void Session::rejectHostLevel() {
    m_pendingMismatch = false;
    m_pendingObjects.clear();
    m_mismatchSummary.clear();
    leave();
}

void Session::applySong(int songId, int audioTrack) {
    if (!m_level || !m_level->m_level) return;

    auto* level = m_level->m_level;
    if (level->m_songID == songId && level->m_audioTrack == audioTrack) return;

    // Only the level header changes: the objects, and the song offset and
    // fades the host set, stay as they are here until Level Settings is used.
    level->m_songID = songId;
    level->m_audioTrack = audioTrack;
    restartMusic(songId);
    log::info("Live Editor: level song is now {} (track {})", songId, audioTrack);
}

void Session::restartMusic(int songId) {
    if (!m_level || !m_level->m_level) return;

    // Writing the id only changes what the level saves; the editor keeps
    // playing the song it started with. Start the new file the way the game
    // does after Level Settings, so both players hear the same track.
    if (songId > 0) {
        auto* downloads = MusicDownloadManager::sharedState();
        if (!downloads || !downloads->isSongDownloaded(songId)) {
            log::warn("Live Editor: custom song {} is not downloaded here", songId);
            if (auto* notification = geode::Notification::create("Download the host's song to hear it here.", geode::NotificationIcon::Info)) {
                notification->show();
            }
            return;
        }
    }
    if (auto* game = GameManager::sharedState()) {
        game->fadeInMusic(m_level->m_level->getAudioFileName());
    }
}

void Session::applyColors(std::string const& colors) {
    auto* settings = m_level ? m_level->m_levelSettings : nullptr;
    if (!settings || !settings->m_effectManager) return;
    auto* manager = settings->m_effectManager;

    auto hostIds = proto::colorChannelIds(colors);
    if (!colors.empty()) manager->setupFromString(colors);

    // What the palette holds now. Everything the host sent should be in it.
    std::vector<int> present;
    if (auto* actions = manager->getAllColorActions()) {
        present.reserve(actions->count());
        for (unsigned i = 0; i < actions->count(); ++i) {
            auto* action = static_cast<ColorAction*>(actions->objectAtIndex(i));
            if (action) present.push_back(action->m_colorID);
        }
    }

    // A merge would keep colours only this player has, so the palettes would
    // still differ - but only prune when the host's palette actually loaded.
    // Removing channels because the host sent none (or a string this build
    // cannot read) leaves every object pointing at a channel that no longer
    // exists, and the game draws those in its default colour: the whole level
    // turns one flat colour.
    if (!proto::canPruneColors(hostIds, present)) {
        log::warn("Live Editor: kept this level's colours ({} channels from the room, {} here)",
                  hostIds.size(), present.size());
    } else {
        std::vector<int> extra;
        for (int id : present) {
            if (std::find(hostIds.begin(), hostIds.end(), id) == hostIds.end()) extra.push_back(id);
        }
        for (int id : extra) manager->removeColorAction(id);
    }

    // The editor refreshes object colour sprites on its next update only while
    // this is set; without it the palette changes but the level keeps the old
    // colours until it is reloaded.
    m_level->m_updateColorSprites = true;
}

void Session::applySettings(proto::LevelSettings const& host) {
    if (!m_level || !m_level->m_levelSettings) return;
    auto* settings = m_level->m_levelSettings;

    bool previous = m_applying;
    m_applying = true;

    applySong(host.songId, host.audioTrack);

    settings->m_backgroundIndex = host.background;
    settings->m_groundIndex = host.ground;
    settings->m_middleGroundIndex = host.middleGround;
    settings->m_fontIndex = host.font;
    settings->m_groundLineIndex = host.groundLine;
    settings->m_songOffset = host.songOffset;
    settings->m_startMode = host.startMode;
    settings->m_startSpeed = static_cast<Speed>(host.startSpeed);
    settings->m_startMini = host.startMini;
    settings->m_startDual = host.startDual;
    settings->m_twoPlayerMode = host.twoPlayer;
    settings->m_platformerMode = host.platformer;
    settings->m_mirrorMode = host.mirror;
    settings->m_rotateGameplay = host.rotate;
    settings->m_isFlipped = host.flipped;
    settings->m_reverseGameplay = host.reverse;
    settings->m_fadeIn = host.fadeIn;
    settings->m_fadeOut = host.fadeOut;
    settings->m_dontReset = host.dontReset;
    settings->m_startsWithStartPos = host.startsWithStartPos;
    settings->m_resetCamera = host.resetCamera;
    settings->m_disableStartPos = host.disableStartPos;
    settings->m_allowMultiRotation = host.allowMultiRotation;
    settings->m_enablePlayerSqueeze = host.enablePlayerSqueeze;
    settings->m_fixGravityBug = host.fixGravityBug;
    settings->m_fixNegativeScale = host.fixNegativeScale;
    settings->m_fixRobotJump = host.fixRobotJump;
    settings->m_dynamicLevelHeight = host.dynamicLevelHeight;
    settings->m_sortGroups = host.sortGroups;
    settings->m_fixRadiusCollision = host.fixRadiusCollision;
    settings->m_enable22Changes = host.enable22Changes;
    settings->m_showEditorTime = host.showEditorTime;
    settings->m_showEditorTimeCopies = host.showEditorTimeCopies;
    settings->m_allowStaticRotate = host.allowStaticRotate;
    settings->m_reverseSync = host.reverseSync;
    settings->m_decreaseBoostSlide = host.decreaseBoostSlide;
    settings->m_enableImpulseFix = host.enableImpulseFix;
    settings->m_freeMode = host.freeMode;
    settings->m_noTimePenalty = host.noTimePenalty;
    settings->m_colorPage = host.colorPage;
    settings->m_spawnGroup = host.spawnGroup;
    settings->m_targetOrder = host.targetOrder;
    settings->m_targetChannel = host.targetChannel;
    settings->m_guidelineString = host.guidelines;
    settings->m_propertykA23 = host.settingA23;
    settings->m_propertykA24 = host.settingA24;
    settings->m_propertykA44 = host.settingA44;
    // m_nextFreeID is deliberately not taken: it is the editor's own running
    // unique-id counter, and overwriting it hands out ids another player is
    // already using, which makes triggers and group targets hit the wrong
    // object.
    applyColors(host.colors);

    // The level's own custom-song and SFX lists decide what the game downloads
    // and plays for Song and SFX Triggers, and they are saved with the level.
    // Union them so an id the other player added at the same moment survives.
    if (auto* level = m_level->m_level) {
        level->m_songIDs = proto::mergeIdLists(level->m_songIDs, host.songIDs);
        level->m_sfxIDs = proto::mergeIdLists(level->m_sfxIDs, host.sfxIDs);
    }

    // This is the editor's own "Level Settings changed" callback: it rebuilds
    // the background, ground and colour sprites from what was just applied.
    m_level->levelSettingsUpdated();

    m_applying = previous;

    // This header is what everyone has now. Remembering it as ours keeps it
    // from being sent straight back to the room as a change we made.
    m_sentSettings = localLevelSettings();
    m_sentSettingsKnown = true;

    log::info("Live Editor: took the room's level header (song {}, {} colours)",
              host.songId, proto::colorChannelIds(host.colors).size());
}

void Session::broadcastSettings() {
    if (!hasEditor() || !m_level->m_level) return;

    // The custom song and SFX lists are sets, not sequences: give them one
    // canonical order so both copies save the same string. The game appends to
    // them as triggers are made, so this also runs before every comparison.
    if (auto* level = m_level->m_level) {
        auto songs = proto::mergeIdLists(level->m_songIDs);
        if (songs != level->m_songIDs) level->m_songIDs = std::move(songs);
        auto sfx = proto::mergeIdLists(level->m_sfxIDs);
        if (sfx != level->m_sfxIDs) level->m_sfxIDs = std::move(sfx);
    }

    auto settings = localLevelSettings();

    // The first look at the editor only records what everyone already has from
    // the join snapshot; it must not be sent back as a change.
    if (!m_sentSettingsKnown) {
        m_sentSettings = std::move(settings);
        m_sentSettingsKnown = true;
        return;
    }

    // Flicking through colour pages is not a change to the level, so it must
    // not pull the other player's palette window onto our page.
    auto current = settings;
    current.colorPage = 0;
    auto sent = m_sentSettings;
    sent.colorPage = 0;
    if (current == sent) return;

    m_sentSettings = std::move(settings);
    enqueue(proto::makeSettings(m_sentSettings));
    log::info("Live Editor: shared the level header");
}

/* ------------------------------------------------------------------------- */
/* Editor binding                                                             */
/* ------------------------------------------------------------------------- */

void Session::tick(float dt) {
    m_clock += dt;

    m_settingsCooldown -= dt;
    if (m_settingsCooldown <= 0.f) {
        m_settingsCooldown = 1.f;
        refreshSettings();
    }

    if (m_state == State::Active || m_state == State::WaitingForHost) {
        m_pollCooldown -= dt;
        if (m_pollCooldown <= 0.f && !m_polling) pollNow();

        m_sendCooldown -= dt;
        if (m_sendCooldown <= 0.f) sendNext();

        if (m_state == State::WaitingForHost) {
            // A host that disconnects in the middle of the level would otherwise
            // leave us waiting for chunks that never come.
            if (m_snapshotActive && (m_clock - m_snapshotClock) > 10.f) {
                m_snapshotActive = false;
                m_pendingObjects.clear();
                m_helloCooldown = 0.f;
            }

            m_helloCooldown -= dt;
            // Ask again only when nothing is arriving and no question is on
            // screen; a hello makes the host upload the whole level again.
            if (m_helloCooldown <= 0.f && !m_snapshotActive && !m_pendingMismatch) {
                m_helloCooldown = 4.f;
                enqueue(proto::makeHello());
            }

            // A host that crashed after sending the level must not take it
            // with it: the relay keeps the last snapshot it saw.
            m_relaySnapshotCooldown -= dt;
            if (m_relaySnapshotCooldown <= 0.f && !m_snapshotActive && !m_pendingMismatch) {
                m_relaySnapshotCooldown = 6.f;
                requestRelaySnapshot();
            }
        }
    }

    if (!hasEditor()) return;

    if (m_state == State::Active) {
        m_shareCooldown -= dt;
        if (m_shareCooldown <= 0.f) {
            m_shareCooldown = 0.5f;
            // Every member, not just the host: whoever changes the song or the
            // colours shares it, and the rest follow.
            broadcastSettings();
        }

        m_scanCooldown -= dt;
        if (m_scanCooldown <= 0.f) {
            m_scanCooldown = kScanInterval;
            bool deep = false;
            if (m_settings.deepSync) {
                m_deepCooldown -= kScanInterval;
                if (m_deepCooldown <= 0.f) {
                    // On a heavy level this rescan is the one thing that can
                    // stutter the editor, so the gap grows with its measured
                    // cost instead of always firing every 2.5 seconds.
                    m_deepCooldown = perf::nextInterval(m_scanStats, kDeepInterval);
                    deep = true;
                }
            }

            auto started = std::chrono::steady_clock::now();
            scanObjects(deep);
            if (deep) {
                auto elapsed = std::chrono::duration<float, std::milli>(
                                   std::chrono::steady_clock::now() - started).count();
                perf::record(m_scanStats, elapsed);
            }
        }

        // Leases and the "someone else is editing that" line both expire on
        // their own, so nothing lingers after the other player stops.
        m_claims.expire(m_clock);
    }

    m_changeCooldown -= dt;
    if (m_changeCooldown <= 0.f) flushChanges();

    if (m_outboxOverflow) {
        m_outboxOverflow = false;
        fail("The relay is not keeping up, so the session was closed.");
        return;
    }

    tickCursor(dt);

    for (auto it = m_cursors.begin(); it != m_cursors.end();) {
        if (m_clock - it->second.updatedAt > kCursorExpiry) {
            it = m_cursors.erase(it);
        } else {
            ++it;
        }
    }
}

void Session::tickCursor(float dt) {
    if (!m_settings.showCursors || m_state != State::Active) return;

    m_cursorCooldown -= dt;
    if (m_cursorCooldown > 0.f) return;
    m_cursorCooldown = kCursorInterval;

#if defined(GEODE_IS_WINDOWS) || defined(GEODE_IS_MACOS)
    auto mouse = cocos::getMousePos();
    if (std::abs(mouse.x) > 100000.f || std::abs(mouse.y) > 100000.f) return;
    auto local = m_level->convertToNodeSpace(mouse);
    if (std::abs(local.x - m_lastCursor.x) < 1.f && std::abs(local.y - m_lastCursor.y) < 1.f) return;
    m_lastCursor = local;
    enqueue(proto::makeCursor(local.x, local.y));
#endif
}

std::vector<PeerCursor> Session::cursors() const {
    std::vector<PeerCursor> result;
    result.reserve(m_cursors.size());
    for (auto const& [id, cursor] : m_cursors) {
        result.push_back(cursor);
    }
    return result;
}

void Session::scanObjects(bool deep) {
    if (!hasEditor() || m_applying) return;

    auto* objects = m_level->getAllObjects();
    if (!objects) return;

    m_seen.clear();
    unsigned count = objects->count();
    m_seen.reserve(static_cast<size_t>(count) * 2 + 16);

    for (unsigned i = 0; i < count; ++i) {
        auto* object = static_cast<GameObject*>(objects->objectAtIndex(i));
        if (!object) continue;
        m_seen.insert(object);

        auto it = m_tracked.find(object);
        if (it == m_tracked.end()) {
            registerLocal(object);
            continue;
        }

        auto& tracked = it->second;
        auto current = transformOf(object, tracked.id);
        if (!transformMatches(tracked, current)) {
            storeTransform(tracked, current);
            tracked.dirty = true;
            tracked.dirtySince = m_clock;
        }

        if (tracked.dirty && (m_clock - tracked.dirtySince) >= m_settings.editThrottle) {
            tracked.dirty = false;
            tracked.layer = object->m_editorLayer;
            auto fresh = object->getSaveString(m_level);
            auto settled = transformOf(object, tracked.id);
            storeTransform(tracked, settled);

            // A move carries the position, angle and scale only. If the object's
            // own properties changed too (a group, a colour, a trigger setting),
            // the move alone would leave the other players with the old values,
            // so send the whole object instead. Position differences on their
            // own are exactly what the move is for.
            if (proto::nonTransformData(fresh) != proto::nonTransformData(tracked.data)) {
                m_pendingMoves.erase(tracked.id);
                m_pendingReplaces[tracked.id] = proto::SnapshotEntry{
                    tracked.id, fresh, static_cast<int>(object->m_editorLayer)};
            } else {
                m_pendingMoves[tracked.id] = settled;
            }
            tracked.data = std::move(fresh);
        }

        if (deep && !tracked.dirty) {
            auto data = object->getSaveString(m_level);
            if (data != tracked.data) {
                tracked.data = data;
                m_pendingReplaces[tracked.id] = proto::SnapshotEntry{tracked.id, data, static_cast<int>(object->m_editorLayer)};
            }
        }
    }

    for (auto it = m_tracked.begin(); it != m_tracked.end();) {
        if (m_seen.find(it->first) == m_seen.end()) {
            m_pendingRemoves.push_back(it->second.id);
            m_byId.erase(it->second.id);
            m_pendingMoves.erase(it->second.id);
            m_pendingReplaces.erase(it->second.id);
            it = m_tracked.erase(it);
        } else {
            ++it;
        }
    }
}

void Session::registerLocal(GameObject* object) {
    if (m_applying || m_clientId == 0 || !m_level || m_state != State::Active) return;

    auto id = nextObjectId();
    auto data = object->getSaveString(m_level);

    Tracked tracked;
    tracked.id = id;
    tracked.data = data;
    tracked.layer = object->m_editorLayer;
    storeTransform(tracked, transformOf(object, id));

    m_tracked.emplace(object, std::move(tracked));
    m_byId[id] = object;
    m_pendingAdds.push_back(proto::SnapshotEntry{id, data, static_cast<int>(object->m_editorLayer)});
}

void Session::registerRemote(GameObject* object, proto::ObjectId id, std::string data) {
    if (!object || id == proto::kInvalidId) return;

    Tracked tracked;
    tracked.id = id;
    tracked.data = std::move(data);
    tracked.layer = object->m_editorLayer;
    storeTransform(tracked, transformOf(object, id));

    m_tracked[object] = std::move(tracked);
    m_byId[id] = object;
}

void Session::forget(GameObject* object) {
    auto it = m_tracked.find(object);
    if (it == m_tracked.end()) return;
    m_byId.erase(it->second.id);
    m_pendingMoves.erase(it->second.id);
    m_pendingReplaces.erase(it->second.id);
    m_localMoveClock.erase(it->second.id);
    m_tracked.erase(it);
}

GameObject* Session::objectFor(proto::ObjectId id) const {
    auto it = m_byId.find(id);
    return it == m_byId.end() ? nullptr : it->second;
}

bool Session::isSelected(GameObject* object) const {
    if (!m_ui || !object) return false;
    if (m_ui->m_selectedObject == object) return true;
    auto* selected = m_ui->m_selectedObjects;
    if (!selected) return false;
    for (unsigned i = 0; i < selected->count(); ++i) {
        if (selected->objectAtIndex(i) == object) return true;
    }
    return false;
}

void Session::deselect(GameObject* object) {
    if (!m_ui || !object) return;
    if (isSelected(object)) {
        m_ui->deselectObject(object);
    }
}

GameObject* Session::createObjectFromData(std::string const& data) {
    if (!m_level || data.empty()) return nullptr;

    std::string single = data;
    if (single.back() != ';') single.push_back(';');

    // noUndo = true (remote edits stay out of the undo stack), noLimit = false.
    CCArray* created = m_level->createObjectsFromString(single, true, false);
    if (!created || created->count() == 0) return nullptr;
    return static_cast<GameObject*>(created->objectAtIndex(0));
}

void Session::applyAdds(std::vector<proto::SnapshotEntry> const& objects) {
    if (!hasEditor()) return;

    bool previous = m_applying;
    m_applying = true;
    for (auto const& entry : objects) {
        if (entry.id == proto::kInvalidId || m_byId.find(entry.id) != m_byId.end()) continue;
        GameObject* object = createObjectFromData(entry.data);
        if (!object) {
            log::warn("Live Editor: could not recreate remote object {}", entry.id);
            continue;
        }
        applyLayer(object, entry.layer);
        registerRemote(object, entry.id, entry.data);
    }
    m_applying = previous;
}

void Session::applyMove(proto::Transform const& transform) {
    if (!hasEditor()) return;
    GameObject* object = objectFor(transform.id);
    if (!object) return;

    auto it = m_tracked.find(object);
    if (it != m_tracked.end()) {
        // The local player is still moving this object, or just moved it. An
        // older move arriving now would snap it out from under them, which is
        // what looked like the level moving objects by itself; their own edit
        // is sent and wins instead.
        if (it->second.dirty) {
            setNotice(m_claims.holder(transform.id, m_clock), "is editing that too");
            return;
        }
        auto recent = m_localMoveClock.find(transform.id);
        if (recent != m_localMoveClock.end() && (m_clock - recent->second) < kLocalMoveGrace) {
            setNotice(m_claims.holder(transform.id, m_clock), "is editing that too");
            return;
        }
    }

    // Already there: repeating it would only make the editor redraw the
    // object (and its undeletable-undo bookkeeping) for nothing.
    if (it != m_tracked.end() && transformMatches(it->second, transform)) return;

    // The other player changed this object, so any undo entry that still holds
    // it would put back a position they have already replaced.
    forgetUndo(object);

    bool previous = m_applying;
    m_applying = true;
    setTransform(object, transform);
    applyLayer(object, transform.layer);

    if (it != m_tracked.end()) {
        storeTransform(it->second, transformOf(object, it->second.id));
        it->second.dirty = false;
        it->second.data = object->getSaveString(m_level);
    }
    m_applying = previous;
}

void Session::forgetUndo(GameObject* object) {
    if (!m_level || !object) return;

    auto purge = [object](cocos2d::CCArray* entries) {
        if (!entries) return;
        for (int i = static_cast<int>(entries->count()) - 1; i >= 0; --i) {
            auto* entry = static_cast<UndoObject*>(entries->objectAtIndex(static_cast<unsigned>(i)));
            if (!entry || !entry->m_objects) continue;
            for (unsigned j = 0; j < entry->m_objects->count(); ++j) {
                if (entry->m_objects->objectAtIndex(j) == object) {
                    entries->removeObjectAtIndex(static_cast<unsigned>(i));
                    break;
                }
            }
        }
    };

    purge(m_level->m_undoObjects);
    purge(m_level->m_redoObjects);
}

void Session::applyReplace(proto::SnapshotEntry const& entry) {
    if (!hasEditor() || entry.id == proto::kInvalidId) return;

    bool previous = m_applying;
    m_applying = true;

    GameObject* existing = objectFor(entry.id);
    if (existing) {
        deselect(existing);
        forgetUndo(existing);
        forget(existing);
        if (m_ui) {
            m_ui->deleteObject(existing, true);
        } else {
            m_level->removeObject(existing, true);
        }
    }

    GameObject* object = createObjectFromData(entry.data);
    if (object) {
        applyLayer(object, entry.layer);
        registerRemote(object, entry.id, entry.data);
    } else {
        log::warn("Live Editor: could not apply an edit to object {}", entry.id);
    }
    m_applying = previous;
}

void Session::applyRemoves(std::vector<proto::ObjectId> const& ids) {
    if (!hasEditor()) return;

    bool previous = m_applying;
    m_applying = true;
    for (auto id : ids) {
        GameObject* object = objectFor(id);
        if (!object) continue;
        deselect(object);
        forgetUndo(object);
        forget(object);
        if (m_ui) {
            m_ui->deleteObject(object, true);
        } else {
            m_level->removeObject(object, true);
        }
    }
    m_applying = previous;
}

void Session::flushChanges() {
    if (m_state != State::Active) return;
    if (m_pendingAdds.empty() && m_pendingRemoves.empty() && m_pendingMoves.empty() && m_pendingReplaces.empty()) {
        return;
    }
    m_changeCooldown = kChangeInterval;

    if (!m_pendingAdds.empty()) {
        for (size_t offset = 0; offset < m_pendingAdds.size(); offset += 64) {
            size_t end = std::min(m_pendingAdds.size(), offset + 64);
            std::vector<proto::SnapshotEntry> chunk(
                m_pendingAdds.begin() + static_cast<long>(offset),
                m_pendingAdds.begin() + static_cast<long>(end));
            enqueue(proto::makeAdd(chunk));
        }
        m_pendingAdds.clear();
    }

    for (auto const& [id, transform] : m_pendingMoves) {
        // Remember when this move left, so an older one from the other player
        // does not undo it a moment later.
        m_localMoveClock[id] = m_clock;
        // Say which object is being worked on, so two players on the same
        // object can see it instead of quietly overwriting each other.
        m_claims.claim(id, m_clientId, m_clock);
        enqueue(proto::makeClaim(id));
        enqueue(proto::makeMove(transform));
    }
    m_pendingMoves.clear();

    for (auto const& [id, entry] : m_pendingReplaces) {
        enqueue(proto::makeReplace(entry));
    }
    m_pendingReplaces.clear();

    if (!m_pendingRemoves.empty()) {
        for (size_t offset = 0; offset < m_pendingRemoves.size(); offset += 128) {
            size_t end = std::min(m_pendingRemoves.size(), offset + 128);
            std::vector<proto::ObjectId> chunk(
                m_pendingRemoves.begin() + static_cast<long>(offset),
                m_pendingRemoves.begin() + static_cast<long>(end));
            enqueue(proto::makeRemove(chunk));
        }
        m_pendingRemoves.clear();
    }
}

proto::LevelSettings Session::localLevelSettings() const {
    proto::LevelSettings out;
    if (!m_level) return out;

    if (auto* level = m_level->m_level) {
        out.songId = level->m_songID;
        out.audioTrack = level->m_audioTrack;
        out.songIDs = level->m_songIDs;
        out.sfxIDs = level->m_sfxIDs;
    }

    auto* settings = m_level->m_levelSettings;
    if (!settings) return out;

    out.background = settings->m_backgroundIndex;
    out.ground = settings->m_groundIndex;
    out.middleGround = settings->m_middleGroundIndex;
    out.font = settings->m_fontIndex;
    out.groundLine = settings->m_groundLineIndex;
    out.songOffset = settings->m_songOffset;
    out.startMode = settings->m_startMode;
    out.startSpeed = static_cast<int>(settings->m_startSpeed);
    out.startMini = settings->m_startMini;
    out.startDual = settings->m_startDual;
    out.twoPlayer = settings->m_twoPlayerMode;
    out.platformer = settings->m_platformerMode;
    out.mirror = settings->m_mirrorMode;
    out.rotate = settings->m_rotateGameplay;
    out.flipped = settings->m_isFlipped;
    out.reverse = settings->m_reverseGameplay;
    out.fadeIn = settings->m_fadeIn;
    out.fadeOut = settings->m_fadeOut;
    out.dontReset = settings->m_dontReset;
    out.startsWithStartPos = settings->m_startsWithStartPos;
    out.resetCamera = settings->m_resetCamera;
    out.disableStartPos = settings->m_disableStartPos;
    out.allowMultiRotation = settings->m_allowMultiRotation;
    out.enablePlayerSqueeze = settings->m_enablePlayerSqueeze;
    out.fixGravityBug = settings->m_fixGravityBug;
    out.fixNegativeScale = settings->m_fixNegativeScale;
    out.fixRobotJump = settings->m_fixRobotJump;
    out.dynamicLevelHeight = settings->m_dynamicLevelHeight;
    out.sortGroups = settings->m_sortGroups;
    out.fixRadiusCollision = settings->m_fixRadiusCollision;
    out.enable22Changes = settings->m_enable22Changes;
    out.showEditorTime = settings->m_showEditorTime;
    out.showEditorTimeCopies = settings->m_showEditorTimeCopies;
    out.allowStaticRotate = settings->m_allowStaticRotate;
    out.reverseSync = settings->m_reverseSync;
    out.decreaseBoostSlide = settings->m_decreaseBoostSlide;
    out.enableImpulseFix = settings->m_enableImpulseFix;
    out.freeMode = settings->m_freeMode;
    out.noTimePenalty = settings->m_noTimePenalty;
    out.colorPage = settings->m_colorPage;
    out.spawnGroup = settings->m_spawnGroup;
    out.targetOrder = settings->m_targetOrder;
    out.targetChannel = settings->m_targetChannel;
    // kA14, the lines the Guideline Creator made. They are saved with the
    // level, so they must be shared like the rest of the header.
    out.guidelines = settings->m_guidelineString;
    // The saved values the game has no UI for (see LevelSettingsObject).
    out.settingA23 = settings->m_propertykA23;
    out.settingA24 = settings->m_propertykA24;
    out.settingA44 = settings->m_propertykA44;
    // out.nextFreeID stays 0: unique ids are allocated per editor (see
    // applySettings), so it is not part of what the room shares.
    if (settings->m_effectManager) {
        out.colors = settings->m_effectManager->getSaveString();
    }
    return out;
}

std::vector<std::string> Session::collectLocal(std::vector<GameObject*>& order) const {
    order.clear();
    std::vector<std::string> data;
    if (!m_level) return data;

    auto* objects = m_level->getAllObjects();
    if (!objects) return data;

    unsigned count = objects->count();
    order.reserve(count);
    data.reserve(count);
    for (unsigned i = 0; i < count; ++i) {
        auto* object = static_cast<GameObject*>(objects->objectAtIndex(i));
        if (!object) continue;
        order.push_back(object);
        data.push_back(object->getSaveString(m_level));
    }
    return data;
}

bool Session::transformMatches(Tracked const& tracked, proto::Transform const& transform) {
    // Compared with the shared tolerance: an object that snapped into place is
    // settled, and must not look like it is still moving to the other players.
    proto::Transform known;
    known.id = tracked.id;
    known.x = tracked.x;
    known.y = tracked.y;
    known.rotation = tracked.rotation;
    known.rotationX = tracked.rotationX;
    known.rotationY = tracked.rotationY;
    known.scaleX = tracked.scaleX;
    known.scaleY = tracked.scaleY;
    known.flipX = tracked.flipX;
    known.flipY = tracked.flipY;
    known.layer = tracked.layer;
    return proto::sameTransform(known, transform);
}

void Session::storeTransform(Tracked& tracked, proto::Transform const& transform) {
    tracked.x = transform.x;
    tracked.y = transform.y;
    tracked.rotation = transform.rotation;
    tracked.rotationX = transform.rotationX;
    tracked.rotationY = transform.rotationY;
    tracked.scaleX = transform.scaleX;
    tracked.scaleY = transform.scaleY;
    tracked.flipX = transform.flipX;
    tracked.flipY = transform.flipY;
    tracked.layer = transform.layer;
}

namespace {
// Applies a remote move to the editor's own bookkeeping. The editor's own
// objectMoved() also records the move in its undo history, which would let the
// undo button reverse another player's edit; updateObjectSection() refreshes
// the section without touching undo and is exported on every platform (the
// Windows build of 2.2091 has no objectMoved binding at all).
void notifyObjectMoved(LevelEditorLayer* level, GameObject* object) {
    level->updateObjectSection(object);
}
} // namespace

void Session::applyLayer(GameObject* object, int layer) {
    if (!object || !m_level) return;
    if (object->m_editorLayer == layer) return;

    // The editor draws objects in their editor layer, so this is what decides
    // which object is in front. Re-file it with the editor so the change shows
    // immediately instead of on the next reload.
    object->m_editorLayer = layer;
    notifyObjectMoved(m_level, object);
}

void Session::setTransform(GameObject* object, proto::Transform const& transform) {
    if (!m_level) return;

    object->setPosition(CCPoint(static_cast<float>(transform.x), static_cast<float>(transform.y)));
    object->setRotation(transform.rotation);
    object->setRotationX(transform.rotationX);
    object->setRotationY(transform.rotationY);
    object->setScaleX(transform.scaleX);
    object->setScaleY(transform.scaleY);
    object->setFlipX(transform.flipX);
    object->setFlipY(transform.flipY);
    notifyObjectMoved(m_level, object);
}

proto::Transform Session::transformOf(GameObject* object, proto::ObjectId id) const {
    proto::Transform transform;
    transform.id = id;
    transform.x = object->getPositionX();
    transform.y = object->getPositionY();
    transform.rotation = object->getRotation();
    transform.rotationX = object->getRotationX();
    transform.rotationY = object->getRotationY();
    transform.scaleX = object->getScaleX();
    transform.scaleY = object->getScaleY();
    transform.flipX = object->isFlipX();
    transform.flipY = object->isFlipY();
    transform.layer = object->m_editorLayer;
    return transform;
}

proto::ObjectId Session::nextObjectId() {
    return proto::makeObjectId(m_clientId, ++m_counter);
}

void Session::replayDeferred() {
    if (m_deferred.empty()) return;
    auto deferred = std::move(m_deferred);
    m_deferred.clear();
    m_needsResync = false;
    for (auto const& event : deferred) {
        handleEvent(event);
    }
}

void Session::applyClaim(int from, proto::ObjectId id) {
    if (from == 0 || from == m_clientId || id == proto::kInvalidId) return;

    // Their lease is recorded, but this player's own edit is never dropped for
    // it: the local editor is the truth for what is on screen here. What the
    // claim buys is an explanation when a move of theirs is ignored.
    m_claims.claim(id, from, m_clock);
    if (m_claims.holder(id, m_clock) == m_clientId) {
        setNotice(from, "is editing that too");
    }
}

void Session::setNotice(int from, std::string const& text) {
    std::string name = "Another player";
    for (auto const& member : m_members) {
        if (member.id == from && !member.name.empty()) {
            name = member.name;
            break;
        }
    }
    m_peerEditNotice = name + " " + text;
    m_peerEditNoticeUntil = m_clock + 2.5f;
}

std::string Session::notice() const {
    if (m_clock >= m_peerEditNoticeUntil) return {};
    return m_peerEditNotice;
}

char const* Session::stateLabel() const {
    switch (m_state) {
        case State::Idle: return "idle";
        case State::Connecting: return "connecting";
        case State::WaitingForHost: return "waiting for the host";
        case State::Active: return "active";
        case State::Failed: return "failed";
    }
    return "idle";
}

std::string Session::diagnostics() const {
    diag::Facts facts;
    if (auto* mod = Mod::get()) facts.version = mod->getVersion().toNonVString(false);
    facts.platform = platformLabel();
    facts.relay = m_settings.serverUrl;
    facts.state = stateLabel();
    facts.code = m_code;
    facts.roomTitle = m_roomTitle;
    facts.host = isHost();
    facts.members = static_cast<int>(m_members.size());
    facts.objects = static_cast<int>(m_tracked.size());
    facts.outbox = static_cast<int>(m_outbox.size());
    facts.deferred = static_cast<int>(m_deferred.size());
    facts.claims = static_cast<int>(m_claims.live(m_clock));
    facts.pollSeconds = m_pollCooldown;
    facts.scanMs = m_scanStats.avgMs;
    facts.scanP95Ms = m_scanStats.p95Ms;
    facts.updateStatus = update::status();
    facts.status = m_status;
    facts.error = m_error;
    return diag::report(facts);
}

bool Session::writeLevelBackup(std::string const& reason) {
    if (!hasEditor()) return false;
    auto* mod = Mod::get();
    if (!mod) return false;

    std::vector<GameObject*> order;
    auto objects = collectLocal(order);
    if (objects.empty()) return false;

    auto folder = mod->getSaveDir() / "backups";
    if (!file::createDirectoryAll(folder).isOk()) {
        log::warn("Live Editor: could not create the backups folder for {}", reason);
        return false;
    }

    std::time_t now = std::time(nullptr);
    std::tm utc{};
#if defined(GEODE_IS_WINDOWS)
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    char stamp[32];
    std::snprintf(stamp, sizeof(stamp), "%04d-%02d-%02d-%02d%02d%02d", utc.tm_year + 1900,
                  utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec);

    std::string name = "level";
    if (m_level && m_level->m_level) name = std::string(m_level->m_level->m_levelName);

    auto path = folder / backup::fileName(name, stamp);
    auto written = file::writeString(path, backup::levelString(objects));
    if (!written.isOk()) {
        log::warn("Live Editor: could not write the {} backup to {}", reason, path);
        return false;
    }
    log::info("Live Editor: backed up {} objects before {} to {}", objects.size(), reason, path);

    // Keep the folder small: ten backups is plenty to recover a mistake from.
    auto entries = file::readDirectory(folder);
    if (entries.isOk()) {
        std::vector<asp::fs::Path> files;
        for (auto const& entry : entries.unwrap()) {
            if (entry.extension() == ".gmd") files.push_back(entry);
        }
        std::sort(files.begin(), files.end());
        auto drop = backup::pruneCount(files.size());
        for (std::size_t i = 0; i < drop && i < files.size(); ++i) {
            (void)std::remove(files[i].string().c_str());
        }
    }
    return true;
}

void Session::requestRelaySnapshot() {
    if (m_state != State::WaitingForHost || m_baseUrl.empty() || m_code.empty()) return;
    if (m_relaySnapshotTried) return;
    m_relaySnapshotTried = true;

    std::string url = m_baseUrl + "/api/rooms/" + m_code + "/snapshot";
    std::weak_ptr<Session> weak = weak_from_this();
    uint32_t generation = m_generation;

    async::spawn(web::WebRequest().timeout(asp::Duration::fromSecs(20.0)).get(url),
                 [weak, generation](web::WebResponse response) {
        auto self = weak.lock();
        if (!self || self->m_generation != generation) return;
        if (self->m_state != State::WaitingForHost) return;
        if (!response.ok()) return;

        auto json = Json::parse(response.string().unwrapOr(std::string()));
        if (!json) return;
        auto const* chunks = json->find("chunks");
        if (!chunks || !chunks->isArray() || chunks->items().empty()) return;

        log::info("Live Editor: restoring the room's level from the relay");
        for (auto const& entry : chunks->items()) {
            auto event = proto::parseEvent(entry);
            // The relay stored these addressed to whichever player the host was
            // sending to; they belong to this player now.
            event.to = self->m_clientId;
            self->handleEvent(event);
        }
        self->m_relaySnapshotTried = true;
    });
}

void Session::resetTracked() {
    // The counter is not reset with the maps: the level keeps objects that were
    // handed ids from this client, and a new object reusing one of them would
    // make every move, edit and delete for the old id hit the new object.
    for (auto const& [id, object] : m_byId) {
        if (proto::clientIdOf(id) == m_clientId) {
            m_counter = std::max(m_counter, proto::counterOf(id));
        }
    }

    m_tracked.clear();
    m_byId.clear();
    m_seen.clear();
    m_pendingAdds.clear();
    m_pendingRemoves.clear();
    m_pendingReplaces.clear();
    m_pendingMoves.clear();
    m_localMoveClock.clear();
    m_scanCooldown = 0.f;
    m_deepCooldown = kDeepInterval;
}

}  // namespace liveedit
