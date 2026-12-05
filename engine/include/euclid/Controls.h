// The plugin's controls: the script's PluginParameters, one for one, in the same order, with the same names, ranges
// and defaults. The plugin builds its parameters from this list, and the equivalence test checks the list against
// the real script's PluginParameters.
//
// The ids were fixed in the first build (0.1.0) and must never change: saved projects and automation refer to them.

#pragma once

#include "euclid/Engine.h"

#include <string>
#include <vector>

namespace euclid
{
enum class ControlType { momentary, checkbox, lin, menu };

struct ControlInfo
{
    std::string id;     // "reset", "v1_enabled", "v1_note" ...
    std::string name;   // the script's name: "Reset Mutations", "V1 Enabled", "V1 Note" ...
    ControlType type;
    int minValue, maxValue, defaultValue;
    std::vector<std::string> menu;   // for menus: the script's valueStrings
};

// Per voice, in the script's order.
enum VoiceControl { vcEnabled, vcNote, vcSteps, vcHits, vcRotation, vcRate, vcMutation, vcVelocity, vcGate, kNumVoiceControls };

inline constexpr int kNumControls = 1 + kNumVoices * kNumVoiceControls;   // 37
inline constexpr int kResetIndex = 0;
inline int controlIndex (int voice, VoiceControl c) { return 1 + voice * kNumVoiceControls + (int) c; }

const std::vector<ControlInfo>& controls();

// The engine's Params from the controls' values (in the order of controls()).
Params paramsFrom (const float* values);
}
