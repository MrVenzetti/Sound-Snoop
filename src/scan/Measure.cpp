#include "Measure.h"

#include <SoundData.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>
#include <complex>
#include <unordered_map>

using namespace juce;
using Complex = std::complex<float>;
using ComplexD = std::complex<double>;

namespace
{
constexpr double rate = Target::rate;
constexpr double twoPi = MathConstants<double>::twoPi;

double toDb (double power, double floorDb = -140.0) { return power > 0 ? jmax (floorDb, 10.0 * std::log10 (power)) : floorDb; }
double fromDb (double db)                           { return std::pow (10.0, db / 20.0); }

// Real FFT. Result has size/2 + 1 bins
std::vector<Complex> spectrum (const float* data, int count, int order)
{
    static std::map<int, std::unique_ptr<dsp::FFT>> engines;
    auto& engine = engines[order];
    if (engine == nullptr)
        engine = std::make_unique<dsp::FFT> (order);
    const auto size = 1 << order;
    std::vector<float> work ((size_t) size * 2, 0.0f);
    std::copy (data, data + jmin (count, size), work.begin());
    engine->performRealOnlyForwardTransform (work.data(), true);
    std::vector<Complex> out ((size_t) size / 2 + 1);
    std::memcpy (out.data(), work.data(), out.size() * sizeof (Complex));
    return out;
}

std::vector<float> inverse (const std::vector<Complex>& bins, int order)
{
    static std::map<int, std::unique_ptr<dsp::FFT>> engines;
    auto& engine = engines[order];
    if (engine == nullptr)
        engine = std::make_unique<dsp::FFT> (order);
    const auto size = 1 << order;
    std::vector<float> work ((size_t) size * 2, 0.0f);
    std::memcpy (work.data(), bins.data(), bins.size() * sizeof (Complex));
    engine->performRealOnlyInverseTransform (work.data());
    work.resize ((size_t) size);
    return work;
}

const std::vector<float>& blackmanHarris (int size)
{
    static std::map<int, std::vector<float>> all;
    auto& w = all[size];
    if (w.empty())
        for (int i = 0; i < size; ++i)
        {
            const auto x = twoPi * i / size;
            w.push_back ((float) (0.35875 - 0.48829 * std::cos (x) + 0.14128 * std::cos (2 * x) - 0.01168 * std::cos (3 * x)));
        }
    return w;
}

double median (std::vector<double> v)
{
    if (v.empty()) return 0.0;
    std::sort (v.begin(), v.end());
    const auto n = v.size();
    return n % 2 != 0 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

double percentile (std::vector<double> v, double p)
{
    if (v.empty()) return 0.0;
    std::sort (v.begin(), v.end());
    return v[(size_t) (p * (double) (v.size() - 1))];
}

AudioBuffer<float> toneBuffer (double seconds)
{
    AudioBuffer<float> b (2, (int) (seconds * rate));
    b.clear();
    return b;
}

// Strength and phase of one frequency around one moment, using a smooth window
struct Probe
{
    Probe (double f, double windowSeconds) : size ((int) (windowSeconds * rate))
    {
        for (int i = 0; i < size; ++i)
        {
            const auto w = 0.5 - 0.5 * std::cos (twoPi * (i + 0.5) / size);
            table.push_back (std::polar (2.0 * w / (0.5 * size), -twoPi * f * i / rate));
        }
    }

    ComplexD at (const float* data, int start) const
    {
        ComplexD sum;
        for (int i = 0; i < size; ++i)
            sum += table[(size_t) i] * (double) data[start + i];
        return sum;
    }

    // The same for a slightly different frequency, so a tone whose pitch moves can be followed
    ComplexD retuned (const float* data, int start, double shiftHz) const
    {
        ComplexD sum, phase = 1.0;
        const auto turn = std::polar (1.0, -twoPi * shiftHz / rate);
        for (int i = 0; i < size; ++i)
        {
            sum += table[(size_t) i] * phase * (double) data[start + i];
            phase *= turn;
        }
        return sum;
    }

    int size;
    std::vector<ComplexD> table;
};
} // namespace

double bandFrequency (int band)      { return 40.0 * std::pow (2.0, band / 3.0); }

//==============================================================================
const StringArray& Measurement::names()
{
    static const auto all = []
    {
        StringArray n;
        auto number = [] (int i) { return String (i).paddedLeft ('0', 2); };
        for (auto* l : levelNames)
        {
            const String s = String ("_") + l;
            for (auto* base : { "gain", "width", "balance", "leak", "thd100", "thd1k", "rough", "hiss", "echo", "echo_ms", "echo_count",
                                "reverb", "reverb_s", "trem", "trem_hz", "wobble", "wobble_hz", "pan", "pan_hz", "sweep", "sweep_hz",
                                "voice_gain", "voice_range" })
                n.add (base + s);
            for (int b = 0; b < numBands; ++b)      n.add ("tone" + s + "_" + number (b));
            for (int b = 0; b < numVoiceBands; ++b) n.add ("voice_tone" + s + "_" + String (b));
        }
        for (int i = 0; i <= 10; ++i) n.add ("curve_" + number (i));
        n.addArray ({ "comp", "comp_noise", "comp_memory", "comp_attack", "comp_release", "hiss_silence",
                      "delay_ms", "side_delay_ms", "flipped", "broken" });
        return n;
    }();
    return all;
}

int Measurement::index (const String& name)
{
    static const auto lookup = []
    {
        std::unordered_map<String, int> m;
        for (int i = 0; i < names().size(); ++i) m[names()[i]] = i;
        return m;
    }();
    const auto found = lookup.find (name);
    jassert (found != lookup.end());
    return found->second;
}

var Measurement::toVar (bool compact) const
{
    if (compact)
    {
        Array<var> list;
        for (auto v : values) list.add (std::round (v * 1000.0) / 1000.0);
        return list;
    }
    auto* o = new DynamicObject();
    for (int i = 0; i < names().size(); ++i)
        o->setProperty (Identifier (names()[i]), std::round (values[(size_t) i] * 10000.0) / 10000.0);
    return o;
}

Measurement Measurement::fromVar (const var& v)
{
    Measurement m;
    if (auto* list = v.getArray())
    {
        for (int i = 0; i < jmin (list->size(), names().size()); ++i) m.values[(size_t) i] = list->getReference (i);
        return m;
    }
    for (int i = 0; i < names().size(); ++i)
        m.values[(size_t) i] = v.getProperty (Identifier (names()[i]), 0.0);
    return m;
}

//==============================================================================
Measurer::Measurer()
{
    // Pink noise, left and right unrelated, the same every time
    Random random (12345);
    pink.setSize (2, (int) (rate * 4.0));
    for (int ch = 0; ch < 2; ++ch)
    {
        double b[7] {};
        double power = 0;
        auto* d = pink.getWritePointer (ch);
        for (int i = 0; i < pink.getNumSamples(); ++i)
        {
            const auto w = random.nextDouble() * 2.0 - 1.0;
            b[0] = 0.99886 * b[0] + w * 0.0555179; b[1] = 0.99332 * b[1] + w * 0.0750759; b[2] = 0.96900 * b[2] + w * 0.1538520;
            b[3] = 0.86650 * b[3] + w * 0.3104856; b[4] = 0.55000 * b[4] + w * 0.5329522; b[5] = -0.7616 * b[5] - w * 0.0168980;
            d[i] = (float) (b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362);
            b[6] = w * 0.115926;
            power += d[i] * d[i];
        }
        pink.applyGain (ch, 0, pink.getNumSamples(), (float) (1.0 / std::sqrt (power / pink.getNumSamples())));
    }

    // Short rising sweep, 30 Hz to 21 kHz
    const auto n = (int) (rate * 0.25);
    const auto k = std::log (21000.0 / 30.0);
    for (int i = 0; i < n; ++i)
    {
        const auto t = (double) i / n;
        const auto fade = jmin (1.0, i / 480.0, (n - i) / 96.0);
        chirp.push_back ((float) (fade * std::sin (twoPi * 30.0 * 0.25 / k * (std::exp (t * k) - 1.0))));
    }

    // About 3.5 s of speech from where it starts, at the measuring rate, peak = 1
    AudioFormatManager formats;
    formats.registerBasicFormats();
    if (std::unique_ptr<AudioFormatReader> reader { formats.createReaderFor (std::make_unique<MemoryInputStream> (SoundData::voice_speaking_wav, (size_t) SoundData::voice_speaking_wavSize, false)) })
    {
        const auto len = (int) reader->lengthInSamples;
        AudioBuffer<float> in (1, len + 8);
        in.clear();
        reader->read (&in, 0, len, 0, true, false);
        const auto peak = in.getMagnitude (0, len);
        int first = 0;
        while (first < len && std::abs (in.getSample (0, first)) < peak * 0.05f) ++first;
        const auto ratio = reader->sampleRate / rate;
        const auto outLen = jmin ((int) (3.5 * rate), (int) ((len - first) / ratio) - 8);
        voice.setSize (2, outLen);
        LagrangeInterpolator().process (ratio, in.getReadPointer (0, first), voice.getWritePointer (0), outLen);
        voice.copyFrom (1, 0, voice, 0, 0, outLen);
        voice.applyGain (1.0f / jmax (0.0001f, voice.getMagnitude (0, outLen)));
    }
}

AudioBuffer<float> Measurer::run (Target& t, const AudioBuffer<float>& input)
{
    // Extra room at the end, so results can be lined up when the effect delays the sound
    AudioBuffer<float> b (2, input.getNumSamples() + jmax (0, latency));
    b.clear();
    for (int ch = 0; ch < 2; ++ch)
        b.copyFrom (ch, 0, input, ch, 0, input.getNumSamples());
    t.clearMemory();
    t.process (b);

    AudioBuffer<float> out (2, input.getNumSamples());
    for (int ch = 0; ch < 2; ++ch)
    {
        out.copyFrom (ch, 0, b, ch, jmax (0, latency), input.getNumSamples());
        auto* d = out.getWritePointer (ch);
        for (int i = 0; i < out.getNumSamples(); ++i)
            if (! std::isfinite (d[i]) || std::abs (d[i]) > 1.0e6f)
            {
                d[i] = 0.0f;
                broken = true;
            }
    }
    return out;
}

Measurement Measurer::measure (Target& t, const std::vector<float>& settingValues)
{
    Measurement m;
    broken = false;
    t.begin (settingValues);
    impulse (t, m); // first: it finds the delay used to line up the other tests
    noise (t, m);
    movement (t, m);
    curve (t, m);
    tones (t, m);
    voiceTest (t, m);

    // Strong tones that don't belong (aliasing, ring modulation) beat against the test chord, which looks like
    // vibrato or tremolo. Real movement hardly adds any to a steady tone, so then the movement can't be believed
    for (auto* l : levelNames)
        if (const auto s = String ("_") + l; m["rough" + s] > 10.0)
            for (auto* name : { "trem", "pan", "wobble", "sweep" }) m.at (name + s) = m.at (String (name) + "_hz" + s) = 0.0;

    m.at ("broken") = broken ? 1.0 : 0.0;
    for (auto& v : m.values)
        if (! std::isfinite (v)) v = 0.0;
    return m;
}

//==============================================================================
// Echo, reverb and delays: a short sweep, turned into the effect's reaction to a single click
void Measurer::impulse (Target& t, Measurement& m)
{
    constexpr int order = 18, size = 1 << order;
    const double levels[] { -34.0, -16.0, -4.0 };
    static std::vector<Complex> dry;
    if (dry.empty())
        dry = spectrum (chirp.data(), (int) chirp.size(), order);

    latency = 0;
    const auto listen = (int) (rate * 4.4);
    for (int level : { 1, 0, 2 })
    {
        const String s = String ("_") + levelNames[(size_t) level];
        AudioBuffer<float> in (2, listen);
        in.clear();
        const auto g = (float) fromDb (levels[level]);
        for (int ch = 0; ch < 2; ++ch)
            in.copyFrom (ch, 0, chirp.data(), (int) chirp.size(), g);
        const auto keep = latency;
        latency = 0;
        const auto out = run (t, in);
        latency = keep;

        // A centred sound went in. What differs between left and right, apart from their volumes?
        double ll = 0, rr = 0, lr = 0;
        for (int i = 0; i < listen; ++i)
        {
            const double l = out.getSample (0, i), r = out.getSample (1, i);
            ll += l * l; rr += r * r; lr += l * r;
        }
        m.at ("leak" + s) = ll + rr > 0 ? toDb ((ll * rr - lr * lr) / jmax (1.0e-20, jmax (ll, rr)) / (ll + rr), -80.0) : -80.0;

        // Is there really sound left after the input has stopped? (A compressor can smear the result below)
        double during = 0, after = 0;
        std::vector<double> atEnd (500, 0.0);  // per millisecond
        const auto stop = (level == 1 ? 0 : latency) + (int) chirp.size() + 400;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < listen; ++i)
            {
                const auto e = (double) out.getSample (ch, i) * out.getSample (ch, i);
                if (i < stop) during += e;
                else          after += e;
                if (i >= listen - 24000) atEnd[(size_t) (i - listen + 24000) / 48] += e;
            }
        after -= median (atEnd) * (listen - stop) / 48.0; // steady noise. The median, so that a late repeat isn't taken for it
        const auto somethingFollows = after > during * 1.0e-5;

        std::vector<float> ir[2];
        for (int ch = 0; ch < 2; ++ch)
        {
            auto wet = spectrum (out.getReadPointer (ch), listen, order);
            for (int i = 0; i <= size / 2; ++i)
            {
                const auto f = i * rate / size;
                // Lows ring for long in any filter, which could pass for an echo, so leave them out
                auto fade = jlimit (0.0, 1.0, (f - 200.0) / 400.0) * jlimit (0.0, 1.0, (19500.0 - f) / 3000.0);
                fade = fade * fade * (3.0 - 2.0 * fade);
                const auto d = dry[(size_t) i] * g;
                wet[(size_t) i] = fade <= 0 ? Complex() : wet[(size_t) i] * std::conj (d) / jmax (1.0e-9f, std::norm (d)) * (float) fade;
            }
            ir[ch] = inverse (wet, order);
        }

        const auto searchEnd = (int) (rate * 4.0);
        double top = 0, topOf[2] {};
        int where = 0, whereOf[2] {};
        for (int i = 0; i < searchEnd; ++i)
            for (int ch = 0; ch < 2; ++ch)
            {
                const auto e = std::abs ((double) ir[ch][(size_t) i]);
                if (e > topOf[ch]) { topOf[ch] = e; whereOf[ch] = i; }
                if (e > top)       { top = e; where = i; }
            }
        m.at ("echo" + s) = m.at ("reverb" + s) = -100.0;
        if (top < 1.0e-6)
            continue; // no sound comes out

        // The direct sound is the first arrival that is nearly as strong as the strongest
        auto firstArrival = [&] (int ch, int limit)
        {
            for (int i = 0; i < limit; ++i)
                if (std::abs (ir[ch][(size_t) i]) > topOf[ch] * 0.25)
                {
                    int best = i;
                    for (int j = i; j < jmin (searchEnd, i + 48); ++j)
                        if (std::abs (ir[ch][(size_t) j]) > std::abs (ir[ch][(size_t) best])) best = j;
                    return best;
                }
            return limit;
        };
        const auto louder = topOf[0] >= topOf[1] ? 0 : 1;
        const auto direct = firstArrival (louder, where);
        if (level == 1)
        {
            latency = direct;
            m.at ("delay_ms") = (direct - t.getLatency()) * 1000.0 / rate;
            m.at ("flipped") = ir[louder][(size_t) direct] < 0 ? 1.0 : 0.0;
            if (jmin (topOf[0], topOf[1]) > top * 0.03)
                m.at ("side_delay_ms") = (firstArrival (1, whereOf[1]) - firstArrival (0, whereOf[0])) * 1000.0 / rate;
        }

        if (! somethingFollows)
            continue;

        // Energy per millisecond after the direct sound
        const auto ms = (int) (rate / 1000.0);
        std::vector<double> e;
        double directEnergy = 0;
        for (int n = direct - 5 * ms; n < direct + 5 * ms; ++n)
        {
            const auto i = (size_t) ((n + size) % size); // ringing before time 0 sits at the end
            directEnergy += (double) ir[0][i] * ir[0][i] + (double) ir[1][i] * ir[1][i];
        }
        for (int start = direct + 8 * ms; start + ms < searchEnd; start += ms)
        {
            double sum = 0;
            for (int i = start; i < start + ms; ++i)
                sum += (double) ir[0][(size_t) i] * ir[0][(size_t) i] + (double) ir[1][(size_t) i] * ir[1][(size_t) i];
            e.push_back (sum);
        }
        if (e.size() < 1000)
            continue;
        // Whatever is still there at the very end is steady noise, not a tail. The median, so that a repeat that
        // happens to fall there doesn't count as noise
        const auto noiseFloor = median (std::vector<double> (e.end() - 300, e.end()));
        double tail = 0;
        for (auto& v : e)
        {
            v = v > jmax (noiseFloor * 4.0, directEnergy * 3.0e-10) ? v - noiseFloor : 0.0;
            tail += v;
        }
        if (tail <= directEnergy * 1.0e-6)
            continue;

        // Separate repeats sit in few places; a reverb is spread out evenly
        auto isRepeat = [&] (size_t i) // stands well above what is around it
        {
            double around = 0;
            int n = 0;
            for (int j = (int) i - 20; j <= (int) i + 20; ++j)
                if (std::abs (j - (int) i) > 4 && isPositiveAndBelow (j, (int) e.size())) { around += e[(size_t) j]; ++n; }
            return e[i] > 12.0 * around / jmax (1, n);
        };
        auto cluster = [&] (size_t i)
        {
            double sum = 0;
            for (int j = jmax (0, (int) i - 3); j <= jmin ((int) e.size() - 1, (int) i + 3); ++j) sum += e[(size_t) j];
            return sum;
        };
        double strongest = 0, inRepeats = 0;
        size_t strongestAt = 0;
        std::vector<std::pair<size_t, double>> repeats;
        for (size_t i = 0; i < e.size(); ++i)
        {
            const auto isTop = e[i] > 0 && (i == 0 || e[i] >= e[i - 1]) && (i + 1 == e.size() || e[i] > e[i + 1]);
            if (! isTop || ! isRepeat (i)) continue;
            const auto c = cluster (i);
            repeats.push_back ({ i, c });
            inRepeats += c;
            if (c > strongest) { strongest = c; strongestAt = i; }
        }
        if (strongest > 0 && inRepeats > tail * 0.1)
        {
            m.at ("echo" + s) = toDb (strongest / directEnergy, -100.0);
            m.at ("echo_ms" + s) = (double) strongestAt + 8.5;
            int count = 0;
            for (auto& r : repeats) if (r.second > strongest * 0.003) ++count;
            m.at ("echo_count" + s) = count;
        }
        const auto smooth = jmax (0.0, tail - inRepeats);
        if (smooth > tail * 0.1)
        {
            // Length: time to fall by 60 dB, from the slope between -5 and -25 dB
            double left = tail;
            int a = -1, b = -1;
            for (size_t i = 0; i < e.size(); ++i)
            {
                left -= e[i];
                if (a < 0 && left < tail * 0.316) a = (int) i;
                if (b < 0 && left < tail * 0.00316) { b = (int) i; break; }
            }
            const auto seconds = a >= 0 && b > a ? (b - a) * 3.0 / 1000.0 : 0.0;
            if (seconds >= 0.06)
            {
                m.at ("reverb" + s) = toDb (smooth / directEnergy, -100.0);
                m.at ("reverb_s" + s) = seconds;
            }
        }
    }
}

//==============================================================================
// Volume, tone and stereo: noise that is different left and right, compared bin by bin with what came out
void Measurer::noise (Target& t, Measurement& m)
{
    constexpr int order = 14, size = 1 << order, hop = size / 4;
    const double levels[] { -42.0, -26.0, -12.0 };
    static const auto window = [] { std::vector<float> w; for (int i = 0; i < size; ++i) w.push_back ((float) (0.5 - 0.5 * std::cos (twoPi * i / size))); return w; }();
    const auto start = (int) (rate * 0.6);

    auto frames = [&] (const AudioBuffer<float>& b, int ch)
    {
        std::vector<std::vector<Complex>> all;
        std::vector<float> f ((size_t) size);
        for (int pos = start; pos + size <= b.getNumSamples(); pos += hop)
        {
            FloatVectorOperations::multiply (f.data(), b.getReadPointer (ch, pos), window.data(), size);
            all.push_back (spectrum (f.data(), size, order));
        }
        return all;
    };
    static std::vector<std::vector<Complex>> dry[2];
    if (dry[0].empty())
        for (int ch = 0; ch < 2; ++ch) dry[ch] = frames (pink, ch);

    for (size_t level = 0; level < 3; ++level)
    {
        const String s = String ("_") + levelNames[level];
        const auto g = fromDb (levels[level]);
        AudioBuffer<float> in (pink);
        in.applyGain ((float) g);
        const auto out = run (t, in);
        const std::vector<std::vector<Complex>> wet[2] { frames (out, 0), frames (out, 1) };

        // power per band: middle -> middle and sides -> sides
        std::vector<double> mm, ss;
        for (int band = 0; band < numBands; ++band)
        {
            const auto centre = bandFrequency (band);
            const auto lo = (int) std::ceil (centre * std::pow (2.0, -1.0 / 6.0) * size / rate);
            const auto hi = jmin (size / 2 - 1, (int) (centre * std::pow (2.0, 1.0 / 6.0) * size / rate));
            double p[2] {};
            for (int i = lo; i <= hi; ++i)
            {
                // Solve out = H * in for the 2x2 matrix H from averages over all frames
                ComplexD a, b, d, x[2][2];
                for (size_t f = 0; f < dry[0].size(); ++f)
                {
                    const ComplexD l (dry[0][f][(size_t) i]), r (dry[1][f][(size_t) i]);
                    a += std::norm (l); d += std::norm (r); b += l * std::conj (r);
                    for (int o = 0; o < 2; ++o)
                    {
                        const ComplexD y (wet[o][f][(size_t) i]);
                        x[o][0] += y * std::conj (l);
                        x[o][1] += y * std::conj (r);
                    }
                }
                const auto det = a * d - b * std::conj (b);
                ComplexD h[2][2];
                for (int o = 0; o < 2; ++o)
                {
                    h[o][0] = (x[o][0] * d - x[o][1] * std::conj (b)) / det / g;
                    h[o][1] = (x[o][1] * a - x[o][0] * b) / det / g;
                }
                p[0] += std::norm (0.5 * (h[0][0] + h[0][1] + h[1][0] + h[1][1]));
                p[1] += std::norm (0.5 * (h[0][0] - h[0][1] - h[1][0] + h[1][1]));
            }
            const auto n = (double) (hi - lo + 1);
            mm.push_back (toDb (p[0] / n, -100)); ss.push_back (toDb (p[1] / n, -100));
        }

        const auto gain = median (mm);
        m.at ("gain" + s) = gain;
        for (int band = 0; band < numBands; ++band)
            m.at ("tone" + s + "_" + String (band).paddedLeft ('0', 2)) = jmax (-80.0, mm[(size_t) band] - gain);

        std::vector<double> width;
        for (size_t band = 0; band < numBands; ++band)
            width.push_back (jlimit (-80.0, 80.0, ss[band] - mm[band]));
        m.at ("width" + s) = median (width);

        // Balance: left against right power in every area, for the same noise
        std::vector<double> balance;
        for (int band = 0; band < numBands; ++band)
        {
            double power[2][2] {};
            const auto lo = (size_t) std::ceil (bandFrequency (band) * std::pow (2.0, -1.0 / 6.0) * size / rate);
            const auto hi = (size_t) jmin (size / 2 - 1, (int) (bandFrequency (band) * std::pow (2.0, 1.0 / 6.0) * size / rate));
            for (int ch = 0; ch < 2; ++ch)
                for (size_t f = 0; f < dry[0].size(); ++f)
                    for (auto i = lo; i <= hi; ++i)
                    {
                        power[0][ch] += std::norm (dry[ch][f][i]);
                        power[1][ch] += std::norm (wet[ch][f][i]);
                    }
            balance.push_back (jlimit (-80.0, 80.0, toDb (power[1][0]) - toDb (power[1][1]) - toDb (power[0][0]) + toDb (power[0][1])));
        }
        m.at ("balance" + s) = median (balance);
    }
    m.at ("comp_noise") = m["gain_q"] - m["gain_l"];
}

//==============================================================================
// Compression: how much, and how fast
void Measurer::curve (Target& t, Measurement& m)
{
    constexpr double f = 1000.0;
    {
        const auto step = (int) (rate * 0.4);
        AudioBuffer<float> in (2, step * 11);
        for (int i = 0; i < in.getNumSamples(); ++i)
        {
            const auto v = (float) (fromDb (-60.0 + 6.0 * (i / step)) * std::sin (twoPi * f * i / rate));
            in.setSample (0, i, v);
            in.setSample (1, i, v);
        }
        const auto out = run (t, in);
        static const Probe probe (f, 0.15);
        for (int k = 0; k <= 10; ++k)
        {
            const auto at = step * (k + 1) - probe.size - 200;
            const auto power = 0.5 * (std::norm (probe.at (out.getReadPointer (0), at)) + std::norm (probe.at (out.getReadPointer (1), at)));
            m.at ("curve_" + String (k).paddedLeft ('0', 2)) = toDb (power, -160.0) - (-60.0 + 6.0 * k);
        }
        m.at ("comp") = m["curve_02"] - m["curve_09"];
    }
    {
        // Quiet, loud, quiet
        const auto t0 = (int) (rate * 0.6), t1 = (int) (rate * 1.8), end = (int) (rate * 3.8);
        const auto quiet = fromDb (-40.0), loud = fromDb (-6.0);
        AudioBuffer<float> in (2, end);
        for (int i = 0; i < end; ++i)
        {
            const auto v = (float) ((i >= t0 && i < t1 ? loud : quiet) * std::sin (twoPi * f * i / rate));
            in.setSample (0, i, v);
            in.setSample (1, i, v);
        }
        const auto out = run (t, in);
        static const Probe probe (f, 0.003);
        auto gainAt = [&] (int centre)
        {
            const auto at = jlimit (0, end - probe.size, centre - probe.size / 2);
            const auto o = 0.5 * (std::norm (probe.at (out.getReadPointer (0), at)) + std::norm (probe.at (out.getReadPointer (1), at)));
            return toDb (o, -160.0) - toDb (std::norm (probe.at (in.getReadPointer (0), at)), -160.0);
        };
        auto average = [&] (int from, int to)
        {
            double sum = 0; int n = 0;
            for (int i = from; i < to; i += 480) { sum += gainAt (i); ++n; }
            return sum / n;
        };
        const auto msec = (int) (rate / 1000.0);
        const auto before = average (t0 - 100 * msec, t0 - 10 * msec), held = average (t1 - 200 * msec, t1 - 10 * msec);
        const auto after = average (end - 200 * msec, end - 10 * msec);
        const auto justAfter = gainAt (t1 + 3 * msec), justIn = gainAt (t0 + 3 * msec);
        m.at ("comp_memory") = after - justAfter;

        m.at ("comp_attack") = m.at ("comp_release") = -1.0;
        auto timeUntil = [&] (int from, int limit, double startGain, double endGain)
        {
            const auto target = startGain + 0.632 * (endGain - startGain);
            for (int i = from + 2 * msec; i < limit; i += msec / 4)
                if ((endGain > startGain) == (gainAt (i) > target))
                    return (double) (i - from) / msec;
            return -1.0;
        };
        // Timing means nothing while echoes or movement change the volume too
        const auto disturbed = m["echo_m"] > -50.0 || m["reverb_m"] > -50.0 || m["trem_m"] > 1.0;
        if (disturbed)
            m.at ("comp_memory") = 0.0;
        else if (std::abs (after - justAfter) > 0.5)
        {
            m.at ("comp_release") = timeUntil (t1, end - 10 * msec, held, after);
            // Starts from the quiet gain, or the first moment's when it overshoots; "0" = faster than 2 ms
            if (std::abs (justIn - held) > 0.3 * std::abs (before - held))
                m.at ("comp_attack") = timeUntil (t0, t1, before, held);
            else
                m.at ("comp_attack") = 0.0;
        }
    }
}

//==============================================================================
// Distortion and noise: steady tones. Anything that wasn't in the tone was added
void Measurer::tones (Target& t, Measurement& m)
{
    constexpr int order = 16, size = 1 << order;
    const double levels[] { -40.0, -20.0, -6.0 };
    const auto& window = blackmanHarris (size);
    const auto windowPower = [&] { double p = 0; for (auto w : window) p += w * w; return p; }();

    // Echoes of the tone's start must have died away before measuring
    const auto lead = m["echo_m"] > -70.0 || m["reverb_m"] > -70.0 ? jlimit (3.0, 6.0, m["reverb_s_m"] * 2.0) : 1.0;
    for (size_t level = 0; level < 3; ++level)
    {
        const String s = String ("_") + levelNames[level];
        double roughest = 0, hiss = -140.0;
        for (const bool low : { true, false })
        {
            const auto binOfTone = (int) std::round ((low ? 100.0 : 1000.0) * size / rate);
            const auto f = binOfTone * rate / size;
            auto in = toneBuffer (lead + size / rate);
            for (int i = 0; i < in.getNumSamples(); ++i)
            {
                const auto v = (float) (fromDb (levels[level]) * std::sin (twoPi * f * i / rate));
                in.setSample (0, i, v);
                in.setSample (1, i, v);
            }
            const auto out = run (t, in);

            std::vector<double> power ((size_t) size / 2 + 1, 0.0);
            std::vector<float> frame ((size_t) size);
            for (int ch = 0; ch < 2; ++ch)
            {
                FloatVectorOperations::multiply (frame.data(), out.getReadPointer (ch, in.getNumSamples() - size), window.data(), size);
                const auto bins = spectrum (frame.data(), size, order);
                for (size_t i = 0; i < power.size(); ++i) power[i] += 0.5 * std::norm (bins[i]);
            }
            auto around = [&] (int bin)
            {
                double sum = 0;
                for (int i = jmax (0, bin - 5); i <= jmin (size / 2, bin + 5); ++i) sum += power[(size_t) i];
                return sum;
            };
            const auto fundamental = around (binOfTone);

            // What lies between the harmonics, in small groups
            const auto away = (int) (30.0 * size / rate);
            const auto top = (int) (20000.0 * size / rate);
            double residual = 0, rough = 0;
            for (int from = (int) (30.0 * size / rate); from < top;)
            {
                const auto to = jmin (top, jmax (from + 60, (int) (from * 1.26)));
                std::vector<double> group;
                for (int i = from; i < to; ++i)
                {
                    const auto nearest = (int) std::round ((double) i / binOfTone) * binOfTone;
                    if (std::abs (i - nearest) > away) group.push_back (power[(size_t) i]);
                }
                if (group.size() >= 10)
                {
                    double sum = 0;
                    for (auto p : group) sum += p;
                    // Hiss is spread evenly (its middle value is 0.69 of its average); extra tones stick out
                    const auto even = jmin (sum, median (group) / 0.65 * (double) group.size());
                    const auto fill = (double) (to - from) / (double) group.size();
                    residual += even * fill;
                    rough += sum > 2.0 * even ? sum - even : 0.0;
                }
                from = to;
            }

            // Harmonics, without the hiss that lies underneath them
            double harmonics = 0;
            for (int h = 2; h <= 20 && h * binOfTone < size / 2 - 40; ++h)
            {
                const auto bin = h * binOfTone;
                double under = 0; // hiss around it, for the same number of bins
                for (int i = 8; i < 38; ++i) under += (power[(size_t) (bin - i)] + power[(size_t) jmin (size / 2, bin + i)]) * 11.0 / 60.0;
                if (const auto here = around (bin); here > under * 4.0) harmonics += here - under;
            }
            const auto toPercent = [&] (double p) { return fundamental > 1.0e-12 ? 100.0 * std::sqrt (p / fundamental) : 0.0; };
            m.at ((low ? "thd100" : "thd1k") + s) = toPercent (harmonics);
            roughest = jmax (roughest, toPercent (rough));
            // Power of a real signal: both halves of the spectrum
            hiss = low ? toDb (2.0 * residual / (windowPower * size)) : jmin (hiss, toDb (2.0 * residual / (windowPower * size)));
        }
        m.at ("rough" + s) = roughest;
        m.at ("hiss" + s) = hiss;
    }

    const auto out = run (t, toneBuffer (1.5));
    double power = 0;
    const auto from = (int) (rate * 0.5);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = from; i < out.getNumSamples(); ++i)
            power += 0.5 * out.getSample (ch, i) * (double) out.getSample (ch, i);
    m.at ("hiss_silence") = toDb (power / (out.getNumSamples() - from));
}

//==============================================================================
// Movement over time: a steady chord, followed for up to 12 seconds
void Measurer::movement (Target& t, Measurement& m)
{
    constexpr std::array<double, 6> f { 150.0, 400.0, 900.0, 2100.0, 4700.0, 9500.0 };
    const double levels[] { -46.0, -30.0, -18.0 };           // per tone
    const double lengths[] { 6.0, 13.0, 6.0 };
    constexpr int hop = 960;                                 // 20 ms
    const auto settle = (int) (rate * 1.0);
    static const std::vector<Probe> probes = [&] { std::vector<Probe> p; for (auto x : f) p.emplace_back (x, x < 200 ? 0.04 : x < 500 ? 0.02 : 0.01); return p; }();

    for (size_t level = 0; level < 3; ++level)
    {
        const String s = String ("_") + levelNames[level];
        auto in = toneBuffer (lengths[level]);
        const auto g = fromDb (levels[level]);
        for (int i = 0; i < in.getNumSamples(); ++i)
        {
            double v = 0;
            for (size_t k = 0; k < f.size(); ++k) v += std::sin (twoPi * f[k] * i / rate + 1.7 * (double) (k * k));
            in.setSample (0, i, (float) (g * v));
            in.setSample (1, i, (float) (g * v));
        }
        const auto out = run (t, in);

        const auto count = (in.getNumSamples() - settle - probes[0].size) / hop;
        std::vector<std::vector<double>> each (f.size(), std::vector<double> ((size_t) count));
        std::vector<double> common ((size_t) count), sides ((size_t) count), pitch ((size_t) count);
        constexpr int apart = 96;                                // 2 ms: short enough to follow fast pitch changes
        for (int n = 0; n < count; ++n)
        {
            double l = 0, r = 0, deviation = 0;
            const auto middle = settle + n * hop + probes[0].size / 2;
            for (const size_t k : { (size_t) 2, (size_t) 3 })
            {
                // Pitch: how fast the phase turns, on the louder side
                ComplexD turned;
                for (int ch = 0; ch < 2; ++ch)
                {
                    const auto at = middle - probes[k].size / 2;
                    turned += probes[k].at (out.getReadPointer (ch), at + apart / 2) * std::conj (probes[k].at (out.getReadPointer (ch), at - apart / 2));
                }
                deviation += 0.5 * std::arg (turned * std::polar (1.0, -twoPi * f[k] * apart / rate)) / (twoPi * f[k] * apart / rate);
            }
            const auto follow = std::abs (deviation) > 0.0015;       // about 2.5 cents
            for (size_t k = 0; k < f.size(); ++k)
            {
                const auto at = middle - probes[k].size / 2;
                const auto look = [&] (int ch) { return follow ? probes[k].retuned (out.getReadPointer (ch), at, f[k] * deviation) : probes[k].at (out.getReadPointer (ch), at); };
                const auto a = look (0), b = look (1);
                const auto pa = toDb (std::norm (a), -160), pb = toDb (std::norm (b), -160);
                each[k][(size_t) n] = toDb (0.5 * (std::norm (a) + std::norm (b)), -160);
                common[(size_t) n] += each[k][(size_t) n] / (double) f.size();
                l += pa / (double) f.size();
                r += pb / (double) f.size();
            }
            sides[(size_t) n] = l - r;
            pitch[(size_t) n] = 1200.0 * std::log2 (jmax (0.1, 1.0 + deviation));
        }

        // Finds a repeating movement: returns its size from lowest to highest and its speed
        const auto seconds = count * hop / rate;
        const auto buildsUp = (m["echo_m"] > -50.0 && m["echo_count_m"] > 1.0) || m["reverb_m"] > -50.0;
        auto regular = [&] (const std::vector<double>& x)
        {
            double mean = 0, total = 0;
            for (auto v : x) mean += v / count;
            for (auto v : x) total += (v - mean) * (v - mean);
            double best = 0, bestHz = 0;
            if (total > 1.0e-9 * count)
                for (double hz = 1.0 / seconds; hz < 14.0; hz += 0.25 / seconds)
                {
                    ComplexD sum;
                    const auto turn = std::polar (1.0, -twoPi * hz * hop / rate);
                    ComplexD phase = 1.0;
                    for (auto v : x) { sum += (v - mean) * phase; phase *= turn; }
                    const auto explained = 2.0 * std::norm (sum) / count / total;
                    if (explained > best) { best = explained; bestHz = hz; }
                }
            // A slow one-way drift also looks like half a wave, so ask for at least about one full turn
            if (best < 0.45) return std::pair { 0.0, 0.0 };
            const auto size = [] (const std::vector<double>& v) { return percentile (v, 0.98) - percentile (v, 0.02); };
            // While repeats pile up, the sound swings by itself, but that comes round only once or twice or dies away
            if (buildsUp)
            {
                const auto half = x.begin() + (std::ptrdiff_t) x.size() / 2;
                // Repeats that outlast the test swing at up to one turn in two repeats
                const auto lasting = (m["echo_count_m"] + 1.0) * m["echo_ms_m"] >= 4000.0;
                if (lasting && bestHz < 500.0 / m["echo_ms_m"]) return std::pair { 0.0, 0.0 };
                if (bestHz * seconds < 3.0 || size ({ half, x.end() }) < 0.75 * size ({ x.begin(), half })) return std::pair { 0.0, 0.0 };
            }
            return std::pair { size (x), bestHz };
        };
        auto store = [&] (const char* name, std::pair<double, double> r)
        {

            m.at (name + s) = r.first;
            m.at (String (name) + "_hz" + s) = r.second;
        };
        store ("trem", regular (common));
        store ("pan", regular (sides));
        store ("wobble", regular (pitch));
        std::pair<double, double> sweep;
        for (auto& tone : each)
        {
            if (median (tone) < levels[level] - 70.0) continue; // this tone is filtered away
            for (size_t n = 0; n < tone.size(); ++n) tone[n] -= common[n];
            if (const auto r = regular (tone); r.first > sweep.first) sweep = r;
        }
        store ("sweep", sweep);
    }
}

//==============================================================================
// The voice recording: some settings only react to a real voice
void Measurer::voiceTest (Target& t, Measurement& m)
{
    if (voice.getNumSamples() < 48000)
        return;
    const double levels[] { -32.0, -14.0, -1.0 };
    constexpr int order = 11, size = 1 << order;
    static const auto window = [] { std::vector<float> w; for (int i = 0; i < size; ++i) w.push_back ((float) (0.5 - 0.5 * std::cos (twoPi * i / size))); return w; }();

    struct Picture { std::vector<double> loudness, bands = std::vector<double> (numVoiceBands, 0.0); double total = 0; };
    auto look = [&] (const AudioBuffer<float>& b)
    {
        Picture p;
        std::vector<float> f ((size_t) size);
        for (int pos = 0; pos + size <= b.getNumSamples(); pos += size / 2)
        {
            double frame = 0;
            for (int ch = 0; ch < 2; ++ch)
            {
                FloatVectorOperations::multiply (f.data(), b.getReadPointer (ch, pos), window.data(), size);
                const auto bins = spectrum (f.data(), size, order);
                for (int i = 3; i < size / 2; ++i)
                {
                    const auto e = (double) std::norm (bins[(size_t) i]);
                    frame += e;
                    const auto band = (int) std::floor (std::log2 (i * rate / size / 125.0) + 0.5);
                    if (isPositiveAndBelow (band, numVoiceBands)) p.bands[(size_t) band] += e;
                }
            }
            p.loudness.push_back (toDb (frame, -100));
            p.total += frame;
        }
        return p;
    };

    for (size_t level = 0; level < 3; ++level)
    {
        const String s = String ("_") + levelNames[level];
        AudioBuffer<float> in (voice);
        in.applyGain ((float) fromDb (levels[level]));
        const auto dry = look (in), wet = look (run (t, in));
        const auto gain = toDb (wet.total) - toDb (dry.total);
        m.at ("voice_gain" + s) = gain;
        for (int b = 0; b < numVoiceBands; ++b)
            m.at ("voice_tone" + s + "_" + String (b)) = toDb (wet.bands[(size_t) b], -100) - toDb (dry.bands[(size_t) b], -100) - gain;

        // Loud and quiet moments of the same words: how much closer together did they get?
        std::vector<double> loudGain, quietGain;
        const auto high = percentile (dry.loudness, 0.80), low = percentile (dry.loudness, 0.35), least = percentile (dry.loudness, 0.10);
        for (size_t i = 0; i < dry.loudness.size(); ++i)
        {
            const auto g = wet.loudness[i] - dry.loudness[i];
            if (dry.loudness[i] >= high) loudGain.push_back (g);
            else if (dry.loudness[i] <= low && dry.loudness[i] >= least) quietGain.push_back (g);
        }
        m.at ("voice_range" + s) = median (loudGain) - median (quietGain);
    }
}
