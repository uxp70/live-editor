#include "Perf.hpp"

#include <algorithm>

namespace liveedit::perf {

void record(Stats& stats, float milliseconds) {
    if (!(milliseconds >= 0.f)) milliseconds = 0.f;

    stats.samples[stats.next] = milliseconds;
    stats.next = (stats.next + 1) % kSamples;
    if (stats.count < kSamples) ++stats.count;
    stats.lastMs = milliseconds;

    float sum = 0.f;
    for (int i = 0; i < stats.count; ++i) sum += stats.samples[i];
    stats.avgMs = stats.count > 0 ? sum / static_cast<float>(stats.count) : 0.f;

    float sorted[kSamples];
    std::copy(stats.samples, stats.samples + stats.count, sorted);
    std::sort(sorted, sorted + stats.count);
    int index = static_cast<int>((static_cast<float>(stats.count) - 1.f) * 0.95f + 0.5f);
    index = std::clamp(index, 0, stats.count - 1);
    stats.p95Ms = stats.count > 0 ? sorted[index] : 0.f;
}

void reset(Stats& stats) {
    stats = Stats{};
}

float nextInterval(Stats const& stats, float base, float budgetMs, float maxInterval) {
    if (base <= 0.f) return 0.f;
    if (budgetMs <= 0.f) return std::min(base, maxInterval);
    if (stats.count <= 0) return std::min(base, maxInterval);

    float cost = std::max(stats.avgMs, stats.p95Ms);
    if (cost <= budgetMs) return std::min(base, maxInterval);

    float factor = std::clamp(cost / budgetMs, 1.f, 4.f);
    return std::min(base * factor, maxInterval);
}

}  // namespace liveedit::perf
