// The factory presets (0.5.0): Init and twelve of our own. Their names and order are fixed (the Preset control's menu).
//
// A preset puts every control it looks after at its default, except the ones listed for it. It never touches what
// belongs to the track or the song: the MIDI out channel, Send as, the two CC number menus, the Tempo knob and the
// Trigger button. The engine and the mapper know nothing about presets.
//
// No preset leaves "Random slider moves" on Rhythm alone: there the algorithm keeps the slider place it had before,
// so the same preset would not always sound the same.

#pragma once

#include "Parameters.h"

#include <vector>

namespace PhPresets
{
    inline constexpr int kNum = 13;
    inline constexpr const char* kNames[kNum] = { "Init", "Slow Weather", "Flicker Freeze", "Wheel Trail", "Touch", "Soft Steps", "Eight-Step Phrase",
                                                  "Loose Wire", "Bar Wave", "Stutter Wave", "Stair Wave", "Same Heartbeat", "Your Pulse" };

    struct Set { const char* id; float value; };

    // The controls a preset leaves as they are (and the Preset control itself).
    inline bool leavesAlone (const juce::String& id)
    {
        using namespace PhParams;
        for (const char* k : { outChannel, sendAs, sourceCc, randomCvCc, randomTempo, trigger, preset })
            if (id == k) return true;
        return false;
    }

    // What a preset sets away from the default, in the controls' own units.
    inline std::vector<Set> changes (int index)
    {
        using namespace PhParams;
        namespace ph = particlehold;
        auto random = [] (std::vector<Set> more)   // the presets of the random section: both its outputs on
        {
            more.push_back ({ randomOn, 1.0f });
            more.push_back ({ randomClockOn, 1.0f });
            return more;
        };
        switch (index)
        {
            case 1:  return { { PhParams::clock, ph::clockInternal }, { rate, 40.0f }, { slew, 3000.0f } };
            case 2:  return { { mode, ph::modeHoldTrack } };
            case 3:  return { { mode, ph::modeHoldTrack }, { source, ph::sourceCc }, { slew, 30.0f }, { slewDown, 3000.0f } };
            case 4:  return { { source, ph::sourceVelocity }, { countLegato, 1.0f } };
            case 5:  return random ({ { randomSlider, 40.0f } });
            case 6:  return random ({ { algorithm, ph::algRepeatable }, { randomSlider, 100.0f * 7.0f / 15.0f }, { randomLock, 1.0f }, { randomBeat, 5 } });
            case 7:  return random ({ { algorithm, ph::algChaos }, { randomSlider, 15.0f } });
            case 8:  return random ({ { algorithm, ph::algLfo }, { randomSlider, 25.0f }, { randomBeat, 2 } });
            case 9:  return random ({ { algorithm, ph::algRhythmLfo }, { randomSlider, 50.0f }, { sliderMoves, ph::movesBoth }, { randomBeat, 3 } });
            case 10: return random ({ { algorithm, ph::algDownsampledLfo }, { randomSlider, 25.0f }, { randomCv, -2.5f }, { randomBeat, 2 } });
            case 11: return random ({ { holdFollows, ph::followRandomClock }, { randomSlider, 60.0f }, { sliderMoves, ph::movesBoth } });
            case 12: return random ({ { randomTempoFrom, ph::tempoHoldClock }, { randomSlider, 60.0f }, { sliderMoves, ph::movesBoth } });
            default: return {};
        }
    }

    // Moves the controls to the preset. A control already in place is not touched. Message thread only.
    inline void load (juce::AudioProcessorValueTreeState& apvts, int index)
    {
        const auto wanted = changes (index);
        for (auto* base : apvts.processor.getParameters())
        {
            auto* p = dynamic_cast<juce::RangedAudioParameter*> (base);
            if (p == nullptr || leavesAlone (p->paramID)) continue;
            float to = p->getDefaultValue();
            for (const auto& s : wanted)
                if (p->paramID == s.id) to = p->convertTo0to1 (s.value);
            if (std::abs (p->getValue() - to) < 1.0e-6f) continue;
            p->beginChangeGesture();
            p->setValueNotifyingHost (to);
            p->endChangeGesture();
        }
    }
}
