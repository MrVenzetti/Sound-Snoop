// Example Effect: volume, a compressor (-30 dB, 4:1), distortion and an echo, so the automatic tests
// have a plugin whose right answers are known.
#include <juce_audio_utils/juce_audio_utils.h>

using namespace juce;

class ExampleProcessor final : public AudioProcessor
{
public:
    ExampleProcessor()
        : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo()).withOutput ("Output", AudioChannelSet::stereo()))
    {
        addParameter (gain = new AudioParameterFloat ({ "gain", 1 }, "Gain", NormalisableRange<float> (-24.0f, 24.0f), 0.0f,
                                                      AudioParameterFloatAttributes().withLabel ("dB")));
        const auto percent = [this] (const char* id, const char* name, float start)
        {
            auto* p = new AudioParameterFloat ({ id, 1 }, name, NormalisableRange<float> (0.0f, 100.0f), start, AudioParameterFloatAttributes().withLabel ("%"));
            addParameter (p);
            return p;
        };
        squash = percent ("squash", "Squash", 50.0f);
        drive = percent ("drive", "Drive", 0.0f);
        echo = percent ("echo", "Echo", 0.0f);
        wet = percent ("mix", "Mix", 100.0f);
    }

    void prepareToPlay (double r, int) override
    {
        rate = r;
        line.assign ((size_t) (r * 0.25), { 0.0f, 0.0f });
        at = 0;
        reduction = 0;
    }
    void releaseResources() override {}
    void reset() override { prepareToPlay (rate, 0); }

    void processBlock (AudioBuffer<float>& b, MidiBuffer&) override
    {
        if (b.getNumChannels() < 2 || line.empty()) return;
        const auto volume = Decibels::decibelsToGain (gain->get());
        const auto amount = squash->get() * 0.01f, dirt = 1.0f + 0.09f * drive->get(), repeats = echo->get() * 0.005f, mix = wet->get() * 0.01f;
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const float dry[] { b.getSample (0, i), b.getSample (1, i) };
            const auto level = Decibels::gainToDecibels ((double) jmax (std::abs (dry[0]), std::abs (dry[1])), -200.0);
            const auto wanted = jmax (0.0, level + 30.0) * 0.75 * amount;
            reduction += (wanted - reduction) * (1.0 - std::exp (-1.0 / (rate * (wanted > reduction ? 0.005 : 0.12))));
            const auto g = (float) Decibels::decibelsToGain (-reduction);
            for (int ch = 0; ch < 2; ++ch)
            {
                auto s = dry[ch] * g;
                if (dirt > 1.0f) s = std::tanh (s * dirt) / dirt;
                const auto late = line[at][(size_t) ch];
                line[at][(size_t) ch] = s + late * 0.4f;
                s = (s + late * repeats) * volume;
                b.setSample (ch, i, dry[ch] + (s - dry[ch]) * mix);
            }
            at = (at + 1) % line.size();
        }
    }

    bool hasEditor() const override { return true; }
    AudioProcessorEditor* createEditor() override { return new GenericAudioProcessorEditor (*this); }
    const String getName() const override { return "Example Effect"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 2.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}

    void getStateInformation (MemoryBlock& m) override
    {
        MemoryOutputStream s (m, false);
        for (auto* p : getParameters()) s.writeFloat (p->getValue());
    }
    void setStateInformation (const void* d, int n) override
    {
        MemoryInputStream s (d, (size_t) n, false);
        for (auto* p : getParameters()) if (! s.isExhausted()) p->setValueNotifyingHost (s.readFloat());
    }

private:
    AudioParameterFloat *gain, *squash, *drive, *echo, *wet;
    double rate = 48000, reduction = 0;
    std::vector<std::array<float, 2>> line;
    size_t at = 0;
};

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ExampleProcessor(); }
