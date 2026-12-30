// Measures what an effect does to the sound at one setting of its knobs.
// Every reading is one named number, so results can be compared, subtracted and saved in a uniform way.
//
// Levels: q = quiet, m = medium, l = loud.
//   gain_*          dB    volume change, measured in the middle of all tones, so it ignores a boost in one area
//   tone_*_NN       dB    volume of one frequency area after removing gain_* (NN = index into bandFrequencies)
//   width_*         dB    change of the stereo sides compared with the middle (-60 or lower = mono)
//   balance_*       dB    left compared with right (positive = left louder)
//   leak_*          dB    a centred sound becomes different left and right (beyond a balance change), -80 = not at all
//   curve_NN        dB    volume change of a tone at -60, -54 ... 0 dB (NN = 0..10)
//   comp            dB    how much less a loud tone (-6 dB) is turned up than a quiet one (-48 dB)
//   comp_noise      dB    the same idea measured with noise: gain_q - gain_l
//   comp_memory     dB    how far the volume is still held down just after a loud part ends (0 = no compressor)
//   comp_attack, comp_release   ms (63 % of the way), -1 = can't be measured
//   thd100_*, thd1k_*   %     added harmonics (distortion) on a low and a middle tone
//   rough_*         %     other added tones that are not harmonics and not hiss
//   hiss_*          dBFS  noise while a tone plays;  hiss_silence: noise with no input
//   echo_*  dB, echo_ms_* , echo_count_*    strongest separate repeat, compared with the direct sound
//   reverb_* dB, reverb_s_*                  smooth tail compared with the direct sound, and its length
//   trem_* dB, trem_hz_*                     regular volume movement, from lowest to highest
//   wobble_* cents, wobble_hz_*              regular pitch movement, from lowest to highest
//   pan_* dB, pan_hz_*                       regular left/right movement
//   sweep_* dB, sweep_hz_*                   regular tone movement (moving filter)
//   voice_gain_*, voice_tone_*_N, voice_range_*   the built-in voice recording: volume, tone, difference between loud and quiet moments
//   delay_ms, side_delay_ms, flipped         whole sound late, one side late, upside-down wave
//   broken          1 = the output had impossible values
#pragma once

#include "Target.h"
#include <array>
#include <map>

class Measurement
{
public:
    static const juce::StringArray& names();
    static int index (const juce::String& name);

    double operator[] (const juce::String& name) const  { return values[(size_t) index (name)]; }
    double& at (const juce::String& name)               { return values[(size_t) index (name)]; }

    std::vector<double> values = std::vector<double> ((size_t) names().size(), 0.0);

    juce::var toVar (bool compact = false) const;        // object, name -> number; compact = just the numbers in order
    static Measurement fromVar (const juce::var&);
};

constexpr std::array<const char*, 3> levelNames { "q", "m", "l" };
constexpr int numBands = 28;                             // third-octaves from 40 Hz to 20 kHz
constexpr int numVoiceBands = 7;                         // octaves from 125 Hz to 8 kHz
double bandFrequency (int band);
double voiceBandFrequency (int band);

class Measurer
{
public:
    Measurer();
    Measurement measure (Target&, const std::vector<float>& knobValues);

private:
    juce::AudioBuffer<float> run (Target&, const juce::AudioBuffer<float>& input);
    void impulse (Target&, Measurement&);
    void noise (Target&, Measurement&);
    void curve (Target&, Measurement&);
    void tones (Target&, Measurement&);
    void movement (Target&, Measurement&);
    void voiceTest (Target&, Measurement&);

    juce::AudioBuffer<float> pink, voice;
    std::vector<float> chirp;
    int latency = 0;
    bool broken = false;
};
