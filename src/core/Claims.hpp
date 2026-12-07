#pragma once

#include <cstddef>
#include <unordered_map>

#include "Protocol.hpp"

namespace liveedit::claims {

// Who is editing what, for a moment.
//
// Moves are last-write-wins, and a move that arrives while the local player is
// still dragging an object is ignored (v1.4.9). That protects the drag, but it
// also means the other player's edit simply disappears with no explanation, and
// two people working on the same platform silently undo each other.
//
// A claim is a short lease on an object: while it is held, other players' moves
// for that object are ignored, and the side that ignored one can say so. Leases
// expire on their own, so a player who crashes mid-drag does not lock anything
// forever, and nothing needs a clock shared between the two machines - every
// client measures the lease with its own clock, because the lease is refreshed
// by the holder's own edits.

inline constexpr float kLeaseSeconds = 3.f;

class Table {
public:
    // Takes (or renews) the lease for `id`. Only one client can hold it.
    void claim(proto::ObjectId id, int clientId, float now, float lease = kLeaseSeconds);

    // Gives the lease up immediately, for example when the object is deleted.
    void release(proto::ObjectId id);

    // The client holding `id` at `now`, or 0 when it is free or expired.
    int holder(proto::ObjectId id, float now) const;

    // True when someone else holds it, which is the case a remote edit has to
    // back off from.
    bool heldByOther(proto::ObjectId id, int me, float now) const;

    // Number of leases that have not expired. Used by the session report.
    std::size_t live(float now) const;

    // Drops expired leases so a long session does not grow the table.
    void expire(float now);

    void clear();

private:
    struct Holder {
        int clientId = 0;
        float expiresAt = 0.f;
    };

    std::unordered_map<proto::ObjectId, Holder> m_holders;
};

}  // namespace liveedit::claims
