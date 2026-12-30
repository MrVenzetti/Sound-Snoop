// Small judgements about one measurement, shared by the scanner and the explanations.
#pragma once

#include "Measure.h"

// Real compression in dB (0 = none). A distortion also squashes loud tones, but at once and with many
// added harmonics; a compressor needs time to let go again, or squashes cleanly.
inline double compressionOf (const Measurement& m)
{
    const auto amount = m["comp"];
    if (amount < 0.3 || m["comp_noise"] < amount * 0.15 || (m["wobble_m"] > 3.0 && m["comp_noise"] < 1.0))
        return 0.0;
    // Echoes and moving volume can look like a small amount of compression
    if (amount < 1.0 && (m["reverb_m"] > -40.0 || m["echo_m"] > -40.0 || m["trem_m"] > 0.3))
        return 0.0;
    const auto letsGoSlowly = m["comp_memory"] > juce::jmax (0.25, amount * 0.25);
    const auto clean = m["thd1k_l"] < 0.3 + amount * 0.1;
    return letsGoSlowly || clean ? amount : 0.0;
}

// The opposite: quiet sounds turned down more than loud ones (a gate or expander), in dB
inline double gateOf (const Measurement& m)
{
    const auto amount = m["curve_06"] - m["curve_01"]; // -24 dB against -54 dB
    if (amount < 0.5 || m["reverb_m"] > -40.0 || m["echo_m"] > -40.0 || m["trem_m"] > 0.5
        || m["wobble_m"] > 3.0) // a moving pitch slips out of the steady-tone test
        return 0.0;
    return amount;
}

inline double strongestTone (const Measurement& m, const char* level = "m")
{
    double top = 0;
    for (int b = 3; b < numBands - 1; ++b) // the very lowest and highest areas are hard to hear
        top = juce::jmax (top, std::abs (m[juce::String ("tone_") + level + "_" + juce::String (b).paddedLeft ('0', 2)]));
    return top;
}

// How much the sound is changed in total, ignoring plain volume. Each kind of change counts up to 10.
inline double amountOfChange (const Measurement& m)
{
    if (m["gain_m"] < -40.0 || m["broken"] > 0.0)
        return 0.0;
    auto capped = [] (double v) { return juce::jlimit (0.0, 10.0, v); };
    return capped (compressionOf (m)) + capped (gateOf (m) / 2.0) + capped (strongestTone (m))
         + capped (juce::jmax (m["thd1k_m"], m["thd100_m"], m["thd1k_l"], m["thd100_l"]) / 3.0) + capped (m["rough_m"] / 3.0)
         + capped (std::abs (m["width_m"])) + capped (std::abs (m["balance_m"])) + capped ((m["leak_m"] + 30.0) / 3.0)
         + capped ((juce::jmax (m["hiss_silence"], m["hiss_m"]) + 90.0) / 6.0)
         + capped ((m["echo_m"] + 40.0) / 3.0) + capped ((m["reverb_m"] + 40.0) / 3.0)
         + capped (m["trem_m"]) + capped (m["pan_m"]) + capped (m["sweep_m"]) + capped (m["wobble_m"] / 5.0);
}
