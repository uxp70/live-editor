#pragma once

#include <Geode/Geode.hpp>

#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../core/Claims.hpp"
#include "../core/Perf.hpp"
#include "../core/Protocol.hpp"

namespace liveedit {

struct Settings {
    std::string serverUrl = "http://127.0.0.1:3004";
    std::string displayName;
    bool showCursors = true;
    bool deepSync = true;
    float editThrottle = 0.2f;
};

// Extra options for a new room. Both are optional: a room without a password
// is open, and a room without a title shows up as "Session CODE".
struct RoomOptions {
    std::string title;
    std::string password;
};

struct PeerCursor {
    proto::Member member;
    cocos2d::CCPoint position;
    float updatedAt = 0.f;
};

// Owns the editor session: the relay connection, the id map between the local
// editor's GameObjects and the session ids other players use, and the diffing
// that turns local edits into messages (and back).
//
// Everything here runs on the main thread: Geode delivers web callbacks on the
// main thread, and all GD edits must happen there anyway.
class Session final : public std::enable_shared_from_this<Session> {
public:
    using Ptr = std::shared_ptr<Session>;

    enum class State {
        Idle,
        Connecting,
        WaitingForHost,
        Active,
        Failed,
    };

    static Ptr ensure();
    static void shutdown();

    Session() = default;

    State state() const { return m_state; }
    bool isActive() const { return m_state == State::Active; }
    bool isBusy() const { return m_state == State::Connecting || m_state == State::WaitingForHost; }
    bool isHost() const { return m_clientId != 0 && m_clientId == m_hostId; }

    std::string const& code() const { return m_code; }
    std::string const& error() const { return m_error; }
    std::string const& status() const { return m_status; }
    std::vector<proto::Member> const& members() const { return m_members; }
    Settings const& settings() const { return m_settings; }
    std::string serverUrl() const { return m_settings.serverUrl; }
    std::string myName() const;
    int clientId() const { return m_clientId; }
    int hostId() const { return m_hostId; }

    void host(RoomOptions options = {});
    void join(std::string code, std::string password = {});
    void leave();

    // Room browser -----------------------------------------------------------
    // Rooms on the configured relay that currently have people in them.
    void refreshRooms();
    proto::RoomList const& rooms() const { return m_rooms; }
    bool roomsLoading() const { return m_roomsLoading; }
    std::string const& roomsError() const { return m_roomsError; }
    std::string const& roomTitle() const { return m_roomTitle; }

    // A locked room refused the join: the UI asks for the password and calls
    // join(passwordCode(), password). Cleared once the prompt is shown.
    bool wantsPassword() const { return m_wantsPassword; }
    std::string const& passwordCode() const { return m_passwordCode; }
    void clearPasswordRequest();

    // Editor binding ---------------------------------------------------------
    void attach(EditorUI* ui, LevelEditorLayer* level);
    void detach();
    void tick(float dt);
    bool hasEditor() const { return m_ui != nullptr && m_level != nullptr; }

    // Snapshot mismatch ------------------------------------------------------
    bool hasPendingMismatch() const { return m_pendingMismatch; }
    std::string mismatchSummary() const { return m_mismatchSummary; }
    void acceptHostLevel();
    void rejectHostLevel();

    // Presence ---------------------------------------------------------------
    std::vector<PeerCursor> cursors() const;

    // A short line for the chip when a remote edit had to be ignored because
    // this player is still moving the object. Empty when there is nothing to
    // say, so the chip keeps its normal text.
    std::string notice() const;

    // Everything a bug report needs, as one block of text: version, platform,
    // relay, session, counters, timings and the last error. No token, no
    // password and no level content.
    std::string diagnostics() const;

private:
    struct Tracked {
        proto::ObjectId id = proto::kInvalidId;
        std::string data;
        double x = 0.0;
        double y = 0.0;
        float rotation = 0.f;
        float rotationX = 0.f;
        float rotationY = 0.f;
        float scaleX = 1.f;
        float scaleY = 1.f;
        bool flipX = false;
        bool flipY = false;
        int layer = 0;
        float dirtySince = 0.f;
        bool dirty = false;
    };

    // --- settings -----------------------------------------------------------
    void refreshSettings();

    // --- room lifecycle -----------------------------------------------------
    void fail(std::string message);
    void stopRoom();
    void requestRoom(bool create, std::string code, RoomOptions options);
    void handleRoomResponse(geode::utils::web::WebResponse response, bool created);
    void handleRoomInfo(proto::RoomInfo const& info, bool created);
    void handleRoomsResponse(geode::utils::web::WebResponse response);

    // --- transport ----------------------------------------------------------
    void postJson(std::string const& path, Json const& body,
                  std::function<void(geode::utils::web::WebResponse)> callback);
    void enqueue(Json message);
    void sendNext();
    void pollNow();
    void handlePollResponse(geode::utils::web::WebResponse response);

    // --- events -------------------------------------------------------------
    void handleEvent(proto::Event const& event);
    void onMemberJoined(int clientId, proto::Member const& member);
    void maybeAdoptOnPromotion();
    void sendSnapshotTo(int clientId);
    void onSnapshotChunk(proto::Event const& event);
    void processPendingSnapshot();
    proto::LevelSettings localLevelSettings() const;
    // Takes the host's whole level header: song, colours, background and the
    // start/gameplay settings, so both editors build and save the same level.
    void applySettings(proto::LevelSettings const& settings);
    void applySong(int songId, int audioTrack);
    // Plays the song the new id points at: changing the id alone leaves the
    // editor playing the track it started with, so the two players would hear
    // different music.
    void restartMusic(int songId);
    void applyColors(std::string const& colors);
    // Tells the room when the level header changes mid-session. Whoever changes
    // it shares the whole header; the last change wins.
    void broadcastSettings();
    // Puts a remote object in the editor layer it was created in.
    void applyLayer(GameObject* object, int layer);
    void adoptSnapshot(std::vector<proto::SnapshotEntry> const& objects,
                       std::vector<GameObject*> const& order,
                       std::vector<std::string> const& data,
                       proto::ReconcileResult const& result);

    // --- editor sync --------------------------------------------------------
    void tickCursor(float dt);
    void scanObjects(bool deep);
    void registerLocal(GameObject* object);
    void registerRemote(GameObject* object, proto::ObjectId id, std::string data);
    void forget(GameObject* object);
    GameObject* objectFor(proto::ObjectId id) const;
    bool isSelected(GameObject* object) const;
    void deselect(GameObject* object);
    GameObject* createObjectFromData(std::string const& data);
    void applyAdds(std::vector<proto::SnapshotEntry> const& objects);
    // Drops undo and redo entries that hold this object, so the undo button can
    // never reverse something another player changed.
    void forgetUndo(GameObject* object);
    void applyMove(proto::Transform const& transform);
    void applyReplace(proto::SnapshotEntry const& entry);
    void applyRemoves(std::vector<proto::ObjectId> const& ids);
    void flushChanges();
    std::vector<std::string> collectLocal(std::vector<GameObject*>& order) const;
    static bool transformMatches(Tracked const& tracked, proto::Transform const& transform);
    static void storeTransform(Tracked& tracked, proto::Transform const& transform);
    void setTransform(GameObject* object, proto::Transform const& transform);
    proto::Transform transformOf(GameObject* object, proto::ObjectId id) const;
    proto::ObjectId nextObjectId();
    void resetTracked();
    void replayDeferred();
    char const* stateLabel() const;
    void applyClaim(int from, proto::ObjectId id);
    // Copies the level's objects to the mod's save folder before anything
    // destructive happens. "Replace mine" is the only action here that throws
    // a player's work away, and until now nothing kept a copy of it.
    bool writeLevelBackup(std::string const& reason);
    void setNotice(int from, std::string const& text);
    // Asks the relay for the room's last full snapshot. A host that vanished
    // after uploading its level no longer takes the level with it.
    void requestRelaySnapshot();

    static Ptr& current();

    // --- state --------------------------------------------------------------
    State m_state = State::Idle;
    Settings m_settings;
    float m_clock = 0.f;

    std::string m_baseUrl;
    std::string m_code;
    std::string m_token;
    std::string m_status = "Not connected";
    std::string m_error;
    std::string m_roomTitle;

    proto::RoomList m_rooms;
    bool m_roomsLoading = false;
    std::string m_roomsError;
    uint32_t m_roomsGeneration = 1;
    bool m_wantsPassword = false;
    std::string m_passwordCode;
    int m_clientId = 0;
    int m_hostId = 0;
    int64_t m_seq = 0;
    std::vector<proto::Member> m_members;

    bool m_polling = false;
    bool m_sending = false;
    // Every callback that belongs to a room captures the generation it was
    // started in; leaving or failing bumps it, so late replies from an old
    // room can never touch the next one.
    uint32_t m_generation = 1;
    int m_sendFailures = 0;
    bool m_outboxOverflow = false;
    float m_pollCooldown = 0.f;
    float m_sendCooldown = 0.f;
    int m_pollFailures = 0;
    float m_helloCooldown = 0.f;

    std::deque<Json> m_outbox;
    std::vector<proto::SnapshotEntry> m_pendingAdds;
    std::vector<proto::ObjectId> m_pendingRemoves;
    std::unordered_map<proto::ObjectId, proto::SnapshotEntry> m_pendingReplaces;
    std::unordered_map<proto::ObjectId, proto::Transform> m_pendingMoves;
    float m_changeCooldown = 0.f;

    float m_settingsCooldown = 0.f;

    EditorUI* m_ui = nullptr;
    LevelEditorLayer* m_level = nullptr;

    std::unordered_map<GameObject*, Tracked> m_tracked;
    std::unordered_map<proto::ObjectId, GameObject*> m_byId;
    // When this player last sent a move for an id. An older move from someone
    // else is ignored for a moment, so the two edits cannot tug the object
    // back and forth, which is what looked like objects moving on their own.
    std::unordered_map<proto::ObjectId, float> m_localMoveClock;
    std::unordered_set<GameObject*> m_seen;
    uint32_t m_counter = 0;
    float m_scanCooldown = 0.f;
    float m_deepCooldown = 0.f;
    bool m_applying = false;

    bool m_needsResync = false;
    bool m_snapshotActive = false;
    float m_snapshotClock = 0.f;
    bool m_pendingMismatch = false;
    std::string m_mismatchSummary;
    proto::LevelSettings m_pendingHostSettings;
    bool m_pendingHostSettingsKnown = false;
    // The level header this player last had or sent. Every member compares
    // against it, so one change is sent once and never echoed back.
    proto::LevelSettings m_sentSettings;
    bool m_sentSettingsKnown = false;
    float m_shareCooldown = 0.f;
    std::vector<proto::SnapshotEntry> m_pendingObjects;
    std::vector<proto::Event> m_deferred;

    // Who is editing what, so an ignored edit can be explained instead of
    // silently vanishing. Leases expire on their own.
    claims::Table m_claims;
    perf::Stats m_scanStats;
    std::string m_peerEditNotice;
    float m_peerEditNoticeUntil = 0.f;
    float m_relaySnapshotCooldown = 0.f;
    bool m_relaySnapshotTried = false;

    std::unordered_map<int, PeerCursor> m_cursors;
    cocos2d::CCPoint m_lastCursor{-10000.f, -10000.f};
    float m_cursorCooldown = 0.f;
};

}  // namespace liveedit
