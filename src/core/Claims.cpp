#include "Claims.hpp"

namespace liveedit::claims {

void Table::claim(proto::ObjectId id, int clientId, float now, float lease) {
    if (id == proto::kInvalidId || clientId == 0) return;
    if (lease <= 0.f) lease = kLeaseSeconds;

    auto it = m_holders.find(id);
    if (it != m_holders.end() && it->second.expiresAt > now && it->second.clientId != clientId) {
        // Still held by somebody else: their lease runs out on its own, so a
        // stale claim can never block the object forever.
        return;
    }
    m_holders[id] = Holder{clientId, now + lease};
}

void Table::release(proto::ObjectId id) {
    m_holders.erase(id);
}

int Table::holder(proto::ObjectId id, float now) const {
    auto it = m_holders.find(id);
    if (it == m_holders.end()) return 0;
    if (it->second.expiresAt <= now) return 0;
    return it->second.clientId;
}

bool Table::heldByOther(proto::ObjectId id, int me, float now) const {
    int other = holder(id, now);
    return other != 0 && other != me;
}

std::size_t Table::live(float now) const {
    std::size_t count = 0;
    for (auto const& [id, holder] : m_holders) {
        (void)id;
        if (holder.expiresAt > now) ++count;
    }
    return count;
}

void Table::expire(float now) {
    for (auto it = m_holders.begin(); it != m_holders.end();) {
        if (it->second.expiresAt <= now) {
            it = m_holders.erase(it);
        } else {
            ++it;
        }
    }
}

void Table::clear() {
    m_holders.clear();
}

}  // namespace liveedit::claims
