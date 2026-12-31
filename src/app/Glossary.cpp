#include "Glossary.h"

using namespace juce;

namespace
{
struct Term { const char *words, *meaning; }; // words: separated by |, a leading = means capitals must match

const Term terms[]
{
    // Loudness over time
    { "gain reduction|=GR", "How much a compressor or limiter is turning the sound down at that moment." },
    { "limiting", "Very strong compression: the sound can hardly get louder than a set level." },
    { "limiter", "An effect that stops the sound from getting louder than a set level." },
    { "compression|compressor|compresses", "Makes the loud parts quieter, so loud and quiet parts are closer together." },
    { "threshold", "The level where a compressor or limiter starts to work. Quieter sound is left alone." },
    { "ratio", "How strongly a compressor holds back sound above the threshold. With 4:1, 4 dB more going in gives 1 dB more coming out." },
    { "inf:1", "The strongest possible ratio: above the threshold the level doesn't rise at all." },
    { "attack time|attack", "How quickly the effect reacts when the sound gets loud." },
    { "release time|release", "How quickly the effect lets go again when the sound gets quieter." },
    { "make-up gain", "Turning the whole sound up after compression, because compression makes it quieter." },
    { "the curve is softer|no fixed ratio|curve", "How output level follows input level. A soft curve starts to compress gradually instead of at one exact level." },
    { "steepest part", "The input levels where the compression is strongest." },
    { "quiet parts", "What happens to the quiet moments of the sound." },
    { "loud parts", "What happens to the loud moments of the sound." },
    { "low-level input|low level", "Quiet sound going into the plugin." },
    { "high-level input|high level", "Loud sound going into the plugin." },
    { "level-dependent", "The result changes with how loud the incoming sound is." },
    { "input-referred", "Given as a level at the plugin's input, before anything is turned up inside it." },
    { "downward expansion|expander/gate|gate/expander|expander|gating|gate", "Turns quiet sound down even more, for example to hide noise between words." },
    { "dynamic range", "The difference between the loudest and the quietest parts." },
    { "driving|drives into", "Turning the sound up before an effect, so the effect works harder." },

    // Level and units
    { "output level|level", "How strong the sound is. Higher means louder." },
    { "gain", "Turning the sound up or down. Plus means louder, minus means quieter." },
    { "=dBFS", "Level compared with the loudest a digital sound can be, which is 0. Lower numbers are quieter." },
    { "=dB", "Decibels, the unit for loudness changes. 1 dB is barely noticeable; 10 dB sounds about twice as loud." },
    { "=RMS", "The average strength of a sound, rather than its highest peak." },
    { "=kHz", "Kilohertz: thousands of vibrations per second. Higher numbers are higher, brighter sounds." },
    { "=Hz", "Hertz: vibrations per second. Low numbers are deep sounds. For movement, it is the number of cycles per second." },
    { "=ms", "Milliseconds: thousandths of a second." },
    { "cents|cent", "Tiny steps of pitch. 100 cents is one piano key." },
    { "peak to peak", "Measured from the lowest to the highest point of the movement." },
    { "relative to the direct sound|direct sound", "The original sound that arrives first, before any repeats or reverb." },
    { "clipping|clips|clipper", "Cutting off the tops of sound waves that are too loud. It adds a harsh, crunchy sound." },

    // Distortion and noise
    { "digital-style distortion|inharmonic distortion|inharmonic components|inharmonic", "Added tones that don't fit the note being played. It can sound metallic or broken." },
    { "aliasing", "False tones that appear when digital sound is processed too coarsely." },
    { "bit reduction", "Storing sound with fewer steps, like an old game console. It sounds gritty." },
    { "intermodulation", "Extra tones made when several notes are distorted together." },
    { "=THD", "Total harmonic distortion: how much extra tone is added to a pure note. A few percent sounds warm or gritty, a lot sounds fuzzy." },
    { "distortion", "Changes the shape of the sound wave and adds extra tones, from warm to fuzzy." },
    { "saturation", "A gentle kind of distortion that flattens the loudest parts." },
    { "fundamental", "The main tone of a note, without its overtones." },
    { "noise floor", "The quiet hiss that is there even when no sound is playing." },
    { "noise-like residue", "Faint hiss that only appears while a sound is playing." },
    { "signal-dependent noise", "Hiss that comes and goes with the sound." },
    { "pink noise", "A steady hiss with equal strength in lows, mids and highs, like a waterfall." },
    { "white noise", "A bright steady hiss, like an untuned radio." },
    { "noise", "Hiss or rustling that isn't part of the music." },

    // Tone
    { "low shelf", "Turns everything below a certain pitch up or down by the same amount." },
    { "high shelf", "Turns everything above a certain pitch up or down by the same amount." },
    { "half-gain point", "The pitch where half of the boost or cut is reached." },
    { "band-pass filter|band-pass", "Lets only a middle range through and removes the lows and highs, like a telephone." },
    { "low-pass filter|low-pass", "Lets the lows through and removes the highs. It sounds duller." },
    { "high-pass filter|high-pass", "Lets the highs through and removes the lows. It sounds thinner." },
    { "high-cut", "Removes the highs above a certain pitch. The same as a low-pass filter." },
    { "low-cut", "Removes the lows below a certain pitch. The same as a high-pass filter." },
    { "cutoff", "The pitch where a filter starts to remove sound." },
    { "(-3 dB|-3 dB point", "The usual way to mark where a filter starts: the pitch where it has turned the sound down by 3 dB." },
    { "dB/octave|slope", "How steeply a filter removes sound. A higher number means a sharper edge." },
    { "passband", "The range of pitches a filter lets through." },
    { "attenuation", "Turning something down." },
    { "filter modulation", "A filter that moves by itself, like a slow wah-wah." },
    { "filter", "Removes part of the sound, such as the lows or the highs." },
    { "frequency response", "How much each pitch, from low to high, is turned up or down." },
    { "spectrum", "The mix of low, middle and high sound." },
    { "=EQ", "Turning some pitches up or down, such as more bass or less treble." },
    { "boost", "Turning part of the sound up." },
    { "cut", "Turning part of the sound down." },
    { "full range", "Nothing is filtered out: lows, mids and highs all get through." },

    // Mixing and stereo
    { "dry/wet", "The mix between the untouched sound (dry) and the sound with the effect (wet)." },
    { "stereo width|stereo widening|stereo narrowing", "How far the sound spreads between left and right." },
    { "side signal|side level|side", "The part of the sound that differs between left and right. More of it sounds wider." },
    { "relative to mid|mid", "The part of the sound that is the same left and right, heard in the middle." },
    { "stereo decorrelation|decorrelates|decorrelation", "Makes left and right different from each other, so a sound in the middle seems wider." },
    { "stereo", "Sound with a separate left and right side." },
    { "mono", "The same sound left and right, heard in the middle." },
    { "pan/balance|balance", "How the sound is shared between left and right." },
    { "pans|pan", "Moves the sound to the left or right." },
    { "auto-pan|pan modulation", "The sound moves between left and right by itself." },
    { "Haas delay|Haas|inter-channel delay", "One side arrives a tiny bit later. You hear it as wider or off to one side, not as an echo." },
    { "polarity inversion|polarity", "The sound wave is flipped upside down. Alone it sounds the same, but mixed with the original it can cancel out." },

    // Space
    { "delay time", "The time between the sound and its repeat." },
    { "delay feedback|feedback", "Sends the repeats back in, so you hear more of them." },
    { "delay", "Repeats the sound a moment later, like an echo." },
    { "repeats", "Echoes of the sound." },
    { "=RT60|reverb time", "How long a reverb takes to fade to almost nothing (60 dB quieter)." },
    { "reverb", "Many echoes that blend together, like the sound of a room or a hall." },
    { "latency", "A short wait before any sound comes out of the plugin." },
    { "host", "The program that runs the plugin. Here that is this app." },

    // Movement
    { "LFO rate|=LFO", "How fast a repeating movement goes, in cycles per second." },
    { "amplitude modulation|tremolo", "The volume goes up and down again and again." },
    { "pitch modulation|vibrato", "The pitch wobbles up and down again and again." },
    { "chorus", "Mixes the sound with slightly wobbling copies, so it seems like several voices." },
    { "modulation", "A repeating movement, such as a wobble in volume, pitch or tone." },
    { "programme-dependent processing", "The effect behaves differently for different sounds, such as voices." },

    // How it was tested
    { "=MIDI", "The way music equipment sends notes and setting changes to each other." },
    { "sines|sine", "The purest possible tone, with no overtones. Used for measuring." },
    { "sweep", "A tone that slides from low to high, used to test all pitches quickly." },
    { "level ladder", "A tone that gets louder step by step, used to see how the plugin treats each level." },
    { "level steps", "A tone that jumps between quiet and loud, used to time how fast the plugin reacts." },
    { "chord", "Several notes at once." },
    { "normal variation", "How much the readings change when the same test is simply repeated." },
    { "self-check", "Before each scan the app measures a built-in effect whose result is known, to see if its own readings are right." },
};

struct Entry { String word; int term; bool exact; };

const std::vector<Entry>& entries()
{
    static const auto all = []
    {
        std::vector<Entry> list;
        for (int i = 0; i < (int) std::size (terms); ++i)
            for (auto w : StringArray::fromTokens (terms[i].words, "|", {}))
                list.push_back ({ w.trimCharactersAtStart ("="), i, w.startsWithChar ('=') });
        std::stable_sort (list.begin(), list.end(), [] (auto& a, auto& b) { return a.word.length() > b.word.length(); });
        return list;
    }();
    return all;
}
} // namespace

String Glossary::meaning (int term) { return isPositiveAndBelow (term, (int) std::size (terms)) ? String::fromUTF8 (terms[term].meaning) : String(); }

std::vector<Glossary::Match> Glossary::find (const String& text)
{
    std::vector<Match> found;
    const auto letter = [&] (int i) { return isPositiveAndBelow (i, text.length()) && CharacterFunctions::isLetter (text[i]); };
    for (auto& e : entries())
        for (int from = 0;;)
        {
            const auto at = e.exact ? text.indexOf (from, e.word) : text.indexOfIgnoreCase (from, e.word);
            if (at < 0) break;
            const auto end = at + e.word.length();
            from = end;
            if (letter (at) && letter (at - 1)) continue;                            // part of a longer word
            if (letter (end - 1) && letter (end)) continue;
            if (std::any_of (found.begin(), found.end(), [&] (auto& m) { return at < m.start + m.length && end > m.start; })) continue;
            found.push_back ({ at, e.word.length(), e.term });
        }
    std::sort (found.begin(), found.end(), [] (auto& a, auto& b) { return a.start < b.start; });
    return found;
}
