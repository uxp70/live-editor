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

enum class EventType {
    Unknown,
    Hello,
    MemberJoin,
    MemberLeave,
    Snapshot,
    Add,
    Move,
    Replace,
    Remove,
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
    double x = 0.0;
    double y = 0.0;
    // Snapshots are chunked; `done` marks the final chunk.
    bool snapshotDone = true;
    int snapshotTotal = 0;
    // host-change: the new host's client id
    int host = 0;
};

// --- outgoing messages ------------------------------------------------------

Json makeHello();
Json makeCursor(double x, double y);
Json makeAdd(std::vector<SnapshotEntry> const& objects);
Json makeMove(Transform const& transform);
Json makeReplace(SnapshotEntry const& object);
Json makeRemove(std::vector<ObjectId> const& ids);
Json makeSnapshot(int to, std::vector<SnapshotEntry> const& objects, int total, bool done);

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
