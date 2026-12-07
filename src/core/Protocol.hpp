#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "Json.hpp"

namespace liveedit::proto {

using ObjectId = uint64_t;
inline constexpr ObjectId kInvalidId = 0;

struct Member {
    int id = 0;
    std::string name;
    uint32_t color = 0xFFFFFF;
};

// One level object: a stable session id plus the game's own object save string.
struct SnapshotEntry {
    ObjectId id = kInvalidId;
    std::string data;
    int layer = 0;
};

// The level-header values that are not objects. They travel with the join
// snapshot so the joiner can take the host's song (and warn about the rest);
// no other value is applied by "Replace mine".
struct LevelSettings {
    int songId = 0;
    int audioTrack = 0;
    int background = 0;
    int ground = 0;
    int middleGround = 0;
    int font = 0;
    int groundLine = 0;
    float songOffset = 0.f;
    int startMode = 0;
    int startSpeed = 0;
    bool startMini = false;
    bool startDual = false;
    bool twoPlayer = false;
    bool platformer = false;
    bool mirror = false;
    bool rotate = false;
    bool flipped = false;
    bool reverse = false;
    bool fadeIn = false;
    bool fadeOut = false;
    bool dontReset = false;
    bool startsWithStartPos = false;
    bool resetCamera = false;
    bool disableStartPos = false;
    bool allowMultiRotation = false;
    bool enablePlayerSqueeze = false;
    bool fixGravityBug = false;
    bool fixNegativeScale = false;
    bool fixRobotJump = false;
    bool dynamicLevelHeight = false;
    bool sortGroups = false;
    bool fixRadiusCollision = false;
    bool enable22Changes = false;
    bool showEditorTime = false;
    bool showEditorTimeCopies = false;
    bool allowStaticRotate = false;
    bool reverseSync = false;
    bool decreaseBoostSlide = false;
    bool enableImpulseFix = false;
    bool freeMode = false;
    bool noTimePenalty = false;
    // The kS38 colour setup exactly as the game writes it into the level.
    std::string colors;
    // kS39: the colour page shown in the colour window.
    int colorPage = 0;
    // kA36: Level Settings > Spawn Group.
    int spawnGroup = 0;
    // kA19 / kA26: the target order and channel of that spawn point.
    int targetOrder = 0;
    int targetChannel = 0;
    // kA14: the guideline timing string made by the Guideline Creator. It is
    // saved with the level, so both editors must draw and save the same lines.
    std::string guidelines;
    // The remaining saved Level Settings values. The game writes them under
    // these property keys and has no UI for them, but a level saved here should
    // carry them exactly like the creator's copy.
    bool settingA23 = false;
    bool settingA24 = false;
    int settingA44 = 0;
    int nextFreeID = 0;
    // GJGameLevel's own lists of the custom songs and SFX IDs the level uses.
    // The game stores them with the level so it can download and play them.
    std::string songIDs;
    std::string sfxIDs;

    bool operator==(LevelSettings const&) const = default;
};

struct Transform {
    ObjectId id = kInvalidId;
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
};

// Whether two transforms are the same edit. Geometry Dash works in floats and
// leaves sub-unit dust behind snapping, so a difference smaller than a pixel,
// a thousandth of a degree or a thousandth of a scale step is the same
// transform, not a change worth sending or applying.
bool sameTransform(Transform const& first, Transform const& second);

// An object's save string without the fields a move message already carries
// (position, flip, rotation, scale). Comparing these tells a property edit - a
// group, a colour, a trigger setting - apart from the move itself, so an edit
// made while an object was being dragged is still shared instead of being
// mistaken for part of the move.
std::string nonTransformData(std::string_view data);

enum class EventType {
    Unknown,
    Hello,
    MemberJoin,
    MemberLeave,
    Snapshot,
    // The host picked a different level song; every member applies it.
    Song,
    // The host's level header changed (colours, background, start settings).
    Settings,
    Add,
    Move,
    Replace,
    Remove,
    // "I am editing this object." A short lease, so two players dragging the
    // same object stop silently overwriting each other.
    Claim,
    Cursor,
    Error,
    Resync,
    HostChange,
};

struct Event {
    EventType type = EventType::Unknown;
    int from = 0;
    int to = 0;
    std::string text;
    Member member;
    std::vector<SnapshotEntry> objects;
    Transform transform;
    SnapshotEntry replace;
    std::vector<ObjectId> ids;
    // claim: the object the sender is editing.
    ObjectId claimId = kInvalidId;
    double x = 0.0;
    double y = 0.0;
    // Snapshots are chunked; `done` marks the final chunk.
    bool snapshotDone = true;
    int snapshotTotal = 0;
    // Present on join snapshots from v1.4.2 onward.
    LevelSettings settings;
    bool hasSettings = false;
    // song: the host's current level song, which every member applies.
    int songId = 0;
    int audioTrack = 0;
    bool hasSong = false;
    // host-change: the new host's client id
    int host = 0;
};

// --- outgoing messages ------------------------------------------------------

Json makeHello();
Json makeCursor(double x, double y);
Json makeSong(int songId, int audioTrack);
Json makeSettings(LevelSettings const& settings);

// The channel ids (``6_<id>_``) in a kS38 colour setup. Used to clear colours
// the host does not have, so both palettes are identical, not just merged.
std::vector<int> colorChannelIds(std::string_view colors);

// Whether a palette may be pruned down to the host's: only when the host sent
// channels and every one of them is present after loading them. A host that
// sent no readable palette must not cost the level its colours - objects that
// point at a deleted channel are drawn in the game's default colour, which
// turns a whole level one flat colour.
bool canPruneColors(std::vector<int> const& hostIds, std::vector<int> const& presentIds);

// Unions two comma-separated id lists (the level's custom song and SFX lists)
// and writes them back sorted and without repeats. Both players end up with the
// same string whichever order they added or received the ids in, and no id is
// dropped when two players add a trigger at the same moment.
std::string mergeIdLists(std::string_view first, std::string_view second = {});
Json makeAdd(std::vector<SnapshotEntry> const& objects);
Json makeMove(Transform const& transform);
Json makeClaim(ObjectId id);
Json makeReplace(SnapshotEntry const& object);
Json makeRemove(std::vector<ObjectId> const& ids);
Json makeSnapshot(int to, std::vector<SnapshotEntry> const& objects, int total, bool done,
                  LevelSettings const& settings);

// Room creation / join bodies. An empty title or password is simply left out,
// so the relay keeps the room unnamed or open.
Json makeCreateRoom(std::string_view player, std::string_view title, std::string_view password);
Json makeJoinRoom(std::string_view player, std::string_view password);

// --- incoming messages ------------------------------------------------------

struct RoomInfo {
    bool ok = false;
    std::string error;
    std::string code;
    std::string title;
    std::string token;
    int clientId = 0;
    int hostId = 0;
    int64_t seq = 0;
    std::vector<Member> members;
};

RoomInfo parseRoomInfo(Json const& json);

struct RoomListing {
    std::string code;
    std::string title;
    int players = 0;
    int capacity = 0;
    bool locked = false;
};

struct RoomList {
    bool ok = false;
    std::string error;
    std::vector<RoomListing> rooms;
};

struct PollResult {
    bool ok = false;
    std::string error;
    int64_t seq = 0;
    bool reset = false;
    int hostId = 0;
    std::vector<Event> events;
    std::vector<Member> members;
};

RoomList parseRoomList(Json const& json);

PollResult parsePoll(Json const& json);

Event parseEvent(Json const& json);

// Extracts `{ok, error}` from a simple API response.
bool parseAck(Json const& json, std::string& error);

// --- join reconciliation ----------------------------------------------------

// Matches the host's snapshot against the objects currently in the local editor.
//
// Objects are matched by their save string, so identical objects are
// interchangeable and the order of the editor's object list does not matter.
// A join is only accepted when both sides hold exactly the same objects.
struct ReconcileResult {
    bool ok = false;
    // snapshot id -> index into `localData`
    std::vector<std::pair<ObjectId, size_t>> pairs;
    // snapshot entries that have no local counterpart
    std::vector<std::string> missing;
    // local objects the host does not have
    std::vector<size_t> extra;
};

ReconcileResult reconcile(std::vector<std::string> const& localData,
                          std::vector<SnapshotEntry> const& snapshot);

std::string summariseReconcileFailure(ReconcileResult const& result);

// --- session object ids -----------------------------------------------------

// Session ids are allocated per client so two players can create objects at the
// same time without colliding: the upper 20 bits hold the client id and the
// lower 32 bits a per-client counter.
ObjectId makeObjectId(int clientId, uint32_t counter);
int clientIdOf(ObjectId id);
uint32_t counterOf(ObjectId id);

}  // namespace liveedit::proto
