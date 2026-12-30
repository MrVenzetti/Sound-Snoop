// One program, three jobs: the main app, the process that runs the plugin (started with --live),
// or a hidden scan process that measures its own copy of the plugin (--scan-worker).
#include "LiveProcess.h"
#include "MainWindow.h"

using namespace juce;

class SoundSnoopApp final : public JUCEApplication
{
public:
    const String getApplicationName() override    { return "Sound Snoop"; }
    const String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override    { return true; }

    void initialise (const String& commandLine) override
    {
        if (runAsScanWorker (getCommandLineParameterArray()))
            return;

        const ArgumentList args ("app", commandLine);
        auto value = [&] (const char* name) { return args.containsOption (name) ? args.getValueForOption (name).unquoted() : String(); };

        if (const auto name = value ("--live"); name.isNotEmpty())
        {
            live = std::make_unique<LiveProcess> (name);
            return;
        }

        MainComponent::Options o;
        o.plugin = value ("--plugin");
        o.separateWindow = args.containsOption ("--separate-window");
        if (const auto f = value ("--test-log"); f.isNotEmpty())      o.log = File (f);
        if (const auto f = value ("--test-commands"); f.isNotEmpty()) o.commands = File (f);
        window = std::make_unique<MainWindow> (o);
    }

    void shutdown() override
    {
        window.reset();
        live.reset();
    }

private:
    std::unique_ptr<MainWindow> window;
    std::unique_ptr<LiveProcess> live;
};

START_JUCE_APPLICATION (SoundSnoopApp)
