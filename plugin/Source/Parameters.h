// Every control of the Euclidean plugin, as Logic sees it: the script's PluginParameters, one for one (built from
// euclid::controls(), which the equivalence test checks against the script).
//
// IMPORTANT: the ids, their order, ranges and menu lists were fixed in the first build (0.1.0) and must never change.
// Saved projects and automation refer to them. If something must be added one day, add it at the END with
// ParameterID version 2.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <euclid/Controls.h>

namespace EuParams
{
    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
}
