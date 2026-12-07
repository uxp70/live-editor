#include "Protocol.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>
#include <unordered_map>

namespace liveedit::proto {

namespace {

Member memberFromJson(Json const& json) {
    Member member;
    member.id = static_cast<int>(json.find("id") ? json.find("id")->asInt() : 0);
    if (auto const* name = json.find("name")) member.name = name->asString();
    if (auto const* color = json.find("color")) member.color = static_cast<uint32_t>(color->asUint(0xFFFFFF));
    return member;
}

Json objectToJson(SnapshotEntry const& object) {
    Json array = Json::array();
    array.push(object.id);
    array.push(object.data);
    array.push(object.layer);
    return array;
}

SnapshotEntry objectFromJson(Json const& json) {
    SnapshotEntry object;
    if (json.isArray()) {
        auto const& items = json.items();
        if (items.size() > 0) object.id = items[0].asUint();
        if (items.size() > 1) object.data = items[1].asString();
        if (items.size() > 2) object.layer = static_cast<int>(items[2].asInt());
    }
    return object;
}

EventType eventTypeFromName(std::string_view name) {
    if (name == "hello") return EventType::Hello;
    if (name == "member-join") return EventType::MemberJoin;
    if (name == "member-leave") return EventType::MemberLeave;
    if (name == "snapshot") return EventType::Snapshot;
    if (name == "song") return EventType::Song;
    if (name == "settings") return EventType::Settings;
    if (name == "add") return EventType::Add;
    if (name == "move") return EventType::Move;
    if (name == "replace") return EventType::Replace;
    if (name == "remove") return EventType::Remove;
    if (name == "claim") return EventType::Claim;
    if (name == "cursor") return EventType::Cursor;
    if (name == "error") return EventType::Error;
    if (name == "resync") return EventType::Resync;
    if (name == "host-change") return EventType::HostChange;
    return EventType::Unknown;
}

Json baseMessage(std::string_view type) {
    Json json = Json::object();
    json.set("type", type);
    return json;
}

Json levelSettingsToJson(LevelSettings const& s) {
    Json json = Json::object();
    json.set("song", s.songId);
    json.set("track", s.audioTrack);
    json.set("bg", s.background);
    json.set("ground", s.ground);
    json.set("mid", s.middleGround);
    json.set("font", s.font);
    json.set("line", s.groundLine);
    json.set("offset", static_cast<double>(s.songOffset));
    json.set("mode", s.startMode);
    json.set("speed", s.startSpeed);
    json.set("mini", s.startMini);
    json.set("dual", s.startDual);
    json.set("twoPlayer", s.twoPlayer);
    json.set("platformer", s.platformer);
    json.set("mirror", s.mirror);
    json.set("rotate", s.rotate);
    json.set("flipped", s.flipped);
    json.set("reverse", s.reverse);
    json.set("fadeIn", s.fadeIn);
    json.set("fadeOut", s.fadeOut);
    json.set("dontReset", s.dontReset);
    json.set("startPos", s.startsWithStartPos);
    json.set("resetCamera", s.resetCamera);
    json.set("noStartPos", s.disableStartPos);
    json.set("multiRotate", s.allowMultiRotation);
    json.set("squeeze", s.enablePlayerSqueeze);
    json.set("fixGravity", s.fixGravityBug);
    json.set("fixScale", s.fixNegativeScale);
    json.set("fixRobot", s.fixRobotJump);
    json.set("dynamicHeight", s.dynamicLevelHeight);
    json.set("sortGroups", s.sortGroups);
    json.set("fixRadius", s.fixRadiusCollision);
    json.set("changes22", s.enable22Changes);
    json.set("editorTime", s.showEditorTime);
    json.set("editorTimeCopies", s.showEditorTimeCopies);
    json.set("staticRotate", s.allowStaticRotate);
    json.set("reverseSync", s.reverseSync);
    json.set("boostSlide", s.decreaseBoostSlide);
    json.set("impulseFix", s.enableImpulseFix);
    json.set("freeMode", s.freeMode);
    json.set("noTimePenalty", s.noTimePenalty);
    json.set("colors", s.colors);
    json.set("colorPage", s.colorPage);
    json.set("spawnGroup", s.spawnGroup);
    json.set("targetOrder", s.targetOrder);
    json.set("targetChannel", s.targetChannel);
    json.set("guidelines", s.guidelines);
    json.set("kA23", s.settingA23);
    json.set("kA24", s.settingA24);
    json.set("kA44", s.settingA44);
    json.set("nextFreeID", s.nextFreeID);
    json.set("songIDs", s.songIDs);
    json.set("sfxIDs", s.sfxIDs);
    return json;
}

LevelSettings levelSettingsFromJson(Json const& json) {
    LevelSettings s;
    if (auto const* v = json.find("song")) s.songId = static_cast<int>(v->asInt());
    if (auto const* v = json.find("track")) s.audioTrack = static_cast<int>(v->asInt());
    if (auto const* v = json.find("bg")) s.background = static_cast<int>(v->asInt());
    if (auto const* v = json.find("ground")) s.ground = static_cast<int>(v->asInt());
    if (auto const* v = json.find("mid")) s.middleGround = static_cast<int>(v->asInt());
    if (auto const* v = json.find("font")) s.font = static_cast<int>(v->asInt());
    if (auto const* v = json.find("line")) s.groundLine = static_cast<int>(v->asInt());
    if (auto const* v = json.find("offset")) s.songOffset = static_cast<float>(v->asNumber());
    if (auto const* v = json.find("mode")) s.startMode = static_cast<int>(v->asInt());
    if (auto const* v = json.find("speed")) s.startSpeed = static_cast<int>(v->asInt());
    if (auto const* v = json.find("mini")) s.startMini = v->asBool();
    if (auto const* v = json.find("dual")) s.startDual = v->asBool();
    if (auto const* v = json.find("twoPlayer")) s.twoPlayer = v->asBool();
    if (auto const* v = json.find("platformer")) s.platformer = v->asBool();
    if (auto const* v = json.find("mirror")) s.mirror = v->asBool();
    if (auto const* v = json.find("rotate")) s.rotate = v->asBool();
    if (auto const* v = json.find("flipped")) s.flipped = v->asBool();
    if (auto const* v = json.find("reverse")) s.reverse = v->asBool();
    if (auto const* v = json.find("fadeIn")) s.fadeIn = v->asBool();
    if (auto const* v = json.find("fadeOut")) s.fadeOut = v->asBool();
    if (auto const* v = json.find("dontReset")) s.dontReset = v->asBool();
    if (auto const* v = json.find("startPos")) s.startsWithStartPos = v->asBool();
    if (auto const* v = json.find("resetCamera")) s.resetCamera = v->asBool();
    if (auto const* v = json.find("noStartPos")) s.disableStartPos = v->asBool();
    if (auto const* v = json.find("multiRotate")) s.allowMultiRotation = v->asBool();
    if (auto const* v = json.find("squeeze")) s.enablePlayerSqueeze = v->asBool();
    if (auto const* v = json.find("fixGravity")) s.fixGravityBug = v->asBool();
    if (auto const* v = json.find("fixScale")) s.fixNegativeScale = v->asBool();
    if (auto const* v = json.find("fixRobot")) s.fixRobotJump = v->asBool();
    if (auto const* v = json.find("dynamicHeight")) s.dynamicLevelHeight = v->asBool();
    if (auto const* v = json.find("sortGroups")) s.sortGroups = v->asBool();
    if (auto const* v = json.find("fixRadius")) s.fixRadiusCollision = v->asBool();
    if (auto const* v = json.find("changes22")) s.enable22Changes = v->asBool();
    if (auto const* v = json.find("editorTime")) s.showEditorTime = v->asBool();
    if (auto const* v = json.find("editorTimeCopies")) s.showEditorTimeCopies = v->asBool();
    if (auto const* v = json.find("staticRotate")) s.allowStaticRotate = v->asBool();
    if (auto const* v = json.find("reverseSync")) s.reverseSync = v->asBool();
    if (auto const* v = json.find("boostSlide")) s.decreaseBoostSlide = v->asBool();
    if (auto const* v = json.find("impulseFix")) s.enableImpulseFix = v->asBool();
    if (auto const* v = json.find("freeMode")) s.freeMode = v->asBool();
    if (auto const* v = json.find("noTimePenalty")) s.noTimePenalty = v->asBool();
    if (auto const* v = json.find("colors")) s.colors = v->asString();
    if (auto const* v = json.find("colorPage")) s.colorPage = static_cast<int>(v->asInt());
    if (auto const* v = json.find("spawnGroup")) s.spawnGroup = static_cast<int>(v->asInt());
    if (auto const* v = json.find("targetOrder")) s.targetOrder = static_cast<int>(v->asInt());
    if (auto const* v = json.find("targetChannel")) s.targetChannel = static_cast<int>(v->asInt());
    if (auto const* v = json.find("guidelines")) s.guidelines = v->asString();
    if (auto const* v = json.find("kA23")) s.settingA23 = v->asBool();
    if (auto const* v = json.find("kA24")) s.settingA24 = v->asBool();
    if (auto const* v = json.find("kA44")) s.settingA44 = static_cast<int>(v->asInt());
    if (auto const* v = json.find("nextFreeID")) s.nextFreeID = static_cast<int>(v->asInt());
    if (auto const* v = json.find("songIDs")) s.songIDs = v->asString();
    if (auto const* v = json.find("sfxIDs")) s.sfxIDs = v->asString();
    return s;
}

}  // namespace

Json makeHello() {
    return baseMessage("hello");
}

Json makeCursor(double x, double y) {
    Json json = baseMessage("cursor");
    json.set("x", x);
    json.set("y", y);
    return json;
}

Json makeSong(int songId, int audioTrack) {
    Json json = baseMessage("song");
    json.set("song", songId);
    json.set("track", audioTrack);
    return json;
}

Json makeSettings(LevelSettings const& settings) {
    Json json = baseMessage("settings");
    json.set("settings", levelSettingsToJson(settings));
    return json;
}

std::vector<int> colorChannelIds(std::string_view colors) {
    std::vector<int> ids;
    size_t start = 0;
    while (start < colors.size()) {
        size_t end = colors.find('|', start);
        if (end == std::string_view::npos) end = colors.size();

        // Every channel is a run of ``key_value_`` pairs; key 6 is its id.
        size_t pos = start;
        while (pos < end) {
            size_t keyEnd = colors.find('_', pos);
            if (keyEnd == std::string_view::npos || keyEnd >= end) break;
            size_t valueStart = keyEnd + 1;
            size_t valueEnd = colors.find('_', valueStart);
            if (valueEnd == std::string_view::npos || valueEnd > end) valueEnd = end;

            if (colors.substr(pos, keyEnd - pos) == "6" && valueEnd > valueStart) {
                ids.push_back(std::atoi(std::string(colors.substr(valueStart, valueEnd - valueStart)).c_str()));
            }
            pos = valueEnd + 1;
        }
        start = end + 1;
    }
    return ids;
}

bool canPruneColors(std::vector<int> const& hostIds, std::vector<int> const& presentIds) {
    if (hostIds.empty()) return false;
    for (int id : hostIds) {
        if (std::find(presentIds.begin(), presentIds.end(), id) == presentIds.end()) return false;
    }
    return true;
}

std::string mergeIdLists(std::string_view first, std::string_view second) {
    std::set<long long> ids;
    auto take = [&ids](std::string_view list) {
        size_t start = 0;
        while (start < list.size()) {
            size_t end = list.find(',', start);
            if (end == std::string_view::npos) end = list.size();
            auto token = list.substr(start, end - start);
            while (!token.empty() && (token.front() == ' ' || token.front() == '\t')) token.remove_prefix(1);
            while (!token.empty() && (token.back() == ' ' || token.back() == '\t')) token.remove_suffix(1);
            if (!token.empty()) {
                std::string text(token);
                char* stop = nullptr;
                long long value = std::strtoll(text.c_str(), &stop, 10);
                // Only whole numbers are ids; anything else was never a list.
                if (stop && *stop == '\0') ids.insert(value);
            }
            start = end + 1;
        }
    };
    take(first);
    take(second);

    std::string out;
    for (auto id : ids) {
        if (!out.empty()) out.push_back(',');
        out += std::to_string(id);
    }
    return out;
}

bool sameTransform(Transform const& first, Transform const& second) {
    constexpr double kTolerance = 0.001;
    auto same = [](double a, double b) { return std::fabs(a - b) <= kTolerance; };

    return same(first.x, second.x) && same(first.y, second.y)
        && same(first.rotation, second.rotation)
        && same(first.rotationX, second.rotationX)
        && same(first.rotationY, second.rotationY)
        && same(first.scaleX, second.scaleX)
        && same(first.scaleY, second.scaleY)
        && first.flipX == second.flipX
        && first.flipY == second.flipY
        && first.layer == second.layer;
}

std::string nonTransformData(std::string_view data) {
    // Geometry Dash writes objects as `key,value,key,value,...;` with one
    // string per object. Keys 2/3 are position, 4/5 flip, 6 rotation and 32/33
    // scale - everything a move message covers.
    auto isTransformKey = [](std::string_view key) {
        return key == "2" || key == "3" || key == "4" || key == "5"
            || key == "6" || key == "32" || key == "33";
    };

    std::string out;
    size_t start = 0;
    while (start < data.size()) {
        size_t end = data.find(';', start);
        if (end == std::string_view::npos) end = data.size();
        auto object = data.substr(start, end - start);

        std::vector<std::string_view> tokens;
        size_t pos = 0;
        while (pos <= object.size()) {
            size_t comma = object.find(',', pos);
            if (comma == std::string_view::npos) comma = object.size();
            if (comma > pos) tokens.push_back(object.substr(pos, comma - pos));
            if (comma == object.size()) break;
            pos = comma + 1;
        }

        if (tokens.size() % 2 != 0) {
            // A shape this does not understand is compared whole, which can
            // only cost an extra replace, never a lost edit.
            return std::string(data);
        }
        for (size_t i = 0; i + 1 < tokens.size(); i += 2) {
            if (isTransformKey(tokens[i])) continue;
            out.append(tokens[i]);
            out.push_back(',');
            out.append(tokens[i + 1]);
            out.push_back(',');
        }
        out.push_back(';');
        start = end + 1;
    }
    return out;
}

Json makeAdd(std::vector<SnapshotEntry> const& objects) {
    Json json = baseMessage("add");
    Json list = Json::array();
    for (auto const& object : objects) {
        list.push(objectToJson(object));
    }
    json.set("objects", std::move(list));
    return json;
}

Json makeMove(Transform const& transform) {
    Json json = baseMessage("move");
    json.set("id", transform.id);
    json.set("x", transform.x);
    json.set("y", transform.y);
    json.set("rot", static_cast<double>(transform.rotation));
    json.set("rotX", static_cast<double>(transform.rotationX));
    json.set("rotY", static_cast<double>(transform.rotationY));
    json.set("sx", static_cast<double>(transform.scaleX));
    json.set("sy", static_cast<double>(transform.scaleY));
    json.set("fx", transform.flipX);
    json.set("fy", transform.flipY);
    json.set("layer", transform.layer);
    return json;
}

Json makeClaim(ObjectId id) {
    Json json = baseMessage("claim");
    json.set("id", id);
    return json;
}

Json makeReplace(SnapshotEntry const& object) {
    Json json = baseMessage("replace");
    json.set("id", object.id);
    json.set("data", object.data);
    json.set("layer", object.layer);
    return json;
}

Json makeRemove(std::vector<ObjectId> const& ids) {
    Json json = baseMessage("remove");
    Json list = Json::array();
    for (auto id : ids) list.push(id);
    json.set("ids", std::move(list));
    return json;
}

Json makeSnapshot(int to, std::vector<SnapshotEntry> const& objects, int total, bool done,
                  LevelSettings const& settings) {
    Json json = baseMessage("snapshot");
    json.set("to", to);
    json.set("total", total);
    json.set("done", done);
    json.set("settings", levelSettingsToJson(settings));
    Json list = Json::array();
    for (auto const& object : objects) {
        list.push(objectToJson(object));
    }
    json.set("objects", std::move(list));
    return json;
}

Json makeCreateRoom(std::string_view player, std::string_view title, std::string_view password) {
    Json json = Json::object();
    json.set("name", player);
    if (!title.empty()) json.set("title", title);
    if (!password.empty()) json.set("password", password);
    return json;
}

Json makeJoinRoom(std::string_view player, std::string_view password) {
    Json json = Json::object();
    json.set("name", player);
    if (!password.empty()) json.set("password", password);
    return json;
}

RoomInfo parseRoomInfo(Json const& json) {
    RoomInfo info;
    if (!json.isObject()) {
        info.error = "Malformed server response.";
        return info;
    }
    if (auto const* ok = json.find("ok"); ok && ok->isBool() && !ok->asBool()) {
        if (auto const* error = json.find("error")) info.error = error->asString("Server refused the request.");
        if (info.error.empty()) info.error = "Server refused the request.";
        return info;
    }
    if (auto const* code = json.find("code")) info.code = code->asString();
    if (auto const* title = json.find("title")) info.title = title->asString();
    if (auto const* token = json.find("token")) info.token = token->asString();
    if (auto const* clientId = json.find("clientId")) info.clientId = static_cast<int>(clientId->asInt());
    if (auto const* host = json.find("host")) info.hostId = static_cast<int>(host->asInt());
    if (auto const* seq = json.find("seq")) info.seq = seq->asInt();
    if (auto const* members = json.find("members"); members && members->isArray()) {
        for (auto const& entry : members->items()) {
            info.members.push_back(memberFromJson(entry));
        }
    }
    if (info.code.empty() || info.token.empty() || info.clientId == 0) {
        info.error = "Malformed server response.";
        return info;
    }
    info.ok = true;
    return info;
}

RoomList parseRoomList(Json const& json) {
    RoomList result;
    if (!json.isObject()) {
        result.error = "Malformed room list.";
        return result;
    }
    if (auto const* ok = json.find("ok"); ok && ok->isBool() && !ok->asBool()) {
        if (auto const* error = json.find("error")) result.error = error->asString("Relay error.");
        if (result.error.empty()) result.error = "Relay error.";
        return result;
    }
    if (auto const* rooms = json.find("rooms"); rooms && rooms->isArray()) {
        for (auto const& entry : rooms->items()) {
            if (!entry.isObject()) continue;
            RoomListing room;
            if (auto const* code = entry.find("code")) room.code = code->asString();
            // A room without a code cannot be joined, so it is not listed.
            if (room.code.empty()) continue;
            if (auto const* title = entry.find("title")) room.title = title->asString();
            if (room.title.empty()) room.title = "Session " + room.code;
            if (auto const* players = entry.find("players")) room.players = static_cast<int>(players->asInt());
            if (auto const* capacity = entry.find("max")) room.capacity = static_cast<int>(capacity->asInt());
            if (auto const* locked = entry.find("locked")) room.locked = locked->asBool();
            result.rooms.push_back(std::move(room));
        }
    }
    result.ok = true;
    return result;
}

PollResult parsePoll(Json const& json) {
    PollResult result;
    if (!json.isObject()) {
        result.error = "Malformed poll response.";
        return result;
    }
    if (auto const* ok = json.find("ok"); ok && ok->isBool() && !ok->asBool()) {
        if (auto const* error = json.find("error")) result.error = error->asString("Relay error.");
        if (result.error.empty()) result.error = "Relay error.";
        return result;
    }
    if (auto const* seq = json.find("seq")) result.seq = seq->asInt();
    if (auto const* host = json.find("host")) result.hostId = static_cast<int>(host->asInt());
    if (auto const* reset = json.find("reset")) result.reset = reset->asBool();
    if (auto const* members = json.find("members"); members && members->isArray()) {
        for (auto const& entry : members->items()) {
            result.members.push_back(memberFromJson(entry));
        }
    }
    if (auto const* events = json.find("events"); events && events->isArray()) {
        for (auto const& entry : events->items()) {
            result.events.push_back(parseEvent(entry));
        }
    }
    result.ok = true;
    return result;
}

Event parseEvent(Json const& json) {
    Event event;
    if (!json.isObject()) return event;

    if (auto const* type = json.find("type")) {
        event.type = eventTypeFromName(type->asString());
    }
    if (auto const* from = json.find("from")) event.from = static_cast<int>(from->asInt());
    if (auto const* to = json.find("to")) event.to = static_cast<int>(to->asInt());
    if (auto const* text = json.find("error")) event.text = text->asString();
    if (auto const* text = json.find("text")) event.text = text->asString();
    if (auto const* member = json.find("member")) event.member = memberFromJson(*member);
    if (auto const* host = json.find("host")) event.host = static_cast<int>(host->asInt());

    switch (event.type) {
        case EventType::Snapshot:
        case EventType::Add: {
            if (auto const* done = json.find("done")) event.snapshotDone = done->asBool(true);
            if (auto const* total = json.find("total")) event.snapshotTotal = static_cast<int>(total->asInt());
            if (auto const* objects = json.find("objects"); objects && objects->isArray()) {
                event.objects.reserve(objects->items().size());
                for (auto const& entry : objects->items()) {
                    event.objects.push_back(objectFromJson(entry));
                }
            }
            if (event.type == EventType::Snapshot) {
                if (auto const* settings = json.find("settings"); settings && settings->isObject()) {
                    event.settings = levelSettingsFromJson(*settings);
                    event.hasSettings = true;
                }
            }
            break;
        }
        case EventType::Song: {
            auto const* song = json.find("song");
            auto const* track = json.find("track");
            if (song) event.songId = static_cast<int>(song->asInt());
            if (track) event.audioTrack = static_cast<int>(track->asInt());
            event.hasSong = song != nullptr || track != nullptr;
            break;
        }
        case EventType::Settings: {
            if (auto const* settings = json.find("settings"); settings && settings->isObject()) {
                event.settings = levelSettingsFromJson(*settings);
                event.hasSettings = true;
            }
            break;
        }
        case EventType::Move: {
            Transform& transform = event.transform;
            if (auto const* id = json.find("id")) transform.id = id->asUint();
            if (auto const* x = json.find("x")) transform.x = x->asNumber();
            if (auto const* y = json.find("y")) transform.y = y->asNumber();
            if (auto const* rot = json.find("rot")) transform.rotation = static_cast<float>(rot->asNumber());
            if (auto const* rotX = json.find("rotX")) transform.rotationX = static_cast<float>(rotX->asNumber());
            if (auto const* rotY = json.find("rotY")) transform.rotationY = static_cast<float>(rotY->asNumber());
            if (auto const* sx = json.find("sx")) transform.scaleX = static_cast<float>(sx->asNumber(1.0));
            if (auto const* sy = json.find("sy")) transform.scaleY = static_cast<float>(sy->asNumber(1.0));
            if (auto const* fx = json.find("fx")) transform.flipX = fx->asBool();
            if (auto const* fy = json.find("fy")) transform.flipY = fy->asBool();
            if (auto const* layer = json.find("layer")) transform.layer = static_cast<int>(layer->asInt());
            break;
        }
        case EventType::Replace: {
            if (auto const* id = json.find("id")) event.replace.id = id->asUint();
            if (auto const* data = json.find("data")) event.replace.data = data->asString();
            if (auto const* layer = json.find("layer")) event.replace.layer = static_cast<int>(layer->asInt());
            break;
        }
        case EventType::Claim: {
            if (auto const* id = json.find("id")) event.claimId = id->asUint();
            break;
        }
        case EventType::Remove: {
            if (auto const* ids = json.find("ids"); ids && ids->isArray()) {
                event.ids.reserve(ids->items().size());
                for (auto const& id : ids->items()) {
                    event.ids.push_back(id.asUint());
                }
            }
            break;
        }
        case EventType::Cursor: {
            if (auto const* x = json.find("x")) event.x = x->asNumber();
            if (auto const* y = json.find("y")) event.y = y->asNumber();
            break;
        }
        default:
            break;
    }
    return event;
}

bool parseAck(Json const& json, std::string& error) {
    if (!json.isObject()) {
        error = "Malformed server response.";
        return false;
    }
    if (auto const* ok = json.find("ok")) {
        if (ok->isBool() && ok->asBool()) return true;
    }
    if (auto const* message = json.find("error")) error = message->asString();
    if (error.empty()) error = "Server refused the request.";
    return false;
}

ReconcileResult reconcile(std::vector<std::string> const& localData,
                          std::vector<SnapshotEntry> const& snapshot) {
    ReconcileResult result;

    std::unordered_map<std::string, std::vector<size_t>> byData;
    byData.reserve(localData.size() * 2 + 1);
    for (size_t i = 0; i < localData.size(); ++i) {
        byData[localData[i]].push_back(i);
    }

    std::vector<bool> used(localData.size(), false);
    result.pairs.reserve(snapshot.size());

    for (auto const& entry : snapshot) {
        auto it = byData.find(entry.data);
        if (it == byData.end() || it->second.empty()) {
            result.missing.push_back(entry.data);
            continue;
        }
        size_t index = it->second.back();
        it->second.pop_back();
        used[index] = true;
        result.pairs.emplace_back(entry.id, index);
    }

    for (size_t i = 0; i < localData.size(); ++i) {
        if (!used[i]) result.extra.push_back(i);
    }

    result.ok = result.missing.empty() && result.extra.empty();
    return result;
}

ObjectId makeObjectId(int clientId, uint32_t counter) {
    return (static_cast<ObjectId>(static_cast<uint32_t>(clientId) & 0xFFFFFu) << 32) | counter;
}

int clientIdOf(ObjectId id) {
    return static_cast<int>((id >> 32) & 0xFFFFFu);
}

uint32_t counterOf(ObjectId id) {
    return static_cast<uint32_t>(id & 0xFFFFFFFFu);
}

std::string summariseReconcileFailure(ReconcileResult const& result) {
    if (result.ok) return {};

    std::string message;
    if (!result.extra.empty()) {
        message += std::to_string(result.extra.size());
        message += result.extra.size() == 1 ? " object here isn't in the host's level" : " objects here aren't in the host's level";
    }
    if (!result.missing.empty()) {
        if (!message.empty()) message += ", and ";
        message += std::to_string(result.missing.size());
        message += result.missing.size() == 1 ? " host object is missing here" : " host objects are missing here";
    }
    if (message.empty()) message = "The levels don't match";
    return message + ".";
}

}  // namespace liveedit::proto
