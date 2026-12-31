#include "LiveProcess.h"
#include "SoundLibrary.h"

using namespace juce;

//==============================================================================
void LoudnessMeter::prepare (double rate)
{
    for (auto& f : filters)
    {
        f[0].setCoefficients (IIRCoefficients::makeHighShelf (rate, 1500.0, 0.707, 1.585f));
        f[1].setCoefficients (IIRCoefficients::makeHighPass (rate, 38.0, 0.5));
        f[0].reset();
        f[1].reset();
    }
    perSlice = (int) (rate * 0.1);
    clear();
}

bool LoudnessMeter::add (float left, float right)
{
    const auto l = filters[0][1].processSingleSampleRaw (filters[0][0].processSingleSampleRaw (left));
    const auto r = filters[1][1].processSingleSampleRaw (filters[1][0].processSingleSampleRaw (right));
    sum += (double) l * l + (double) r * r;
    if (++samples < perSlice)
        return false;
    slice[(size_t) at] = sum / samples;
    at = (at + 1) % (int) slice.size();
    count = jmin (count + 1, (int) slice.size());
    sum = 0;
    samples = 0;
    return true;
}

double LoudnessMeter::average (int slices) const
{
    slices = jmin (slices, count);
    double total = 0;
    for (int i = 1; i <= slices; ++i) total += slice[(size_t) ((at - i + (int) slice.size()) % (int) slice.size())];
    return slices > 0 ? total / slices : 0.0;
}

void LiveEngine::chooseSound (const String& id)
{
    soundId = id;
    if (rate <= 0)
        return;
    auto next = SoundLibrary::load (id, rate);
    {
        const SpinLock::ScopedLockType lock (soundLock);
        std::swap (sound, next);
        position = 0;
        loopSlices = jlimit (10, 150, (int) std::ceil (sound.getNumSamples() / (rate * 0.1)));
    }
    settingsChanged();
}

void LiveEngine::audioDeviceAboutToStart (AudioIODevice* device)
{
    rate = device->getCurrentSampleRate();
    const auto block = jmax (2048, device->getCurrentBufferSizeSamples());
    plugin.prepare (rate, block);
    work.setSize (jmax (2, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()), block);
    volume.reset (rate, 0.05);
    playFade.reset (rate, 0.02);
    pluginFade.reset (rate, 0.02);
    volume.setCurrentAndTargetValue (0.0f);
    playFade.setCurrentAndTargetValue (0.0f);
    pluginFade.setCurrentAndTargetValue (shared.usePlugin ? 1.0f : 0.0f);
    limiterGain = 1.0f;
    dryGain.reset (rate, 0.15);
    dryGain.setCurrentAndTargetValue (1.0f);
    for (auto* m : { &dryLoudness, &wetLoudness, &heardLoudness }) m->prepare (rate);
    late.setSize (2, 1 << 17);
    late.clear();
    lateAt = 0;
    chooseSound (soundId);
}

void LiveEngine::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* out, int numOut,
                                                   int numSamples, const AudioIODeviceCallbackContext&)
{
    const auto started = Time::getHighResolutionTicks();

    for (int ch = 0; ch < numOut; ++ch)
        if (out[ch] != nullptr)
            FloatVectorOperations::clear (out[ch], numSamples);

    if (numSamples > work.getNumSamples() || numSamples <= 0)
        return;

    AudioBuffer<float> block (work.getArrayOfWritePointers(), work.getNumChannels(), numSamples);
    block.clear();
    float dry[2][8192];
    const auto keepDry = numSamples <= 8192;

    playFade.setTargetValue (shared.playing ? 1.0f : 0.0f);
    {
        const SpinLock::ScopedTryLockType lock (soundLock);
        if (lock.isLocked() && sound.getNumSamples() > 0)
            for (int i = 0; i < numSamples; ++i)
            {
                const auto g = playFade.getNextValue();
                if (g > 0.0f)
                {
                    block.setSample (0, i, sound.getSample (0, position) * g);
                    block.setSample (1, i, sound.getSample (1, position) * g);
                    position = (position + 1) % sound.getNumSamples();
                }
            }
    }

    if (keepDry)
    {
        const auto mask = late.getNumSamples() - 1, hold = jlimit (0, mask, plugin->getLatencySamples());
        for (int i = 0; i < numSamples; ++i, lateAt = (lateAt + 1) & mask)
            for (int ch = 0; ch < 2; ++ch)
            {
                late.setSample (ch, lateAt, block.getSample (ch, i));
                dry[ch][i] = late.getSample (ch, (lateAt - hold) & mask);
            }
    }

    // The plugin always runs, so its meters and memory behave normally even when we listen without it
    shared.audioEntered = nowMs();
    {
        const ScopedLock lock (plugin->getCallbackLock());
        midi.clear();
        if (! plugin->isSuspended())
            plugin->processBlock (block, midi);
    }
    shared.audioEntered = 0;

    volume.setTargetValue (Decibels::decibelsToGain (shared.volumeDb.load()));
    pluginFade.setTargetValue (shared.usePlugin ? 1.0f : 0.0f);
    const auto release = std::exp (-1.0f / (float) (rate * 0.1));
    const auto right = plugin->getTotalNumOutputChannels() == 1 ? 0 : 1;
    float peak = 0.0f;
    const auto listening = keepDry && shared.playing && ! playFade.isSmoothing();

    // Equal loudness: only the sound without the plugin is adjusted. After a change, only what came later counts
    if (const auto c = changes.load(); c != changesSeen)
    {
        changesSeen = c;
        slicesSinceChange = 0;
    }

    for (int i = 0; i < numSamples; ++i)
    {
        const auto wet = keepDry ? pluginFade.getNextValue() : 1.0f;
        const auto g = volume.getNextValue();
        auto l = block.getSample (0, i);
        auto r = block.getSample (right, i);
        if (! std::isfinite (l)) l = 0.0f;
        if (! std::isfinite (r)) r = 0.0f;
        if (keepDry)
        {
            if (listening)
            {
                wetLoudness.add (l, r);
                if (dryLoudness.add (dry[0][i], dry[1][i]))
                {
                    const auto window = jlimit (4, loopSlices.load(), ++slicesSinceChange);
                    if (const auto in = dryLoudness.average (window); in > 1.0e-9)
                        dryGain.setTargetValue ((float) jlimit (0.001, 1000.0, std::sqrt (wetLoudness.average (window) / in)));
                    shared.matchDb = Decibels::gainToDecibels (dryGain.getTargetValue());
                    shared.heardDb = (float) (10.0 * std::log10 (jmax (1.0e-12, heardLoudness.average (loopSlices))));
                }
            }
            const auto level2 = dryGain.getNextValue();
            l = dry[0][i] * level2 + (l - dry[0][i] * level2) * wet;
            r = dry[1][i] * level2 + (r - dry[1][i] * level2) * wet;
            if (listening) heardLoudness.add (l, r);
        }
        l *= g;
        r *= g;

        // Safety limiter: instant attack, slow release, never above -6 dBFS
        const auto level = jmax (std::abs (l), std::abs (r));
        const auto wanted = level > 0.5f ? 0.5f / level : 1.0f;
        limiterGain = jmin (wanted, 1.0f - (1.0f - limiterGain) * release);
        l *= limiterGain;
        r *= limiterGain;
        peak = jmax (peak, std::abs (l), std::abs (r));

        if (numOut > 0 && out[0] != nullptr) out[0][i] = l;
        if (numOut > 1 && out[1] != nullptr) out[1][i] = r;
    }

    shared.outputPeak = jmax (peak, shared.outputPeak.load() * 0.9f);

    const auto used = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - started) * rate / numSamples;
    if (++shared.audioBlocks > 50) // ignore the start-up blocks
    {
        if (used > shared.busiest) shared.busiest = (float) used;
        if (used > 1.0)            ++shared.lateBlocks;
    }
}

//==============================================================================
// Holds the plugin's own window. Inside the app it is a child of a window in the main app's process.
class LiveProcess::EditorHolder final : public Component
{
public:
    EditorHolder (AudioProcessorEditor* e, SharedData& s) : editor (e), shared (s)
    {
        setOpaque (true);
        addAndMakeVisible (*editor);
        setSize (editor->getWidth(), editor->getHeight());
        attach();
    }

    ~EditorHolder() override
    {
        editor.reset();
        removeFromDesktop();
    }

    void paint (Graphics& g) override { g.fillAll (Colours::black); }

    void childBoundsChanged (Component*) override
    {
        editor->setTopLeftPosition (0, 0);
        setSize (editor->getWidth(), editor->getHeight());
        publishSize();
    }

    // Call regularly: follows the main window when it moves to a screen with different scaling
    void checkScaling()
    {
        auto* parent = getParent();
        if (parent == nullptr || ! IsWindow (parent))
            return;
        const auto dpi = GetDpiForWindow (parent);
        if (dpi != 0 && dpi != attachedDpi)
        {
            removeFromDesktop();
            attach();
        }
        publishSize();
    }

private:
    HWND getParent() const { return (HWND) (pointer_sized_int) shared.parentWindow; }

    void attach()
    {
        if (auto* parent = getParent())
        {
            attachedDpi = GetDpiForWindow (parent);
            addToDesktop (0, parent);
            setTopLeftPosition (0, 0);
        }
        else
        {
            setName (shared.pluginName);
            addToDesktop (ComponentPeer::windowHasTitleBar | ComponentPeer::windowAppearsOnTaskbar | ComponentPeer::windowHasDropShadow);
            centreWithSize (getWidth(), getHeight());
        }
        setVisible (true);
        publishSize();
    }

    void publishSize()
    {
        if (auto* peer = getPeer())
        {
            RECT r {};
            GetClientRect ((HWND) peer->getNativeHandle(), &r);
            shared.editorWidth = r.right;
            shared.editorHeight = r.bottom;
        }
    }

    std::unique_ptr<AudioProcessorEditor> editor;
    SharedData& shared;
    UINT attachedDpi = 0;
};

//==============================================================================
LiveProcess::LiveProcess (const String& memoryName) : shared (memoryName, false)
{
    // A crash must end this process at once, without a Windows error box holding it open
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior (0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);

    if (shared.get() == nullptr)
    {
        JUCEApplicationBase::quit();
        return;
    }

    parentProcess = OpenProcess (SYNCHRONIZE, FALSE, shared->parentProcessId);
    shared->windowBeat = nowMs();
    shared->phase = (int) Phase::loading;
    MessageManager::callAsync ([this] { start(); });
}

LiveProcess::~LiveProcess()
{
    stopTimer();
    if (shared.get() != nullptr && shared->phase == (int) Phase::running)
        saveState();
    if (engine != nullptr)
        devices.removeAudioCallback (engine.get());
    devices.closeAudioDevice();
    holder.reset();
    if (parentProcess != nullptr)
        CloseHandle (parentProcess);
}

void LiveProcess::fail (const String& why)
{
    copyText (shared->message, why);
    shared->phase = (int) Phase::failed;
    startTimerHz (20);
}

void LiveProcess::start()
{
    const auto error = plugin.load (String::fromUTF8 (shared->pluginPath), 48000.0, 2048);
    if (error.isNotEmpty())
        return fail (error);

    copyText (shared->pluginName, plugin->getName());
    const File stateFile (String::fromUTF8 (shared->statePath));
    if (shared->restoreState != 0 && stateFile.loadFileAsData (lastSaved))
        plugin.restoreState (lastSaved);

    const auto count = jmin (SharedData::maxParams, plugin->getParameters().size());
    lastValues.resize ((size_t) count);
    streaks.resize ((size_t) count);
    putBack.resize ((size_t) count);
    for (int i = 0; i < count; ++i)
    {
        copyText (shared->params[i].name, plugin->getParameters()[i]->getName (60));
        lastValues[(size_t) i] = plugin.getValue (i);
        shared->params[i].value = lastValues[(size_t) i];
    }
    publishParams (true);
    shared->numParams = count;

    engine = std::make_unique<LiveEngine> (plugin, *shared.get());
    soundSeen = shared->soundChange;
    engine->chooseSound (String::fromUTF8 (shared->soundPath));
    const auto audioError = devices.initialiseWithDefaultDevices (0, 2);
    if (audioError.isNotEmpty() || devices.getCurrentAudioDevice() == nullptr)
        copyText (shared->message, "No sound output was found. " + audioError);
    devices.addAudioCallback (engine.get());

    openWindow();
    shared->windowBeat = nowMs();
    shared->phase = (int) Phase::running;
    startTimerHz (20);
}

void LiveProcess::openWindow()
{
    auto* editor = plugin->hasEditor() ? plugin->createEditorAndMakeActive() : nullptr;
    if (editor == nullptr)
        editor = new GenericAudioProcessorEditor (*plugin); // the plugin has no window of its own
    holder = std::make_unique<EditorHolder> (editor, *shared.get());
}

void LiveProcess::timerCallback()
{
    shared->windowBeat = nowMs();

    if (shared->quit || (parentProcess != nullptr && WaitForSingleObject (parentProcess, 0) == WAIT_OBJECT_0))
    {
        JUCEApplicationBase::quit();
        return;
    }
    if (shared->phase != (int) Phase::running)
        return;

    if (const auto change = shared->soundChange.load(); change != soundSeen)
    {
        soundSeen = change;
        engine->chooseSound (String::fromUTF8 (shared->soundPath));
    }
    if (const auto change = shared->paramChange.load(); change != paramSeen)
    {
        paramSeen = change;
        if (auto* p = plugin->getParameters()[shared->paramIndex]; p != nullptr && ! isLocked)
            p->setValue (shared->paramValue);
    }

    if ((shared->locked != 0) != isLocked)
        setLocked (! isLocked);
    if (const auto wanted = shared->saveNow.load(); wanted != saveSeen)
    {
        saveSeen = wanted;
        publishParams (false);
        saveState();
        shared->saveDone = wanted;
    }

    ++ticks;
    if (ticks % 2 == 0)
        publishParams (false);
    if (ticks % 10 == 0)
        holder->checkScaling();
    if (ticks % 60 == 0)
        saveState();
}

void LiveProcess::publishParams (bool allTexts)
{
    const auto count = (int) lastValues.size();
    bool anyMoved = allTexts;
    int moved = -1;
    for (int i = 0; i < count; ++i)
    {
        const auto v = plugin.getValue (i);
        auto& streak = streaks[(size_t) i];
        if (std::abs (v - lastValues[(size_t) i]) <= 1.0e-6f)
        {
            if (streak < 100) streak = 0;
            continue;
        }
        if (isLocked && streak < 100 && ! plugin.isReadOnly (i) && ! plugin.isProgramChange (i) && putBack[(size_t) i] < 20)
        {
            ++putBack[(size_t) i];                      // nothing may change during a scan
            plugin->getParameters()[i]->setValue (lastValues[(size_t) i]);
            continue;
        }
        lastValues[(size_t) i] = v;
        shared->params[i].value = v;
        anyMoved = true;
        // A control that has been moving for 10 s without a pause is a meter, not a setting being changed
        if (! allTexts && ! plugin.isReadOnly (i) && streak < 100 && ++streak < 100) moved = i;
    }
    if (! anyMoved)
        return;

    ++shared->textVersion; // odd: being written
    for (int i = 0; i < count; ++i)
    {
        auto* p = plugin->getParameters()[i];
        copyText (shared->params[i].text, (p->getText (lastValues[(size_t) i], 40) + " " + p->getLabel()).trim());
    }
    ++shared->textVersion;
    if (moved >= 0)
    {
        shared->lastMoved = moved;
        ++shared->moves;
        engine->settingsChanged();
    }
}

// Switches every window of this process off for the mouse and keyboard, and on again
void LiveProcess::setLocked (bool lock)
{
    isLocked = lock;
    std::fill (putBack.begin(), putBack.end(), 0);
    if (! lock)
    {
        for (auto h : disabledWindows) if (IsWindow (h)) EnableWindow (h, TRUE);
        disabledWindows.clear();
        return;
    }
    if (holder != nullptr)
        if (auto* peer = holder->getPeer()) disabledWindows.push_back ((HWND) peer->getNativeHandle());
    EnumThreadWindows (GetCurrentThreadId(), [] (HWND h, LPARAM list) -> BOOL
    {
        if (IsWindowVisible (h) && IsWindowEnabled (h)) ((std::vector<HWND>*) list)->push_back (h);
        return TRUE;
    }, (LPARAM) &disabledWindows);
    for (auto h : disabledWindows) EnableWindow (h, FALSE);
}

void LiveProcess::saveState()
{
    MemoryBlock state;
    plugin->getStateInformation (state);
    if (state.getSize() > 0 && state != lastSaved)
    {
        const File file (String::fromUTF8 (shared->statePath));
        file.getParentDirectory().createDirectory();
        if (! file.replaceWithData (state.getData(), state.getSize()))
            return;
        // Something changed that isn't one of the listed settings. Plugins that always save something new don't count
        if (lastSaved.getSize() > 0 && shared->moves == movesAtSave && ++unexplainedSaves <= 5) ++shared->moves;
        else if (shared->moves != movesAtSave) unexplainedSaves = 0;
        movesAtSave = shared->moves;
        lastSaved = state;
    }
    ++shared->savedStates;
}
