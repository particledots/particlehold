// Runs the C++ engine through a scenario read from stdin and prints every note it sends, for the equivalence test
// (equivalence_test.js runs the real Scripter script through the same scenario and compares).
//
// Scenario lines:
//   seed <n>                                  the random numbers (mulberry32, the same on both sides)
//   p <voice 0-3> <enabled> <note> <steps> <hits> <rotation> <rate> <mutation> <velocity> <gate>
//   r                                         Reset Mutations pressed
//   n                                         a note played into the plugin
//   b <playing 0/1> <start beat> <end beat>   one block (ProcessMIDI)
// Output lines:
//   note <block> <beat> <pitch> <velocity> <off beat>      (beats printed as exact doubles)
//   state <voice> <step index> <current pattern> <base pattern>   at the end

#include "euclid/Engine.h"
#include "euclid/Controls.h"

#include <cstdio>
#include <iostream>
#include <sstream>
#include <string>

using namespace euclid;

struct Printer : NoteSink
{
    long block = 0;
    void note (int, double beat, int pitch, int velocity, double offBeat) override
    {
        std::printf ("note %ld %.17g %d %d %.17g\n", block, beat, pitch, velocity, offBeat);
    }
};

static std::string bits (const std::vector<bool>& p)
{
    std::string s;
    for (bool b : p) s += b ? 'x' : '.';
    return s.empty() ? "-" : s;
}

int main (int argc, char** argv)
{
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode == "--patterns")   // every Euclidean shape the controls can ask for: steps 0-32, hits 0-32, rotation 0-31
    {
        for (int s = 0; s <= 32; ++s)
            for (int h = 0; h <= 32; ++h)
                for (int r = 0; r <= 31; ++r)
                    std::printf ("%d %d %d %s\n", s, h, r, bits (rotateArray (euclideanRhythm (s, h), r)).c_str());
        return 0;
    }
    if (mode == "--controls")   // the plugin's control list: id|name|type|min|max|default|menu
    {
        const char* types[] = { "momentary", "checkbox", "lin", "menu" };
        for (const auto& c : controls())
        {
            std::string menu;
            for (size_t i = 0; i < c.menu.size(); ++i) menu += (i ? "," : "") + c.menu[i];
            std::printf ("%s|%s|%s|%d|%d|%d|%s\n", c.id.c_str(), c.name.c_str(), types[(int) c.type], c.minValue, c.maxValue, c.defaultValue, menu.c_str());
        }
        return 0;
    }

    Mulberry32 rng (1);
    Engine e ([&rng] { return rng(); });
    Params params;
    Printer printer;
    std::string line;
    while (std::getline (std::cin, line))
    {
        std::istringstream in (line);
        std::string cmd;
        in >> cmd;
        if (cmd == "seed") { unsigned long s; in >> s; rng = Mulberry32 ((std::uint32_t) s); }
        else if (cmd == "p")
        {
            int v; in >> v;
            auto& p = params.voice[(size_t) v];
            in >> p.enabled >> p.note >> p.steps >> p.hits >> p.rotation >> p.rate >> p.mutation >> p.velocity >> p.gate;
            e.setParams (params);
        }
        else if (cmd == "r" || cmd == "n") e.resetAllMutations();
        else if (cmd == "b")
        {
            int playing; Timing t; in >> playing >> t.blockStartBeat >> t.blockEndBeat;
            t.playing = playing != 0;
            e.process (t, printer);
            ++printer.block;
        }
    }
    for (int v = 0; v < kNumVoices; ++v)
        std::printf ("state %d %d %s %s\n", v, e.stepIndex (v), bits (e.currentPattern (v)).c_str(), bits (e.basePattern (v)).c_str());
    return 0;
}
