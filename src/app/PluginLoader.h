// Loads one VST3 effect and reads its knobs from the plugin itself.
// Never load two plugins in one process: some mix up their knob names if you do.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <pluginterfaces/vst/ivstcomponent.h>
#include <pluginterfaces/vst/ivsteditcontroller.h>

class LoadedPlugin
{
public:
    // Returns an error message, or an empty string when it worked
    juce::String load (const juce::String& path, double rate, int block)
    {
        juce::VST3PluginFormat format;
        juce::OwnedArray<juce::PluginDescription> found;
        format.findAllTypesForFile (found, path);
        if (found.isEmpty())
            return "No VST3 plugin could be found in this file.";

        const juce::PluginDescription* effect = nullptr;
        for (auto* d : found)
            if (effect == nullptr && ! d->isInstrument)
                effect = d;
        if (effect == nullptr)
            return "This is an instrument (synth). This app only works with effects.";

        juce::AudioPluginFormatManager manager;
        manager.addFormat (std::make_unique<juce::VST3PluginFormat>());
        juce::String error;
        instance = manager.createPluginInstance (*effect, rate, block, error);
        if (instance == nullptr)
            return error.isNotEmpty() ? error : juce::String ("The plugin refused to start.");
        if (instance->getTotalNumInputChannels() == 0)
            return "This plugin has no sound input, so it isn't an effect.";

        findController();
        syncValues();
        return {};
    }

    ~LoadedPlugin()
    {
        if (controller != nullptr)
            controller->release();
    }

    void prepare (double rate, int block)
    {
        instance->releaseResources();
        instance->enableAllBuses();
        instance->setRateAndBufferSizeDetails (rate, block);
        instance->prepareToPlay (rate, block);
    }

    void restoreState (const juce::MemoryBlock& state)
    {
        instance->setStateInformation (state.getData(), (int) state.getSize());
        syncValues();
    }

    // The real current value: asks the plugin when possible, otherwise uses JUCE's copy
    float getValue (int index) const
    {
        if (controller != nullptr && ids[(size_t) index].known)
            return (float) controller->getParamNormalized (ids[(size_t) index].id);
        return instance->getParameters()[index]->getValue();
    }

    bool isProgramChange (int i) const { return ids[(size_t) i].programChange; }
    bool isReadOnly (int i) const      { return ids[(size_t) i].readOnly; }
    bool isHidden (int i) const        { return ids[(size_t) i].hidden; }

    juce::AudioPluginInstance& operator*() const  { return *instance; }
    juce::AudioPluginInstance* operator->() const { return instance.get(); }
    bool isLoaded() const                         { return instance != nullptr; }

private:
    struct Id { Steinberg::Vst::ParamID id = 0; bool known = false, programChange = false, readOnly = false, hidden = false; };

    void findController()
    {
        ids.resize ((size_t) instance->getParameters().size());
        auto* client = instance->getVST3Client();
        auto* component = client != nullptr ? client->getIComponentPtr() : nullptr;
        if (component == nullptr
            || component->queryInterface (Steinberg::Vst::IEditController_iid, (void**) &controller) != Steinberg::kResultOk)
        {
            controller = nullptr; // separate controller: JUCE already reads these correctly
            return;
        }

        for (Steinberg::int32 i = 0; i < controller->getParameterCount(); ++i)
        {
            Steinberg::Vst::ParameterInfo info {};
            controller->getParameterInfo (i, info);
            const auto idText = juce::String ((juce::int64) info.id);
            for (size_t j = 0; j < ids.size(); ++j)
                if (auto* p = instance->getHostedParameter ((int) j); p != nullptr && p->getParameterID() == idText)
                    ids[j] = { info.id, true, (info.flags & Steinberg::Vst::ParameterInfo::kIsProgramChange) != 0,
                               (info.flags & Steinberg::Vst::ParameterInfo::kIsReadOnly) != 0, (info.flags & Steinberg::Vst::ParameterInfo::kIsHidden) != 0 };
        }
    }

    // JUCE copies knob values before some plugins have them ready, so correct its copy
    void syncValues()
    {
        if (controller == nullptr)
            return;
        for (size_t i = 0; i < ids.size(); ++i)
            if (ids[i].known && ! ids[i].programChange) // sending a program change could load a preset
                instance->getParameters()[(int) i]->setValue (getValue ((int) i));
    }

    std::unique_ptr<juce::AudioPluginInstance> instance;
    Steinberg::Vst::IEditController* controller = nullptr;
    std::vector<Id> ids;
};
