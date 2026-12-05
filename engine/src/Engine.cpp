// A line-by-line copy of euclidean_rhythm_generator.js. Each function below carries the script's name; the order of
// the operations is kept so that the doubles come out bit for bit the same.

#include "euclid/Engine.h"

#include <algorithm>
#include <cmath>

namespace euclid
{
Params::Params()
{
    for (int v = 0; v < kNumVoices; ++v)
    {
        auto& p = voice[(size_t) v];
        p.enabled = 1;
        p.note = kDefaultNote[v];
        p.steps = kDefaultSteps[v];
        p.hits = kDefaultHits[v];
        p.rotation = kDefaultRotation[v];
        p.rate = kDefaultRate;
        p.mutation = kDefaultMutation[v];
        p.velocity = kDefaultVelocity[v];
        p.gate = kDefaultGate[v];
    }
}

std::vector<bool> euclideanRhythm (int steps, int hits)
{
    steps = std::max (0, steps);
    hits = std::max (0, std::min (hits, steps));
    if (steps == 0) return {};
    if (hits == 0) return std::vector<bool> ((size_t) steps, false);
    if (hits >= steps) return std::vector<bool> ((size_t) steps, true);

    std::vector<int> counts;
    std::vector<int> remainders { hits };
    int divisor = steps - hits;
    int level = 0;
    while (true)
    {
        counts.push_back (divisor / remainders[(size_t) level]);   // all positive: the same as Math.floor
        remainders.push_back (divisor % remainders[(size_t) level]);
        divisor = remainders[(size_t) level];
        level++;
        if (remainders[(size_t) level] <= 1) break;
    }
    counts.push_back (divisor);

    std::vector<bool> pattern;
    std::function<void (int)> build = [&] (int lvl) {
        if (lvl == -1)
            pattern.push_back (false);
        else if (lvl == -2)
            pattern.push_back (true);
        else
        {
            for (int i = 0; i < counts[(size_t) lvl]; i++) build (lvl - 1);
            if (remainders[(size_t) lvl] != 0) build (lvl - 2);
        }
    };
    build (level);

    const auto it = std::find (pattern.begin(), pattern.end(), true);
    const long firstHit = it == pattern.end() ? -1 : (long) (it - pattern.begin());
    if (firstHit > 0) std::rotate (pattern.begin(), pattern.begin() + firstHit, pattern.end());
    return pattern;
}

std::vector<bool> rotateArray (const std::vector<bool>& arr, int rotation)
{
    const int n = (int) arr.size();
    if (n == 0) return arr;
    const int r = ((rotation % n) + n) % n;
    std::vector<bool> out (arr.begin() + r, arr.end());
    out.insert (out.end(), arr.begin(), arr.begin() + r);
    return out;
}

Engine::Engine (Random r) : random (std::move (r)) { clear(); }

void Engine::clear()
{
    for (int v = 0; v < kNumVoices; ++v)
    {
        base[(size_t) v].clear();
        current[(size_t) v].clear();
        stepIdx[(size_t) v] = 0;
        lastStepBeat[(size_t) v] = -1;
        cachedSteps[(size_t) v] = cachedHits[(size_t) v] = cachedRotation[(size_t) v] = -1;
    }
    havePrevEnd = false;
    prevBlockEndBeat = 0;
}

double Engine::jsRound (double x) { return std::floor (x + 0.5); }

void Engine::resetAllMutations()
{
    for (int v = 0; v < kNumVoices; v++)
        if (! base[(size_t) v].empty()) current[(size_t) v] = base[(size_t) v];
}

std::vector<bool> Engine::mutatePattern (const std::vector<bool>& pattern)
{
    std::vector<int> hitIdx, restIdx;
    for (int i = 0; i < (int) pattern.size(); i++)
    {
        if (pattern[(size_t) i]) hitIdx.push_back (i);
        else restIdx.push_back (i);
    }
    if (hitIdx.empty() || restIdx.empty()) return pattern;
    const int hi = hitIdx[(size_t) std::floor (random() * (double) hitIdx.size())];
    const int ri = restIdx[(size_t) std::floor (random() * (double) restIdx.size())];
    auto next = pattern;
    next[(size_t) hi] = false;
    next[(size_t) ri] = true;
    return next;
}

void Engine::ensurePatternCurrent (int v)
{
    const auto& p = params.voice[(size_t) v];
    const double steps = jsRound (p.steps);
    const double hits = jsRound (p.hits);
    const double rotation = jsRound (p.rotation);

    if (steps != cachedSteps[(size_t) v] || hits != cachedHits[(size_t) v] || rotation != cachedRotation[(size_t) v])
    {
        const auto raw = euclideanRhythm ((int) steps, (int) hits);
        const auto rotated = rotateArray (raw, (int) rotation);
        base[(size_t) v] = rotated;
        current[(size_t) v] = rotated;
        cachedSteps[(size_t) v] = steps;
        cachedHits[(size_t) v] = hits;
        cachedRotation[(size_t) v] = rotation;
        stepIdx[(size_t) v] = stepIdx[(size_t) v] % std::max (1, (int) rotated.size());
    }
}

static int rateIndex (double r) { return std::clamp ((int) std::lround (r), 0, kNumRates - 1); }

void Engine::scheduleVoiceStep (int v, double beat, NoteSink& sink)
{
    ensurePatternCurrent (v);
    const auto& pattern = current[(size_t) v];
    const int len = (int) pattern.size();
    if (len == 0) return;

    const auto& p = params.voice[(size_t) v];
    const int idx = stepIdx[(size_t) v] % len;
    if (pattern[(size_t) idx])
    {
        const int note = (int) jsRound (p.note);
        const int velocity = (int) jsRound (p.velocity);
        const double gatePct = p.gate;
        const double stepLength = kRateBeats[rateIndex (p.rate)];
        sink.note (v, beat, note, velocity, beat + stepLength * (gatePct / 100));
    }

    stepIdx[(size_t) v] = idx + 1;
    if (stepIdx[(size_t) v] >= len)
    {
        stepIdx[(size_t) v] = 0;
        const double mutationAmt = p.mutation;
        if (random() * 100 < mutationAmt) current[(size_t) v] = mutatePattern (current[(size_t) v]);
    }
}

void Engine::process (const Timing& t, NoteSink& sink)
{
    if (! t.playing)
    {
        for (int v = 0; v < kNumVoices; v++) lastStepBeat[(size_t) v] = -1;
        havePrevEnd = false;
        return;
    }

    const bool discontinuity = (! havePrevEnd)
                            || (t.blockStartBeat < prevBlockEndBeat - 0.001)
                            || (t.blockStartBeat - prevBlockEndBeat > 1.0);

    for (int v = 0; v < kNumVoices; v++)
    {
        const auto& p = params.voice[(size_t) v];
        if (p.enabled < 0.5) continue;

        const double stepLength = kRateBeats[rateIndex (p.rate)];

        if (lastStepBeat[(size_t) v] < 0 || discontinuity)
        {
            lastStepBeat[(size_t) v] = std::floor (t.blockStartBeat / stepLength) * stepLength;
            if (discontinuity) stepIdx[(size_t) v] = 0;
        }

        double nextStep = lastStepBeat[(size_t) v] + stepLength;
        while (nextStep < t.blockEndBeat)
        {
            if (nextStep >= t.blockStartBeat) scheduleVoiceStep (v, nextStep, sink);
            lastStepBeat[(size_t) v] = nextStep;
            nextStep += stepLength;
        }
    }

    havePrevEnd = true;
    prevBlockEndBeat = t.blockEndBeat;
}
}
