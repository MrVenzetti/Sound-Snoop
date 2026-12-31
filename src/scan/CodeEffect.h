// A simple effect written directly in code, so the scanner can be checked against known answers.
// To add one: put a .cpp file in src/scan_tool/effects that includes this header, derives from CodeEffect
// and ends with REGISTER_EFFECT (MyClass). Then rebuild ScanTool (CMake finds new files by itself).
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <functional>
#include <memory>
#include <vector>

struct CodeSetting
{
    juce::String name;
    float start = 0.0f;                                  // 0..1
    int positions = 0;                                   // 0 = smooth setting, 2 or more = switch
    std::function<juce::String (float)> text = {};       // shown value for 0..1; left out = percent
};

class CodeEffect
{
public:
    virtual ~CodeEffect() = default;
    virtual juce::String getName() const = 0;            // unique, no spaces needed
    virtual std::vector<CodeSetting> getSettings() const = 0;
    virtual void prepare (double sampleRate) = 0;        // must also clear all memory (delays, envelopes...)
    virtual void setSetting (int index, float value) = 0;   // value 0..1, may arrive before or after prepare
    virtual void process (float* left, float* right, int numSamples) = 0; // in place
};

using CodeEffectMaker = std::function<std::unique_ptr<CodeEffect>()>;

inline std::vector<CodeEffectMaker>& codeEffects()
{
    static std::vector<CodeEffectMaker> all;
    return all;
}

struct CodeEffectRegistration
{
    explicit CodeEffectRegistration (CodeEffectMaker m) { codeEffects().push_back (std::move (m)); }
};

#define REGISTER_EFFECT(Class) \
    static const CodeEffectRegistration registration_##Class { [] { return std::unique_ptr<CodeEffect> (new Class()); } };
