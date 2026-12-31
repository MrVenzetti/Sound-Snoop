#include "Explain.h"
#include "Focus.h"
#include "Judge.h"

#include <set>

using namespace juce;

namespace
{
String number (double v)
{
    v = std::abs (v);
    return v >= 9.95 ? String (roundToInt (v)) : v >= 0.095 ? String (v, 1) : v >= 0.005 ? String (v, 2) : "0";
}
String dB (double v)       { return number (v) + " dB"; }
String signedDb (double v) { return (std::abs (v) < 0.005 ? "" : v < 0 ? "-" : "+") + number (v) + " dB"; }
String percent (double v)  { return number (v) + "%"; }
String frequency (double f)
{
    if (f >= 9950.0) return String (roundToInt (f / 1000.0)) + " kHz";
    if (f >= 1000.0) return String (f / 1000.0, 1).replace (".0", "") + " kHz";
    return String (roundToInt (f / 10.0) * 10) + " Hz";
}
String milliseconds (double ms) { return ms >= 1000.0 ? String (ms / 1000.0, 1) + " s" : (ms < 10.0 ? String (ms, 1) : String (roundToInt (ms))) + " ms"; }
String perSecond (double hz) { return hz < 0.95 ? String (hz, 2) + " Hz" : number (hz) + " Hz"; }
String capital (const String& s) { return s.substring (0, 1).toUpperCase() + s.substring (1); }
String two (int i)               { return String (i).paddedLeft ('0', 2); }

String joined (const StringArray& a, const String& last = " and ")
{
    if (a.size() < 2) return a.joinIntoString ("");
    auto b = a;
    const auto end = b[b.size() - 1];
    b.remove (b.size() - 1);
    return b.joinIntoString (", ") + last + end;
}

//==============================================================================
// The shape of one reading along a setting's travel, compared with where it began
struct Shape
{
    double first = 0, last = 0, top = 0;    // top = the value furthest from the first one
    int at = 0;                             // where that is
    bool turnsBack = false;
    int starts = 0, done = 0;               // where the change begins to show, and where nearly all of it has happened
    int half = 0;                           // where half of it has happened
    double change() const { return top - first; }
};

// "Starts" = 8 % of the whole change, or this fixed amount if that is less (so a huge maximum can't hide an early start)
Shape shapeOf (const std::vector<double>& v, double showsAt = 0.5)
{
    Shape s;
    s.first = s.top = v.front();
    s.last = v.back();
    for (int i = 0; i < (int) v.size(); ++i)
        if (std::abs (v[(size_t) i] - s.first) > std::abs (s.top - s.first)) { s.top = v[(size_t) i]; s.at = i; }
    const auto size = std::abs (s.change());
    // The end counts as the top if it's practically as far, so tiny wobbles don't move the "most" away from the end
    if (std::abs (s.last - s.first) > size * 0.97 && (s.last - s.first) * s.change() > 0) { s.top = s.last; s.at = (int) v.size() - 1; }
    s.turnsBack = std::abs (s.last - s.top) > jmax (0.2 * size, 0.0);
    while (s.starts < (int) v.size() - 1 && std::abs (v[(size_t) s.starts] - s.first) < jmin (size * 0.08, showsAt)) ++s.starts;
    while (s.done < (int) v.size() - 1 && std::abs (v[(size_t) s.done] - s.first) < size * 0.95) ++s.done;
    while (s.half < (int) v.size() - 1 && std::abs (v[(size_t) s.half] - s.first) < size * 0.5) ++s.half;
    return s;
}

// Levels in dB with a "nothing" end: judge the travel by real strength, not by the dB scale
// It "starts" where it first rises above the level that can just be noticed
Shape strengthOf (std::vector<double> v, double noticed)
{
    int starts = 0;
    if (v.front() < noticed)
        while (starts < (int) v.size() - 1 && v[(size_t) starts] < noticed) ++starts;
    for (auto& x : v) x = std::pow (10.0, x / 20.0);
    auto s = shapeOf (v, 1.0e9);
    s.starts = starts;
    return s;
}

//==============================================================================
// What the level curve (1 kHz sine, -60 to 0 dBFS in 6 dB steps) says about a compressor
struct Dynamics
{
    double reduction = 0;        // dB of gain reduction at -6 dBFS, compared with the gain at -60 dBFS
    double reductionLow = 0;     // the same at -18 dBFS
    double threshold = 0;        // dBFS
    double ratio = 1;            // 0 = infinite
    bool soft = false;           // clearly curved over a wide range
    bool hard = false;           // straight line above the threshold, so one ratio fits
    double holdsTo = 0;          // dBFS: up to here the straight line holds
    bool known = false;          // the curve starts flat, so the threshold lies inside the tested range
};

Dynamics dynamicsOf (const Measurement& m)
{
    Dynamics d;
    if (compressionOf (m) <= 0) return d;
    std::array<double, 11> g {};
    for (int i = 0; i <= 10; ++i) g[(size_t) i] = m["curve_" + two (i)];
    const auto level = [] (int i) { return -60.0 + 6.0 * i; };
    d.reduction = g[0] - g[9];
    d.reductionLow = g[0] - g[7];
    d.known = std::abs (g[1] - g[0]) < 0.3;

    int steepest = 0;
    for (int i = 0; i < 10; ++i)
        if (g[(size_t) i] - g[(size_t) i + 1] > g[(size_t) steepest] - g[(size_t) steepest + 1] + 0.05) steepest = i;
    const auto slope = (g[(size_t) steepest] - g[(size_t) steepest + 1]) / 6.0; // dB of reduction per dB of input
    if (slope < 0.05) return d;
    d.ratio = slope > 0.95 ? 0.0 : 1.0 / (1.0 - slope);
    int alike = 0;
    for (int i = 0; i < 10; ++i)
        if (std::abs ((g[(size_t) i] - g[(size_t) i + 1]) / 6.0 - slope) < 0.06 * jmax (0.3, slope)) ++alike;
    int working = 0; // steps where the compressor does anything
    for (int i = 0; i < 10; ++i) if ((g[(size_t) i] - g[(size_t) i + 1]) / 6.0 > 0.1 * slope) ++working;
    d.soft = working >= 5 && alike < working - 2; // clearly curved, not just too little of the line to read
    d.hard = alike >= 2 && alike >= working - 2;
    if (d.hard) // where the straight line meets the unreduced gain
    {
        d.threshold = level (steepest + 1) - (g[0] - g[(size_t) steepest + 1]) / slope;
        for (int i = steepest + 1; i <= 10 && std::abs (g[0] - slope * (level (i) - d.threshold) - g[(size_t) i]) < 1.0; ++i) d.holdsTo = level (i);
    }
    else        // where the reduction passes 1 dB
        for (int i = 1; i <= 10; ++i)
            if (const auto now = g[0] - g[(size_t) i], before = g[0] - g[(size_t) i - 1]; now >= 1.0)
            {
                d.threshold = level (i - 1) + 6.0 * (1.0 - before) / jmax (0.01, now - before);
                break;
            }
    return d;
}

// Readings for the left side of the app, in the same words and with the same rounding as the sentences
String signedNumber (double v) { return number (v) == "0" ? String ("0") : (v < 0 ? "-" : "+") + number (v); }
NowReading change (const String& label, double v, double most)            { return { label, "dB", signedNumber (v), v, -most, most, true }; }
NowReading amount (const String& label, const String& shown, double v, double low, double high) // shown = "4.5 kHz"
{
    return { label, shown.fromLastOccurrenceOf (" ", false, false), shown.upToLastOccurrenceOf (" ", false, false), v, low, high };
}
NowReading pitch (const String& label, double hz)                         { return amount (label, frequency (hz), std::log10 (jmax (20.0, hz)), std::log10 (20.0), std::log10 (20000.0)); }

// What the same level curve says about a gate or expander
struct Gating
{
    bool known = false;                      // the point where it opens lies inside the tested range
    double low = 0, high = 0;                // dBFS: it opens somewhere between these. With a ratio, high is the threshold itself
    double ratio = 0;                        // 3 = 1:3; 0 = too steep or too curved to read
};

Gating gatingOf (const Measurement& m)
{
    Gating x;
    if (gateOf (m) < 1.0 || compressionOf (m) > 0) return x;
    std::array<double, 11> g {};
    for (int i = 0; i <= 10; ++i) g[(size_t) i] = m["curve_" + two (i)];
    const auto open = *std::max_element (g.begin(), g.end());
    const auto lost = [&] (int i) { return open - g[(size_t) i]; };
    const auto level = [] (int i) { return -60.0 + 6.0 * i; };
    int lowest = (int) std::distance (g.begin(), std::max_element (g.begin(), g.end()));
    while (lowest > 0 && lost (lowest - 1) < 0.5) --lowest;          // the lowest level that still passes untouched
    if (lowest == 0) return x;
    x.known = true;
    x.low = level (lowest - 1);
    x.high = level (lowest);
    if (lowest >= 3)
    {
        const auto first = lost (lowest - 2) - lost (lowest - 1), second = lost (lowest - 3) - lost (lowest - 2);
        if (first >= 1.0 && std::abs (first - second) < 0.1 * first) // a straight line, so one ratio fits
            if (const auto threshold = level (lowest - 1) + 6.0 * lost (lowest - 1) / first; threshold <= x.high + 0.5)
            {
                x.high = threshold;
                x.ratio = 1.0 + first / 6.0;
            }
    }
    return x;
}

String ratioText (double ratio) { return ratio <= 0 || ratio > 20.0 ? String ("inf:1") : number (ratio) + ":1"; }

//==============================================================================
class Describer
{
public:
    Describer (const std::vector<const Measurement*>& p, const std::vector<String>& l, const std::vector<float>& t, Wording w, const Measurement& v)
        : points (p), labels (l), travel (t), wording (w), variation (v) {}

    std::vector<Finding> run()
    {
        // Positions without any sound can't be compared, so begin at the first one that has some
        const auto silent = [] (const Measurement& m) { return m["gain_q"] < -90.0 && m["gain_l"] < -90.0; };
        size_t firstWithSound = 0;
        while (firstWithSound < points.size() && silent (*points[firstWithSound])) ++firstWithSound;
        if (firstWithSound == points.size())
        {
            add ("silence", 100, false, wording == Wording::comparedWithDry ? "No sound comes out." : "No sound comes out at any position.", "silence");
            return found;
        }
        if (firstWithSound > 0)
        {
            add ("silence", 100, false, "At " + place (0) + " there is no sound at all. The rest of this describes what happens from " + place ((int) firstWithSound) + " on.", "gain", "Silent at 0%");
            const auto n = (std::ptrdiff_t) firstWithSound;
            points.erase (points.begin(), points.begin() + n);
            labels.erase (labels.begin(), labels.begin() + n);
            travel.erase (travel.begin(), travel.begin() + n);
        }
        while (points.size() > 1 && silent (*points.back()))
        {
            if (wording != Wording::journey || std::none_of (found.begin(), found.end(), [] (auto& f) { return f.kind == "silence end"; }))
                add ("silence end", 99, false, wording == Wording::journey ? "At the end of its travel (" + place ((int) points.size() - 1) + ") the sound disappears completely." : "The sound disappears completely.", "gain");
            points.pop_back();
            labels.pop_back();
            travel.pop_back();
        }
        if (points.size() < 2)
            return found;

        pitchMoves = std::any_of (points.begin(), points.end(), [] (auto* m) { return (*m)["wobble_m"] > 3.0; });
        prepareTone();
        volumeAndCompression();
        tone();
        // No level "outside the EQ" when the EQ itself can't be told
        if (wording == Wording::comparedWithDry && unsure.response)
            for (auto& f : found)
                if (f.kind == "volume" && f.text.startsWith ("Level of the part the EQ leaves alone"))
                {
                    const auto change2 = points.back()->operator[] ("voice_gain_m");
                    levelFollowsTone = false;
                    f.text = f.text.fromFirstOccurrenceOf (". ", false, false);
                    f.figures = { change ("Level (voice test)", change2, 40) };
                }
        distortion();
        stereo();
        noise();
        repeats();
        movement();
        timing();
        if (std::none_of (found.begin(), found.end(), [] (auto& f) { return ! f.tiny; }))
            voiceOnly();
        std::stable_sort (found.begin(), found.end(), [] (auto& a, auto& b) { return a.tiny != b.tiny ? b.tiny : a.weight > b.weight; });
        return found;
    }

    // What the rules looked at but couldn't judge. Not the same as "no change"
    struct Unsure { bool reduction = false, thd = false, level = false, response = false; } unsure;
    bool levelFollowsTone = false;           // the level only changes because the EQ takes or adds something

private:
    std::vector<const Measurement*> points;
    std::vector<String> labels;
    std::vector<float> travel;
    Wording wording;
    const Measurement& variation;
    std::vector<Finding> found;
    bool pitchMoves = false;                             // disturbs the volume and tone tests
    bool filteredAtStart = false;                        // a strong filter already works at the first position
    std::vector<size_t> reference;                       // the areas that count as unchanged tone
    std::vector<double> toneShift;                       // moves part of a strong filter's change back into the volume
    std::vector<std::vector<double>> toneChange;         // [point][band]

    void add (const String& kind, double weight, bool tiny, const String& text, const String& effect, const String& brief = {})
    {
        found.push_back ({ kind, text, effect, weight, tiny, brief, {} });
    }

    // Puts a figure from the sentence that was just added on the left side of the app
    void figure (const NowReading& r) { if (wording == Wording::comparedWithDry) found.back().figures.push_back (r); }

    String fromTo (const String& a, const String& b) const { return a + " to " + b; }

    // "(above 65%)" when something only starts well into the travel
    String above (const Shape& s) const
    {
        const auto i = jmax (0, s.starts - 1);
        return wording == Wording::journey && s.starts > 0 && travel[(size_t) i] >= 0.3f ? " (above " + String (roundToInt (travel[(size_t) i] * 100.0f)) + "%)" : String();
    }

    std::vector<double> series (const String& name) const
    {
        std::vector<double> v;
        for (auto* p : points) v.push_back ((*p)[name]);
        return v;
    }

    std::vector<double> series (std::function<double (const Measurement&)> f) const
    {
        std::vector<double> v;
        for (auto* p : points) v.push_back (f (*p));
        return v;
    }

    double wobbleOf (const String& name) const { return 2.0 * variation[name]; }

    // "75% (9.0 dB)"
    String place (int i) const
    {
        const auto& label = labels[(size_t) i];
        if (wording == Wording::switched) return "\"" + label + "\"";
        const auto p = String (roundToInt (travel[(size_t) i] * 100.0f)) + "%";
        const auto isPercent = label.containsChar ('%') && std::abs (label.getDoubleValue() - travel[(size_t) i] * 100.0) < 1.0;
        return isPercent || label.isEmpty() ? p : p + " (" + label + ")";
    }

    // Extra sentence about where on the travel it happens
    String where (const Shape& s, const String& what = "This") const
    {
        if (wording != Wording::journey) return {};
        String t;
        const auto startsAt = jmax (0, s.starts - 1);
        if (s.starts > 0 && travel[(size_t) startsAt] >= 0.15f)
            t << " " << what << " starts between " << place (startsAt) << " and " << place (s.starts) << ".";
        if (s.turnsBack)
            t << " It is strongest at " << place (s.at) << (std::abs (s.last - s.first) < 0.15 * std::abs (s.change()) ? " and is gone again at 100%." : " and weaker again towards 100%.");
        else if (travel[(size_t) s.done] <= 0.7f && s.done > 0)
            t << " Nearly all of this has happened by " << place (s.done) << "; turning it further changes little.";
        else if (s.half > 0 && travel[(size_t) s.half] <= 0.25f)
            t << " More than half of this happens before " << place (s.half) << ".";
        return t;
    }

    String upTo() const { return wording == Wording::journey ? "by up to " : "by "; }

    //==============================================================================
    void prepareTone()
    {
        toneShift.assign (points.size(), 0.0);
        size_t most = 0;
        double widest = 0;
        for (size_t i = 0; i < points.size(); ++i)
        {
            std::vector<double> d;
            for (int b = 0; b < numBands; ++b) d.push_back ((*points[i])["tone_m_" + two (b)] - (*points[0])["tone_m_" + two (b)]);
            const auto range = *std::max_element (d.begin(), d.end()) - *std::min_element (d.begin(), d.end());
            if (range > widest) { widest = range; most = i; }
            toneChange.push_back (d);
        }
        if (widest < 0.5) return;

        // Some areas must count as "unchanged", so that the rest is EQ; the same ones for the whole travel.
        // Normally: the largest group that moves together. With a strong filter: the highest group at the
        // position where the filter works hardest, because that is the part it lets through.
        const auto profile = [&] (size_t i) { std::vector<double> v; for (int b = 0; b < numBands; ++b) v.push_back ((*points[i])["tone_m_" + two (b)]); return v; };
        const auto rangeOf = [] (const std::vector<double>& v) { return *std::max_element (v.begin(), v.end()) - *std::min_element (v.begin(), v.end()); };
        const auto strongFilter = widest > 20.0;
        const auto d = ! strongFilter ? toneChange[most] : rangeOf (profile (0)) > rangeOf (profile (most)) ? profile (0) : profile (most);
        const auto group = [&] (double value, double near)
        {
            std::vector<size_t> members;
            for (size_t b = 0; b < d.size(); ++b) if (std::abs (d[b] - value) <= near) members.push_back (b);
            return members;
        };
        const auto average = [] (const std::vector<double>& v, const std::vector<size_t>& members)
        {
            double sum = 0;
            for (auto b : members) sum += v[b];
            return sum / (double) jmax ((size_t) 1, members.size());
        };
        std::vector<size_t> best;
        if (strongFilter)
        {
            filteredAtStart = rangeOf (profile (0)) > 20.0;
            const auto highest = *std::max_element (d.begin(), d.end());
            for (auto [near, least] : { std::pair { 0.75, (size_t) 4 }, std::pair { 1.5, (size_t) 3 } })
            {
                for (auto x : d)
                    if (const auto g = group (x, near); x > highest - 10.0 && g.size() >= least && (best.empty() || average (d, g) > average (d, best))) best = g;
                if (! best.empty()) break;
            }
            if (best.empty() || average (d, best) < highest - 0.7) best = group (highest, 0.01); // a narrow band: its strongest area
        }
        else
        {
            const auto near = jmax (0.15, 0.06 * widest);
            best = group (0.0, near);
            for (auto x : d)
                if (const auto g = group (x, near); g.size() > best.size() + 1) best = g;
        }
        if (best.empty()) return;
        reference = best;
        for (size_t i = 0; i < points.size(); ++i)
        {
            toneShift[i] = average (toneChange[i], best);
            for (auto& x : toneChange[i]) x -= toneShift[i];
        }
    }

    // Volume at one level, including what was moved over from the tone
    std::vector<double> gain (const String& level) const
    {
        auto v = series ("gain_" + level);
        for (size_t i = 0; i < v.size(); ++i) v[i] += toneShift[i];
        return v;
    }

    //==============================================================================
    void volumeAndCompression()
    {
        const auto quiet = gain ("q"), medium = gain ("m"), loud = gain ("l");
        const auto squash = shapeOf (series ([] (const Measurement& m) { return compressionOf (m); }));
        const auto volume = shapeOf (medium);
        const auto limit = jmax (0.5, wobbleOf ("comp"), 0.15 * std::abs (volume.change()));

        const auto agree = [&] { const auto i = (size_t) squash.at; const auto d = (quiet[i] - quiet[0]) - (loud[i] - loud[0]); return d * squash.change() > 0 && std::abs (d) > 0.15 * std::abs (squash.change()); };
        if (std::abs (squash.change()) >= limit && agree())
        {
            std::vector<Dynamics> all;
            for (auto* m : points) all.push_back (dynamicsOf (*m));
            std::vector<double> reduction;
            // Where the tone is clipping hard, its level drop is no longer gain reduction, so stop at the last clean position
            const auto clipped = [&] (size_t n) { return (*points[n])["thd1k_l"] > 10.0 || (all[n].hard && all[n].holdsTo < -6.0 && (*points[n])["thd1k_l"] > 5.0); };
            size_t lastClean = 0;
            bool someClipped = false;
            for (size_t n = 0; n < all.size(); ++n)
            {
                const auto hold = clipped (n) && n > 0 && all[lastClean].reduction >= 1.0;
                if (! hold) lastClean = n; else someClipped = true;
                reduction.push_back (all[lastClean].reduction);
            }
            auto path = shapeOf (reduction);
            // "Changes little from here" must hold for the whole curve, not just at -6 dBFS
            const auto reductionAt = [&] (size_t n, int k) { return (*points[n])["curve_00"] - (*points[n])["curve_" + two (k)]; };
            for (int k = 2; k <= 9; ++k)
                if (std::abs (reductionAt ((size_t) path.done, k) - reductionAt (points.size() - 1, k)) > 1.5) path.done = path.half = (int) points.size() - 1;
            const auto more = path.change() > 0;
            auto i = (size_t) path.at;
            while (i > 0 && clipped (i) && reduction[i] <= reduction[i - 1]) --i;
            const auto& there = more ? all[i] : all[0];
            const auto& source = more ? *points[i] : *points[0];
            const auto q = shapeOf (quiet), l = shapeOf (loud);

            const String type = more && there.hard && there.ratio <= 0 ? "Limiting" : "Compression";
            String brief = ! more ? "Less GR: " + fromTo (dB (path.first), dB (path.top))
                                  : type + ": " + (wording == Wording::journey ? "up to " : "") + dB (path.top) + " GR";
            String t;
            if (path.first < 0.5 && wording != Wording::journey)
                t << dB (path.top) << " of gain reduction on a 1 kHz sine at -6 dBFS (" << dB (there.reductionLow) << " at -18 dBFS).";
            else
                t << "Gain reduction " << (more ? "rises" : "falls") << " from " << dB (path.first) << " to " << dB (path.top) << " (1 kHz sine at -6 dBFS).";
            if (someClipped && clipped (points.size() - 1)) t << " Measured up to " << place ((int) i) << "; beyond that, high-level input is no longer held (THD at -6 dBFS reaches " << percent (shapeOf (series ("thd1k_l")).top) << ") and clipping takes over.";
            else if (more && source["thd1k_l"] > 10.0) t << " Part of that is clipping rather than gain reduction, because the THD is high there.";
            t << where (path, "Gain reduction");

            t << (more ? (wording == Wording::journey ? " At " + place ((int) i) + ": " : " Settings: ") : " At the start: ");
            if (! there.known)    t << "threshold below -54 dBFS, ";
            else if (there.hard)  t << "threshold about " << roundToInt (there.threshold) << " dBFS, ";
            else                  t << "1 dB of reduction at about " << roundToInt (there.threshold) << " dBFS, ";
            t << (there.hard ? "ratio " + ratioText (there.ratio) + (there.ratio <= 0 || there.ratio > 20.0 ? " (limiting)" : "") + (there.holdsTo < 0 ? " up to " + String (roundToInt (there.holdsTo)) + " dBFS input" : String()) : "no fixed ratio (steepest part " + ratioText (there.ratio) + ")");
            const auto timed = source["comp_release"] > 0, attackTimed = timed && source["comp_attack"] >= 0; // -1 = couldn't be measured
            if (attackTimed) t << ", attack " << (source["comp_attack"] < 2.0 ? String ("under 2 ms") : "about " + milliseconds (source["comp_attack"]));
            if (timed)       t << ", release about " << milliseconds (source["comp_release"]);
            t << ".";

            if (wording == Wording::journey)
            {
                // A softer curve on the way?
                int soft = -1;
                if (there.hard)
                    for (int n = 0; n < (int) all.size(); ++n)
                        if (all[(size_t) n].soft && all[(size_t) n].known && all[(size_t) n].reduction >= 3.0 && ! clipped ((size_t) n)
                            && (soft < 0 || std::abs (travel[(size_t) n] - 0.5f) < std::abs (travel[(size_t) soft] - 0.5f))) soft = n;
                if (soft >= 0)
                {
                    const auto& s2 = all[(size_t) soft];
                    t << " On the way the curve is softer: at " << place (soft) << ", 1 dB of reduction at about " << roundToInt (s2.threshold) << " dBFS, " << dB (s2.reductionLow) << " at -18 dBFS and " << dB (s2.reduction)
                      << " at -6 dBFS, no fixed ratio (steepest part " << ratioText (s2.ratio) << ").";
                }

                bool drives = false;

                // Does the threshold move? Compare the first and last position that clearly compress with a straight curve
                int from = -1, to = -1;
                for (int n = 0; n < (int) all.size(); ++n)
                    if (all[(size_t) n].known && all[(size_t) n].hard && all[(size_t) n].reduction >= 2.0) { if (from < 0) from = n; to = n; }
                if (from >= 0 && std::abs (all[(size_t) to].threshold - all[(size_t) from].threshold) >= 3.0)
                    {
                    const auto gainMoves = (*points[(size_t) to])["curve_00"] - (*points[(size_t) from])["curve_00"];
                    const auto thresholdMoves = all[(size_t) to].threshold - all[(size_t) from].threshold;
                    drives = std::abs (gainMoves + thresholdMoves) < 1.5;
                    if (drives)
                        t << " It behaves like driving the signal into a fixed threshold: referred to the plugin input, the threshold falls 1 dB per dB of gain.";
                    else if (std::abs (gainMoves) < 1.0 && thresholdMoves < 0)
                        t << " It lowers the threshold.";
                    if (drives) brief = "Drives into the " + String (there.ratio <= 0 ? "limiter" : "compressor") + ": up to " + dB (path.top) + " GR";
                    t << " Input-referred threshold: from about " << roundToInt (all[(size_t) from].threshold) << " dBFS at " << place (from) << " (the first position where it can be read) to " << roundToInt (all[(size_t) to].threshold) << " dBFS at " << place (to) << ".";
                }
            }
            if (someClipped && clipped (points.size() - 1)) brief << ", clips above " << roundToInt (travel[i] * 100.0f) << "%";
            add ("compression", std::abs (path.change()) * 1.5, std::abs (path.change()) < 0.5, t, ! more ? "less gain reduction" : there.hard && there.ratio <= 0 ? "limiting" : "compression", brief);
            figure (amount ("Gain reduction", dB (path.top), path.top, 0, 30));
            if (! there.known) figure ({ "Threshold", "dBFS", "< -54", -60, -60, 0 });
            else               figure ({ there.hard ? "Threshold" : "1 dB of GR at", "dBFS", String (roundToInt (there.threshold)), there.threshold, -60, 0 });
            if (there.hard)    figure ({ "Ratio", "", ratioText (there.ratio), there.ratio <= 0 ? 20.0 : there.ratio, 1, 20 });
            if (attackTimed)   figure (source["comp_attack"] < 2.0 ? NowReading { "Attack", "ms", "< 2", 0, 0, 100 } : amount ("Attack", milliseconds (source["comp_attack"]), source["comp_attack"], 0, 100));
            if (timed)         figure (amount ("Release", milliseconds (source["comp_release"]), source["comp_release"], 0, 1000));

            // The level that comes with it
            // What a make-up gain puts back is enough: the loud parts follow from it and the threshold and ratio
            const auto parts = [&] (bool both)
            {
                if (q.change() > 0.5) { figure (change (both ? "Gain" : "Make-up gain", q.change(), 40)); return; }
                if (q.change() < -0.5) figure (change ("Quiet parts", q.change(), 40));
                if (std::abs (l.change()) >= 0.5) figure (change ("Loud parts", l.change(), 40));
            };
            if (jmax (std::abs (q.change()), std::abs (l.change())) >= 0.5)
            {
                const auto both = q.change() * l.change() > 0 && jmin (std::abs (q.change()), std::abs (l.change())) >= jmax (6.0, 0.4 * jmax (std::abs (q.change()), std::abs (l.change())));
                add ("volume", both ? std::abs (path.change()) * 1.5 + 1.0 : std::abs (path.change()) * 1.4, false,
                     "Output level: " + signedDb (q.change()) + " for low-level input (-42 dBFS RMS noise), " + signedDb (l.change()) + " for high-level input (-12 dBFS RMS)."
                     + (wording == Wording::journey && (*points[0])["gain_m"] < -50.0 ? " At 0% the output is nearly silent (" + String (roundToInt ((*points[0])["gain_m"])) + " dB)." : ""),
                     q.change() > 0.5 ? (both ? "gain" : "make-up gain") : "",
                     ! both && q.change() >= 1.0 ? "quiet parts " + signedDb (q.change()) + ", loud parts " + signedDb (l.change()) : String());
                parts (both);
            }
        }
        else
        {
            // Plain volume. Say so separately when loud sounds move differently because they are being flattened
            // One side going up while the other goes down is a balance change, not a volume change
            const auto size = std::abs (volume.change());
            const auto sideways = std::abs (shapeOf (series ("balance_m")).change());
            const auto echoes = std::any_of (points.begin(), points.end(), [] (auto* m) { return (*m)["echo_m"] > -40.0 || (*m)["reverb_m"] > -40.0; });
            const auto voice = shapeOf (series ("voice_gain_m"));
            std::vector<double> gap;
            for (size_t n = 0; n < quiet.size(); ++n) gap.push_back ((loud[n] - loud[0]) - (quiet[n] - quiet[0]));
            const auto flat = shapeOf (gap);
            const auto each = [&] (const std::vector<double>& v, int at) { const auto c = v[(size_t) at] - v[0]; return std::abs (c) < 0.3 ? String ("unchanged") : signedDb (c); };
            double toneSize = 0;
            for (auto x : toneChange[(size_t) volume.at]) toneSize = jmax (toneSize, std::abs (x));
            const auto voiceThere = series ("voice_gain_m")[(size_t) (size >= 0.5 ? volume.at : voice.at)] - voice.first;
            const auto parts = [&] (int at)
            {
                const auto one = [&] (const char* label, const std::vector<double>& v) { if (const auto c = v[(size_t) at] - v[0]; std::abs (c) >= 0.5) figure (change (label, c, 40)); };
                one ("Quiet parts", quiet);
                one ("Loud parts", loud);
            };

            if (pitchMoves || filteredAtStart)
            {
                unsure.level = std::abs (voice.change()) < 0.5;
                if (! unsure.level)
                {
                    add ("volume", std::abs (voice.change()) * 0.5, false, "Level of the voice recording: " + signedDb (voice.change()) + "." + where (voice), "", "Level " + signedDb (voice.change()) + " (voice test)");
                    figure (change ("Level (voice test)", voice.change(), 40));
                }
            }
            else if (echoes && size < 1.2)
            {
                // The volume test compares moment by moment and misses the repeats, but the voice test hears them
                if (std::abs (voice.change()) >= 0.3)
                {
                    add ("volume", std::abs (voice.change()) * 0.5, std::abs (voice.change()) < 0.5, "Total level including the " + String (std::any_of (points.begin(), points.end(), [] (auto* m) { return (*m)["reverb_m"] > (*m)["echo_m"]; }) ? "reverb" : "repeats") + ": " + signedDb (voice.change()) + " (voice recording)." + where (voice), "");
                    figure (change ("Total level", voice.change(), 40));
                }
            }
            else if (size < 0.5 && std::abs (flat.change()) >= 1.0)
            {
                add ("volume", std::abs (flat.change()) * 0.7, false, "High-level input (-12 dBFS RMS): " + each (loud, flat.at) + ", low-level input (-42 dBFS): " + each (quiet, flat.at) + (gateOf (*points[(size_t) flat.at]) >= 1.0 ? ". That is the gating." : ". That is saturation, not timed gain reduction.") + where (flat), "gain");
                parts (flat.at);
            }
            else if (toneSize >= 6.0 && std::abs (voiceThere) >= 1.0 && (size < 0.5 || voiceThere * volume.change() < 0 || std::abs (std::abs (voiceThere) - size) > 1.5))
            {
                // With a strong tone change, "louder" depends on which part you listen to
                String t;
                if (size >= 0.5)
                {
                    t << "Level of the part the EQ leaves alone: " << signedDb (volume.change());
                    if (std::abs (gap[(size_t) volume.at]) >= 1.0) t << " (low-level input " << each (quiet, volume.at) << ", high-level input " << each (loud, volume.at) << ")";
                    t << ". ";
                }
                t << "Level of the voice recording: " << signedDb (voiceThere) << ".";
                add ("volume", jmax (0.6, 0.5 * std::abs (voiceThere)), false, t, "");
                levelFollowsTone = size < 0.5;
                if (! levelFollowsTone) figure (change ("Level outside the EQ", volume.change(), 40));
            }
            else if (size >= jmax (0.05, wobbleOf ("gain_m")))
            {
                const auto besideBalance = size <= 0.4 * sideways; // mostly one side being turned down
                String t = "Gain: ";
                t << signedDb (volume.change()) << ".";
                if (! volume.turnsBack || wording != Wording::journey)
                    t << where (volume);
                else
                {
                    const auto end = volume.last - volume.first;
                    t << " That is at " << place (volume.at) << "; at 100% it is " << (std::abs (end) < 0.3 ? String ("back at its starting level") : signedDb (end) + " compared with 0%") << ".";
                }
                if (size >= 0.5 && std::abs (gap[(size_t) volume.at]) >= 1.0)
                    t << " Low-level input (-42 dBFS RMS): " << each (quiet, volume.at) << ", high-level input (-12 dBFS RMS): " << each (loud, volume.at) << ".";
                double blur = 0;
                for (auto* m : points)
                    if ((*m)["trem_m"] > 0.5 || (*m)["pan_m"] > 0.5) blur = jmax (blur, 0.25 * jmax ((*m)["trem_m"], (*m)["pan_m"]));
                if (size < blur) t << " This may only be the modulation disturbing the measurement.";
                add ("volume", size, size < jmax (0.5, blur) || (besideBalance && size < 1.0), t, besideBalance ? "" : "gain", besideBalance ? String() : signedDb (volume.change()) + " gain");
                if (std::abs (gap[(size_t) volume.at]) >= 1.0) parts (volume.at);
                else                                          figure (change ("Gain", volume.change(), 40));
            }
            else
                unsure.level = size >= 0.5; // no more than the level moves by itself

            // Squashing that the rules above didn't accept as gain reduction, though something is there
            const auto& m = *points.back();
            const auto repeats = [&] (double from) { return m["echo_m"] > from || m["reverb_m"] > from; };
            const auto hidden = m["comp"] >= 0.5 && compressionOf (m) <= 0.0 && m["comp_noise"] >= 0.15 * m["comp"]
                && (repeats (-50.0) || m["trem_m"] > 1.0 || (m["comp"] < 1.0 && m["trem_m"] > 0.3) || (pitchMoves && m["comp_noise"] < 1.0));
            unsure.reduction = hidden || std::abs (squash.change()) >= 0.5;
        }

        const auto gate = shapeOf (series ([] (const Measurement& m) { return gateOf (m); }));
        if (std::abs (gate.change()) >= 1.0)
        {
            const auto g = gatingOf (*points.back());
            String opens;
            if (wording == Wording::comparedWithDry && g.known)
                opens = g.ratio > 0 ? " Threshold about " + String (roundToInt (g.high)) + " dBFS, ratio 1:" + number (g.ratio) + "."
                                    : " Threshold between " + String (roundToInt (g.low)) + " and " + String (roundToInt (g.high)) + " dBFS.";
            add ("gate", std::abs (gate.change()), false,
                 String (gate.change() > 0 ? "Downward expansion (gating): " : "Less downward expansion (gating): ") + "the gain at -54 dBFS moves " + upTo() + dB (gate.change())
                 + String (gate.change() > 0 ? " below" : " towards") + " the gain at -24 dBFS." + opens + where (gate), "expander/gate", String (gate.change() > 0 ? "Gate/expander: up to " : "Less gating: ") + dB (gate.change()));
            if (g.known)     figure ({ "Gate threshold", "dBFS", g.ratio > 0 ? String (roundToInt (g.high)) : String (roundToInt (g.low)) + " to " + String (roundToInt (g.high)), g.high, -60, 0 });
            if (g.ratio > 0) figure ({ "Gate ratio", "", "1:" + number (g.ratio), jmin (20.0, g.ratio), 1, 20 });
            figure (change ("Gain at -54 vs -24 dBFS", -gate.change(), 60));
        }
    }

    //==============================================================================
    struct Area { int from, to, peak; double amount; };

    // Flat out to the end of the range, like a shelf?
    static bool isShelf (const Area& a, const std::vector<double>& d)
    {
        const auto end = atBottom (a) ? (size_t) 0 : d.size() - 1, inner = atBottom (a) ? (size_t) 3 : d.size() - 4;
        return std::abs (d[end]) > 0.8 * std::abs (a.amount) && std::abs (d[inner]) > 0.75 * std::abs (a.amount);
    }

    // Falls away towards one end of the range, past -3 dB
    static bool isCut (const Area& a, const std::vector<double>& d)
    {
        if (a.amount > -3.5 || atBottom (a) == atTop (a)) return false;
        return isStrong (a) || (! isShelf (a, d) && std::abs (atTop (a) ? d.back() : d.front()) > 0.9 * std::abs (a.amount));
    }

    // Where the change passes a given size, read between the measured areas
    static double crossing (const Area& a, const std::vector<double>& d, double size)
    {
        const int step = atTop (a) ? -1 : 1;         // from the end of the range inwards
        int b = a.peak;
        while (isPositiveAndBelow (b + step, numBands) && std::abs (d[(size_t) (b + step)]) >= size && (d[(size_t) (b + step)] > 0) == (a.amount > 0)) b += step;
        if (! isPositiveAndBelow (b + step, numBands)) return bandFrequency (b);
        const auto outer = std::abs (d[(size_t) b]), inner = (d[(size_t) (b + step)] > 0) == (a.amount > 0) ? std::abs (d[(size_t) (b + step)]) : 0.0;
        return bandFrequency (b) * std::pow (2.0, step / 3.0 * (outer - size) / jmax (0.01, outer - inner));
    }

    // Steepness of a cut in dB per octave, 0 = can't be read
    static int slopeOf (const Area& a, const std::vector<double>& d)
    {
        const int step = atTop (a) ? 1 : -1;
        int b = atTop (a) ? 0 : numBands - 1;
        while (isPositiveAndBelow (b, numBands) && d[(size_t) b] > -12.0) b += step;
        int e = b;
        while (std::abs (e - b) < 6 && e + step >= 2 && e + step <= numBands - 4 && d[(size_t) (e + step)] > -65.0) e += step;
        if (std::abs (e - b) < 3) return 0;
        const auto slope = (d[(size_t) b] - d[(size_t) e]) * 3.0 / std::abs (e - b);
        const auto usual = 6.0 * std::round (slope / 6.0); // filters come in steps of 6 dB/octave
        return roundToInt (std::abs (slope - usual) < 1.5 ? usual : slope);
    }
    std::vector<Area> areasOf (const std::vector<double>& d, double least, bool ofFilter = false) const
    {
        std::vector<Area> all;
        for (int b = 0; b < numBands;)
        {
            if (std::abs (d[(size_t) b]) < least) { ++b; continue; }
            Area a { b, b, b, d[(size_t) b] };
            const auto up = d[(size_t) b] > 0;
            while (b < numBands && std::abs (d[(size_t) b]) >= least && (d[(size_t) b] > 0) == up)
            {
                if (std::abs (d[(size_t) b]) > std::abs (a.amount)) { a.amount = d[(size_t) b]; a.peak = b; }
                a.to = b++;
            }
            if (a.to == a.from && std::abs (a.amount) < 1.5) continue; // one lonely area is more likely a measuring error
            // Edges: where half of the change is reached, but at most 3 dB for a strong filter
            const auto edge = isStrong (a) || ofFilter ? 3.0 : std::abs (a.amount) * 0.5;
            const auto counts = [&] (int i) { return isPositiveAndBelow (i, numBands) && std::abs (d[(size_t) i]) >= edge && (d[(size_t) i] > 0) == up; };
            while (counts (a.from - 1)) --a.from;
            while (counts (a.to + 1)) ++a.to;
            while (a.from < a.peak && ! counts (a.from)) ++a.from;
            while (a.to > a.peak && ! counts (a.to)) --a.to;
            b = jmax (b, a.to + 1);
            all.push_back (a);
        }
        std::sort (all.begin(), all.end(), [] (auto& a, auto& b) { return std::abs (a.amount) > std::abs (b.amount); });
        if (all.size() > 3) all.resize (3);
        return all;
    }

    static bool isStrong (const Area& a)   { return std::abs (a.amount) >= 12.0; }
    static bool atBottom (const Area& a)   { return a.from <= 1; }
    static bool atTop (const Area& a)      { return a.to >= numBands - 2; }
    static double lowEdge (const Area& a)  { return bandFrequency (a.from) * std::pow (2.0, -1.0 / 6.0); }
    static double highEdge (const Area& a) { return bandFrequency (a.to) * std::pow (2.0, 1.0 / 6.0); }

    String describeArea (const Area& a, const std::vector<double>& d) const
    {
        if (atBottom (a) == atTop (a))
            return signedDb (a.amount) + " around " + frequency (bandFrequency (a.peak));
        const auto high = atTop (a);
        if (! isCut (a, d))
            return signedDb (a.amount) + (isShelf (a, d) ? (high ? " high shelf above" : " low shelf below") : (high ? " above" : " below")) + " about "
                 + frequency (crossing (a, d, std::abs (a.amount) * 0.5)) + " (half-gain point)";

        const auto slope = slopeOf (a, d);
        return String (high ? "high-cut" : "low-cut") + " at about " + frequency (crossing (a, d, 3.0)) + " (-3 dB"
             + (slope > 0 ? ", about " + String (slope) + " dB/octave" : String()) + "), reaching " + signedDb (a.amount) + " at " + frequency (bandFrequency (a.peak));
    }

    // The same as figures
    void figuresOf (const Area& a, const std::vector<double>& d)
    {
        const auto high = atTop (a);
        if (atBottom (a) == high)
            figure (change ("EQ at " + frequency (bandFrequency (a.peak)), a.amount, 20));
        else if (! isCut (a, d))
            figure (change ((isShelf (a, d) ? String (high ? "High shelf above " : "Low shelf below ") : String (high ? "EQ above " : "EQ below ")) + frequency (crossing (a, d, std::abs (a.amount) * 0.5)), a.amount, 20));
        else
        {
            figure (pitch (high ? "High-cut at" : "Low-cut at", crossing (a, d, 3.0)));
            if (const auto slope = slopeOf (a, d); slope > 0) figure (amount (high ? "High-cut slope" : "Low-cut slope", String (slope) + " dB/octave", slope, 0, 48));
        }
    }

    // Which part of the sound gets through at one position
    String passes (size_t i) const
    {
        std::vector<double> v;
        for (int b = 0; b < numBands; ++b) v.push_back ((*points[i])["tone_m_" + two (b)]);
        const auto top = (int) std::distance (v.begin(), std::max_element (v.begin(), v.end()));
        if (v[(size_t) top] - *std::min_element (v.begin(), v.end()) < 10.0) return "full range";
        // Walk outwards to the -3 dB points
        const auto edge = [&] (int step)
        {
            int b = top;
            while (isPositiveAndBelow (b + step, numBands) && v[(size_t) (b + step)] > v[(size_t) top] - 3.0) b += step;
            if (! isPositiveAndBelow (b + step, numBands)) return 0.0;
            const auto in = v[(size_t) top] - v[(size_t) b], out = v[(size_t) top] - v[(size_t) (b + step)];
            return bandFrequency (b) * std::pow (2.0, step / 3.0 * (3.0 - in) / jmax (0.01, out - in));
        };
        const auto low = edge (-1), high = edge (1);
        if (low <= 0)  return "below about " + frequency (high);
        if (high <= 0) return "above about " + frequency (low);
        return "about " + frequency (low) + " to " + frequency (high);
    }

    // A moving pitch blurs the finer test, but not the voice recording's octaves. Only a large change counts there
    bool toneFromVoice()
    {
        size_t at = 0;
        int band = 0;
        double most = 0;
        const auto changeOf = [&] (size_t i, int b) { const auto n = "voice_tone_m_" + String (b); return (*points[i])[n] - (*points[0])[n]; };
        for (size_t i = 0; i < points.size(); ++i)
            for (int b = 0; b < numVoiceBands; ++b)
                if (std::abs (changeOf (i, b)) > std::abs (most)) { most = changeOf (i, b); at = i; band = b; }
        if (std::abs (most) < 6.0) return false;
        const auto around = frequency (125.0 * std::pow (2.0, band));
        // Removing one end of the range and leaving the other alone is a filter
        const auto high = most < 0 && band == numVoiceBands - 1 && changeOf (at, band - 1) < 0 && changeOf (at, 0) > -3.0;
        const auto low = most < 0 && band == 0 && changeOf (at, 1) < 0 && changeOf (at, numVoiceBands - 1) > -3.0;
        add ("voice tone", jmin (30.0, std::abs (most) * 0.9), false, "EQ: " + signedDb (most) + " around " + around + ", from the voice recording in whole octaves, because the pitch modulation blurs the finer test."
             + (wording == Wording::journey ? " That is at " + place ((int) at) + "." : String()), high ? "low-pass filter" : low ? "high-pass filter" : most > 0 ? "EQ boost" : "EQ cut",
             (high ? "Low-pass: " : low ? "High-pass: " : "EQ: ") + signedDb (most) + " around " + around + " (voice test)");
        figure (change ("EQ at " + around + " (voice test)", most, 20));
        return true;
    }

    void tone()
    {
        if (pitchMoves)
        {
            add ("unsure", 0.1, true, "Pitch modulation is active, so small EQ and level changes can't be measured reliably here.", "");
            unsure.response = ! toneFromVoice();
            return;
        }
        if (filteredAtStart)
        {
            const auto a = passes (0), b = passes (points.size() - 1);
            double size = 0;
            for (auto& i : toneChange) for (auto x : i) size = jmax (size, std::abs (x));
            add ("tone", jmin (30.0, size), false, a == b ? "Filter with a passband " + a + "; the attenuation outside it changes by up to " + dB (size) + "."
                                                          : "Filter: the passband (-3 dB) is " + a + " at " + place (0) + " and " + b + " at " + place ((int) points.size() - 1) + ".", a.contains (" to ") && b.contains (" to ") ? "band-pass filter" : "filter",
                 (a.contains (" to ") && b.contains (" to ") ? "Band-pass: from " : "Filter: from ") + a.replace ("about ", "").replace (" to ", "-") + " to " + b.replace ("about ", "").replace (" to ", "-"));
            return;
        }
        // Echoes and squashing blur this test a little, so ask for more before believing it
        double doubt = 0.08;
        for (auto* p : points)
        {
            if ((*p)["echo_m"] > -40.0)   doubt = jmax (doubt, 2.0);
            if ((*p)["reverb_m"] > -40.0) doubt = jmax (doubt, 2.0);
            if (jmax ((*p)["trem_m"], (*p)["pan_m"]) > 1.0) doubt = jmax (doubt, 1.3);
            if (compressionOf (*p) > 0.5 || (*p)["thd1k_m"] > 1.0)  doubt = jmax (doubt, 0.25);
            if ((*p)["sweep_m"] > 1.0)                              doubt = jmax (doubt, 2.0);
        }
        // Repeats and reverb ripple most in the narrow areas below 80 Hz, so those follow the first one that can be trusted
        bool rippled = false;
        if (doubt >= 2.0 && std::any_of (points.begin(), points.end(), [] (auto* p) { return (*p)["echo_m"] > -40.0 || (*p)["reverb_m"] > -40.0; }))
            for (auto& bands : toneChange)
                for (size_t b = 0; b < 3; ++b)
                {
                    rippled = rippled || std::abs (bands[b] - bands[3]) >= 0.5;
                    bands[b] = bands[3];
                }
        size_t strongest = 0;
        double size = 0;
        std::vector<double> along;
        for (size_t i = 0; i < points.size(); ++i)
        {
            double top = 0;
            for (int b = 1; b < numBands - 1; ++b)
                top = jmax (top, jmin (std::abs (toneChange[i][(size_t) b]), jmax (std::abs (toneChange[i][(size_t) b - 1]), std::abs (toneChange[i][(size_t) b + 1])) * 2.0));
            along.push_back (top);
            if (top > size) { size = top; strongest = i; }
        }
        for (int b = 0; b < numBands; ++b) doubt = jmax (doubt, wobbleOf ("tone_m_" + two (b)));
        unsure.response = size >= 0.5 || rippled;            // until there's a sentence about it
        if (size < doubt) return;

        auto s = shapeOf (along);
        if (s.at > (int) strongest) strongest = (size_t) s.at;
        auto areas = areasOf (toneChange[strongest], jmax (doubt, 0.3 * size));
        if (areas.empty()) return;
        unsure.response = false;


        // A filter is described against the input, not against 0%, where it may already cut a little
        const auto againstInput = [&] (size_t i)
        {
            std::vector<double> v;
            double sum = 0;
            for (auto b : reference) sum += (*points[i])["tone_m_" + two ((int) b)];
            for (int b = 0; b < numBands; ++b) v.push_back ((*points[i])["tone_m_" + two (b)] - sum / (double) jmax ((size_t) 1, reference.size()));
            return v;
        };
        auto shape = toneChange[strongest];
        const auto filter = wording == Wording::journey && ! reference.empty() && isCut (areas.front(), shape);
        if (filter)
        {
            shape = againstInput (strongest);
            areas = areasOf (shape, jmax (doubt, 0.3 * size));
            if (areas.empty()) return;
        }

        StringArray parts;
        double top = 0;
        bool boost = false, cut = false;
        for (auto& a : areas)
        {
            parts.add (describeArea (a, shape));
            top = jmax (top, std::abs (a.amount));
            (a.amount > 0 ? boost : cut) = true;
        }
        const auto tiny = top < 0.5;
        String t = "EQ: ";
        t << joined (parts, ", ") << ".";
        bool edgeMoves = false;
        String brief, cutoffs;
        for (auto& x : areas)
            if (! isCut (x, shape) || areas.size() == 1)
            {
                if (isCut (x, shape)) brief = String (atTop (x) ? "Low-pass at " : "High-pass at ") + frequency (crossing (x, shape, 3.0));
                else if (brief.isEmpty()) brief = "EQ: " + describeArea (x, shape).replace (" (half-gain point)", "").replace ("about ", "");
            }
        if (areas.size() >= 2 && isCut (areas[0], shape) && isCut (areas[1], shape) && atTop (areas[0]) != atTop (areas[1]))
            brief = "Band-pass " + frequency (crossing (atTop (areas[0]) ? areas[1] : areas[0], shape, 3.0)) + " to " + frequency (crossing (atTop (areas[0]) ? areas[0] : areas[1], shape, 3.0));
        else if (brief.isEmpty())
            brief = "EQ: " + describeArea (areas.front(), shape).replace ("about ", "");
        if (const auto& main = areas.front(); wording == Wording::journey && isStrong (main) && main.amount < 0 && atBottom (main) != atTop (main))
            for (size_t i = 0; i < strongest; ++i)
            {
                // Where was the edge when the filter first became clear?
                const auto now = filter ? againstInput (i) : toneChange[i];
                const auto early = areasOf (now, 2.0, true);
                if (early.empty() || early.front().amount > -6.0 || atTop (early.front()) != atTop (main)) continue;
                const auto a = crossing (early.front(), now, 3.0), b = crossing (main, shape, 3.0);
                if (jmax (a, b) > 1.4 * jmin (a, b))
                {
                    edgeMoves = true;
                    brief = String (atTop (main) ? "Low-pass: cutoff " : "High-pass: cutoff ") + fromTo (frequency (a), frequency (b));
                    t << " The cutoff moves from about " << frequency (a) << " at " << place ((int) i) << " to " << frequency (b) << " at " << place ((int) strongest) << ".";
                }
                break;
            }
        if (! edgeMoves) t << where (s);

        // "+9 dB" can also mean "9 dB less of a cut": give the absolute values too
        if (const auto& x = areas.front(); wording == Wording::journey && ! tiny && ! filter && ! reference.empty())
        {
            const auto absolute = [&] (size_t i)
            {
                double sum = 0;
                for (auto b : reference) sum += (*points[i])["tone_m_" + two ((int) b)];
                return (*points[i])["tone_m_" + two (x.peak)] - sum / (double) reference.size();
            };
            if (std::abs (absolute (0)) >= 0.5 && atBottom (x) != atTop (x))
                brief = String (isShelf (x, shape) ? (atTop (x) ? "High shelf above " : "Low shelf below ") : (atTop (x) ? "EQ above " : "EQ below ")) + frequency (crossing (x, shape, std::abs (x.amount) * 0.5))
                      + ": " + fromTo (signedDb (absolute (0)), signedDb (absolute (points.size() - 1)));
            if (std::abs (absolute (0)) >= 0.5)
                t << " Compared with the input that is " << signedDb (absolute (0)) << " at " << place (0) << " and " << signedDb (absolute (points.size() - 1)) << " at " << place ((int) points.size() - 1) << ".";
        }

        // Is it the same for loud and quiet sounds?
        const auto& a = areas.front();
        const auto at = [&] (const char* level) { const auto n = String ("tone_") + level + "_" + two (a.peak); return (*points[strongest])[n] - (*points[0])[n]; };
        if (! tiny && std::abs (at ("l") - at ("q")) >= jmax (1.5, 0.4 * top) && toneShift[strongest] == 0.0)
            t << " It is level-dependent: " << signedDb (at ("q")) << " at low level and " << signedDb (at ("l")) << " at high level.";

        bool lowCut = false, highCut = false;
        for (auto& x : areas) if (isCut (x, shape)) (atTop (x) ? highCut : lowCut) = true;
        const String effect = lowCut && highCut ? "band-pass filter" : highCut ? "low-pass filter" : lowCut ? "high-pass filter" : areas.size() == 1 && atBottom (areas[0]) != atTop (areas[0]) && isShelf (areas[0], shape) ? String (atTop (areas[0]) ? "high shelf" : "low shelf") : String (top < 3.0 ? "small EQ " : "EQ ") + (boost && cut ? "change" : boost ? "boost" : "cut");
        add ("tone", top * 0.9, tiny, t, effect, brief);
        for (auto& x : areas) if (std::abs (x.amount) >= 0.5) figuresOf (x, shape);
    }

    //==============================================================================
    void distortion()
    {
        const auto along = [&] (const char* tone, const char* level) { return shapeOf (series (String (tone) + level), 1.0); };
        const auto lowL = along ("thd100_", "l"), lowM = along ("thd100_", "m"), midL = along ("thd1k_", "l"), midM = along ("thd1k_", "m");
        const auto size2 = [] (const Shape& a, const Shape& b) { return jmax (std::abs (a.change()), std::abs (b.change())); };
        const auto useLow = size2 (lowL, lowM) > size2 (midL, midM);
        const auto &loud = useLow ? lowL : midL, &medium = useLow ? lowM : midM;
        const auto& main = std::abs (loud.change()) >= std::abs (medium.change()) ? loud : medium;
        const auto size = std::abs (main.change());
        if (size >= jmax (0.05, wobbleOf ("thd1k_l"), wobbleOf ("thd1k_m"), jmax (wobbleOf ("thd100_l"), wobbleOf ("thd100_m"))))
        {
            const auto changedCount = [&] { int n = 0; for (auto* x : { &lowL, &lowM, &midL, &midM }) if (std::abs (x->change()) >= 0.5) ++n; return n; }; // of the four tests
            const auto tiny = jmax (main.first, main.top) < 1.0 || size < 0.5;
            const auto amount = [] (double v) { return percent (v); };
            const auto& from = *points[0];
            const auto& m = *points[(size_t) main.at];
            const auto pair = [&] (const Measurement& x, const char* tone) { return number (x[String (tone) + "m"]) + " / " + percent (x[String (tone) + "l"]); };
            const auto highest = [] (const Measurement& x) { return jmax (x["thd100_m"], x["thd100_l"], x["thd1k_m"], x["thd1k_l"]); };
            const auto rises = main.change() > 0;
            String t = "THD ";
            t << (rises ? "rises to " : "falls: ") << (rises ? percent (highest (m)) + ": " : String());
            if (highest (from) < 0.05) t << "100 Hz " << pair (m, "thd100_") << ", 1 kHz " << pair (m, "thd1k_");
            else t << "100 Hz from " << pair (from, "thd100_") << " to " << pair (m, "thd100_") << ", 1 kHz from " << pair (from, "thd1k_") << " to " << pair (m, "thd1k_");
            t << " (at -20 / -6 dBFS).";
            auto all = shapeOf (series ([&] (const Measurement& x) { return highest (x); }), 1.0);
            for (auto* x : { &lowL, &lowM, &midL, &midM }) if (x->change() >= 1.0)
            {
                all.starts = jmin (all.starts, x->starts); // whichever rises first
                all.done = jmax (all.done, x->done);       // and whichever settles last
                all.half = jmax (all.half, x->half);
            }
            const auto onlyOne = changedCount() == 1 && ! tiny && main.change() < 0;
            if (onlyOne)
                t = "THD falls from " + percent (main.first) + " to " + percent (main.top) + " for " + (useLow ? "100 Hz" : "1 kHz") + " at " + (&main == &loud ? "-6" : "-20") + " dBFS; the other readings barely change.";
            // Low for a long way, then steep?
            const auto v = series (String (useLow ? "thd100_" : "thd1k_") + (&main == &loud ? "l" : "m"));
            const auto& path = main;
            size_t quarter = 0;
            while (quarter + 1 < v.size() && std::abs (v[quarter] - path.first) < 0.25 * std::abs (path.change())) ++quarter;
            String steep;
            if (wording == Wording::journey && ! tiny && ! path.turnsBack && quarter > 0 && travel[quarter] - travel[(size_t) path.starts] >= 0.6f * (travel.back() - travel[(size_t) path.starts]))
                {
                size_t low = quarter;
                while (low > 0 && std::abs (v[low] - path.first) > 0.1 * std::abs (path.change())) --low;
                steep << " It stays low at first (about " << amount (v[low]) << " at " << place ((int) low) << ") and then rises quickly.";
            }
            add ("distortion", jmin (30.0, size / 1.2) * (onlyOne ? 0.3 : 1.0), tiny, t + where (rises ? all : main) + steep, onlyOne ? "" : main.change() > 0 ? "distortion" : "less distortion",
                 onlyOne ? String() : rises ? "THD " + String (wording == Wording::journey ? "up to " : "") + percent (highest (m)) + above (all) : "less THD: " + fromTo (percent (main.first), percent (main.top)));

            // At both levels, because that tells a gentle drive from a hard one. The higher one first
            const auto atLevel = [&] (const char* level) { return jmax (m[String ("thd100_") + level], m[String ("thd1k_") + level]); };
            const auto thd = [&] (const char* label, double v) { if (v >= 1.0) figure ({ label, "%", number (v), v, 0, 60 }); };
            const auto loudFirst = atLevel ("l") >= atLevel ("m");
            if (! loudFirst) thd ("THD at -20 dBFS", atLevel ("m"));
            thd ("THD at -6 dBFS", atLevel ("l"));
            if (loudFirst) thd ("THD at -20 dBFS", atLevel ("m"));
            unsure.thd = tiny && pitchMoves;
        }
        else
            unsure.thd = size >= 1.0 || pitchMoves; // a moving tone smears its own harmonics
        const auto rough = shapeOf (series ([] (const Measurement& m)
        {
            if (m["trem_m"] > 0.5 || m["wobble_m"] > 3.0 || m["sweep_m"] > 1.0 || m["pan_m"] > 0.5) return 0.0; // movement also makes extra tones
            const auto v = jmax (m["rough_m"], m["rough_l"]);
            if (v < 3.0 && m["echo_m"] > -40.0 && m["echo_count_m"] > 1.0) return 0.0; // repeats of the tone's start that are still dying away
            return compressionOf (m) > 1.0 && v < 0.5 ? 0.0 : v;
        }));
        if (std::abs (rough.change()) >= jmax (0.15, wobbleOf ("rough_l"), wobbleOf ("rough_m")))
        {
            add ("rough", jmin (20.0, std::abs (rough.change())), std::abs (rough.change()) < 0.5,
                 String (rough.change() > 0 ? "Adds inharmonic components (aliasing, bit reduction or intermodulation): " : "Fewer inharmonic components: down to ")
                 + (rough.change() > 0 && wording == Wording::journey ? "up to " : "") + percent (rough.top) + " of the fundamental." + where (rough), "inharmonic distortion", String (rough.change() > 0 ? "Digital-style distortion up to " : "Less digital-style distortion: ") + percent (rough.top));
            figure ({ "Inharmonic distortion", "%", number (rough.top), rough.top, 0, 60 });
        }
    }

    //==============================================================================
    void stereo()
    {
        if (pitchMoves) return;
        const auto panning = std::any_of (points.begin(), points.end(), [] (auto* p) { return (*p)["pan_m"] > 0.5; });
        const auto blurred = std::any_of (points.begin(), points.end(), [] (auto* p) { return compressionOf (*p) > 1.0 || (*p)["echo_m"] > -40.0 || (*p)["reverb_m"] > -40.0; });
        const auto width = shapeOf (series ([] (const Measurement& m) { return jmax (-60.0, m["width_m"]); }));
        if (std::abs (width.change()) >= jmax (blurred ? 0.4 : 0.1, wobbleOf ("width_m")))
        {
            String t;
            if (width.top < -40.0)
                t << "Sums to mono: no side signal is left.";
            else if (width.first < -40.0)
                t << "Goes from mono (no side signal) to stereo.";
            else
                t << "Stereo width: side level " << signedDb (width.change()) << " relative to mid.";
            if (wording == Wording::journey && width.first > -40.0 && width.top > -40.0 && std::abs (width.first) >= 0.5)
                t << " Compared with the input: " << signedDb (width.first) << " at 0%, " << signedDb (width.last) << " at 100%.";
            add ("width", jmin (20.0, std::abs (width.change()) * 1.1), std::abs (width.change()) < 0.5, t + where (width), width.change() > 0 ? "stereo widening" : "stereo narrowing",
                 width.top < -40.0 ? String ("Makes the sound mono") : "Stereo width " + (wording == Wording::journey && width.first > -40.0 ? fromTo (signedDb (width.first), signedDb (width.last)) : signedDb (width.change())));
            if (width.top < -40.0) figure ({ "Stereo width", "", "mono", -20, -20, 20, true });
            else                   figure (change ("Stereo width", width.change(), 20));
        }

        const auto balance = shapeOf (series ("balance_m"));
        if (! panning && std::abs (balance.change()) >= jmax (blurred ? 0.4 : 0.1, wobbleOf ("balance_m")))
        {
            const auto v = series ("balance_m");
            const auto low = *std::min_element (v.begin(), v.end()), high = *std::max_element (v.begin(), v.end());
            String t;
            if (wording == Wording::journey && low < -0.5 && high > 0.5)
                t << "Pan/balance from " << (v.front() > 0 ? "left" : "right") << " (" << dB (v.front()) << " louder at 0%) to " << (v.back() > 0 ? "left" : "right") << " (" << dB (v.back()) << " louder at 100%).";
            else
                t << "Balance shifts to the " << (balance.change() > 0 ? "left " : "right ") << upTo() << dB (balance.change()) << "." << where (balance);
            add ("balance", jmin (20.0, std::abs (balance.change()) * 1.1), std::abs (balance.change()) < 0.5, t, "pan/balance", low < -0.5 && high > 0.5 ? String ("Pans ") + (v.front() > 0 ? "left to right" : "right to left") : "Pans to the " + String (balance.change() > 0 ? "left" : "right") + ", up to " + dB (balance.change()));
            figure (amount (balance.change() > 0 ? "Left louder by" : "Right louder by", dB (balance.change()), std::abs (balance.change()), 0, 20));
        }

        const auto leakValues = series ([] (const Measurement& m)
        {
            // Hiss that is different left and right would count as spreading, so leave it out
            return m["hiss_silence"] > -70.0 || m["pan_m"] > 0.5 ? -60.0 : jmax (-60.0, m["leak_m"]);
        });
        const auto leak = shapeOf (leakValues);
        const auto echoes = std::any_of (points.begin(), points.end(), [] (auto* p) { return (*p)["echo_m"] > -40.0 || (*p)["reverb_m"] > -40.0; });
        if (std::abs (leak.change()) >= 3.0 && jmax (leak.first, leak.top) > -30.0)
            add ("spread", jlimit (0.5, 15.0, (jmax (leak.first, leak.top) + 30.0) / 2.0), false,
                 (leak.change() > 0 ? String ("Decorrelates a mono input: left and right become different") : String ("Decorrelates a mono input less"))
                 + (echoes ? " (here through the repeats or reverb)." : ".") + where (strengthOf (leakValues, -30.0)), "stereo decorrelation", echoes || leak.change() < 0 ? String() : String ("Widens mono sounds"));

        const auto side = shapeOf (series ("side_delay_ms"));
        if (std::abs (side.change()) >= 0.1 && ! echoes)
        {
            add ("side delay", jmin (15.0, std::abs (side.change()) * 2.0), false,
                 "Inter-channel delay (Haas): the " + String (side.top > 0 ? "right" : "left") + " channel is late by " + (wording == Wording::journey ? "up to " : "") + milliseconds (std::abs (side.top)) + ".", "Haas delay", "One side delayed by up to " + milliseconds (std::abs (side.top)));
            figure (amount (side.top > 0 ? "Right side later by" : "Left side later by", milliseconds (std::abs (side.top)), std::abs (side.top), 0, 40));
        }

        const auto flipped = series ("flipped");
        for (size_t i = 1; i < flipped.size(); ++i)
            if (! approximatelyEqual (flipped[i], flipped[0]))
            {
                add ("flipped", 0.6, true, "Polarity is inverted" + (wording == Wording::journey ? " from about " + place ((int) i) : String()) + ".", "polarity inversion");
                break;
            }
    }

    //==============================================================================
    void noise()
    {
        const auto still = shapeOf (series ([] (const Measurement& m) { return jmax (-120.0, m["hiss_silence"]); }));
        if (std::abs (still.change()) >= jmax (3.0, wobbleOf ("hiss_silence")))
        {
            const auto loudest = jmax (still.first, still.top);
            const auto tiny = loudest < -80.0;
            String t;
            if (still.change() > 0) t << "Adds noise: the noise floor with no input is " << (wording == Wording::journey ? "up to " : "") << roundToInt (still.top) << " dBFS RMS.";
            else                    t << "The noise floor drops from " << roundToInt (still.first) << " to " << roundToInt (still.top) << " dBFS RMS.";
            add ("noise", jlimit (0.3, 25.0, (loudest + 85.0) / 2.5), tiny, t + where (strengthOf (series ("hiss_silence"), -80.0)), still.change() > 0 ? "noise" : "less noise", String (still.change() > 0 ? "Adds noise up to " : "Less noise: ") + String (roundToInt (still.top)) + " dBFS");
            figure ({ "Noise floor", "dBFS", String (roundToInt (still.top)), still.top, -120, 0 });
            return;
        }
        // Noise that only comes along with the sound, measured against that sound
        const auto along = shapeOf (series ([] (const Measurement& m)
        {
            if (m["echo_m"] > -60.0 || m["reverb_m"] > -60.0 || m["trem_m"] > 0.3 || m["sweep_m"] > 0.5 || m["wobble_m"] > 1.0 || m["pan_m"] > 0.3) return -110.0;
            return m["hiss_m"] < -120.0 ? -110.0 : jmax (-110.0, m["hiss_m"] + 20.0 - m["gain_m"]);
        }));
        const auto most = jmax (along.first, along.top);
        const auto squashing = std::any_of (points.begin(), points.end(), [] (auto* p) { return compressionOf (*p) > 1.0; }); // causes traces of this too
        if (std::abs (along.change()) >= jmax (6.0, wobbleOf ("hiss_m")) && most > (squashing ? -72.0 : -85.0))
        {
            add ("noise with sound", jlimit (0.2, 20.0, (most + 65.0) / 2.5), most < -60.0,
                 String (along.change() > 0 ? "Noise-like residue while a signal plays, " : "Less noise-like residue while a signal plays, ") + "about " + number (most) + " dB below the signal. Cause unclear: the noise floor with no input stays clean." + where (along),
                 "signal-dependent noise");
            figure ({ "Noise below the signal", "dB", number (most), std::abs (most), 0, 100 });
        }
    }

    //==============================================================================
    // The delay test listens for 4.4 s. Was there room for one more repeat than it counted?
    static bool heardOut (const Measurement& m) { return m["echo_ms_m"] > 0.0 && (m["echo_count_m"] + 1.0) * m["echo_ms_m"] < 4000.0; }

    void repeats()
    {
        auto level = [] (const char* name) { return [name] (const Measurement& m) { return jmax (-60.0, jmin (60.0, m[name])); }; };
        const auto say = [&] (const char* kind, const char* name, const char* length, double weightExtra)
        {
            const auto isEcho = String (kind) == "echo";
            const auto amounts = series (level (name));
            const auto s = shapeOf (amounts);
            const auto lengths = series (length);
            const auto most = *std::max_element (amounts.begin(), amounts.end());
            if (most <= -59.0) return;
            const auto tiny = most < -40.0;

            // Which length goes with it, only looking where it can be heard
            double shortest = 1.0e9, longest = 0, firstLength = 0, lastLength = 0;
            for (size_t i = 0; i < amounts.size(); ++i)
                if (amounts[i] > -30.0 && lengths[i] > 0)
                {
                    if (firstLength <= 0) firstLength = lengths[i];
                    lastLength = lengths[i];
                    shortest = jmin (shortest, lengths[i]);
                    longest = jmax (longest, lengths[i]);
                }
            const auto shown = [&] (double v) { return isEcho ? milliseconds (v) : v < 0.95 ? milliseconds (v * 1000.0) : String (v, 1) + " s"; };
            const auto lengthMoves = longest > 0 && longest > shortest * (isEcho ? 1.05 : 1.25) && longest - shortest > (isEcho ? 1.0 : 0.05);
            const auto levelText = [&] (double v) { return std::abs (v) < 0.5 ? String ("0 dB relative to the direct sound") : signedDb (v) + " relative to the direct sound"; };

            if (std::abs (s.change()) >= 1.0)
            {
                String t;
                if (s.change() > 0 && s.first < -45.0)
                {
                    t << (isEcho ? "Adds a delay" : "Adds reverb");
                    if (longest > 0 && ! lengthMoves) t << (isEcho ? " of " + shown (longest) : ", RT60 about " + shown (longest));
                    t << ", peaking at " << levelText (s.top) << ".";
                    if (isEcho)
                    {
                        const auto count = (int) (*points[(size_t) s.at])["echo_count_m"];
                        if (count > 1) t << " With feedback (more than one repeat).";
                    }
                }
                else
                    t << (isEcho ? "Delay level from " : "Reverb level from ") << levelText (s.first) << (s.top <= -59.0 ? String (" to nothing") : " to " + levelText (s.top)) << ".";
                add (kind, s.first > -45.0 ? std::abs (s.change()) : jlimit (0.3, 30.0, (most + 40.0) / 2.0 + weightExtra), tiny, t + where (strengthOf (amounts, -40.0)), isEcho ? "delay" : "reverb",
                     String (isEcho ? "Delay" : "Reverb") + " level" + (s.change() > 0 && s.first < -45.0 ? " up to " + signedDb (s.top) : ": " + fromTo (signedDb (s.first), s.top <= -59.0 ? String ("off") : signedDb (s.top))));
                if (longest > 0)                             // otherwise it's too weak to read its time, so there is nothing to copy
                {
                    figure (isEcho ? amount ("Delay time", shown (longest), longest, 0, 1000) : amount ("Reverb time (RT60)", shown (longest), longest, 0, 6));
                    figure ({ isEcho ? "Delay level" : "Reverb level", "dB", std::abs (s.top) < 0.5 ? String ("0") : signedNumber (s.top), s.top, -60, 0 });
                    if (const auto count = roundToInt ((*points[(size_t) s.at])["echo_count_m"]); isEcho && count > 1)
                        figure ({ "Measurable repeats", "", String (count) + (heardOut (*points[(size_t) s.at]) ? "" : " or more"), (double) count, 0, 20 });
                }
            }
            if (lengthMoves && ! tiny)
            {
                String t;
                if (isEcho) t << "Delay time from " << shown (firstLength) << " to " << shown (lastLength) << ".";
                else        t << "RT60 from " << shown (firstLength) << " to " << shown (lastLength) << ".";
                add (String (kind) + " length", jlimit (2.0, 20.0, 10.0 * (longest / jmax (0.001, shortest) - 1.0)), false, t, isEcho ? "delay time" : "reverb time", (isEcho ? "Delay time: " : "Reverb time: ") + fromTo (shown (firstLength), shown (lastLength)));
            }
            const auto repeatsShape = shapeOf (series ("echo_count_m"));
            // Fewer repeats can also mean that the test ended before they did
            if (isEcho && s.first > -45.0 && std::abs (repeatsShape.change()) >= 1.0 && (repeatsShape.change() > 0 || heardOut (*points[(size_t) repeatsShape.at])))
                add ("echo count", 6.0, false, String (repeatsShape.change() > 0 ? "More feedback: " : "Less feedback: ") + String (roundToInt (repeatsShape.first)) + " to " + String (roundToInt (repeatsShape.top)) + " measurable repeats.", "delay feedback", String (repeatsShape.change() > 0 ? "More" : "Less") + " delay feedback");
        };
        say ("echo", "echo_m", "echo_ms_m", 2.0);
        say ("reverb", "reverb_m", "reverb_s_m", 2.0);
    }

    //==============================================================================
    void movement()
    {
        struct Kind { const char *name, *what, *effect; double least, clear, weight; bool cents; };
        const Kind kinds[]
        {
            { "trem",   "Amplitude modulation (tremolo)", "tremolo", 0.1, 0.5, 1.5, false },
            { "pan",    "Pan modulation (auto-pan)", "auto-pan", 0.1, 0.5, 1.5, false },
            { "sweep",  "Filter modulation", "filter modulation", 0.3, 1.0, 1.2, false },
            { "wobble", "Pitch modulation (vibrato or chorus)", "pitch modulation", 1.0, 5.0, 0.4, true },
        };
        for (auto& k : kinds)
        {
            const String name (k.name);
            auto v = series (name + "_m");
            const auto hz = series (name + "_hz_m");
            // A compressor reacting to the test chord can look like a small movement
            bool uncertain = false;
            for (size_t i = 0; i < v.size(); ++i)
            {
                const auto pitch = (*points[i])["wobble_m"];
                if ((name == "sweep" && pitch > 3.0) || (name == "trem" && pitch > 3.0 && v[i] < 1.5)) v[i] = 0;
                if (name == "sweep" && v[i] < 0.3 * (*points[i])["trem_m"]) v[i] = 0;
                // Repeats of a tremolo or auto-pan arrive out of step with it. Together they move the tone too, but there is no filter
                if (name == "sweep" && ((*points[i])["reverb_m"] > -40.0 || ((*points[i])["echo_m"] > -40.0 && (*points[i])["echo_ms_m"] >= 40.0)))
                    for (const String other : { "trem", "pan" })
                        if (const auto rate = (*points[i])[other + "_hz_m"]; (*points[i])[other + "_m"] > 1.0 && rate > 0)
                            if (const auto turns = hz[i] / rate; turns > 0.5 && std::abs (turns - std::round (turns)) < 0.1) v[i] = 0;
                if (compressionOf (*points[i]) > 1.0 && v[i] > 0 && v[i] < 1.5 && ! k.cents) uncertain = true;
            }
            const auto s = shapeOf (v);
            if (std::abs (s.change()) < jmax (k.least, wobbleOf (name + "_m"), 0.12 * jmax (s.first, s.top)))
            {
                // Same amount, but perhaps another speed
                if (s.first > k.clear)
                {
                    const auto speed = shapeOf (hz);
                    if (std::abs (speed.change()) > jmax (0.05, 0.1 * speed.first)) addSpeed (s.first * k.weight, speed, hz);
                }
                continue;
            }
            const auto fromPanning = name == "trem" && shapeOf (series ("pan_m")).top > 3.0 * s.top;
            const auto tiny = jmax (s.first, s.top) < k.clear || uncertain || fromPanning;
            const auto unit = [&] (double x) { return k.cents ? number (x) + " cents" : dB (x); };
            String t (k.what);
            if (s.change() > 0) t << ": " << (wording == Wording::journey ? "up to " : "") << unit (s.top) << " peak to peak at " << perSecond (jmax (0.01, hz[(size_t) s.at])) << ".";
            else                t << " drops from " << unit (s.first) << " to " << unit (s.top) << " peak to peak.";
            if (uncertain) t << (wording == Wording::journey ? " It is strongest at " + place (s.at) + "." : String()) << " Uncertain: it may just be the compressor reacting to the test chord.";
            else
            {
                t << where (s);
                std::vector<double> speeds;
                for (size_t i = 0; i < v.size(); ++i) if (v[i] > k.clear) speeds.push_back (hz[i]);
                if (speeds.size() > 2)
                    if (const auto speed = shapeOf (speeds); std::abs (speed.change()) > jmax (0.1, 0.15 * speed.first)) addSpeed (jmax (s.first, s.top) * k.weight, speed, speeds);
            }
            add (name, jmin (25.0, jmax (s.first, s.top) * k.weight), tiny, t, k.effect, capital (k.effect) + (s.change() > 0 ? String (wording == Wording::journey ? " up to " : " ") + unit (s.top) + " at " + perSecond (jmax (0.01, hz[(size_t) s.at])) : ": " + fromTo (unit (s.first), unit (s.top))));
            figure (amount (capital (k.effect) + " depth", unit (s.top), s.top, 0, k.cents ? 200 : 20));
            if (const auto rate = hz[(size_t) s.at]; rate > 0) figure (amount (capital (k.effect) + " rate", perSecond (rate), rate, 0, 14));
        }
    }

    double speedStrength = 0;

    // Only the speed of the strongest movement counts
    void addSpeed (double strength, const Shape& s, const std::vector<double>& hz)
    {
        if (strength <= speedStrength) return;
        speedStrength = strength;
        std::erase_if (found, [] (auto& f) { return f.kind == "speed"; });
        add ("speed", 8.0, false, "LFO rate from " + perSecond (jmax (0.01, hz.front())) + " to " + perSecond (jmax (0.01, s.top)) + ".", "LFO rate", "LFO rate: " + fromTo (perSecond (jmax (0.01, hz.front())), perSecond (jmax (0.01, s.top))));
    }

    //==============================================================================
    void timing()
    {
        const auto working = [] (const Measurement& m) { return compressionOf (m) >= 1.0 && m["comp_release"] > 0; };
        std::vector<double> release, attack;
        for (auto* p : points)
            if (working (*p)) { release.push_back ((*p)["comp_release"]); attack.push_back ((*p)["comp_attack"]); }
        if (release.size() >= 2)
        {
            const auto r = shapeOf (release);
            const auto alone = std::none_of (found.begin(), found.end(), [] (auto& f) { return f.kind == "compression" && ! f.tiny; });
            if (std::abs (r.change()) >= jmax (3.0, 0.05 * r.first))
                add ("release", alone ? 12.0 : 1.0, std::abs (r.change()) < (alone ? 0.25 : 0.5) * r.first, "Release time: from " + milliseconds (r.first) + " to " + milliseconds (r.last) + (std::abs (r.top - r.last) > 0.05 * r.top ? " (between " + milliseconds (*std::min_element (release.begin(), release.end())) + " and " + milliseconds (*std::max_element (release.begin(), release.end())) + " on the way)" : String()) + ".", "release time", alone ? "Release: " + fromTo (milliseconds (r.first), milliseconds (r.last)) : String());
            const auto a = shapeOf (attack);
            if (std::abs (a.change()) >= jmax (2.0, 0.3 * a.first))
            {
                const auto shown = [] (double ms) { return ms < 2.0 ? String ("under 2 ms") : milliseconds (ms); };
                add ("attack", alone ? 12.0 : 1.0, ! alone && std::abs (a.change()) < 5.0, "Attack time: from " + shown (a.first) + " to " + shown (a.top) + ".", "attack time", alone ? "Attack: " + fromTo (shown (a.first), shown (a.top)) : String());
            }
        }
        const auto delay = shapeOf (series ("delay_ms"));
        if (! pitchMoves && std::abs (delay.change()) >= 0.5)
        {
            add ("delay", jmin (10.0, std::abs (delay.change()) / 5.0), std::abs (delay.change()) < 5.0, "Latency that the plugin doesn't report to the host: " + String (delay.change() > 0 ? "+" : "-") + milliseconds (std::abs (delay.change())) + "." + where (delay), "extra latency", "Unreported latency " + milliseconds (std::abs (delay.change())));
            figure (amount ("Unreported latency", milliseconds (std::abs (delay.change())), std::abs (delay.change()), 0, 100));
        }
        if (std::any_of (points.begin(), points.end(), [] (auto* p) { return (*p)["broken"] > 0; }))
            add ("broken", 50.0, false, "At some positions the plugin produced impossible sound values, so readings there can't be trusted.", "a fault in the plugin", "Faulty output at some positions");
    }

    // Only when the test sounds found nothing
    void voiceOnly()
    {
        const auto volume = shapeOf (series ("voice_gain_m")), range = shapeOf (series ("voice_range_m"));
        double toneSize = 0;
        for (int b = 0; b < numVoiceBands; ++b)
            toneSize = jmax (toneSize, std::abs (shapeOf (series ("voice_tone_m_" + String (b))).change()));
        if (std::abs (volume.change()) >= 0.5 || std::abs (range.change()) >= 1.0 || toneSize >= 1.0)
        {
            StringArray parts;
            if (std::abs (volume.change()) >= 0.5) parts.add ("the level changes by up to " + dB (volume.change()));
            if (std::abs (range.change()) >= 1.0)  parts.add ("the dynamic range changes by up to " + dB (range.change()));
            if (toneSize >= 1.0)                   parts.add ("the spectrum changes by up to " + dB (toneSize));
            add ("voice", 5.0, false, "The test signals show no clear change, but on the voice recording " + joined (parts) + ". Cause unclear.", "programme-dependent processing (unclear)", "Reacts to voices only (unclear how)");
        }
    }
};

//==============================================================================
String effectList (const std::vector<Finding>& f)
{
    StringArray names;
    for (auto& i : f) if (! i.tiny && i.effect.isNotEmpty()) names.addIfNotAlreadyThere (i.effect);
    return names.joinIntoString (" + ");
}


const Measurement& untouched()
{
    static const auto m = []
    {
        Measurement x;
        for (auto* l : levelNames)
        {
            x.at (String ("echo_") + l) = x.at (String ("reverb_") + l) = -100.0;
            x.at (String ("leak_") + l) = -80.0;
            x.at (String ("hiss_") + l) = -140.0;
        }
        x.at ("hiss_silence") = -140.0;
        x.at ("comp_attack") = x.at ("comp_release") = -1.0;
        return x;
    }();
    return m;
}

std::vector<Finding> describeRun (const ScanResult& r, const SettingRun& run)
{
    const auto& k = r.settings[(size_t) run.setting];
    std::vector<const Measurement*> points;
    std::vector<String> labels;
    std::vector<float> travel;
    for (size_t i = 0; i < run.points.size(); ++i)
        if (run.points[i].ok)
        {
            points.push_back (&run.points[i].m);
            labels.push_back (k.texts[i]);
            travel.push_back (k.positions[i]);
        }
    if (points.size() < 2) return {};
    if (! k.isSwitch)
        return describeChange (points, labels, travel, Wording::journey, r.variation);

    // Switches: every position compared with the first
    std::vector<Finding> all;
    std::map<String, StringArray> same; // positions that sound exactly alike share a line
    std::vector<String> order;
    std::map<String, std::vector<Finding>> findings;
    for (size_t i = 1; i < points.size(); ++i)
    {
        auto f = describeChange ({ points[0], points[i] }, { labels[0], labels[i] }, { travel[0], travel[i] }, Wording::switched, r.variation);
        String key;
        for (auto& x : f) key << x.text << "|";
        if (same.count (key) == 0) order.push_back (key);
        same[key].add ("\"" + labels[i] + "\"");
        findings[key] = f;
    }
    for (auto& key : order)
        for (auto f : findings[key])
        {
            f.text = "At " + joined (same[key]) + " (compared with \"" + labels[0] + "\"): " + f.text;
            all.push_back (f);
        }
    std::stable_sort (all.begin(), all.end(), [] (auto& a, auto& b) { return ! a.tiny && b.tiny; });
    return all;
}

//==============================================================================
// Pairs
double difference (const Measurement& a, const Measurement& b) // roughly in dB
{
    double d = 0;
    auto more = [&] (double v) { d = jmax (d, std::abs (v)); };
    for (auto* l : levelNames)
    {
        const String s = String ("_") + l;
        more (jmax (-90.0, a["gain" + s]) - jmax (-90.0, b["gain" + s]));
        more ((a["thd1k" + s] - b["thd1k" + s]) / 1.5);
        more ((a["thd100" + s] - b["thd100" + s]) / 1.5);
        for (int i = 2; i < numBands - 1; ++i) more ((a["tone" + s + "_" + two (i)] - b["tone" + s + "_" + two (i)]) * 0.8);
    }
    more (a["width_m"] - b["width_m"]);
    more (a["balance_m"] - b["balance_m"]);
    more ((jmax (-100.0, a["hiss_silence"]) - jmax (-100.0, b["hiss_silence"])) / 3.0);
    more ((jmax (-50.0, a["echo_m"]) - jmax (-50.0, b["echo_m"])) / 2.0);
    if (jmin (a["echo_m"], b["echo_m"]) > -45.0) more ((a["echo_ms_m"] - b["echo_ms_m"]) / 5.0);
    more ((jmax (-50.0, a["reverb_m"]) - jmax (-50.0, b["reverb_m"])) / 2.0);
    if (jmin (a["reverb_m"], b["reverb_m"]) > -45.0) more ((a["reverb_s_m"] - b["reverb_s_m"]) * 10.0);
    for (auto* n : { "trem", "pan", "sweep" })
    {
        const String name (n);
        if (compressionOf (a) < 1.0 && compressionOf (b) < 1.0) more (a[name + "_m"] - b[name + "_m"]);
        if (jmin (a[name + "_m"], b[name + "_m"]) > 1.0) more ((a[name + "_hz_m"] - b[name + "_hz_m"]) * 3.0);
    }
    more ((a["wobble_m"] - b["wobble_m"]) / 5.0);
    if (compressionOf (a) > 1.0 && compressionOf (b) > 1.0) { more ((a["comp_release"] - b["comp_release"]) / 20.0); more ((a["comp_attack"] - b["comp_attack"]) / 5.0); }
    return d;
}

struct Trait
{
    const char* what;                               // "you get ..."
    std::function<double (const Measurement&)> value;
    double least;                                   // smallest extra amount worth reporting
    std::function<String (double)> shown;
};

const std::vector<Trait>& traits()
{
    static const std::vector<Trait> all
    {
        { "THD", [] (const Measurement& m) { return jmax (m["thd1k_m"], m["thd100_m"], m["thd1k_l"], m["thd100_l"]); }, 3.0, [] (double v) { return percent (v); } },
        { "gain reduction", [] (const Measurement& m) { return compressionOf (m); }, 3.0, [] (double v) { return dB (v); } },
        { "delay", [] (const Measurement& m) { return jlimit (0.0, 60.0, m["echo_m"] + 45.0); }, 8.0, [] (double v) { return dB (45.0 - v) + " below the direct sound"; } },
        { "reverb", [] (const Measurement& m) { return jlimit (0.0, 60.0, m["reverb_m"] + 45.0); }, 8.0, [] (double v) { return dB (45.0 - v) + " below the direct sound"; } },
        { "noise", [] (const Measurement& m) { return jlimit (0.0, 90.0, m["hiss_silence"] + 90.0); }, 10.0, [] (double v) { return "at " + String (roundToInt (v - 90.0)) + " dBFS"; } },
        { "EQ", [] (const Measurement& m) { return m["echo_m"] > -40.0 || m["reverb_m"] > -40.0 ? 0.0 : strongestTone (m); }, 2.0, [] (double v) { return dB (v); } },
        { "tremolo", [] (const Measurement& m) { return compressionOf (m) > 1.0 ? 0.0 : m["trem_m"]; }, 1.5, [] (double v) { return dB (v); } },
    };
    return all;
}

void explainPairs (const ScanResult& r, Explanation& out)
{
    const auto name = [&] (int k) { return r.settings[(size_t) k].name; };
    const auto at = [&] (int k, int position)
    {
        const auto& i = r.settings[(size_t) k];
        return i.name + " at " + (i.isSwitch ? "\"" + i.texts[(size_t) position] + "\"" : i.texts[(size_t) position]);
    };

    std::map<std::pair<int, int>, std::set<int>> switchedOff;    // (setting, position) -> settings that do nothing then
    std::set<int> hasEffect;
    StringArray special, specialGlance;

    struct Needs { bool aNeedsB = false, bNeedsA = false; std::vector<std::pair<std::pair<int, int>, int>> off; };
    std::vector<Needs> needs (r.pairs.size());
    size_t pairNumber = 0;
    for (auto& p : r.pairs)
    {
        const auto na = p.positionsA.size(), nb = p.positionsB.size();
        const auto point = [&] (size_t a, size_t b) -> const ScanPoint& { return p.points[a * nb + b]; };
        if (std::any_of (p.points.begin(), p.points.end(), [] (auto& s) { return ! s.ok; })) { ++pairNumber; continue; }

        // 2. One setting does nothing at some position of the other
        auto spread = [&] (bool ofB, size_t fixed)
        {
            double d = 0;
            const auto n = ofB ? nb : na;
            for (size_t i = 0; i < n; ++i)
                for (size_t j = i + 1; j < n; ++j)
                    d = jmax (d, ofB ? difference (point (fixed, i).m, point (fixed, j).m) : difference (point (i, fixed).m, point (j, fixed).m));
            return d;
        };
        auto& [aNeedsB, bNeedsA, off] = needs[pairNumber++];
        for (const bool ofB : { true, false })
        {
            const auto n = ofB ? na : nb;
            std::vector<double> s;
            for (size_t i = 0; i < n; ++i) s.push_back (spread (ofB, i));
            const auto most = *std::max_element (s.begin(), s.end());
            if (most >= 1.5) hasEffect.insert (ofB ? p.b : p.a);
            if (most < 1.5) continue;
            for (size_t i = 0; i < n; ++i)
                if (s[i] < jmin (0.3, 0.05 * most))
                {
                    (ofB ? bNeedsA : aNeedsB) = true;
                    off.push_back ({ { ofB ? p.a : p.b, ofB ? p.positionsA[i] : p.positionsB[i] }, ofB ? p.b : p.a });
                }
        }
    }

    // A position that silences several settings at once is a kind of off switch, not a joint effect
    std::map<std::pair<int, int>, std::set<int>> silences;
    for (auto& n : needs) for (auto& o : n.off) silences[o.first].insert (o.second);
    const auto isOffSwitch = [&] (int setting, int position) { const auto i = silences.find ({ setting, position }); return i != silences.end() && i->second.size() >= 2; };

    pairNumber = 0;
    for (auto& p : r.pairs)
    {
        const auto& [aNeedsB, bNeedsA, off] = needs[pairNumber++];
        const auto na = p.positionsA.size(), nb = p.positionsB.size();
        const auto point = [&] (size_t a, size_t b) -> const ScanPoint& { return p.points[a * nb + b]; };
        if (std::any_of (p.points.begin(), p.points.end(), [] (auto& s) { return ! s.ok; })) continue;

        // Compare with moving only one of the two. Those points were measured in the single-setting rounds
        // (from the starting settings when nothing else was moved for the pairs, otherwise from the working setting)
        bool fromStart = true;
        if (r.workingFound)
            for (int k = 0; k < (int) r.settings.size(); ++k)
                if (k != p.a && k != p.b && ! approximatelyEqual (r.working[(size_t) k], r.start[(size_t) k])) fromStart = false;
        const auto& base = fromStart ? r.start : r.working;
        const auto& none = fromStart ? r.atStart : r.atWorking;
        const auto single = [&] (int setting, int position) -> const ScanPoint*
        {
            for (auto& run : fromStart ? r.alone : r.whileWorking)
                if (run.setting == setting) return &run.points[(size_t) position];
            return nullptr;
        };
        const auto moved = [&] (int setting, int position) { return std::abs (r.settings[(size_t) setting].positions[(size_t) position] - base[(size_t) setting]) > 0.004f; };
        const auto forEachCorner = [&] (auto&& use) // (position of A, position of B, only A, only B, both)
        {
            for (size_t a = 0; a < na; ++a)
                for (size_t b = 0; b < nb; ++b)
                {
                    const auto *onlyA = single (p.a, p.positionsA[a]), *onlyB = single (p.b, p.positionsB[b]);
                    if (isOffSwitch (p.a, p.positionsA[a]) || isOffSwitch (p.b, p.positionsB[b])) continue; // said once, below
                    if (moved (p.a, p.positionsA[a]) && moved (p.b, p.positionsB[b]) && onlyA != nullptr && onlyB != nullptr && onlyA->ok && onlyB->ok)
                        use (a, b, onlyA->m, onlyB->m, point (a, b).m);
                }
        };

        // 1. Something that needs both
        String best, bestBrief;
        double bestScore = 0;
        for (auto& trait : traits())
            forEachCorner ([&] (size_t a, size_t b, const Measurement& onlyA, const Measurement& onlyB, const Measurement& bothAt)
            {
                const auto both = trait.value (bothAt), rest = jmax (trait.value (none), trait.value (onlyA), trait.value (onlyB));
                const auto score = (both - rest) / trait.least;
                if (both < trait.least || rest > 0.25 * both || score <= bestScore * 1.02) return;
                bestScore = score;
                bestBrief = at (p.a, p.positionsA[a]) + " + " + at (p.b, p.positionsB[b]) + ": " + trait.shown (both) + " " + trait.what + ", neither alone";
                best = "With " + at (p.a, p.positionsA[a]) + " and " + at (p.b, p.positionsB[b]) + " together, you get " + trait.what + " (" + trait.shown (both)
                     + ") that neither adds alone. " + (rest < 0.05 * trait.least ? String ("Moving only one of them doesn't cause any.") : "Moving only one of them gives at most " + trait.shown (rest) + ".");
            });

        // When only one of the two depends on the other (such as a Mix setting at 0), say just that, once, below.
        // When each needs the other, it is a real joint effect
        if (best.isNotEmpty() && aNeedsB == bNeedsA)
        {
            special.add (best);
            specialGlance.add (bestBrief);
            continue;
        }
        for (auto& o : off) switchedOff[o.first].insert (o.second);
        if (off.empty())
        {
            // 3. Together clearly more or less than the two separately: at most one of each
            struct Best { double score = 0; String text, brief; } more, less;
            const auto consider = [&] (const String& what, double least, auto value, auto shown, bool lookForMore, bool lookForLess, auto stillThere)
            {
                forEachCorner ([&] (size_t a, size_t b, const Measurement& onlyA, const Measurement& onlyB, const Measurement& bothAt)
                {
                    const auto both = value (bothAt), expected = jmax (0.0, value (onlyA) + value (onlyB) - value (none));
                    const auto extra = both - expected, score = std::abs (extra) / least;
                    if (score < 1.0) return;
                    const auto first = at (p.a, p.positionsA[a]), second = at (p.b, p.positionsB[b]);
                    if (extra > 0 && lookForMore && score > more.score && extra >= 0.28 * both)
                        more = { score, "With " + first + " and " + second + " together, there is more " + what + " than the two separate changes predict: "
                                         + shown (both) + " instead of about " + shown (expected) + "." , first + " + " + second + ": " + shown (both) + " " + what.upToFirstOccurrenceOf (" (", false, false) };
                    if (extra < 0 && lookForLess && score > less.score)
                    {
                        // One setting takes away much of what the other adds
                        const auto aAdds = value (onlyA) >= value (onlyB);
                        const auto adds = aAdds ? value (onlyA) : value (onlyB);
                        if (adds < value (none) + least || both > 0.6 * adds || stillThere (bothAt) > both + 0.01) return; // quote the reading that stays highest
                        less = { score, "With " + (aAdds ? second : first) + ", " + (aAdds ? first : second) + " gives much less " + what + ": " + shown (both) + " instead of " + shown (adds) + "." };
                    }
                });
            };
            const std::pair<const char*, const char*> readings[] { { "thd1k_l", "THD (1 kHz at -6 dBFS)" }, { "thd1k_m", "THD (1 kHz at -20 dBFS)" }, { "thd100_l", "THD (100 Hz at -6 dBFS)" }, { "thd100_m", "THD (100 Hz at -20 dBFS)" } };
            for (auto& [reading, what] : readings) // "less" only counts when no other reading stays high
                consider (what, 5.0, [name2 = reading] (const Measurement& m) { return m[name2]; }, traits()[0].shown, true, true, traits()[0].value);
            if (std::none_of (p.points.begin(), p.points.end(), [] (auto& s) { return s.m["thd1k_l"] > 10.0; })) // heavy distortion hides compression
                consider ("gain reduction", 4.0, traits()[1].value, traits()[1].shown, true, true, traits()[1].value);
            for (auto* x : { &more, &less }) if (x->text.isNotEmpty()) special.add (x->text);
            if (more.brief.isNotEmpty()) specialGlance.add (more.brief);
        }
    }

    // Say "nothing works while X is off" once instead of for every pair
    for (auto& [where, settings] : switchedOff)
    {
        auto others = hasEffect;
        others.erase (where.first);
        StringArray names;
        for (auto k : settings) names.add (name (k));
        StringArray left; // what still works
        for (auto k : others) if (settings.count (k) == 0) left.add (name (k));
        out.togetherGlance.add (at (where.first, where.second) + (left.isEmpty() && settings.size() >= 2 ? String (" disables all other controls")
                                                                  : left.size() <= 2 && settings.size() >= 3 ? " disables everything except " + joined (left) : " disables " + joined (names)));
        if (settings.size() >= 2 && std::includes (settings.begin(), settings.end(), others.begin(), others.end()))
            out.together.add ("With " + at (where.first, where.second) + ", none of the other controls has any effect.");
        else
            out.together.add ("With " + at (where.first, where.second) + ", " + joined (names) + (names.size() > 1 ? " have" : " has") + " no measurable effect.");
    }
    out.together.addArray (special);
    out.togetherGlance.addArray (specialGlance);
}
} // namespace

// The overview line: the main things only, most noticeable first
String glanceOf (const std::vector<Finding>& f, int most)
{
    StringArray parts;
    for (auto& i : f)
        if (! i.tiny && i.brief.isNotEmpty() && parts.size() < most && ! (i.kind == "distortion" && parts.joinIntoString (" ").contains ("clips above"))) parts.addIfNotAlreadyThere (i.brief);
    return parts.joinIntoString ("; ");
}

//==============================================================================
std::vector<Finding> describeChange (const std::vector<const Measurement*>& points, const std::vector<String>& labels,
                                     const std::vector<float>& travel, Wording w, const Measurement& variation)
{
    return Describer (points, labels, travel, w, variation).run();
}

static Describer comparedWithDry (const Measurement& m, const Measurement& variation)
{
    static const std::vector<String> labels { "", "" };
    static const std::vector<float> travel { 0.0f, 1.0f };
    return { { &untouched(), &m }, labels, travel, Wording::comparedWithDry, variation };
}

std::vector<Finding> describeSettings (const Measurement& m, const Measurement& variation)
{
    return comparedWithDry (m, variation).run();
}

std::vector<Finding> describeSettingRun (const ScanResult& r, const SettingRun& run) { return describeRun (r, run); }

// The round that the explanation of a setting is based on
const SettingRun* runFor (const ScanResult& r, int setting)
{
    for (auto& x : r.workingFound ? r.whileWorking : r.alone) if (x.setting == setting) return &x;
    return nullptr;
}

StringArray compareScans (const ScanResult& before, const ScanResult& now)
{
    StringArray names;
    if (before.settings.size() != now.settings.size()) return { "the list of controls itself" };
    if (difference (before.atStart, now.atStart) > 0.5) names.add ("the starting settings");
    for (auto& run : now.alone)
        for (auto& old : before.alone)
            if (old.setting == run.setting && old.points.size() == run.points.size())
                for (size_t i = 0; i < run.points.size(); ++i)
                    if (old.points[i].ok != run.points[i].ok || (run.points[i].ok && difference (old.points[i].m, run.points[i].m) > 0.5))
                    {
                        names.add (now.settings[(size_t) run.setting].name);
                        break;
                    }
    return names;
}

//==============================================================================
SettingNow describeOneSettingNow (const ScanResult& r, const Explanation& e, int setting, const std::vector<float>& current)
{
    SettingNow now;
    if (! isPositiveAndBelow (setting, (int) r.settings.size()) || current.size() < r.settings.size()) { now.glance = "This control wasn't in the scan. Press Scan again."; return now; }
    const auto& info = r.settings[(size_t) setting];
    if (info.skip.isNotEmpty()) { now.glance = "Not tested. " + info.skip; return now; }
    const auto* run = runFor (r, setting);
    const auto audible = [] (const ScanPoint& p) { return p.ok && (p.m["gain_q"] >= -90.0 || p.m["gain_l"] >= -90.0); };
    int nearest = -1, reference = -1;
    if (run != nullptr)
        for (int i = 0; i < (int) run->points.size(); ++i)
        {
            const auto distance = [&] (int p) { return std::abs (info.positions[(size_t) p] - current[(size_t) setting]); };
            if (reference < 0 && audible (run->points[(size_t) i])) reference = i;
            if (run->points[(size_t) i].ok && (nearest < 0 || distance (i) < distance (nearest))) nearest = i;
        }
    if (nearest < 0) { now.glance = "This control couldn't be measured."; return now; }

    const auto label = [&] (int i) { return info.isSwitch ? "\"" + info.texts[(size_t) i] + "\"" : String (roundToInt (info.positions[(size_t) i] * 100.0f)) + "%"; };
    if (reference < 0 || ! audible (run->points[(size_t) nearest]))
        now.glance = "At " + label (nearest) + " no sound comes out.";
    else if (nearest == reference)
        now.glance = "At " + label (nearest) + ": the position that all amounts are compared with.";
    else
    {
        now.findings = describeChange ({ &run->points[(size_t) reference].m, &run->points[(size_t) nearest].m }, { info.texts[(size_t) reference], info.texts[(size_t) nearest] },
                                       { info.positions[(size_t) reference], info.positions[(size_t) nearest] }, Wording::switched, r.variation);
        const auto g = glanceOf (now.findings);
        now.glance = "At " + label (nearest) + ", compared with " + label (reference) + ": "
                   + (g.isNotEmpty() ? g : now.findings.empty() ? String ("no change found with these tests") : String ("only tiny changes"));
    }

    const auto& base = r.workingFound ? r.working : r.start;
    StringArray far;
    for (auto& k : e.settings)
        if (k.setting != setting && k.matters && std::abs (current[(size_t) k.setting] - base[(size_t) k.setting]) > (r.settings[(size_t) k.setting].isSwitch ? 0.02f : 0.15f)) far.add (k.name);
    if (far.size() > 4) { const auto more = far.size() - 3; far.removeRange (3, far.size()); far.add (String (more) + " others"); }
    if (! far.isEmpty())
        now.cautions.add (joined (far) + (far.size() > 1 ? " are" : " is") + " set very differently from the scan, so the amounts may differ.");
    return now;
}

//==============================================================================
std::vector<Graph> graphsFor (const ScanResult& r, const SettingExplanation& k, bool withTiny)
{
    std::vector<Graph> all;
    const auto* run = runFor (r, k.setting);
    if (run == nullptr) return all;
    const auto& info = r.settings[(size_t) k.setting];
    using Reading = std::function<double (const Measurement&)>;
    const auto none = std::numeric_limits<double>::quiet_NaN();
    const auto named = [] (const char* name) -> Reading { return [n = String (name)] (const Measurement& m) { return m[n]; }; };
    const auto add = [&] (const String& title, const String& unit, std::vector<std::pair<String, Reading>> lines)
    {
        for (auto& g : all) if (g.title == title) return;
        Graph g;
        g.title = title;
        g.unit = unit;
        for (auto& [name, reading] : lines)
        {
            Graph::Line line;
            line.name = name;
            for (size_t i = 0; i < run->points.size(); ++i)
            {
                line.x.push_back (info.positions[i] * 100.0);
                line.y.push_back (run->points[i].ok ? reading (run->points[i].m) : none);
            }
            g.lines.push_back (line);
        }
        if (info.isSwitch) for (auto& t : info.texts) g.positions.add (t);
        all.push_back (g);
    };
    const auto when = [none] (const char* level, double least, const char* reading) -> Reading
    { return [=] (const Measurement& m) { return m[level] > least ? m[reading] : none; }; };

    const auto filtered = std::any_of (k.findings.begin(), k.findings.end(), [] (auto& f) { return f.kind == "tone" && f.weight > 15.0; });
    for (auto& f : k.findings)
    {
        if (f.tiny && ! withTiny) continue;
        const auto& kind = f.kind;
        if (kind == "volume" && ! filtered) add ("Gain", "dB", { { "low level (-42 dBFS)", named ("gain_q") }, { "high level (-12 dBFS)", named ("gain_l") } });
        else if (kind == "compression")     add ("Gain reduction (1 kHz at -6 dBFS)", "dB", { { "", [] (const Measurement& m) { return dynamicsOf (m).reduction; } } });
        else if (kind == "gate")            add ("Gain at -54 dBFS below gain at -24 dBFS", "dB", { { "", gateOf } });
        else if (kind == "distortion")      add ("THD (at -6 dBFS)", "%", { { "1 kHz", named ("thd1k_l") }, { "100 Hz", named ("thd100_l") } });
        else if (kind == "rough")           add ("Inharmonic components", "%", { { "", [] (const Measurement& m) { return jmax (m["rough_m"], m["rough_l"]); } } });
        else if (kind == "width")           add ("Stereo width (side relative to mid)", "dB", { { "", [] (const Measurement& m) { return jmax (-60.0, m["width_m"]); } } });
        else if (kind == "balance")         add ("Balance (positive = left louder)", "dB", { { "", named ("balance_m") } });
        else if (kind == "spread")          add ("Decorrelation of a mono input", "dB", { { "", [] (const Measurement& m) { return jmax (-60.0, m["leak_m"]); } } });
        else if (kind == "side delay")      add ("Inter-channel delay", "ms", { { "", named ("side_delay_ms") } });
        else if (kind == "noise")           add ("Noise floor with no input", "dBFS", { { "", [] (const Measurement& m) { return jmax (-120.0, m["hiss_silence"]); } } });
        else if (kind == "echo")            add ("Delay level (relative to the direct sound)", "dB", { { "", [] (const Measurement& m) { return jmax (-60.0, m["echo_m"]); } } });
        else if (kind == "echo length")     add ("Delay time", "ms", { { "", when ("echo_m", -30.0, "echo_ms_m") } });
        else if (kind == "echo count")      add ("Measurable repeats (feedback)", "", { { "", named ("echo_count_m") } });
        else if (kind == "reverb")          add ("Reverb level (relative to the direct sound)", "dB", { { "", [] (const Measurement& m) { return jmax (-60.0, m["reverb_m"]); } } });
        else if (kind == "reverb length")   add ("RT60", "s", { { "", when ("reverb_m", -30.0, "reverb_s_m") } });
        else if (kind == "trem")            add ("Tremolo depth", "dB", { { "", named ("trem_m") } });
        else if (kind == "pan")             add ("Auto-pan depth", "dB", { { "", named ("pan_m") } });
        else if (kind == "sweep")           add ("Filter modulation depth", "dB", { { "", named ("sweep_m") } });
        else if (kind == "wobble")          add ("Pitch modulation depth", "cents", { { "", named ("wobble_m") } });
        else if (kind == "release")         add ("Release", "ms", { { "", when ("comp_release", 0.0, "comp_release") } });
        else if (kind == "attack")          add ("Attack", "ms", { { "", when ("comp_release", 0.0, "comp_attack") } });
        else if (kind == "delay")           add ("Unreported latency", "ms", { { "", named ("delay_ms") } });
        else if (kind == "voice")           add ("Level of the voice recording", "dB", { { "", named ("voice_gain_m") } });
        else if (kind == "speed")
        {
            // Follow whichever modulation is strongest
            String strongest ("trem");
            double top = 0;
            for (auto [name, weight] : { std::pair { "trem", 1.5 }, std::pair { "pan", 1.5 }, std::pair { "sweep", 1.2 }, std::pair { "wobble", 0.4 } })
                for (auto& p : run->points)
                    if (p.ok && p.m[String (name) + "_m"] * weight > top) { top = p.m[String (name) + "_m"] * weight; strongest = name; }
            add ("LFO rate", "Hz", { { "", [=] (const Measurement& m) { return m[strongest + "_m"] > 0 ? m[strongest + "_hz_m"] : none; } } });
        }
        else if (kind == "tone")
        {
            // The frequency response at the lowest, middle and highest position
            Graph g;
            g.title = "Frequency response";
            g.unit = "dB";
            g.overFrequency = true;
            const auto n = (int) run->points.size();
            std::vector<int> shown;
            for (int i : { 0, n / 2, n - 1 }) if (run->points[(size_t) i].ok && std::find (shown.begin(), shown.end(), i) == shown.end()) shown.push_back (i);
            for (auto i : shown)
            {
                Graph::Line line;
                line.name = info.isSwitch ? info.texts[(size_t) i] : String (roundToInt (info.positions[(size_t) i] * 100.0f)) + "%";
                for (int b = 0; b < numBands; ++b)
                {
                    line.x.push_back (bandFrequency (b));
                    line.y.push_back (jmax (-60.0, run->points[(size_t) i].m["tone_m_" + two (b)]));
                }
                g.lines.push_back (line);
            }
            all.push_back (g);
        }
    }
    return all;
}

//==============================================================================
// Kinds of readings that move without any setting being touched
static StringArray varyingKinds (const ScanResult& r)
{
    StringArray kinds;
    const std::pair<const char*, const char*> groups[] { { "gain", "level" }, { "tone", "EQ" }, { "thd", "THD" }, { "comp", "gain reduction" }, { "curve", "gain reduction" }, { "width", "stereo" }, { "balance", "stereo" },
                                                         { "leak", "stereo" }, { "hiss", "noise" }, { "rough", "inharmonic distortion" }, { "echo", "delay" }, { "reverb", "reverb" }, { "trem", "modulation" }, { "wobble", "modulation" },
                                                         { "pan", "modulation" }, { "sweep", "modulation" }, { "voice", "voice test" } };
    for (int i = 0; i < Measurement::names().size(); ++i)
        if (r.variation.values[(size_t) i] > 0.1)
            for (auto& [start, kind] : groups)
                if (Measurement::names()[i].startsWith (start)) kinds.addIfNotAlreadyThere (kind);
    return kinds;
}

Explanation explain (const ScanResult& r)
{
    Explanation e;
    e.name = r.name;
    e.beforeTouching = describeSettings (r.atStart, r.variation);

    StringArray wrong;
    for (auto& i : r.selfCheck)
        if (! i.ok) wrong.add (i.what + ": should be " + String (i.expected, 2) + " " + i.unit + ", measured " + String (i.measured, 2) + " " + i.unit);
    if (r.selfCheckError.isNotEmpty()) e.warnings.add ("Self-check failed: " + r.selfCheckError + " Don't rely on this scan.");
    else if (! wrong.isEmpty())        e.warnings.add ("Self-check failed. A built-in effect with a known answer measured wrongly (" + wrong.joinIntoString ("; ") + "). Don't rely on this scan.");
    if (r.variation["gain_m"] > 3.0)
        e.warnings.add ("The output level changed by " + dB (r.variation["gain_m"]) + " between identical tests, so the amounts may be wrong. A trial version that mutes or adds noise now and then can cause this.");
    if (r.comparedWithLast)
        e.repeatability = r.differsFromLast.isEmpty() ? String ("This scan matches the one before it.") : "Measured differently from the scan before: " + joined (r.differsFromLast) + ".";

    const auto valuesText = [&] (const std::vector<float>& values, int except)
    {
        StringArray s;
        for (size_t i = 0; i < r.settings.size(); ++i)
            if ((int) i != except && r.settings[i].skip.isEmpty() && ! approximatelyEqual (values[i], r.start[i]))
            {
                const auto& k = r.settings[i];
                size_t nearest = 0;
                for (size_t p = 0; p < k.positions.size(); ++p)
                    if (std::abs (k.positions[p] - values[i]) < std::abs (k.positions[nearest] - values[i])) nearest = p;
                s.add (k.name + " at " + k.texts[nearest]);
            }
        return s;
    };

    for (int k = 0; k < (int) r.settings.size(); ++k)
    {
        const auto& info = r.settings[(size_t) k];
        if (info.skip.isNotEmpty())
        {
            e.skipped.add (info.name + ": " + info.skip);
            e.skippedNames.add (info.name);
            continue;
        }
        const auto runOf = [&] (const std::vector<SettingRun>& list) -> const SettingRun* { for (auto& x : list) if (x.setting == k) return &x; return nullptr; };
        const auto* alone = runOf (r.alone);
        const auto* working = r.workingFound ? runOf (r.whileWorking) : nullptr;
        const auto* used = working != nullptr ? working : alone;
        if (used == nullptr) continue;

        SettingExplanation x;
        x.setting = k;
        x.title = info.name + (info.isSwitch ? " (switch: " + joined (StringArray (info.texts.data(), (int) info.texts.size()), " / ").replace (", ", " / ") + ")"
                                             : " (" + info.texts.front() + " to " + info.texts.back() + ")");
        const auto measured = std::count_if (used->points.begin(), used->points.end(), [] (auto& p) { return p.ok; });
        String problem;
        for (auto& f : r.failures) if (f.settings.size() == 1 && f.settings[0] == k) problem = f.what;
        x.findings = describeRun (r, *used);
        for (auto& p : used->points) if (p.ok && used->points.front().ok && difference (used->points.front().m, p.m) > 0.5) x.matters = true;
        if (measured >= 2)
            for (auto [reading, what, unit] : { std::tuple { "gain_m", "Level", " dB" }, std::tuple { "comp", "Gain reduction", " dB" }, std::tuple { "thd1k_l", "THD", "%" }, std::tuple { "width_m", "Stereo width", " dB" }, std::tuple { "trem_m", "Tremolo", " dB" } })
            {
                double low = 1.0e9, high = -1.0e9;
                for (auto& p : used->points) if (p.ok) { low = jmin (low, p.m[reading]); high = jmax (high, p.m[reading]); }
                const auto itself = r.variation[reading];
                if (high - low >= 0.02 && high - low <= 2.0 * itself)
                    x.withinVariation.add (String (what) + " moves by " + number (high - low) + unit + ", which is no more than the normal variation without changing any setting (" + number (itself) + unit + ").");
            }
        x.effects = effectList (x.findings);
        x.name = info.name;
        x.glance = glanceOf (x.findings);
        if (info.isSwitch && info.positions.size() > 2)
        {
            // Several positions: say which one does what
            StringArray lines;
            for (size_t i = 1; i < used->points.size(); ++i)
                if (used->points[0].ok && used->points[i].ok)
                    if (const auto g = glanceOf (describeChange ({ &used->points[0].m, &used->points[i].m }, { info.texts[0], info.texts[i] }, { 0.0f, 1.0f }, Wording::switched, r.variation)); g.isNotEmpty())
                        lines.add (info.texts[i] + " = " + g);
            x.glance = lines.joinIntoString (" | ");
        }
        // Does it bring in everything the plugin does, from nothing?
        const auto& ends = *used;
        if (ends.points.front().ok && ends.points.back().ok && difference (untouched(), r.atStart) > 1.0
            && difference (untouched(), ends.points.front().m) < 0.1 && difference (r.atStart, ends.points.back().m) < 0.3 && r.settings.size() > 1)
            x.glance = info.isSwitch ? "Turns the whole effect on or off" : "Dry/wet: blends in the whole effect";
        if (x.glance.isEmpty()) x.glance = x.findings.empty() ? "No effect found with these tests" : "Only tiny changes";
        if (measured < 2)                x.glance = "Not measured: " + (problem.isNotEmpty() ? problem + " during the test" : String ("the tests failed"));
        else if (problem.isNotEmpty())   x.glance << " (partly measured: " << problem << ")";
        if (measured < 2) {}
        else if (std::none_of (x.findings.begin(), x.findings.end(), [] (auto& f) { return ! f.tiny; }))
            x.notes.add (x.findings.empty() ? "No effect found with these tests." : "No clearly audible effect found with these tests, only the tiny changes listed.");
        if (used->points.front().ok && difference (untouched(), used->points.front().m) < 0.1 && difference (untouched(), r.atStart) > 1.0)
            x.notes.add ("At " + (info.isSwitch ? "\"" + info.texts.front() + "\"" : info.texts.front()) + " the output is identical to the input (with the other settings at their starting positions).");
        if (info.doubt.isNotEmpty()) x.notes.add (info.doubt);

        if (working != nullptr && ! r.workingIsStart)
        {
            const auto first = describeRun (r, *alone);
            const auto clear = [] (const std::vector<Finding>& f, const String& kind) { return std::any_of (f.begin(), f.end(), [&] (auto& i) { return ! i.tiny && i.kind == kind; }); };
            const auto others = valuesText (r.working, k);
            StringArray onlyWorking, onlyAlone;
            for (auto& f : x.findings) if (! f.tiny && f.effect.isNotEmpty() && ! clear (first, f.kind)) onlyWorking.addIfNotAlreadyThere (f.effect);
            for (auto& f : first) if (! f.tiny && ! clear (x.findings, f.kind)) onlyAlone.addIfNotAlreadyThere (f.text);
            if (others.size() > 0 && measured >= 2)
            {
                x.notes.add ("Tested with the main effect working (" + joined (others) + ").");
                if (onlyWorking.size() > 0) x.notes.add ("At the plugin's starting settings this part doesn't show: " + joined (onlyWorking) + ".");
                if (onlyAlone.size() > 0)   x.notes.add ("At the plugin's starting settings it does this instead: " + onlyAlone.joinIntoString (" "));
            }
        }
        const auto missing = std::count_if (used->points.begin(), used->points.end(), [] (auto& p) { return ! p.ok; });
        for (auto& f : r.failures)
            if (f.settings.size() == 1 && f.settings[0] == k) { x.notes.add ("While testing this setting " + f.what + ", so " + String (missing) + " of its positions could not be measured."); break; }
        e.settings.push_back (x);
    }

    if (r.pairsDropped)
    {
        e.together = r.pairTexts;
        e.togetherGlance = r.pairGlances;
    }
    else
        explainPairs (r, e);
    e.focus = focusOf (r, e);
    e.startGlance = glanceOf (e.beforeTouching, 3);
    if (e.startGlance.isEmpty()) e.startGlance = "No clear change";
    if (e.settings.size() > 1)
        e.basis = ! r.workingFound ? String ("Measured at the starting settings (no setting was found where a main effect clearly works).")
                : r.workingIsStart ? String ("Measured at the starting settings, where the main effect already works.")
                                   : "Measured with the main effect working: " + joined (valuesText (r.working, -1)) + ".";

    if (! r.workingFound)            e.notes.add ("No combination of values was found where a main effect clearly works, so every setting was tested with the others at their starting positions.");
    else if (r.workingIsStart)       e.notes.add ("The plugin's main effect already works at its starting values, so every setting was tested with the others at their starting positions.");
    else if (e.settings.size() > 1)     e.notes.add ("Some settings only matter while the main effect is working. So each one is explained with these values: " + joined (valuesText (r.working, -1)) + ".");
    int varying = 0;
    for (size_t i = 0; i < r.variation.values.size(); ++i) if (r.variation.values[i] > 0.1) ++varying;
    if (varying > 0) e.notes.add ("Some readings change a little by themselves, even when no setting changes: " + joined (varyingKinds (r)) + " (" + String (varying) + " of " + String (r.variation.values.size()) + " readings). Changes no bigger than that are listed as normal variation.");
    if (! r.selfCheck.empty() && wrong.isEmpty()) e.notes.add ("Self-check passed: a built-in effect with known answers measured correctly (" + String (r.selfCheck.size()) + " readings).");
    if (e.repeatability.isNotEmpty()) e.notes.add (e.repeatability);
    e.notes.add ("Test signals: pink noise at -42, -26 and -12 dBFS RMS (gain, EQ, stereo), sines at 100 Hz and 1 kHz (THD, noise), a 1 kHz level ladder from -60 to 0 dBFS (gain reduction, threshold, ratio), level steps (attack and release, 63% times), a sweep (delay, reverb), a chord (modulation) and a voice recording.");
    if (e.settings.size() > 1) e.notes.add ("Settings were tested one at a time and in pairs. Effects that need three or more settings at once may be missed.");
    if (std::any_of (r.settings.begin(), r.settings.end(), [] (auto& k) { return ! k.isSwitch && k.skip.isEmpty(); })) e.notes.add ("Smooth settings were tested every 5% of their range, so something that only happens between two of those points may be missed.");
    for (auto& f : r.failures)
        if (f.settings.empty()) e.notes.add ("While testing a mix of settings " + f.what + ". Those tests were skipped.");
        else if (f.settings.size() == 2) e.notes.add ("While testing " + r.settings[(size_t) f.settings[0]].name + " and " + r.settings[(size_t) f.settings[1]].name + " together, " + f.what + ". That test was skipped.");
    return e;
}

void dropPairs (ScanResult& r, const Explanation& e)
{
    r.pairTexts = e.together;
    r.pairGlances = e.togetherGlance;
    r.pairsDropped = true;
    std::vector<PairRun>().swap (r.pairs);
}

String Explanation::toGlance() const
{
    int widest = 0;
    for (auto& k : settings) widest = jmax (widest, k.name.length());
    widest = jmin (widest, 24) + 3;
    String t;
    t << name << "\n";
    for (auto& w : warnings) t << "WARNING: " << w << "\n";
    t << "At its starting settings: " << startGlance << "\n\n";
    for (auto& k : settings) t << k.name.paddedRight (' ', jmax (widest, k.name.length() + 1)) << k.glance << "\n";
    if (! togetherGlance.isEmpty()) t << "\nTogether:\n";
    for (auto& s : togetherGlance) t << "  " << s << "\n";
    if (! skippedNames.isEmpty()) t << "\nSkipped (not tested): " << skippedNames.joinIntoString (", ") << "\n";
    return t;
}

String Explanation::toText() const
{
    String t;
    const String line = "\n";
    t << name << line << String::repeatedString ("=", name.length()) << line << line;
    for (auto& w : warnings) t << "WARNING: " << w << line << line;
    t << "Amounts are the largest change over the setting's range, compared with 0% (for switches: with the first position)." << line << line;

    const auto list = [&] (const std::vector<Finding>& f, bool tiny)
    {
        for (auto& i : f) if (i.tiny == tiny) t << "  - " << i.text << line;
    };
    const auto any = [] (const std::vector<Finding>& f, bool tiny) { return std::any_of (f.begin(), f.end(), [&] (auto& i) { return i.tiny == tiny; }); };

    t << "AT THE STARTING SETTINGS" << line << "Compared with the input:" << line;
    if (any (beforeTouching, false)) list (beforeTouching, false);
    else t << "  - No clear change found with these tests." << line;
    if (any (beforeTouching, true)) { t << "  Tiny changes:" << line; list (beforeTouching, true); }

    t << line << "CONTROLS" << line;
    for (auto& k : settings)
    {
        t << line << k.title << line;
        list (k.findings, false);
        if (k.effects.isNotEmpty()) t << "  Effects involved: " << k.effects << line;
        for (auto& n : k.notes) t << "  Note: " << n << line;
        if (any (k.findings, true) || ! k.withinVariation.isEmpty()) { t << "  Tiny changes:" << line; list (k.findings, true); }
        for (auto& v : k.withinVariation) t << "  - " << v << line;
    }

    t << line << "INTERACTIONS" << line;
    if (together.isEmpty()) t << "  - No interactions found with these tests." << line;
    for (auto& s : together) t << "  - " << s << line;
    if (! skipped.isEmpty())
    {
        t << line << "SKIPPED CONTROLS" << line;
        for (auto& s : skipped) t << "  - " << s << line;
    }
    t << line << "TEST CONDITIONS" << line;
    for (auto& s : notes) t << "  - " << s << line;
    return t;
}

//==============================================================================
PanelNow panelNow (const Measurement& m, const Measurement& variation)
{
    PanelNow now;
    auto rules = comparedWithDry (m, variation);
    const auto findings = rules.run();
    const auto clear = [&] (const char* kind) { return std::any_of (findings.begin(), findings.end(), [&] (auto& f) { return ! f.tiny && f.kind == kind; }); };

    // Without any sound, or with impossible values in it, there is nothing to trust
    if (clear ("silence") || clear ("silence end") || clear ("broken"))
    {
        now.unmeasured = "gain reduction, THD, level, frequency response";
        return now;
    }

    StringArray unchanged, unmeasured;
    const auto check = [&] (const char* name, bool changes, bool unsure) { if (! changes) (unsure ? unmeasured : unchanged).add (name); };
    check ("gain reduction", clear ("compression"), rules.unsure.reduction);
    check ("THD", clear ("distortion"), rules.unsure.thd);
    check ("level", clear ("volume"), rules.unsure.level);
    now.levelFollowsTone = rules.levelFollowsTone && clear ("tone");
    check ("frequency response", clear ("tone") || clear ("voice tone"), rules.unsure.response);
    now.unchanged = unchanged.joinIntoString (", ");
    now.unmeasured = unmeasured.joinIntoString (", ");

    // When there is no room for everything, the main figure of each change goes before the finer ones
    constexpr auto most = PanelNow::most;
    size_t main = 0, finer = 0;
    StringArray left;
    for (auto& f : findings) if (! f.tiny && ! f.figures.empty() && ++main > most) left.addIfNotAlreadyThere (f.figures[0].label.toLowerCase());
    for (auto& f : findings)
    {
        if (f.tiny || f.figures.empty() || now.readings.size() == most) continue;
        for (size_t i = 0; i < f.figures.size(); ++i)
            if (i == 0 || jmin (main, most) + ++finer <= most) now.readings.push_back (f.figures[i]);
    }
    now.left = left.joinIntoString (", ");

    if (clear ("tone"))
    {
        Graph g;
        g.title = "Frequency response";
        g.unit = "dB";
        g.overFrequency = true;
        Graph::Line line;
        for (int b = 0; b < numBands; ++b)
        {
            line.x.push_back (bandFrequency (b));
            line.y.push_back (jmax (-60.0, m["tone_m_" + two (b)]));
        }
        g.lines.push_back (line);
        now.response = g;
    }
    return now;
}
