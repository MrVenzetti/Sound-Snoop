#include "Focus.h"
#include "Judge.h"

using namespace juce;

namespace
{
enum Job { compressing, gating, toning, distorting, delaying, reverberating, chorusing, tremolo, panning, sweeping, widening, hissing, numJobs };

// How much of each job there is. 1 = clearly heard, 2 = the most that counts
struct Doses
{
    std::array<double, numJobs> jobs {};
    double volume = 0;
    bool strongFilter = false;               // takes 20 dB or more away somewhere it can be heard
    double& operator[] (Job j)               { return jobs[(size_t) j]; }
    double operator[] (Job j) const          { return jobs[(size_t) j]; }
    double total() const                     { double t = 0; for (auto x : jobs) t += x; return t; }
    double most() const                      { return *std::max_element (jobs.begin(), jobs.end()); }
};

// Copies closer together than this aren't heard as an echo, but as a doubled, wider or hollow sound (precedence effect)
constexpr double shortestEchoMs = 40.0;

// Turns findings into doses. points = the measurements they are about
Doses dosesOf (const std::vector<Finding>& findings, const std::vector<const Measurement*>& points)
{
    const auto clear = [&] (const char* kind) { return std::any_of (findings.begin(), findings.end(), [&] (auto& f) { return ! f.tiny && f.kind == kind; }); };
    std::vector<double> gaps, differences;
    bool repeats = false;
    double wobble = 0, tone = 0;             // tone = where it can be heard, not only at the very edges
    for (auto* m : points)
    {
        tone = jmax (tone, strongestTone (*m));
        if ((*m)["echo_m"] > -40.0) { gaps.push_back ((*m)["echo_ms_m"]); differences.push_back ((*m)["leak_m"]); }
        if ((*m)["echo_m"] > -40.0 || (*m)["reverb_m"] > -40.0) repeats = true;
        wobble = jmax (wobble, (*m)["wobble_m"]);
    }
    const auto usual = [] (std::vector<double> v, double none) { if (v.empty()) return none; std::sort (v.begin(), v.end()); return v[v.size() / 2]; };
    const auto doubled = usual (gaps, 1000.0) < shortestEchoMs;
    // Copies that differ left and right and keep their pitch make the sound wide; with a moving pitch it's a chorus
    const auto copies = wobble < 12.0 && usual (differences, -80.0) > -20.0 ? widening : chorusing;

    // Coarse rounding also swallows quiet sound, but that is no gate: it comes with added tones nearly every time
    int gated = 0, gatedRough = 0;
    for (auto* m : points)
        if (gateOf (*m) >= 1.0) { ++gated; if (jmax ((*m)["rough_m"], (*m)["rough_l"]) >= 0.5) ++gatedRough; }
    const auto crushed = gated > 0 && gatedRough >= 0.8 * gated;

    // A moving filter also has an average tone and moves the level a little, which is no EQ and no tremolo
    double sweep = 0, level = 0;
    for (auto* m : points) { sweep = jmax (sweep, (*m)["sweep_m"]); level = jmax (level, (*m)["trem_m"]); }
    const auto sweeps = sweep > 3.0 && sweep > level && ! repeats;

    Doses d;
    double modulation = 0, speed = 0;
    for (auto& f : findings)
    {
        if (f.tiny) continue;
        const auto give = [&] (Job j, double amount) { d[j] = jmax (d[j], jmin (2.0, amount)); };
        // How much of a movement a setting changes; its finding tells how large the movement gets
        const auto changed = [&]
        {
            if (points.size() < 2) return 1.0;
            double low = 1.0e9, high = 0;
            for (auto* m : points) { const auto v = (*m)[f.kind + "_m"]; low = jmin (low, v); high = jmax (high, v); }
            return high > 0 ? (high - low) / high : 1.0;
        };
        const auto moves = [&] (Job j, double amount) // copies that drift against each other also move the level and the tone
        {
            amount *= changed();
            give (doubled ? copies : wobble > 5.0 ? chorusing : j, amount);
            modulation = jmax (modulation, amount);
        };
        const auto& k = f.kind;
        const auto w = f.weight; // see where Explain.cpp adds each kind
        if ((k == "tone" && ! sweeps && jmin (w / 0.9, tone) >= 20.0) || (k == "voice tone" && w / 0.9 >= 20.0)) d.strongFilter = f.effect.contains ("filter");
        if (k == "compression")                                 give (compressing, w / 9.0);              // 6 dB of gain reduction = 1
        else if (k == "attack" || k == "release")               give (compressing, w / 12.0);
        else if (k == "gate")                                   { if (! crushed) give (gating, w / 10.0); }
        else if (k == "tone")                                   { if (! sweeps) give (toning, jmin (w / 5.4, tone / 6.0)); } // 6 dB
        else if (k == "voice tone")                             give (toning, w / 5.4);
        else if (k == "distortion")                             give (distorting, w * 1.2 / 10.0);        // 10 % THD
        else if (k == "rough")                                  give (distorting, w / 5.0);
        else if (k == "width" || k == "balance")                give (widening, w / 6.6);                 // 6 dB
        else if (k == "side delay")                             give (widening, w / 7.5);
        else if (k == "spread")                                 { if (! repeats || doubled) give (widening, w / 7.5); }
        else if (k == "echo")                                   give (doubled ? copies : delaying, w / 11.0);
        else if (k == "echo length")                            give (doubled ? copies : delaying, w / 10.0);
        else if (k == "echo count")                             give (doubled ? copies : delaying, w / 6.0);
        else if (k == "reverb" || k == "reverb length")         give (reverberating, w / 11.0);
        else if (k == "trem")                                   moves (sweeps ? sweeping : tremolo, w / 9.0);
        else if (k == "pan")                                    moves (panning, w / 9.0);
        else if (k == "sweep")                                  moves (sweeping, w / 7.2);
        else if (k == "wobble")                                 moves (chorusing, w / 12.0);              // 30 cents
        else if (k == "speed")                                  speed = w / 8.0;
        else if (k == "noise")                                  give (hissing, w / 12.0);
        else if (k == "volume")                                 d.volume = jmax (d.volume, w / 6.0);
    }
    if (speed > 0 && modulation <= 0) // only the speed changes: it belongs to the strongest movement there is
    {
        const std::pair<Job, const char*> kinds[] { { tremolo, "trem_m" }, { panning, "pan_m" }, { sweeping, "sweep_m" }, { chorusing, "wobble_m" } };
        auto job = tremolo;
        double top = 0;
        for (auto* m : points)
            for (auto& [j, reading] : kinds)
                if (const auto v = (*m)[reading] / (j == chorusing ? 5.0 : 1.0); v > top) { top = v; job = j; }
        d[doubled ? copies : wobble > 5.0 ? chorusing : job] = jmin (2.0, speed);
    }
    return d;
}

//==============================================================================
// What all the measured points together say about the character of a job
struct Character
{
    int compressing = 0, limiting = 0;
    double thd = 0, rough = 0;
    int clipping = 0, bending = 0;           // distorted points with a sudden and with a gradual start
    int lowPass = 0, highPass = 0, bandPass = 0, filter = 0, eq = 0;
    bool wider = false, narrower = false, sideways = false, sound = false;
    bool pitch = false, copies = false;

    void add (const Measurement& m, const std::vector<Finding>& findings)
    {
        if (m["gain_q"] >= -90.0 || m["gain_l"] >= -90.0) sound = true;
        for (auto& f : findings)
        {
            if (f.tiny) continue;
            if (f.kind == "compression" && f.weight >= 4.5) ++(f.effect == "limiting" ? limiting : compressing);
            if (f.kind == "distortion")
            {
                thd = jmax (thd, m["thd1k_l"], m["thd100_l"], jmax (m["thd1k_m"], m["thd100_m"]));
                addCurve (m);
            }
            if (f.kind == "rough")   rough = jmax (rough, m["rough_m"], m["rough_l"]);
            if (f.kind == "tone" || f.kind == "voice tone") ++(f.effect == "low-pass filter" ? lowPass : f.effect == "high-pass filter" ? highPass : f.effect == "band-pass filter" ? bandPass : eq);
            if (f.kind == "width")   (f.effect == "stereo widening" ? wider : narrower) = true;
            if (f.kind == "spread" || f.kind == "side delay") wider = true;
            if (f.kind == "balance") sideways = true;
            if (f.kind == "wobble")  pitch = true;
            if (f.kind == "echo" || f.kind == "sweep" || f.kind == "trem") copies = true;
        }
    }

    // A clipper leaves a tone alone up to its ceiling and flattens it at once above that. Others bend it little by little
    void addCurve (const Measurement& m)
    {
        const auto lost = [&] (int i) { return m["curve_00"] - m["curve_" + String (i).paddedLeft ('0', 2)]; };
        if (compressionOf (m) > 0 || lost (10) < 3.0) return;
        int flat = 0;
        while (flat < 10 && std::abs (lost (flat + 1)) < 0.05) ++flat;
        if (flat + 2 <= 10) ++(lost (flat + 2) >= 6.0 ? clipping : bending);
    }
};

struct Name { String noun, activity; };      // "a compressor", "compression"

Name nameOf (Job j, const Character& c)
{
    switch (j)
    {
        case compressing:   return c.limiting > 4 * c.compressing ? Name { "a limiter", "limiting" } : Name { "a compressor", "compression" };
        case gating:        return { "a gate or expander", "gating" };
        case toning:
        {
            const auto cuts = c.lowPass + c.highPass + c.bandPass;
            if (cuts <= c.eq)                                   return { "an EQ", "EQ" };
            if (c.lowPass > 0.8 * cuts)                         return { "a low-pass filter", "low-pass filtering" };
            if (c.highPass > 0.8 * cuts)                        return { "a high-pass filter", "high-pass filtering" };
            if (c.bandPass > 0.8 * cuts)                        return { "a band-pass filter", "band-pass filtering" };
            return { "a filter", "filtering" };
        }
        case distorting:
            if (c.rough > 0.5 * c.thd)                          return { "a digital-style distortion", "digital-style distortion" };
            if (c.clipping > c.bending)                         return { "a clipper", "clipping" };
            if (c.thd < 10.0)                                   return { "a gentle saturator", "gentle saturation" };
            if (c.thd < 35.0)                                   return { "a saturator", "saturation" };
            return { "a heavy distortion", "heavy distortion" };
        case delaying:      return { "a delay", "delay" };
        case reverberating: return { "a reverb", "reverb" };
        case chorusing:     return c.pitch && ! c.copies ? Name { "a vibrato", "vibrato" } : c.pitch ? Name { "a chorus", "chorus" } : Name { "a doubler", "doubling" };
        case tremolo:       return { "a tremolo", "tremolo" };
        case panning:       return { "an auto-pan", "auto-pan" };
        case sweeping:      return { "a moving filter", "a moving filter" };
        case widening:
            if (c.sideways)                                     return c.wider || c.narrower ? Name { "a stereo tool: width and balance", "stereo width and balance" } : Name { "a panner", "panning" };
            if (c.wider && c.narrower)                          return { "a stereo width control", "stereo width" };
            return c.narrower ? Name { "a stereo narrower", "stereo narrowing" } : Name { "a stereo widener", "stereo widening" };
        case hissing:       return { "a noise generator", "noise" };
        case numJobs:       break;
    }
    return {};
}

struct Verdict
{
    std::vector<Name> names;                 // strongest first; several = no single focus
    bool slight = false;                     // there is something, but hardly to be heard
    bool volumeOnly = false;
};

constexpr double leastDose = 0.25;           // less than this is a trace, not a job

Verdict judge (const std::array<double, numJobs>& scores, const Doses& most, const Character& c)
{
    Verdict v;
    if (most.volume >= leastDose && most.volume >= 4.0 * most.most() && most.most() < 0.5) { v.volumeOnly = true; return v; }
    std::vector<Job> order;
    for (int j = 0; j < numJobs; ++j) if (most.jobs[(size_t) j] >= leastDose) order.push_back ((Job) j);
    std::stable_sort (order.begin(), order.end(), [&] (Job a, Job b) { return scores[(size_t) a] > scores[(size_t) b]; });
    for (auto j : order)
        if (v.names.size() < 3 && scores[(size_t) j] >= 0.5 * scores[(size_t) order.front()]) v.names.push_back (nameOf (j, c));
    v.slight = v.names.empty() && (most.most() > 0 || most.volume > 0);
    return v;
}

// Many effects also shape the tone a little on the side, so it takes more of it to be what a plugin is for
double importance (Job j) { return j == toning ? 0.6 : 1.0; }

String activities (const Verdict& v)
{
    String s;
    for (size_t i = 0; i < v.names.size(); ++i) s << (i == 0 ? "" : i + 1 == v.names.size() ? " and " : ", ") << v.names[i].activity;
    return s;
}
} // namespace

//==============================================================================
String focusOf (const ScanResult& r, const Explanation& e)
{
    // What the plugin does without touching anything
    Character character;
    const auto start = dosesOf (e.beforeTouching, { &r.atStart });
    character.add (r.atStart, e.beforeTouching);
    auto most = start;
    const auto reach = [&most] (const Doses& d)
    {
        for (size_t j = 0; j < d.jobs.size(); ++j) most.jobs[j] = jmax (most.jobs[j], d.jobs[j]);
        most.volume = jmax (most.volume, d.volume);
    };

    // What its settings are for: each has one vote, shared between the jobs it changes. Plain volume doesn't count
    std::array<double, numJobs> votes {};
    std::array<bool, numJobs> ownSetting {};
    double voters = 0;
    for (auto& k : e.settings)
    {
        // Both rounds count: what the main effect hides in one can show in the other
        Doses d;
        for (auto* round : { &r.alone, &r.whileWorking })
        {
            if (round == &r.whileWorking && (! r.workingFound || r.workingIsStart)) continue; // the same again
            for (auto& run : *round)
            {
                if (run.setting != k.setting) continue;
                std::vector<const Measurement*> points;
                for (auto& p : run.points)
                    if (p.ok)
                    {
                        points.push_back (&p.m);
                        character.add (p.m, describeSettings (p.m, r.variation));
                    }
                const auto now = dosesOf (describeSettingRun (r, run), points);
                for (size_t j = 0; j < d.jobs.size(); ++j) d.jobs[j] = jmax (d.jobs[j], now.jobs[j]);
                d.volume = jmax (d.volume, now.volume);
                d.strongFilter = d.strongFilter || now.strongFilter;
            }
        }
        reach (d);
        if (d.most() < leastDose) continue;
        double all = 0;
        for (auto x : d.jobs) all += x * x;                          // squared, so that side effects don't add up to a job
        for (size_t j = 0; j < votes.size(); ++j)
        {
            const auto share = d.jobs[j] * d.jobs[j] / all;
            votes[j] += share;
            const auto job = (Job) j;
            if (job == compressing || job == delaying || job == reverberating) ownSetting[j] = ownSetting[j] || (share >= 0.5 && d.jobs[j] >= 1.0);
            else if (job == toning)                                            ownSetting[j] = ownSetting[j] || (share >= 0.7 && d.strongFilter && ! r.settings[(size_t) k.setting].isSwitch);
            else if (job != widening && job != hissing)       ownSetting[j] = ownSetting[j] || (share >= 0.7 && d.jobs[j] >= 1.5 && d.volume < d.jobs[j]);
        }
        ++voters;
    }

    // Both count the same, unless the plugin only does a little at its start, or nothing
    const auto trust = voters > 0 ? 0.25 * jmin (2.0, start.total()) : 1.0;
    std::array<double, numJobs> scores {};
    for (size_t j = 0; j < scores.size(); ++j)
        scores[j] = importance ((Job) j) * ((voters > 0 ? (1.0 - trust) * votes[j] / voters : 0.0) + (start.total() > 0 ? trust * start.jobs[j] / start.total() : 0.0));

    // A strong setting of its own is enough for a job to be named, though not to come first. Compression, delay and
    // reverb are never a side effect or a finishing touch. The others only count when the setting does little else;
    // one that mostly turns the sound up isn't there for the distortion that this causes. Tone, width and noise are
    // usual finishing touches, so they need more than one setting, or a strong filter that can be moved.
    // Beside a job with four times as much to set, it stays an extra
    const auto top = *std::max_element (scores.begin(), scores.end()), mostVotes = *std::max_element (votes.begin(), votes.end());
    for (size_t j = 0; j < scores.size(); ++j)
        if (ownSetting[j] && votes[j] >= 0.25 * mostVotes) scores[j] = jmax (scores[j], 0.5 * top);

    if (! character.sound) return "No sound came out in the scan";
    const auto v = judge (scores, most, character);
    if (v.volumeOnly)          return "Mainly a volume control";
    if (v.names.size() == 1)   return "Mainly " + v.names[0].noun;
    if (! v.names.empty())     return "Several jobs: " + activities (v);
    return v.slight ? "Hardly changes the sound at all" : "No clear effect found";
}

String focusSoFar (const Measurement& m, const Measurement& variation)
{
    const auto findings = describeSettings (m, variation);
    const String scan = " Scan to be sure.";
    Character character;
    character.add (m, findings);
    if (! character.sound) return "No sound comes out so far." + scan;
    const auto doses = dosesOf (findings, { &m });
    auto scores = doses.jobs;
    for (size_t j = 0; j < scores.size(); ++j) scores[j] *= importance ((Job) j);
    const auto v = judge (scores, doses, character);
    if (v.volumeOnly)          return "Looks like a volume control so far." + scan;
    if (v.names.size() == 1)   return "Looks like " + v.names[0].noun + " so far." + scan;
    if (! v.names.empty())     return "Looks like " + activities (v) + " so far." + scan;
    return "No clear effect so far. Scan to see what it can do.";
}
