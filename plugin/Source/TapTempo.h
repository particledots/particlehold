// The Tap button's timing: two presses give a tempo; further presses in the same rhythm are averaged (the last four
// gaps), and a gap that is off by more than a fifth starts afresh from that gap. Our own.

#pragma once

#include <particlehold/RandomEngine.h>

#include <cmath>

class TapTempo
{
public:
    // A press at this time. Returns the tempo in BPM, or 0 if there is none yet (the first press).
    double press (double ms)
    {
        const double gap = ms - last;
        const bool chained = last >= 0.0 && gap <= 60000.0 / particlehold::kTempoMin * 1.05;
        if (chained && gap < 100.0) return 0.0;   // a bounce
        last = ms;
        if (! chained) { count = 0; return 0.0; }
        double mean = 0.0;
        for (int i = 0; i < count; ++i) mean += gaps[i] / count;
        if (count > 0 && std::fabs (gap - mean) > mean * 0.2) count = 0;
        if (count == 4) { for (int i = 0; i < 3; ++i) gaps[i] = gaps[i + 1]; count = 3; }
        gaps[count++] = gap;
        mean = 0.0;
        for (int i = 0; i < count; ++i) mean += gaps[i] / count;
        const double bpm = 60000.0 / mean;
        return bpm < particlehold::kTempoMin ? particlehold::kTempoMin : (bpm > particlehold::kTempoMax ? particlehold::kTempoMax : bpm);
    }

private:
    double last = -1.0, gaps[4] {};
    int count = 0;
};
