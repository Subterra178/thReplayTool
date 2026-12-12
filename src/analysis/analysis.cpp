#include "analysis/analysis.h"
#include <algorithm>

std::vector<Run> extractRuns(const std::vector<FrameInput>& frames, uint16_t mask) {
    std::vector<Run> runs;
    const size_t n = frames.size();
    size_t i = 0;
    while (i < n) {
        if (frames[i].held & mask) {
            size_t j = i;
            while (j < n && (frames[j].held & mask)) ++j;
            runs.push_back({static_cast<uint32_t>(i), static_cast<uint32_t>(j - i)});
            i = j;
        }
        else {
            ++i;
        }
    }
    return runs;
}

uint32_t findGameplayEnd(const std::vector<FrameInput>& frames) {
    const std::vector<Run> shot = extractRuns(frames, 0x1);
    for (size_t i = shot.size(); i-- > 0;) {
        if (shot[i].length >= 30) return shot[i].start + shot[i].length;
    }
    return static_cast<uint32_t>(frames.size());
}

std::vector<uint32_t> widthHistogram(const std::vector<Run>& runs, uint32_t endFrame, uint32_t maxWidth) {
    std::vector<uint32_t> hist(maxWidth + 1, 0);
    for (const Run& r : runs) {
        if (r.start >= endFrame) break;
        hist[std::min(r.length, maxWidth)]++;
    }
    return hist;
}

std::vector<uint16_t> windowPressCounts(const std::vector<uint32_t>& sortedStarts,
                                        uint32_t frameCount, uint32_t window) {
    std::vector<uint16_t> counts(frameCount, 0);
    size_t lo = 0;
    size_t hi = 0;
    for (uint32_t f = 0; f < frameCount; ++f) {
        while (lo < sortedStarts.size() && sortedStarts[lo] < f) ++lo;
        if (hi < lo) hi = lo;
        while (hi < sortedStarts.size() && sortedStarts[hi] < f + window) ++hi;
        counts[f] = static_cast<uint16_t>(hi - lo);
    }
    return counts;
}

std::vector<uint32_t> collectStarts(const std::vector<const std::vector<Run>*>& runLists, uint32_t endFrame) {
    std::vector<uint32_t> starts;
    for (const std::vector<Run>* list : runLists) {
        for (const Run& r : *list) {
            if (r.start >= endFrame) break;
            starts.push_back(r.start);
        }
    }
    std::sort(starts.begin(), starts.end());
    return starts;
}

std::vector<double> cumulativeRealTime(const ReplayData& data) {
    std::vector<double> t(data.frames.size() + 1, 0.0);
    for (size_t i = 0; i < data.frames.size(); ++i) {
        const size_t chunk = i / 30;
        const double fps = chunk < data.fpsSamples.size() && data.fpsSamples[chunk] > 0
                               ? data.fpsSamples[chunk]
                               : 60.0;
        t[i + 1] = t[i] + 1.0 / fps;
    }
    return t;
}

WindowMax maxPressesInWindow(const std::vector<uint32_t>& sortedStarts, uint32_t window) {
    WindowMax best;
    size_t hi = 0;
    for (size_t lo = 0; lo < sortedStarts.size(); ++lo) {
        if (hi < lo) hi = lo;
        while (hi < sortedStarts.size() && sortedStarts[hi] < sortedStarts[lo] + window) ++hi;
        const uint32_t c = static_cast<uint32_t>(hi - lo);
        if (c > best.count) {
            best.count = c;
            best.startFrame = sortedStarts[lo];
        }
    }
    return best;
}

uint32_t minPressInterval(const std::vector<Run>& runs, uint32_t endFrame) {
    uint32_t best = 0;
    for (size_t i = 1; i < runs.size(); ++i) {
        if (runs[i].start >= endFrame) break;
        const uint32_t d = runs[i].start - runs[i - 1].start;
        if (best == 0 || d < best) best = d;
    }
    return best;
}

uint32_t countOppositeFrames(const std::vector<FrameInput>& frames, uint16_t maskA, uint16_t maskB, uint32_t endFrame) {
    uint32_t n = 0;
    const size_t end = std::min<size_t>(endFrame, frames.size());
    for (size_t i = 0; i < end; ++i) {
        if ((frames[i].held & maskA) && (frames[i].held & maskB)) ++n;
    }
    return n;
}

ReversalStats reversalStats(const std::vector<Run>& runsA, const std::vector<Run>& runsB, uint32_t endFrame,
                            uint32_t maxGap) {
    ReversalStats st;
    for (const Run& a : runsA) {
        if (a.start >= endFrame) break;
        auto it = std::upper_bound(runsB.begin(), runsB.end(), a.start,
                                   [](uint32_t v, const Run& r) { return v < r.start; });
        if (it == runsB.begin()) continue;
        const Run& b = *(it - 1);
        const uint32_t bEnd = b.start + b.length;
        if (a.start < bEnd) {
            ++st.overlap;
            ++st.total;
        }
        else {
            const uint32_t gap = a.start - bEnd;
            if (gap <= maxGap) {
                ++st.total;
                if (gap == 0) ++st.gap0;
                if (gap == 1) ++st.gap1;
            }
        }
    }
    return st;
}
