#include "SoundLibrary.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <SoundData.h>
#include <functional>

using namespace juce;

namespace
{
constexpr double twoPi = MathConstants<double>::twoPi;

AudioBuffer<float> empty (double seconds, double rate)
{
    AudioBuffer<float> b (2, (int) (seconds * rate));
    b.clear();
    return b;
}

AudioBuffer<float> fromFormula (double seconds, double rate, const std::function<double (double)>& f)
{
    auto b = empty (seconds, rate);
    for (int i = 0; i < b.getNumSamples(); ++i)
    {
        const auto v = (float) f (i / rate);
        b.setSample (0, i, v);
        b.setSample (1, i, v);
    }
    return b;
}

// Noise, blended into itself at the ends so the loop has no gap
AudioBuffer<float> noise (double rate, bool pink)
{
    const auto n = (int) (8.0 * rate), blend = (int) (0.2 * rate);
    AudioBuffer<float> out (2, n);
    Random random (4711);
    for (int ch = 0; ch < 2; ++ch)
    {
        std::vector<double> v;
        double b0 = 0, b1 = 0, b2 = 0, power = 0;
        for (int i = 0; i < n + blend; ++i)
        {
            const auto w = random.nextDouble() * 2.0 - 1.0;
            b0 = 0.99765 * b0 + w * 0.0990460;
            b1 = 0.96300 * b1 + w * 0.2965164;
            b2 = 0.57000 * b2 + w * 1.0526913;
            v.push_back (pink ? b0 + b1 + b2 + w * 0.1848 : w);
            power += v.back() * v.back();
        }
        const auto g = 0.1 / std::sqrt (power / (double) v.size()); // -20 dBFS RMS
        for (int i = 0; i < n; ++i)
        {
            const auto t = i < blend ? (double) i / blend : 1.0;
            const auto x = i < blend ? v[(size_t) i] * std::sqrt (t) + v[(size_t) (n + i)] * std::sqrt (1.0 - t) : v[(size_t) i];
            out.setSample (ch, i, (float) (x * g));
        }
    }
    return out;
}

// Adds a note or a hit; what rings past the end continues at the start of the loop
void mix (AudioBuffer<float>& b, double rate, double at, double length, const std::function<double (double)>& f, double left = 1.0, double right = 1.0)
{
    const auto start = (int) (at * rate);
    for (int i = 0; i < (int) (length * rate); ++i)
    {
        const auto v = f (i / rate);
        const auto n = (start + i) % b.getNumSamples();
        b.addSample (0, n, (float) (v * left));
        b.addSample (1, n, (float) (v * right));
    }
}

void setPeak (AudioBuffer<float>& b, float peak) { b.applyGain (peak / jmax (0.0001f, b.getMagnitude (0, b.getNumSamples()))); }

AudioBuffer<float> chords (double rate)
{
    auto b = empty (8.0, rate);
    const int notes[2][4] { { 57, 60, 64, 71 }, { 53, 57, 60, 67 } };
    for (int c = 0; c < 2; ++c)
        for (int n = 0; n < 4; ++n)
        {
            const auto f = 440.0 * std::pow (2.0, (notes[c][n] - 69) / 12.0);
            const auto side = n % 2 == 0 ? 1.0 : 0.45;
            mix (b, rate, c * 4.0, 4.2, [=] (double t)
            {
                double v = 0;
                for (int h = 1; h <= 12; ++h) v += std::sin (twoPi * f * h * t + h) / (h * 1.2);
                return v * jmin (1.0, t * 5.0) * jlimit (0.0, 1.0, (4.2 - t) * 5.0);
            }, side, 1.45 - side);
        }
    setPeak (b, 0.4f);
    return b;
}

AudioBuffer<float> fromRecording (const String& name, double targetRate)
{
    AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> reader;
    for (int i = 0; i < SoundData::namedResourceListSize; ++i)
        if (String (SoundData::originalFilenames[i]).upToLastOccurrenceOf (".", false, false) == name)
        {
            int size = 0;
            const auto* data = SoundData::getNamedResource (SoundData::namedResourceList[i], size);
            reader.reset (formats.createReaderFor (std::make_unique<MemoryInputStream> (data, (size_t) size, false)));
        }
    if (reader == nullptr)
        return {};

    const auto inLen = (int) reader->lengthInSamples;
    AudioBuffer<float> in (2, inLen + 8);
    in.clear();
    reader->read (&in, 0, inLen, 0, true, true);
    if (reader->numChannels == 1)
        in.copyFrom (1, 0, in, 0, 0, inLen);

    const auto ratio = reader->sampleRate / targetRate;
    const auto outLen = (int) ((double) inLen / ratio);
    AudioBuffer<float> out (2, outLen);
    for (int ch = 0; ch < 2; ++ch)
    {
        LagrangeInterpolator interpolator;
        interpolator.process (ratio, in.getReadPointer (ch), out.getWritePointer (ch), outLen);
    }

    // Short fades so the loop point doesn't click
    const auto fade = jmin (outLen / 2, (int) (targetRate * 0.01));
    out.applyGainRamp (0, fade, 0.0f, 1.0f);
    out.applyGainRamp (outLen - fade, fade, 1.0f, 0.0f);
    return out;
}

struct Recording { const char *name, *label, *credit; };
const Recording recordings[]
{
    { "voice_speaking", "Speaking voice: good for hearing compression and EQ",
      "Speaking voice: m3_row_spoken.wav from VocalSet (zenodo.org/records/1442513), by Julia Wilkins, Prem Seetharaman, Alison Wahl and Bryan Pardo. Licence: CC BY 4.0." },
    { "voice_singing", "Singing voice: good for hearing reverb, delay and pitch effects",
      "Singing voice: f1_dona_straight.wav from VocalSet (zenodo.org/records/1442513), by Julia Wilkins, Prem Seetharaman, Alison Wahl and Bryan Pardo. Licence: CC BY 4.0." },
    { "drums", "Drums: good for hearing compression, attack and release",
      "Drums: Drum loop (Carrai Pass).wav, by Pannage, from Wikimedia Commons. Licence: CC BY-SA 3.0." },
    { "bass", "Bass: good for hearing low EQ and distortion",
      "Bass: Fingerstyle Bass line over an Am chord progression.ogg, by Serolillo, from Wikimedia Commons. Licence: CC BY 2.5." },
    { "guitar_acoustic", "Acoustic guitar: good for hearing EQ and attack",
      "Acoustic guitar: 00_Funk1-114-Ab_comp_mic.wav from GuitarSet (zenodo.org/records/3371780), by Qingyang Xi, Rachel M. Bittner, Johan Pauwels, Xuzhou Ye and Juan P. Bello. Licence: CC BY 4.0." },
};
} // namespace

std::vector<LibrarySound> SoundLibrary::all()
{
    std::vector<LibrarySound> list;
    for (auto& r : recordings)
        list.push_back ({ "recording:" + String (r.name), r.label, r.credit });
    list.push_back ({ "make:chords", "Synth chords: good for hearing stereo, chorus and movement", {} });
    list.push_back ({ "make:clicks", "Clicks: good for hearing delay and reverb", {} });
    list.push_back ({ "make:steps", "Loud and quiet tone: good for hearing attack and release", {} });
    list.push_back ({ "make:sweep", "Rising tone: good for hearing filters and EQ", {} });
    list.push_back ({ "make:low", "Low steady tone (100 Hz): good for hearing distortion", {} });
    list.push_back ({ "make:mid", "Middle steady tone (1 kHz): good for hearing distortion and tremolo", {} });
    list.push_back ({ "make:pink", "Pink noise: good for hearing EQ and filters", {} });
    list.push_back ({ "make:white", "White noise: good for hearing changes in the highs", {} });
    return list;
}

AudioBuffer<float> SoundLibrary::load (const String& id, double rate)
{
    if (id.startsWith ("recording:")) return fromRecording (id.fromFirstOccurrenceOf (":", false, false), rate);
    const auto what = id.substring (5);
    if (what == "chords") return chords (rate);
    if (what == "pink")   return noise (rate, true);
    if (what == "white")  return noise (rate, false);
    if (what == "low")    return fromFormula (2.0, rate, [] (double t) { return 0.25 * std::sin (twoPi * 100.0 * t); });
    if (what == "mid")    return fromFormula (2.0, rate, [] (double t) { return 0.25 * std::sin (twoPi * 1000.0 * t); });
    if (what == "clicks") return fromFormula (2.0, rate, [] (double t) { return t < 0.004 ? 0.7 * std::sin (twoPi * 1200.0 * t) * std::exp (-t * 900.0) : 0.0; });
    if (what == "steps")
        return fromFormula (2.0, rate, [] (double t) // the level glides over 1 ms, so the steps don't click
        {
            const auto p = std::fmod (t, 1.0);
            const auto up = jlimit (0.0, 1.0, (p - 0.5) * 1000.0) * jlimit (0.0, 1.0, (1.0 - p) * 1000.0);
            return (0.04 + 0.46 * up) * std::sin (twoPi * 440.0 * t);
        });
    if (what == "sweep")
        return fromFormula (8.0, rate, [] (double t)
        {
            const auto k = std::log (16000.0 / 40.0);
            return 0.25 * jmin (1.0, t * 50.0, (8.0 - t) * 50.0) * std::sin (twoPi * 40.0 * 8.0 / k * (std::exp (t / 8.0 * k) - 1.0));
        });
    return {};
}

String SoundLibrary::credits()
{
    String t ("SOUND RECORDINGS\n\n");
    for (auto& s : all())
    {
        if (s.credit.isNotEmpty()) t << s.credit << "\n\n";
    }
    t << "The recordings are unchanged. While playing, the app converts the sample rate and adds very short fades.\n\n";
    t << "The chords, clicks, tones and noise are made by the app.\n\n"
         "Licences: creativecommons.org/licenses\n\n"
         "SOFTWARE\n\n"
         "Sound Snoop's own source code: copyright (c) 2026 MrVenzetti, MIT licence.\n\n"
         "This program is built with JUCE 9 (juce.com) under the AGPLv3 licence, so the finished program as a whole is covered by the AGPLv3. "
         "It comes without any warranty. Source code: github.com/MrVenzetti/Sound-Snoop\n\n"
         "VST3 SDK by Steinberg, MIT licence. VST is a trademark of Steinberg Media Technologies GmbH.\n\n"
         "Font: Libre Franklin, copyright the Libre Franklin Project Authors, SIL Open Font License 1.1.\n\n"
         "The full licence texts follow.\n\n";
    t << String::fromUTF8 (SoundData::THIRD_PARTY_LICENCES_txt, SoundData::THIRD_PARTY_LICENCES_txtSize);
    return t;
}
