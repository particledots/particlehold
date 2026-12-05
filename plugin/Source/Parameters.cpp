#include "Parameters.h"

namespace EuParams
{
juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    for (const auto& c : euclid::controls())
    {
        const juce::ParameterID id { c.id, 1 };
        const juce::String name (c.name);
        switch (c.type)
        {
            case euclid::ControlType::momentary:
            case euclid::ControlType::checkbox:
                l.add (std::make_unique<juce::AudioParameterBool> (id, name, c.defaultValue != 0));
                break;
            case euclid::ControlType::lin:
            {
                const bool pct = name.endsWith ("%");
                l.add (std::make_unique<juce::AudioParameterInt> (id, name, c.minValue, c.maxValue, c.defaultValue,
                    juce::AudioParameterIntAttributes().withLabel (pct ? "%" : "")));
                break;
            }
            case euclid::ControlType::menu:
            {
                juce::StringArray items;
                for (const auto& m : c.menu) items.add (m);
                l.add (std::make_unique<juce::AudioParameterChoice> (id, name, items, c.defaultValue));
                break;
            }
        }
    }
    return l;
}
}
