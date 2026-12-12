#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

struct Run {
    uint32_t start = 0;
    uint32_t length = 0;
};

std::vector<Run> extractRuns(const std::vector<FrameInput>& frames, uint16_t mask);

uint32_t findGameplayEnd(const std::vector<FrameInput>& frames);

std::vector<uint32_t> widthHistogram(const std::vector<Run>& runs, uint32_t endFrame, uint32_t maxWidth);

std::vector<uint16_t> windowPressCounts(const std::vector<uint32_t>& sortedStarts,
                                        uint32_t frameCount, uint32_t window);

std::vector<uint32_t> collectStarts(const std::vector<const std::vector<Run>*>& runLists, uint32_t endFrame);

std::vector<double> cumulativeRealTime(const ReplayData& data);

struct WindowMax {
    uint32_t count = 0;
    uint32_t startFrame = 0;
};

WindowMax maxPressesInWindow(const std::vector<uint32_t>& sortedStarts, uint32_t window);

uint32_t minPressInterval(const std::vector<Run>& runs, uint32_t endFrame);

uint32_t countOppositeFrames(const std::vector<FrameInput>& frames, uint16_t maskA, uint16_t maskB, uint32_t endFrame);

struct ReversalStats {
    uint32_t total = 0;
    uint32_t overlap = 0;
    uint32_t gap0 = 0;
    uint32_t gap1 = 0;
};

ReversalStats reversalStats(const std::vector<Run>& runsA, const std::vector<Run>& runsB, uint32_t endFrame,
                            uint32_t maxGap);
