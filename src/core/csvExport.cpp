#include "core/csvExport.h"
#include <cstdio>
#include <fstream>
#include <string>
#include "core/keyDefs.h"
#include "core/pathUtil.h"

namespace {
    int bit(uint16_t v, uint16_t mask) { return (v & mask) ? 1 : 0; }
}

bool writeFramesCsv(const ReplayData& data, const std::string& path) {
    std::ofstream out(pathFromUtf8(path), std::ios::binary);
    if (!out) return false;
    const std::vector<KeyDef>& keys = keysForGame(data.gameId);
    const std::vector<EventDef>& events = eventsForGame(data.gameId);
    out << "frame,held,heldHex,pressed,released";
    for (const KeyDef& k : keys) out << "," << k.csvName;
    if (!events.empty()) {
        out << ",events,eventHex";
        for (const EventDef& e : events) out << "," << e.csvName;
    }
    out << ",dirCount,fps,realTimeSec\n";
    double realTime = 0.0;
    char buf[128];
    for (size_t i = 0; i < data.frames.size(); ++i) {
        const FrameInput& f = data.frames[i];
        const size_t chunk = i / 30;
        // 記録FPSが無い形式(th06)は60fps換算
        const int fps = data.fpsSamples.empty() ? 60
                        : chunk < data.fpsSamples.size() ? data.fpsSamples[chunk] : 0;
        std::snprintf(buf, sizeof(buf), "%zu,%u,%04X,%u,%u", i, f.held, f.held, f.pressed, f.released);
        std::string line = buf;
        int dirCount = 0;
        for (const KeyDef& k : keys) {
            const int v = bit(f.held, k.mask);
            if (k.isDirection) dirCount += v;
            line += ",";
            line += v ? "1" : "0";
        }
        if (!events.empty()) {
            std::snprintf(buf, sizeof(buf), ",%u,%04X", f.events, f.events);
            line += buf;
            for (const EventDef& e : events) line += bit(f.events, e.mask) ? ",1" : ",0";
        }
        std::snprintf(buf, sizeof(buf), ",%d,%d,%.4f\n", dirCount, fps, realTime);
        line += buf;
        out << line;
        if (fps > 0) realTime += 1.0 / fps;
    }
    return static_cast<bool>(out);
}
