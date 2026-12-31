#include "SelfCheck.h"
#include "CodeEffect.h"

#include <array>
#include <complex>
#include <deque>

using namespace juce;

namespace
{
enum Mode { nothing, gain, narrow, balance, shelf, compressor, distortion, hiss, echo, reverb, tremolo, vibrato, modeCount };

constexpr double cubic = 0.4;              // distortion: y = x + 0.4 x^3

IIRCoefficients shelfFilter (double rate) { return IIRCoefficients::makeLowShelf (rate, 200.0, 0.707, 2.0f); }

// The filter's exact response in dB, worked out from its formula
double shelfAt (double f)
{
    const auto c = shelfFilter (Target::rate).coefficients;
    const auto z = std::polar (1.0, -MathConstants<double>::twoPi * f / Target::rate);
    return 20.0 * std::log10 (std::abs (((double) c[0] + (double) c[1] * z + (double) c[2] * z * z) / (1.0 + (double) c[3] * z + (double) c[4] * z * z)));
}

class SelfCheckEffect final : public CodeEffect
{
public:
    String getName() const override { return "SelfCheck"; }
    std::vector<CodeSetting> getSettings() const override { return { { "Mode", 0.0f, modeCount } }; }
    void setSetting (int, float v) override { mode = roundToInt (v * (modeCount - 1)); }

    void prepare (double r) override
    {
        rate = r;
        at = 0;
        reduction = 0;
        random.setSeed (7);
        for (auto& l : line) l.assign (1 << 15, 0.0f);
        for (auto& f : filters) { f.setCoefficients (shelfFilter (r)); f.reset(); }
        peaks.clear();
        for (int ch = 0; ch < 2; ++ch)
            for (size_t i = 0; i < combs[ch].size(); ++i)
            {
                combs[ch][i].assign ((size_t) (r * (0.0297 + 0.0031 * (double) i + 0.0011 * ch)), 0.0f);
                combAt[ch][i] = 0;
            }
    }

    void process (float* l, float* r, int n) override
    {
        for (int i = 0; i < n; ++i, ++at)
        {
            float s[] { l[i], r[i] };
            const auto time = (double) at / rate;
            switch (mode)
            {
                case gain:    s[0] *= 2.0f; s[1] *= 2.0f; break;
                case narrow:  { const auto mid = 0.5f * (s[0] + s[1]), side = 0.25f * (s[0] - s[1]); s[0] = mid + side; s[1] = mid - side; break; }
                case balance: s[1] *= 0.5f; break;
                case shelf:   for (int ch = 0; ch < 2; ++ch) s[ch] = filters[ch].processSingleSampleRaw (s[ch]); break;
                case compressor:
                {
                    // -30 dBFS, 4:1, 10 ms / 100 ms. The highest peak of the last millisecond is the level of a sine
                    const auto now = jmax (std::abs (s[0]), std::abs (s[1]));
                    while (! peaks.empty() && peaks.back().second <= now) peaks.pop_back();
                    peaks.push_back ({ at, now });
                    while (peaks.front().first < at - 48) peaks.pop_front();
                    const auto wanted = jmax (0.0, Decibels::gainToDecibels ((double) peaks.front().second, -200.0) + 30.0) * 0.75;
                    reduction += (wanted - reduction) * (1.0 - std::exp (-1.0 / (rate * (wanted > reduction ? 0.010 : 0.100))));
                    for (auto& x : s) x *= (float) Decibels::decibelsToGain (-reduction);
                    break;
                }
                case distortion: for (auto& x : s) x += (float) cubic * x * x * x; break;
                case hiss:       for (auto& x : s) x += (random.nextFloat() * 2.0f - 1.0f) * 0.001f * 1.7320508f; break; // -60 dBFS RMS
                case echo:
                    for (int ch = 0; ch < 2; ++ch) { const auto x = s[ch]; s[ch] += 0.25f * read (ch, 0.3 * rate); line[ch][index (0)] = x; }
                    break;
                case reverb:     // combs that all fade by 60 dB in 0.8 s
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        float sum = 0;
                        for (size_t c = 0; c < combs[ch].size(); ++c)
                        {
                            auto& comb = combs[ch][c];
                            auto& p = combAt[ch][c];
                            const auto old = comb[p];
                            sum += old;
                            comb[p] = s[ch] + old * (float) std::pow (10.0, -3.0 * (double) comb.size() / rate / 0.8);
                            p = (p + 1) % comb.size();
                        }
                        s[ch] += 0.05f * sum;
                    }
                    break;
                case tremolo:    for (auto& x : s) x *= (float) Decibels::decibelsToGain (1.5 * std::sin (MathConstants<double>::twoPi * 4.0 * time)); break;
                case vibrato:    // 5 Hz, 20 cents from lowest to highest
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        line[ch][index (0)] = s[ch];
                        s[ch] = read (ch, 40.0 + 0.0057930 * rate / (MathConstants<double>::twoPi * 5.0) * std::sin (MathConstants<double>::twoPi * 5.0 * time));
                    }
                    break;
                default: break;
            }
            l[i] = s[0];
            r[i] = s[1];
        }
    }

private:
    size_t index (int64 back) const { return (size_t) ((at - back) & ((1 << 15) - 1)); }
    float read (int ch, double delay) const
    {
        const auto whole = (int64) delay;
        const auto part = (float) (delay - (double) whole);
        return line[ch][index (whole)] * (1.0f - part) + line[ch][index (whole + 1)] * part;
    }

    double rate = 48000, reduction = 0;
    int mode = 0;
    int64 at = 0;
    std::vector<float> line[2];
    SingleThreadedIIRFilter filters[2];
    std::deque<std::pair<int64, float>> peaks;
    std::array<std::vector<float>, 12> combs[2];
    std::array<size_t, 12> combAt[2] {};
    Random random;
};
} // namespace

REGISTER_EFFECT (SelfCheckEffect)

//==============================================================================
int SelfCheck::numModes() { return modeCount; }

std::vector<SelfCheckItem> SelfCheck::judge (const std::vector<Measurement>& m)
{
    std::vector<SelfCheckItem> all;
    const auto check = [&] (const char* what, const char* unit, Mode mode, const char* reading, double expected, double allowed)
    {
        const auto measured = m[(size_t) mode][reading];
        all.push_back ({ what, unit, expected, measured, allowed, std::abs (measured - expected) <= allowed });
    };
    check ("gain of an effect that does nothing", "dB", nothing, "gain_m", 0.0, 0.05);
    check ("THD of an effect that does nothing", "%", nothing, "thd1k_l", 0.0, 0.01);
    for (auto* reading : { "gain_q", "gain_m", "gain_l" }) check ("gain", "dB", gain, reading, 6.02, 0.1);
    check ("stereo width", "dB", narrow, "width_m", -6.02, 0.15);
    check ("balance", "dB", balance, "balance_m", 6.02, 0.15);
    check ("EQ (low shelf, 63 Hz)", "dB", shelf, "tone_m_02", shelfAt (bandFrequency (2)), 0.2);
    check ("EQ (low shelf, 202 Hz)", "dB", shelf, "tone_m_07", shelfAt (bandFrequency (7)), 0.2);
    check ("EQ (low shelf, 4 kHz)", "dB", shelf, "tone_m_20", 0.0, 0.1);
    check ("gain reduction", "dB", compressor, "comp", 18.0, 0.4);
    check ("attack", "ms", compressor, "comp_attack", 10.0, 2.5);
    check ("release", "ms", compressor, "comp_release", 100.0, 8.0);
    for (auto [reading, dbfs] : { std::pair { "thd1k_l", -6.0 }, std::pair { "thd100_l", -6.0 } })
    {
        const auto a2 = std::pow (10.0, dbfs / 10.0);
        check ("THD", "%", distortion, reading, 100.0 * (cubic * a2 / 4.0) / (1.0 + 0.75 * cubic * a2), 0.1);
    }
    check ("noise floor", "dBFS", hiss, "hiss_silence", -60.0, 0.5);
    check ("delay level", "dB", echo, "echo_m", -12.04, 0.7);
    check ("delay time", "ms", echo, "echo_ms_m", 300.0, 2.0);
    check ("reverb time", "s", reverb, "reverb_s_m", 0.8, 0.12);
    check ("tremolo", "dB", tremolo, "trem_m", 3.0, 0.3);
    check ("LFO rate", "Hz", tremolo, "trem_hz_m", 4.0, 0.15);
    check ("vibrato", "cents", vibrato, "wobble_m", 20.0, 2.0);
    return all;
}

var SelfCheckItem::toVar() const
{
    auto* o = new DynamicObject();
    o->setProperty ("what", what);
    o->setProperty ("unit", unit);
    o->setProperty ("expected", expected);
    o->setProperty ("measured", measured);
    o->setProperty ("allowed", allowed);
    o->setProperty ("ok", ok);
    return o;
}

SelfCheckItem SelfCheckItem::fromVar (const var& v)
{
    return { v["what"].toString(), v["unit"].toString(), v["expected"], v["measured"], v["allowed"], v["ok"] };
}
