// Example effects with known answers, for trying out the scanner while building it.
#include "CodeEffect.h"

using namespace juce;

namespace
{
// Compressor (-30 dB, 4:1, 5 ms / 120 ms) whose strength is the first setting, plus an echo and a soft distortion
class ExampleMix final : public CodeEffect
{
public:
    String getName() const override { return "ExampleMix"; }

    std::vector<CodeSetting> getSettings() const override
    {
        return { { "Squash", 0.0f }, { "Echo", 0.0f }, { "Drive", 0.0f }, { "Mode", 0.0f, 3 } };
    }

    void prepare (double r) override
    {
        rate = r;
        line.assign ((size_t) (r * 0.25), { 0.0f, 0.0f });
        at = 0;
        reduction = 0;
    }

    void setSetting (int i, float v) override { settings[i] = v; }

    void process (float* l, float* r, int n) override
    {
        for (int i = 0; i < n; ++i)
        {
            const auto level = Decibels::gainToDecibels ((double) jmax (std::abs (l[i]), std::abs (r[i])), -200.0);
            const auto wanted = jmax (0.0, level + 30.0) * 0.75 * settings[0];
            reduction += (wanted - reduction) * (1.0 - std::exp (-1.0 / (rate * (wanted > reduction ? 0.005 : 0.12))));
            const auto g = (float) Decibels::decibelsToGain (-reduction);
            float s[] { l[i] * g, r[i] * g };
            for (int ch = 0; ch < 2; ++ch)
            {
                if (settings[2] > 0) s[ch] = std::tanh (s[ch] * (1 + 9 * settings[2])) / (1 + 9 * settings[2]);
                const auto late = line[at][ch];
                line[at][ch] = s[ch] + late * 0.4f;
                s[ch] += late * 0.5f * settings[1];
                if (settings[3] > 0.75f) s[ch] *= 0.5f;
            }
            at = (at + 1) % line.size();
            l[i] = s[0];
            r[i] = s[1];
        }
    }

private:
    double rate = 48000, reduction = 0;
    float settings[4] {};
    std::vector<std::array<float, 2>> line;
    size_t at = 0;
};
} // namespace

REGISTER_EFFECT (ExampleMix)
