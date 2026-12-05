#include "euclid/Controls.h"

namespace euclid
{
const std::vector<ControlInfo>& controls()
{
    static const std::vector<ControlInfo> list = [] {
        std::vector<ControlInfo> l;
        l.push_back ({ "reset", "Reset Mutations", ControlType::momentary, 0, 1, 0, {} });
        std::vector<std::string> rates (kRateLabels, kRateLabels + kNumRates);
        for (int vi = 0; vi < kNumVoices; vi++)
        {
            const std::string n = std::to_string (vi + 1), id = "v" + n + "_", nm = "V" + n + " ";
            l.push_back ({ id + "enabled",  nm + "Enabled",    ControlType::checkbox, 0, 1, 1, {} });
            l.push_back ({ id + "note",     nm + "Note",       ControlType::lin, 0, 127, kDefaultNote[vi], {} });
            l.push_back ({ id + "steps",    nm + "Steps",      ControlType::lin, 1, 32, kDefaultSteps[vi], {} });
            l.push_back ({ id + "hits",     nm + "Hits",       ControlType::lin, 0, 32, kDefaultHits[vi], {} });
            l.push_back ({ id + "rotation", nm + "Rotation",   ControlType::lin, 0, 31, kDefaultRotation[vi], {} });
            l.push_back ({ id + "rate",     nm + "Rate",       ControlType::menu, 0, kNumRates - 1, kDefaultRate, rates });
            l.push_back ({ id + "mutation", nm + "Mutation %", ControlType::lin, 0, 100, kDefaultMutation[vi], {} });
            l.push_back ({ id + "velocity", nm + "Velocity",   ControlType::lin, 1, 127, kDefaultVelocity[vi], {} });
            l.push_back ({ id + "gate",     nm + "Gate %",     ControlType::lin, 5, 100, kDefaultGate[vi], {} });
        }
        return l;
    }();
    return list;
}

Params paramsFrom (const float* values)
{
    Params p;
    for (int v = 0; v < kNumVoices; ++v)
    {
        auto get = [&] (VoiceControl c) { return (double) values[controlIndex (v, c)]; };
        auto& vp = p.voice[(size_t) v];
        vp.enabled  = get (vcEnabled) >= 0.5 ? 1.0 : 0.0;
        vp.note     = get (vcNote);
        vp.steps    = get (vcSteps);
        vp.hits     = get (vcHits);
        vp.rotation = get (vcRotation);
        vp.rate     = get (vcRate);
        vp.mutation = get (vcMutation);
        vp.velocity = get (vcVelocity);
        vp.gate     = get (vcGate);
    }
    return p;
}
}
