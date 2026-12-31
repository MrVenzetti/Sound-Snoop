#include "Target.h"
#include "CodeEffect.h"
#include "../app/PluginLoader.h"

#include "../WindowsApi.h"

using namespace juce;

namespace
{
Array<var> toArray (const auto& items)
{
    Array<var> a;
    for (const auto& i : items) a.add (i);
    return a;
}

bool isNumberText (const String& t)
{
    return t.retainCharacters ("0123456789").isNotEmpty();
}

// Two notes that are also kept inside saved scans
static const char* const automaticMidi = "This is an automatic MIDI control, not a real setting.";

static String listedAsSmooth (int positions)
{
    return "The plugin lists this as a smooth setting, but it only has " + String (positions) + " different positions, so it was tested as a switch.";
}

// Chooses the positions to test. Switches: all of them. Smooth settings: every 5 %, plus the starting position.
void choosePositions (SettingInfo& k, int reportedSteps, const std::function<String (float)>& text)
{
    k.positions.clear();
    if (reportedSteps >= 2 && reportedSteps <= 40)
    {
        k.isSwitch = true;
        for (int i = 0; i < reportedSteps; ++i)
            k.positions.push_back ((float) i / (float) (reportedSteps - 1));
    }
    else
    {
        // Some switches say they are smooth settings, but only ever show a few different words
        std::vector<std::pair<String, std::pair<float, float>>> runs;
        for (int i = 0; i <= 200; ++i)
        {
            const auto v = (float) i / 200.0f;
            const auto t = text (v);
            if (runs.empty() || runs.back().first != t) runs.push_back ({ t, { v, v } });
            else                                        runs.back().second.second = v;
        }
        const auto words = std::all_of (runs.begin(), runs.end(), [] (auto& r) { return ! isNumberText (r.first) && r.first.isNotEmpty(); });
        if (runs.size() >= 2 && runs.size() <= 12 && words)
        {
            k.isSwitch = true;
            k.doubt = listedAsSmooth ((int) runs.size());
            for (size_t i = 0; i < runs.size(); ++i)
                k.positions.push_back (i == 0 ? 0.0f : i + 1 == runs.size() ? 1.0f : (runs[i].second.first + runs[i].second.second) * 0.5f);
        }
        else
        {
            for (int i = 0; i <= 20; ++i)
                k.positions.push_back ((float) i / 20.0f);
            if (std::none_of (k.positions.begin(), k.positions.end(), [&] (float p) { return std::abs (p - k.start) < 0.004f; }))
                k.positions.push_back (k.start);
            std::sort (k.positions.begin(), k.positions.end());
        }
    }
    for (auto p : k.positions)
        k.texts.push_back (text (p));
    k.startText = text (k.start);
}

//==============================================================================
class CodeTarget final : public Target
{
public:
    explicit CodeTarget (std::unique_ptr<CodeEffect> e) : effect (std::move (e))
    {
        for (const auto& c : effect->getSettings())
        {
            SettingInfo k;
            k.name = c.name;
            k.start = c.start;
            choosePositions (k, c.positions, c.text != nullptr ? c.text : [] (float v) { return String (v * 100.0f, 1) + " %"; });
            settings.push_back (k);
        }
    }

    String getName() const override                         { return effect->getName(); }
    const std::vector<SettingInfo>& getSettings() const override  { return settings; }
    int getLatency() const override                         { return 0; }

    void begin (const std::vector<float>& values) override
    {
        effect->prepare (rate);
        for (size_t i = 0; i < settings.size(); ++i)
            effect->setSetting ((int) i, values[i]);
    }

    void clearMemory() override { effect->prepare (rate); }

    void process (AudioBuffer<float>& b) override
    {
        for (int pos = 0; pos < b.getNumSamples(); pos += block)
            effect->process (b.getWritePointer (0, pos), b.getWritePointer (1, pos), jmin (block, b.getNumSamples() - pos));
    }

private:
    std::unique_ptr<CodeEffect> effect;
    std::vector<SettingInfo> settings;
};

//==============================================================================
class PluginTarget final : public Target
{
public:
    String load (const String& path)
    {
        const auto error = plugin.load (path, rate, block);
        if (error.isNotEmpty())
            return error;
        plugin->setNonRealtime (true);
        plugin.prepare (rate, block);
        work.setSize (jmax (2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), block);

        const auto& params = plugin->getParameters();
        for (int i = 0; i < params.size(); ++i)
        {
            auto* p = params[i];
            SettingInfo k;
            k.name = p->getName (100).trim();
            k.label = p->getLabel().trim();
            k.start = plugin.getValue (i);
            const auto lower = k.name.toLowerCase();

            if (p == plugin->getBypassParameter() || lower == "bypass" || lower == "master bypass" || lower == "plugin bypass")
                k.skip = "This is the plugin's own bypass switch.";
            else if (lower.startsWith ("midi cc") || lower.contains ("midi controller") || lower.contains ("pitch bend") || lower.contains ("aftertouch"))
                k.skip = automaticMidi;
            else if (plugin.isProgramChange (i))
                k.skip = "This selects a preset, which moves the other controls, so it isn't tested by itself.";
            else if (plugin.isReadOnly (i))
                k.skip = "This only shows a reading (such as a meter). It can't be turned.";
            else if (k.name.isEmpty())
                k.doubt = "The plugin gives this control no name.";

            choosePositions (k, p->isDiscrete() || p->isBoolean() ? p->getNumSteps() : 0, [&] (float v)
            {
                const auto t = p->getText (v, 60).trim();
                return k.label.isEmpty() || t.endsWithIgnoreCase (k.label) ? t : t + " " + k.label;
            });
            if (plugin.isHidden (i))
                k.doubt = (k.doubt + " The plugin marks this control as hidden, so you may not see it in its window.").trim();
            settings.push_back (k);
        }
        return {};
    }

    String getName() const override                         { return plugin->getName(); }
    const std::vector<SettingInfo>& getSettings() const override  { return settings; }
    int getLatency() const override                         { return plugin->getLatencySamples(); }
    void restoreState (const MemoryBlock& state) override   { plugin.restoreState (state); }

    void begin (const std::vector<float>& values) override
    {
        plugin.prepare (rate, block);
        for (int i = 0; i < (int) settings.size(); ++i)
            if (! plugin.isProgramChange (i) && ! plugin.isReadOnly (i))
                plugin->getParameters()[i]->setValue (values[(size_t) i]);
        pumpWindowsMessages();
        silence (0.5);          // lets the plugin glide to the new settings
        pumpWindowsMessages();
        clearMemory();
    }

    void clearMemory() override
    {
        plugin->reset();
        silence (0.5);
    }

    void process (AudioBuffer<float>& b) override
    {
        for (int pos = 0; pos < b.getNumSamples(); pos += block)
        {
            const auto n = jmin (block, b.getNumSamples() - pos);
            work.clear();
            for (int ch = 0; ch < jmin (2, work.getNumChannels()); ++ch)
                work.copyFrom (ch, 0, b, ch, pos, n);
            AudioBuffer<float> part (work.getArrayOfWritePointers(), work.getNumChannels(), n);
            midi.clear();
            plugin->processBlock (part, midi);
            for (int ch = 0; ch < 2; ++ch)
                b.copyFrom (ch, pos, work, plugin->getTotalNumOutputChannels() == 1 ? 0 : ch, 0, n);
        }
    }

private:
    void silence (double seconds)
    {
        AudioBuffer<float> quiet (2, (int) (seconds * rate));
        quiet.clear();
        process (quiet);
    }

    LoadedPlugin plugin;
    std::vector<SettingInfo> settings;
    AudioBuffer<float> work;
    MidiBuffer midi;
};
} // namespace

//==============================================================================
var SettingInfo::toVar() const
{
    auto* o = new DynamicObject();
    o->setProperty ("name", name);
    o->setProperty ("start", start);
    o->setProperty ("startText", startText);
    o->setProperty ("skip", skip);
    o->setProperty ("doubt", doubt);
    o->setProperty ("isSwitch", isSwitch);
    o->setProperty ("positions", toArray (positions));
    o->setProperty ("texts", toArray (texts));
    return o;
}

SettingInfo SettingInfo::fromVar (const var& v)
{
    SettingInfo k;
    k.name = v["name"];
    k.start = (float) v["start"];
    k.startText = v["startText"];
    k.skip = v["skip"];
    k.doubt = v["doubt"];
    // Scans saved before the wording changed hold the old sentences
    if (k.skip.startsWith ("This is an automatic MIDI control")) k.skip = automaticMidi;
    if (k.doubt.startsWith ("The plugin lists this as a ")) k.doubt = listedAsSmooth (k.doubt.fromFirstOccurrenceOf ("only has ", false, false).getIntValue());
    k.isSwitch = v["isSwitch"];
    if (auto* a = v["positions"].getArray()) for (auto& p : *a) k.positions.push_back ((float) p);
    if (auto* a = v["texts"].getArray())     for (auto& t : *a) k.texts.push_back (t);
    return k;
}

std::unique_ptr<Target> Target::open (const String& what, String& error)
{
    if (what.startsWith ("code:"))
    {
        for (auto& make : codeEffects())
            if (auto e = make(); e->getName() == what.substring (5))
                return std::make_unique<CodeTarget> (std::move (e));
        error = "There is no effect with this name in the program.";
        return {};
    }
    auto t = std::make_unique<PluginTarget>();
    error = t->load (what);
    if (error.isNotEmpty())
        return {};
    return t;
}
