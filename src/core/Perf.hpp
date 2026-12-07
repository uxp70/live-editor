#pragma once

namespace liveedit::perf {

// Timing for the periodic work the mod does in the editor.
//
// Deep sync rescans every object's save string to notice edits that do not move
// anything (triggers, colours, groups). That cost grows with the level, and on
// a very large level it is the one thing in this mod that can visibly slow the
// editor down. Rather than guessing, the scan is measured and the interval
// between scans is stretched while a scan is expensive, so a heavy level gets
// fewer rescans instead of a stutter every 2.5 seconds.

inline constexpr int kSamples = 32;

struct Stats {
    float samples[kSamples] = {};
    int count = 0;
    int next = 0;
    float lastMs = 0.f;
    float avgMs = 0.f;
    float p95Ms = 0.f;
};

// Adds one measurement and refreshes the average and the 95th percentile.
void record(Stats& stats, float milliseconds);

// Drop everything: used when the editor closes, so the next session starts
// from measurements rather than from another level's.
void reset(Stats& stats);

// How long to wait before the next scan. `base` is the normal interval; while
// scans cost more than `budgetMs` the interval grows with the cost (up to four
// times the base and never beyond `maxInterval`). A cheap scan keeps the base.
float nextInterval(Stats const& stats, float base, float budgetMs = 8.f,
                   float maxInterval = 10.f);

}  // namespace liveedit::perf
