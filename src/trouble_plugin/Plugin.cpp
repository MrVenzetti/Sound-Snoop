// Trouble Maker: a plain volume effect whose window has a slider, a text box, a menu and a resize corner,
// plus buttons that crash or freeze it on purpose. What you type and choose shows up as setting values,
// so an automatic test can see that clicks and keys really arrived.
#include <juce_audio_utils/juce_audio_utils.h>
#include <windows.h>

using namespace juce;

namespace
{
const StringArray troubles { "None", "Crash window", "Crash sound", "Freeze window", "Freeze sound", "Freeze 10 seconds" };

void crashNow()
{
    volatile int* nowhere = nullptr;
    *nowhere = 1;
}
} // namespace

class TroubleProcessor final : public AudioProcessor, private Timer
{
public:
    TroubleProcessor()
        : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo()).withOutput ("Output", AudioChannelSet::stereo()))
    {
        addParameter (gain = new AudioParameterFloat ({ "gain", 1 }, "Gain", NormalisableRange<float> (-24.0f, 24.0f), 0.0f,
                                                      AudioParameterFloatAttributes().withLabel ("dB")));
        addParameter (trouble = new AudioParameterChoice ({ "trouble", 1 }, "Trouble", troubles, 0));
        addParameter (typed = new AudioParameterInt ({ "typed", 1 }, "Letters typed", 0, 100, 0));
        addParameter (menu = new AudioParameterChoice ({ "menu", 1 }, "Menu", { "First", "Second", "Third" }, 0));
        addParameter (big = new AudioParameterBool ({ "big", 1 }, "Big window", false));
        startTimerHz (20);
    }

    void prepareToPlay (double, int) override {}
    void releaseResources() override {}

    void processBlock (AudioBuffer<float>& b, MidiBuffer&) override
    {
        if (trouble->getIndex() == 2) crashNow();
        if (trouble->getIndex() == 4) Sleep (INFINITE);
        b.applyGain (Decibels::decibelsToGain (gain->get()));
    }

    void timerCallback() override
    {
        const auto t = trouble->getIndex();
        if (t == 1) crashNow();
        if (t == 3) Sleep (INFINITE);
        if (t == 5)
        {
            *trouble = 0;
            Sleep (10000);
        }
    }

    bool hasEditor() const override { return true; }
    AudioProcessorEditor* createEditor() override;
    const String getName() const override { return "Trouble Maker"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}

    // Trouble itself is never saved, or every reload would crash again
    void getStateInformation (MemoryBlock& m) override
    {
        MemoryOutputStream s (m, false);
        s.writeFloat (gain->get());
        s.writeInt (typed->get());
        s.writeInt (menu->getIndex());
    }
    void setStateInformation (const void* d, int n) override
    {
        MemoryInputStream s (d, (size_t) n, false);
        *gain = s.readFloat();
        *typed = s.readInt();
        *menu = s.readInt();
    }

    AudioParameterFloat* gain;
    AudioParameterChoice* trouble;
    AudioParameterInt* typed;
    AudioParameterChoice* menu;
    AudioParameterBool* big;
};

class TroubleEditor final : public AudioProcessorEditor, private Timer
{
public:
    explicit TroubleEditor (TroubleProcessor& p) : AudioProcessorEditor (p), processor (p), gainAttachment (*p.gain, slider)
    {
        addAndMakeVisible (slider);
        addAndMakeVisible (text);
        addAndMakeVisible (box);
        text.setTextToShowWhenEmpty ("Type here", Colours::grey);
        text.onTextChange = [this] { *processor.typed = jmin (100, text.getText().length()); };
        box.addItemList ({ "First", "Second", "Third" }, 1);
        box.setSelectedItemIndex (p.menu->getIndex(), dontSendNotification);
        box.onChange = [this] { *processor.menu = box.getSelectedItemIndex(); };
        for (int i = 1; i < troubles.size(); ++i)
        {
            auto* b = buttons.add (new TextButton (troubles[i]));
            b->onClick = [this, i] { *processor.trouble = i; };
            addAndMakeVisible (b);
        }
        setResizable (true, true);
        setResizeLimits (300, 260, 1000, 900);
        setSize (360, 300);
        startTimerHz (10);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (Colours::darkred.darker());
        g.setColour (Colours::white);
        g.drawText ("Trouble Maker (test plugin)", getLocalBounds().removeFromTop (28), Justification::centred);
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedTop (28).reduced (10, 2);
        slider.setBounds (r.removeFromTop (30));
        text.setBounds (r.removeFromTop (30).reduced (0, 2));
        box.setBounds (r.removeFromTop (30).reduced (0, 2));
        for (auto* b : buttons)
            b->setBounds (r.removeFromTop (30).reduced (0, 2));
    }

private:
    void timerCallback() override
    {
        if (std::exchange (wasBig, processor.big->get()) != processor.big->get())
            setSize (wasBig ? 700 : 360, wasBig ? 620 : 300);
    }

    bool wasBig = false;
    TroubleProcessor& processor;
    Slider slider;
    SliderParameterAttachment gainAttachment;
    TextEditor text;
    ComboBox box;
    OwnedArray<TextButton> buttons;
};

AudioProcessorEditor* TroubleProcessor::createEditor() { return new TroubleEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TroubleProcessor(); }
