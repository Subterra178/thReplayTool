#include "core/csvExport.h"
#include <cstdio>
#include <fstream>
#include "core/pathUtil.h"

namespace {
    int bit(uint16_t v, uint16_t mask) { return (v & mask) ? 1 : 0; }
}

bool writeFramesCsv(const ReplayData& data, const std::string& path) {
    std::ofstream out(pathFromUtf8(path), std::ios::binary);
    if (!out) return false;
    out << "frame,held,heldHex,pressed,released,shot,bomb,focus,k10,k20,k40,k80,k200,k400,dirCount,fps,realTimeSec\n";
    double realTime = 0.0;
    char line[256];
    for (size_t i = 0; i < data.frames.size(); ++i) {
        const FrameInput& f = data.frames[i];
        const size_t chunk = i / 30;
        const int fps = chunk < data.fpsSamples.size() ? data.fpsSamples[chunk] : 0;
        const int dirCount = bit(f.held, 0x10) + bit(f.held, 0x20) + bit(f.held, 0x40) + bit(f.held, 0x80);
        std::snprintf(line, sizeof(line), "%zu,%u,%04X,%u,%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%.4f\n",
                      i, f.held, f.held, f.pressed, f.released,
                      bit(f.held, 0x1), bit(f.held, 0x2), bit(f.held, 0x8),
                      bit(f.held, 0x10), bit(f.held, 0x20), bit(f.held, 0x40), bit(f.held, 0x80),
                      bit(f.held, 0x200), bit(f.held, 0x400), dirCount, fps, realTime);
        out << line;
        if (fps > 0) realTime += 1.0 / fps;
    }
    return static_cast<bool>(out);
}
