#include "MainWindow.h"

using namespace juce;

namespace
{
constexpr int barHeight = 108, sideWidth = 500, gap = 10, leastHeight = 760;

HWND createContainer()
{
    static const auto registered = []
    {
        WNDCLASSW c {};
        c.lpfnWndProc = DefWindowProcW;
        c.hInstance = GetModuleHandleW (nullptr);
        c.lpszClassName = L"SoundSnoopContainer";
        c.hbrBackground = (HBRUSH) GetStockObject (BLACK_BRUSH);
        return RegisterClassW (&c);
    }();
    ignoreUnused (registered);
    return CreateWindowExW (0, L"SoundSnoopContainer", L"", WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                            0, 0, 10, 10, nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
}

String timeText (double seconds)
{
    if (seconds < 60)   return "about " + String (jmax (1, roundToInt (seconds))) + " s left";
    if (seconds < 5400) return "about " + String (roundToInt (seconds / 60.0)) + " min left";
    return "about " + String (seconds / 3600.0, 1) + " hours left";
}

const char* const scanFirst = "Press Scan first. A hidden copy of the plugin then moves every knob by itself, and an explanation of each one appears here. Your own settings stay as they are.";
} // namespace

//==============================================================================
MainComponent::MainComponent (Options o) : options (std::move (o))
{
    for (auto* c : std::initializer_list<Component*> { &pluginBox, &browseButton, &soundBox, &playButton, &throughButton,
                                                       &volumeLabel, &volumeSlider, &statusLabel, &scanButton, &creditsButton,
                                                       &nowView, &detailsButton, &graphsButton, &tinyButton, &explanations })
        addAndMakeVisible (c);
    for (auto* c : std::initializer_list<Component*> { &messageTitle, &messageText, &reloadButton, &freshButton, &progressBar, &progressLabel, &cancelButton })
        addChildComponent (c);

    findPlugins();
    pluginBox.setTextWhenNothingSelected ("Choose a plugin");
    pluginBox.onChange = [this]
    {
        const auto i = pluginBox.getSelectedId() - 1;
        if (isPositiveAndBelow (i, pluginPaths.size()))
            openPlugin (pluginPaths[i], false);
    };
    browseButton.onClick = [this] { browse(); };

    sounds = SoundLibrary::all();
    for (size_t i = 0; i < sounds.size(); ++i)
        soundBox.addItem (sounds[i].label, (int) i + 1);
    soundBox.setSelectedId (1, dontSendNotification);
    soundBox.onChange = [this]
    {
        if (plugin != nullptr)
        {
            copyText (plugin->data().soundPath, sounds[(size_t) soundBox.getSelectedItemIndex()].id);
            ++plugin->data().soundChange;
        }
    };

    playButton.setClickingTogglesState (true);
    playButton.onClick = [this]
    {
        playButton.setButtonText (playButton.getToggleState() ? "Stop" : "Play");
        if (plugin != nullptr)
            plugin->data().playing = playButton.getToggleState() ? 1 : 0;
    };
    throughButton.setClickingTogglesState (true);
    throughButton.setToggleState (true, dontSendNotification);
    throughButton.setTooltip ("Switches between the sound with and without the plugin. Only the sound without the plugin is adjusted, so that both are equally loud.");
    throughButton.onClick = [this]
    {
        throughButton.setButtonText (throughButton.getToggleState() ? "With plugin" : "Without plugin");
        if (plugin != nullptr)
            plugin->data().usePlugin = throughButton.getToggleState() ? 1 : 0;
    };
    volumeSlider.setRange (-60.0, 0.0, 1.0);
    volumeSlider.setTextValueSuffix (" dB");
    volumeSlider.setValue (-18.0, dontSendNotification);
    volumeSlider.onValueChange = [this]
    {
        if (plugin != nullptr)
            plugin->data().volumeDb = (float) volumeSlider.getValue();
    };

    scanButton.onClick = [this] { pressScan(); };
    cancelButton.onClick = [this]
    {
        job.cancel();
        cancelButton.setEnabled (false);
        progressLabel.setText ("Cancelling...", dontSendNotification);
    };
    creditsButton.onClick = [this] { showCredits(); };
    for (auto* b : { &detailsButton, &graphsButton, &tinyButton })
    {
        b->setClickingTogglesState (true);
        b->onClick = [this]
        {
            explanations.setShow ({ detailsButton.getToggleState(), graphsButton.getToggleState(), tinyButton.getToggleState() });
            updateNow();
            resized();
        };
    }
    for (auto* b : { &detailsButton, &graphsButton, &tinyButton, &throughButton, &playButton })
        b->setColour (TextButton::buttonOnColourId, Colour (0xff1b64be));
    nowView.setViewedComponent (&nowText, false);
    nowView.setScrollBarsShown (true, false);

    messageTitle.setFont (FontOptions (20.0f, Font::bold));
    messageText.setFont (FontOptions (15.0f));
    messageText.setJustificationType (Justification::topLeft);
    reloadButton.onClick = [this] { openPlugin (currentPath, true); };
    freshButton.onClick = [this] { openPlugin (currentPath, false); };

    showMessage ("Choose a plugin to start", "Pick one from the list at the top, or press Find.", false);
    explanations.setMessage (scanFirst);
    auto room = 1000;
    if (auto* screen = Desktop::getInstance().getDisplays().getPrimaryDisplay()) room = (int) screen->userBounds.getHeight() - 60;
    setSize (gap * 3 + pluginSize.x + sideWidth, jmin (room, leastHeight));
    startTimerHz (20);

    if (options.plugin.isNotEmpty())
        MessageManager::callAsync ([safe = SafePointer (this)] { if (safe != nullptr) safe->openPlugin (safe->options.plugin, false); });
}

MainComponent::~MainComponent()
{
    stopTimer();
    job.cancel();
    closePlugin();
}

void MainComponent::findPlugins()
{
    const File folder ("C:\\Program Files\\Common Files\\VST3");
    for (const auto& entry : RangedDirectoryIterator (folder, true, "*.vst3", File::findFilesAndDirectories))
        if (! entry.getFile().getFullPathName().dropLastCharacters (5).containsIgnoreCase (".vst3")) // skip files inside bundles
            pluginPaths.add (entry.getFile().getFullPathName());

    std::sort (pluginPaths.begin(), pluginPaths.end(), [] (const String& a, const String& b)
               { return File (a).getFileName().compareIgnoreCase (File (b).getFileName()) < 0; });
    for (int i = 0; i < pluginPaths.size(); ++i)
        pluginBox.addItem (File (pluginPaths[i]).getFileNameWithoutExtension(), i + 1);
}

void MainComponent::browse()
{
    chooser = std::make_unique<FileChooser> ("Choose a VST3 effect", File ("C:\\Program Files\\Common Files\\VST3"), "*.vst3");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& c)
    {
        if (c.getResult() != File())
        {
            pluginBox.setSelectedId (0, dontSendNotification);
            openPlugin (c.getResult().getFullPathName(), false);
        }
    });
}

File MainComponent::getUserFile (const String& path, const String& folder, const String& ending) const
{
    auto f = File::getSpecialLocation (File::currentExecutableFile).getSiblingFile ("Sound Snoop data");
    if (folder.isNotEmpty()) f = f.getChildFile (folder);
    return f.getChildFile (File (path).getFileNameWithoutExtension() + "_" + String::toHexString (path.toLowerCase().hashCode64()) + ending);
}

void MainComponent::closePlugin()
{
    if (container != nullptr)
        container->setVisible (false);
    summary.reset();
    step = SummaryStep::nothing;
    plugin.reset();    // first the process, then the window that held it
    container.reset();
}

void MainComponent::openPlugin (const String& path, bool restore)
{
    closePlugin();
    if (path != currentPath)
    {
        scan = {};
        explanations.setMessage (getScanFile (path).existsAsFile() ? String ("Opening the saved scan...") : String (scanFirst));
        if (! job.isScanning()) job.load (path, getScanFile (path));
    }
    measured.reset();
    summaryError.clear();
    currentPath = path;
    pluginBox.setText (File (path).getFileNameWithoutExtension(), dontSendNotification);
    lastWasReload = restore;
    textVersion = 0;
    seenPixels = {};
    movesSeen = 0;

    PluginHandle::Options o;
    o.pluginPath = path;
    o.stateFile = getStateFile (path);
    o.restoreState = restore && o.stateFile.existsAsFile();
    o.soundPath = sounds[(size_t) soundBox.getSelectedItemIndex()].id;
    o.locked = job.isScanning();
    o.playing = playButton.getToggleState();
    o.usePlugin = throughButton.getToggleState();
    o.volumeDb = (float) volumeSlider.getValue();
    if (auto* peer = getPeer())
        o.mainWindow = (HWND) peer->getNativeHandle();

    if (! options.separateWindow)
    {
        container = std::make_unique<HWNDComponent>();
        container->setHWND (createContainer());
        addChildComponent (*container);
        container->setBounds (gap, barHeight, pluginSize.x, pluginSize.y);
        o.container = (HWND) container->getHWND();
    }

    plugin = std::make_unique<PluginHandle> (o);
    if (job.isScanning()) setLocked (true);
    shownStatus = PluginHandle::Status::running;
    showMessage ("Loading " + File (path).getFileNameWithoutExtension() + "...", "Some plugins take a while the first time.", false);
}

void MainComponent::showMessage (const String& title, const String& text, bool canReload)
{
    const auto show = title.isNotEmpty();
    messageTitle.setText (title, dontSendNotification);
    messageText.setText (text, dontSendNotification);
    messageTitle.setVisible (show);
    messageText.setVisible (show);
    reloadButton.setVisible (canReload);
    freshButton.setVisible (canReload && closedSoonAfterReload);
    if (container != nullptr)
        container->setVisible (! show);
}

bool MainComponent::isPluginReady() const
{
    return plugin != nullptr && plugin->getStatus() == PluginHandle::Status::running && plugin->data().phase == (int) Phase::running;
}

void MainComponent::timerCallback()
{
    ++ticks;
    updatePlugin();
    updateScan();
    updateSummary();
    if (options.commands != File())
        runTestCommands();
    if (options.log != File() && ticks % 4 == 0)
        writeLog();
}

void MainComponent::updatePlugin()
{
    if (plugin != nullptr)
    {
        auto& d = plugin->data();
        const auto status = plugin->getStatus();
        const auto phase = (Phase) d.phase.load();
        const auto name = d.pluginName[0] != 0 ? String::fromUTF8 (d.pluginName) : File (currentPath).getFileNameWithoutExtension();

        if (status == PluginHandle::Status::running && phase == Phase::running)
        {
            updateSize();
            if (messageTitle.isVisible())
                showMessage ({}, {}, false);
        }
        else if (status == PluginHandle::Status::running && phase == Phase::failed && shownStatus != PluginHandle::Status::failed)
        {
            shownStatus = PluginHandle::Status::failed;
            showMessage (name + " couldn't be opened", plugin->getError(), false);
        }
        else if (status != shownStatus && (status == PluginHandle::Status::crashed || status == PluginHandle::Status::closedAfterFreeze
                                           || (status == PluginHandle::Status::failed && shownStatus != PluginHandle::Status::failed)))
        {
            shownStatus = status;
            const auto hasSaved = getStateFile (currentPath).existsAsFile();
            closedSoonAfterReload = lastWasReload && plugin->getUptimeMs() < 60000;
            const String after = hasSaved ? " This app is still fine. Press the button to open the plugin again with your latest saved settings."
                                          : " This app is still fine. Press the button to open the plugin again.";
            if (status == PluginHandle::Status::crashed)
                showMessage (name + " crashed", "The plugin stopped working and closed itself." + after, true);
            else if (status == PluginHandle::Status::closedAfterFreeze)
                showMessage (name + " froze and was closed", "The plugin stopped responding." + after, true);
            else
                showMessage (name + " couldn't be opened", plugin->getError(), false);
        }

        if (const auto version = d.textVersion.load(); version != textVersion && (version & 1) == 0 && isPluginReady())
        {
            textVersion = version;
            explanations.setCurrentValues (getValues());
            updateNow();
        }

        String s = name;
        if (status == PluginHandle::Status::notResponding)
            s << "  |  not responding";
        else if (status == PluginHandle::Status::running && phase == Phase::running)
        {
            s << "  |  output " << String (Decibels::gainToDecibels (d.outputPeak.load(), -100.0f), 0) << " dB";
            if (const auto i = d.lastMoved.load(); i >= 0)
                s << "  |  last moved: " << String::fromUTF8 (d.params[i].name) << " = " << String::fromUTF8 (d.params[i].text);
            if (d.message[0] != 0)
                s << "  |  " << String::fromUTF8 (d.message);
        }
        if (job.isScanning())
            s << "  |  locked until the scan ends";
        statusLabel.setText (s, dontSendNotification);
    }
}

//==============================================================================
std::vector<float> MainComponent::getValues() const
{
    std::vector<float> v;
    if (plugin != nullptr)
        for (int i = 0; i < plugin->data().numParams; ++i) v.push_back (plugin->data().params[i].value);
    return v;
}

void MainComponent::pressScan()
{
    if (job.isScanning() || currentPath.isEmpty() || plugin == nullptr) return;
    setLocked (true);
    job.scan (currentPath, getScanFile (currentPath));
}

// Nobody can change the plugin during a scan
void MainComponent::setLocked (bool lock)
{
    if (plugin != nullptr) plugin->data().locked = lock ? 1 : 0;
    if (container != nullptr)
    {
        EnableWindow ((HWND) container->getHWND(), ! lock);
        if (auto* peer = getPeer(); lock && peer != nullptr) SetFocus ((HWND) peer->getNativeHandle()); // takes the keyboard away from it too
    }
}

void MainComponent::updateScan()
{
    const auto scanning = job.isScanning();
    if (scanning != wasScanning)
    {
        wasScanning = scanning;
        setLocked (scanning);
        for (auto* c : std::initializer_list<Component*> { &progressBar, &progressLabel, &cancelButton }) c->setVisible (scanning);
        cancelButton.setEnabled (true);
        pluginBox.setEnabled (! scanning);
        browseButton.setEnabled (! scanning);
        resized();
    }
    if (scanning)
    {
        const auto p = job.getProgress();
        progressValue = p.part;
        if (cancelButton.isEnabled())
            progressLabel.setText (p.stage + (p.total > 0 ? " (" + String (p.done) + " of " + String (p.total) + ")" : String()) + ", "
                                   + (p.secondsLeft >= 0 ? timeText (p.secondsLeft) : String ("estimating the time...")), dontSendNotification);
    }
    if (auto f = job.takeFinished())
    {
        if (f->pluginPath == currentPath)
        {
            if (f->result != nullptr)
            {
                scan = *f;
                explanations.setScan (scan, scan.result->fileStamp != fileStampOf (currentPath));
            }
            else if (scan.result == nullptr)
                explanations.setMessage (f->error == "Cancelled" ? "The scan was cancelled. " + String (scanFirst) : f->error);
            else if (f->error != "Cancelled")
            {
                scan.note = "The new scan didn't work, so this is the one before it. " + f->error;
                explanations.setScan (scan, scan.result->fileStamp != fileStampOf (currentPath));
            }
        }
        updateNow();
        resized();
    }
    scanButton.setEnabled (! scanning && ! job.isLoading() && plugin != nullptr && isPluginReady());
    scanButton.setButtonText (scan.result != nullptr ? "Scan again" : "Scan");
}

//==============================================================================
void MainComponent::updateSummary()
{
    if (! isPluginReady()) return;
    auto& d = plugin->data();
    const auto before = step;

    if (summary == nullptr)
    {
        summary = std::make_unique<SettingsSummary> (currentPath);
        step = SummaryStep::waiting;
        movesSeen = d.moves;
        lastMoveAt = nowMs();
    }
    if (const auto m = d.moves.load(); m != movesSeen)
    {
        movesSeen = m;
        lastMoveAt = nowMs();
        step = SummaryStep::waiting;
    }
    if (step == SummaryStep::waiting && nowMs() - lastMoveAt > 700 && ! job.isScanning())
    {
        saveWanted = ++d.saveNow;
        step = SummaryStep::saving;
    }
    if (step == SummaryStep::saving && d.saveDone == saveWanted && d.moves == movesSeen)
    {
        summary->measure (++summaryId, getValues(), getStateFile (currentPath));
        step = SummaryStep::measuring;
    }
    if (auto a = summary->takeAnswer(); a && a->id == summaryId && step == SummaryStep::measuring)
    {
        step = SummaryStep::nothing;
        ++summariesDone;
        summaryError = a->error;
        if (a->error.isEmpty()) measured = a->m; else measured.reset();
    }
    if (step != before) updateNow();
}

// The box at the top: the whole plugin at its current settings, and the knob that was turned last
void MainComponent::updateNow()
{
    using Style = RichText::Style;
    std::vector<RichText::Line> lines;
    const auto details = detailsButton.getToggleState(), tiny = tinyButton.getToggleState();
    const auto addFindings = [&] (const std::vector<Finding>& findings)
    {
        for (auto& f : findings)
            if (f.tiny ? tiny : details) lines.push_back ({ f.text, Style::bullet, f.tiny ? "Tiny:" : "" });
    };

    if (summaryError.isNotEmpty())
        lines.push_back ({ summaryError, Style::body, "Whole plugin now" });
    else if (measured)
    {
        const auto findings = describeSettings (*measured, scan.result != nullptr ? scan.result->variation : Measurement());
        const auto g = glanceOf (findings, 3);
        lines.push_back ({ g.isNotEmpty() ? g : findings.empty() ? String ("No change to the sound found with these tests") : String ("Only tiny changes to the sound"), Style::body, "Whole plugin now" });
        addFindings (findings);
    }
    else
        lines.push_back ({ plugin == nullptr ? "Choose a plugin first." : "Measuring...", Style::body, "Whole plugin now" });
    if (measured && step != SummaryStep::nothing)
        lines.push_back ({ job.isScanning() ? "This is measured again after the scan." : "Measuring your new settings...", Style::small });

    if (plugin != nullptr)
    {
        const auto& d = plugin->data();
        if (const auto i = d.lastMoved.load(); i >= 0 && i < d.numParams)
        {
            const auto name = String::fromUTF8 (d.params[i].name), value = String::fromUTF8 (d.params[i].text);
            if (scan.result == nullptr)
                lines.push_back ({ "Press Scan first", Style::body, name + " = " + value });
            else
            {
                const auto now = describeKnobNow (*scan.result, *scan.explanation, i, getValues());
                lines.push_back ({ now.glance, Style::body, name + " = " + value });
                addFindings (now.findings);
                for (auto& c : now.cautions) lines.push_back ({ c, Style::small });
            }
        }
        else
            lines.push_back ({ "Turn a knob to see what it is doing at that position.", Style::small });
    }
    const auto old = nowText.getHeight();
    nowText.setLines (lines);
    if (nowText.heightFor (jmax (100, nowView.getWidth() - 14)) != old) resized();
}

void MainComponent::showCredits()
{
    auto* text = new TextEditor();
    text->setMultiLine (true);
    text->setReadOnly (true);
    text->setCaretVisible (false);
    text->setFont (FontOptions (15.0f));
    text->setText (SoundLibrary::credits());
    text->setSize (640, 480);
    DialogWindow::LaunchOptions o;
    o.content.setOwned (text);
    o.dialogTitle = "Credits";
    o.dialogBackgroundColour = Theme::surface;
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void MainComponent::updateSize()
{
    auto* peer = getPeer();
    const Point<int> pixels { plugin->data().editorWidth, plugin->data().editorHeight };
    if (peer == nullptr || container == nullptr || pixels.x <= 0 || pixels.y <= 0)
        return;

    const auto scale = peer->getPlatformScaleFactor();
    const Point<int> size { roundToInt (std::ceil (pixels.x / scale)), roundToInt (std::ceil (pixels.y / scale)) };
    if (size == pluginSize && container->getWidth() == size.x && seenPixels == pixels)
        return;
    seenPixels = pixels;
    pluginSize = size;
    container->setBounds (gap, barHeight, size.x, size.y);

    // Grow the window when the plugin needs more room; never shrink one the user has made bigger
    const auto w = jmax (getWidth(), gap * 3 + size.x + sideWidth);
    const auto h = jmax (getHeight(), barHeight + size.y + gap);
    if (w != getWidth() || h != getHeight())
        setSize (w, h);
    else
        resized();
}

void MainComponent::paint (Graphics& g)
{
    g.fillAll (Theme::page);
    g.setColour (Colours::black.withAlpha (0.25f));
    g.fillRect (gap, barHeight, pluginSize.x, pluginSize.y);
    g.setColour (Theme::grid);
    g.fillRect (explanations.getX(), explanations.getY() - 6, explanations.getWidth(), 1);
}

void MainComponent::resized()
{
    auto area = getLocalBounds().reduced (gap, 8);
    auto row = area.removeFromTop (30);
    pluginBox.setBounds (row.removeFromLeft (190));
    row.removeFromLeft (4);
    browseButton.setBounds (row.removeFromLeft (60));
    row.removeFromLeft (4);
    scanButton.setBounds (row.removeFromLeft (100));
    creditsButton.setBounds (row.removeFromRight (70));
    area.removeFromTop (4);
    row = area.removeFromTop (30);
    playButton.setBounds (row.removeFromLeft (60));
    row.removeFromLeft (4);
    throughButton.setBounds (row.removeFromLeft (126));
    row.removeFromLeft (8);
    auto volume = row.removeFromRight (230);
    volumeLabel.setBounds (volume.removeFromLeft (62));
    volumeSlider.setBounds (volume);
    soundBox.setBounds (row.withTrimmedRight (6));
    area.removeFromTop (2);
    statusLabel.setBounds (area.removeFromTop (24));
    if (container != nullptr)
        container->setBounds (gap, barHeight, pluginSize.x, pluginSize.y);

    auto message = juce::Rectangle<int> (gap, barHeight, pluginSize.x, pluginSize.y).reduced (16);
    messageTitle.setBounds (message.removeFromTop (56));
    messageText.setBounds (message.removeFromTop (100));
    reloadButton.setBounds (message.removeFromTop (36).withWidth (jmin (200, message.getWidth())));
    message.removeFromTop (8);
    freshButton.setBounds (message.removeFromTop (36).withWidth (jmin (240, message.getWidth())));

    auto side = getLocalBounds().withTrimmedTop (barHeight).withTrimmedBottom (gap).withTrimmedRight (gap)
                                .withTrimmedLeft (gap * 2 + pluginSize.x);
    if (progressBar.isVisible())
    {
        progressLabel.setBounds (side.removeFromTop (24));
        auto line = side.removeFromTop (28);
        cancelButton.setBounds (line.removeFromRight (80));
        line.removeFromRight (6);
        progressBar.setBounds (line);
        side.removeFromTop (8);
    }
    side.removeFromTop (6);
    const auto textWidth = jmax (100, side.getWidth() - 14), wanted = nowText.heightFor (textWidth);
    nowText.setSize (textWidth, wanted);
    nowView.setBounds (side.removeFromTop (jmin (wanted, side.getHeight() * 2 / 5)));
    side.removeFromTop (8);
    auto buttons = side.removeFromTop (26);
    detailsButton.setBounds (buttons.removeFromLeft (90));
    buttons.removeFromLeft (4);
    graphsButton.setBounds (buttons.removeFromLeft (90));
    buttons.removeFromLeft (4);
    tinyButton.setBounds (buttons.removeFromLeft (110));
    side.removeFromTop (10);
    explanations.setBounds (side);
    repaint();
}

//==============================================================================
// Automatic tests: the app writes one line describing itself, and obeys simple commands from a file.
void MainComponent::writeLog()
{
    auto* o = new DynamicObject();
    const var line (o);
    o->setProperty ("tick", ticks);
    o->setProperty ("message", messageTitle.isVisible() ? messageTitle.getText() : String());
    o->setProperty ("reloadShown", reloadButton.isVisible());
    if (auto* peer = getPeer())
        o->setProperty ("mainWindow", (int64) (pointer_sized_int) peer->getNativeHandle());
    if (plugin != nullptr)
    {
        auto& d = plugin->data();
        static const char* names[] { "running", "notResponding", "crashed", "closedAfterFreeze", "failed", "ended" };
        o->setProperty ("status", names[(int) plugin->getStatus()]);
        o->setProperty ("phase", d.phase.load());
        o->setProperty ("pid", (int64) plugin->getProcessId());
        o->setProperty ("exitCode", String::toHexString ((int64) plugin->getExitCode()));
        o->setProperty ("error", plugin->getError());
        o->setProperty ("container", container != nullptr ? (int64) (pointer_sized_int) container->getHWND() : 0);
        o->setProperty ("editor", String (d.editorWidth) + "x" + String (d.editorHeight));
        o->setProperty ("blocks", (int64) d.audioBlocks.load());
        o->setProperty ("late", (int64) d.lateBlocks.load());
        o->setProperty ("busiest", d.busiest.load());
        o->setProperty ("peak", d.outputPeak.load());
        o->setProperty ("locked", d.locked.load());
        o->setProperty ("matchDb", d.matchDb.load());
        o->setProperty ("heardDb", d.heardDb.load());
        o->setProperty ("containerEnabled", container != nullptr && IsWindowEnabled ((HWND) container->getHWND()));
        o->setProperty ("saves", (int64) d.savedStates.load());
        auto* params = new DynamicObject();
        for (int i = 0; i < jmin (40, d.numParams.load()); ++i)
            params->setProperty (Identifier (String::fromUTF8 (d.params[i].name).replaceCharacter (' ', '_')), String::fromUTF8 (d.params[i].text));
        o->setProperty ("params", var (params));
    }
    o->setProperty ("command", lastCommand.upToFirstOccurrenceOf (" ", false, false).getIntValue());
    o->setProperty ("playing", playButton.getToggleState());
    o->setProperty ("tip", nowText.getMeaningAt (tipPosition));
    o->setProperty ("scanning", job.isScanning());
    o->setProperty ("hasScan", scan.result != nullptr);
    o->setProperty ("scanDate", scan.result != nullptr ? scan.result->date : String());
    o->setProperty ("progress", progressLabel.getText());
    o->setProperty ("scanButton", scanButton.getButtonText());
    o->setProperty ("now", nowText.getPlainText());
    o->setProperty ("summaries", summariesDone);
    o->setProperty ("summaryBusy", step != SummaryStep::nothing);
    o->setProperty ("explanations", explanations.getPlainText());
    o->setProperty ("graphs", explanations.getNumGraphs());
    options.log.replaceWithText (JSON::toString (line, true));
}

void MainComponent::runTestCommands()
{
    // "<number> <command> [arguments]": the number makes each command run once
    const auto text = options.commands.loadFileAsString().trim();
    if (text.isEmpty() || text == lastCommand)
        return;
    lastCommand = text;
    const auto parts = StringArray::fromTokens (text, " ", "\"");
    const auto what = parts[1];
    if (what == "param" && plugin != nullptr)
    {
        plugin->data().paramIndex = parts[2].getIntValue();
        plugin->data().paramValue = parts[3].getFloatValue();
        ++plugin->data().paramChange;
    }
    else if (what == "reload")  reloadButton.triggerClick();
    else if (what == "open")    openPlugin (parts[2].unquoted(), false);
    else if (what == "play")    playButton.triggerClick();
    else if (what == "volume")  volumeSlider.setValue (parts[2].getDoubleValue());
    else if (what == "scan")    pressScan();
    else if (what == "cancel")  cancelButton.triggerClick();
    else if (what == "through") throughButton.triggerClick();
    else if (what == "details") detailsButton.triggerClick();
    else if (what == "graphs")  graphsButton.triggerClick();
    else if (what == "tiny")    tinyButton.triggerClick();
    else if (what == "tip")     tipPosition = { parts[2].getFloatValue(), parts[3].getFloatValue() };
    else if (what == "credits") showCredits();
    else if (what == "sound")   soundBox.setSelectedId (parts[2].getIntValue());
    else if (what == "scroll")  explanations.setViewPosition (0, parts[2].getIntValue());
    else if (what == "quit")    JUCEApplicationBase::quit();
}

//==============================================================================
MainWindow::MainWindow (MainComponent::Options o)
    : DocumentWindow ("Sound Snoop", Desktop::getInstance().getDefaultLookAndFeel().findColour (backgroundColourId), allButtons)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new MainComponent (std::move (o)), true);
    setResizable (true, false);
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

void MainWindow::closeButtonPressed() { JUCEApplicationBase::quit(); }
