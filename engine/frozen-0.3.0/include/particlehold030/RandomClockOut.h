// The Random clock output (0.3.0). Plain C++, no plugin code. The same rules as Pulses (the Clock output): sent as CC
// (127 while high, then 0), a note (velocity 100, released when low) or both; whatever is on is ended when Send as or
// the channel changes, when the output is switched off and on rest, and is not started again until the next pulse.
// Two differences: each pulse has its own length (half the time to the next one, at least 20 ms), and a pulse that
// comes while the last one is still high ends it and starts again, so no pulse is lost (one within 20 ms merges).

#pragma once

#include "particlehold030/CcStream.h"
#include "particlehold030/Outputs.h"

#include <cmath>

namespace particlehold030
{
    class RandomClockOut
    {
    public:
        void prepare (double sampleRate)
        {
            shortest = (long long) std::llround (kPulseSeconds * sampleRate);
            if (shortest < 1) shortest = 1;
            until = started = 0;
        }

        void configure (bool on, int ch, int sendAs, int offset, MidiSink& sink)
        {
            if (ch != channel || sendAs != mode || ! on) close (offset, sink);
            enabled = on;
            channel = ch;
            mode = sendAs;
        }

        void pulse (long long abs, int offset, double lengthSamples, MidiSink& sink)
        {
            if (! enabled) return;
            if (isOn() && abs - started >= shortest) close (offset, sink);
            if (! isOn())
            {
                if (mode != sendAsNote) { sink.cc (offset, channel, kRandomClockCc, 127); cc = true; }
                if (mode != sendAsCc)   { sink.note (offset, channel, kRandomClockNote, kPulseVelocity); note = true; }
                sentOn = channel;
                started = abs;
                ++count;
            }
            const long long len = (long long) std::llround (lengthSamples);
            until = abs + (len > shortest ? len : shortest);
        }

        void step (long long abs, int offset, MidiSink& sink) { if (isOn() && abs >= until) close (offset, sink); }

        void close (int offset, MidiSink& sink)
        {
            if (cc)   sink.cc (offset, sentOn, kRandomClockCc, 0);
            if (note) sink.note (offset, sentOn, kRandomClockNote, 0);
            cc = note = false;
        }

        bool isOn() const       { return cc || note; }
        unsigned starts() const { return count; }

    private:
        bool enabled = false, cc = false, note = false;
        int channel = kDefaultChannel, sentOn = kDefaultChannel, mode = sendAsCc;
        long long until = 0, started = 0, shortest = 960;
        unsigned count = 0;
    };
}
