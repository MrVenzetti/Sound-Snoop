// Command-line version of the scanner, used to test it. It can scan a VST3 or a simple effect written in code
// (every .cpp in src/scan_tool/effects is built in).
#include "../scan/CodeEffect.h"
#include "../scan/Explain.h"
#include "../scan/Focus.h"
#include "../scan/Scan.h"

#include <juce_events/juce_events.h>
#include <cstdlib>
#include <iostream>

using namespace juce;

static void print (const String& s) { std::cout << s << std::endl; }

// <name>.txt = the overview, <name> details.txt = everything
static bool saveTexts (const File& json, const ScanResult& r)
{
    const auto e = explain (r);
    return json.withFileExtension ("txt").replaceWithText (e.toGlance())
        && json.getSiblingFile (json.getFileNameWithoutExtension() + " details.txt").replaceWithText (e.toText());
}

// The left side of the app as text
static void printPanel (const ScanResult& r)
{
    const auto show = [&] (const String& title, const Measurement& m)
    {
        print (title);
        const auto now = panelNow (m, r.variation);
        for (auto& x : now.readings) print ("    " + x.label.paddedRight (' ', 28) + (x.text + " " + x.unit).trimEnd());
        if (now.readings.empty())        print ("    (no figures)");
        print ("    Frequency response graph: " + String (now.response ? "shown" : "not shown"));
        if (now.unchanged.isNotEmpty())  print ("    No change: " + now.unchanged);
        if (now.unmeasured.isNotEmpty()) print ("    Couldn't measure: " + now.unmeasured);
        if (now.levelFollowsTone)        print ("    Changes only through the EQ: level");
        if (now.left.isNotEmpty())       print ("    Also changes: " + now.left);
    };
    print (r.name);
    print ("  Headline after the scan:      " + explain (r).focus);
    print ("  Headline before the scan:     " + focusSoFar (r.atStart, {}));
    show ("  At the starting settings", r.atStart);
    if (r.workingFound && ! r.workingIsStart) show ("  Where the main effect clearly works", r.atWorking);
}

int main (int argc, char* argv[])
{
    const ScopedJuceInitialiser_GUI juceIsRunning;
    StringArray arguments;
    for (int i = 1; i < argc; ++i) arguments.add (String::fromUTF8 (argv[i]));
    if (runAsScanWorker (arguments)) return 0;

    auto value = [&] (const String& name) -> String
    {
        for (auto& a : arguments) if (a.startsWith (name + "=")) return a.fromFirstOccurrenceOf ("=", false, false).unquoted();
        return {};
    };
    const auto file = [] (const String& path) { return File::getCurrentWorkingDirectory().getChildFile (path); };

    if (arguments.contains ("--list"))
    {
        for (auto& make : codeEffects()) print ("code:" + make()->getName());
        return 0;
    }

    if (const auto target = value ("--measure"); target.isNotEmpty())
    {
        // One setting: --set=0:0.5,2:1 (setting number : position from 0 to 1)
        String error;
        auto t = Target::open (target, error);
        if (t == nullptr) { print ("ERROR " + error); return 1; }
        std::vector<float> values;
        int n = 0;
        for (auto& k : t->getSettings())
        {
            values.push_back (k.start);
            print (String (n++) + "  " + k.name + "  start=" + k.startText + (k.isSwitch ? "  switch" : "") + "  positions=" + String (k.positions.size())
                   + "  " + k.texts.front() + " ... " + k.texts.back() + (k.skip.isNotEmpty() ? "  SKIP: " + k.skip : String()) + (k.doubt.isNotEmpty() ? "  NOTE: " + k.doubt : String()));
        }
        for (auto& s : StringArray::fromTokens (value ("--set"), ",", {}))
            values[(size_t) s.upToFirstOccurrenceOf (":", false, false).getIntValue()] = s.fromFirstOccurrenceOf (":", false, false).getFloatValue();
        Measurer measurer;
        const auto began = Time::getMillisecondCounterHiRes();
        const auto m = measurer.measure (*t, values);
        print ("took " + String (Time::getMillisecondCounterHiRes() - began, 0) + " ms");
        String line;
        for (int i = 0; i < Measurement::names().size(); ++i)
            line << Measurement::names()[i] << "=" << String (m.values[(size_t) i], 3) << (i % 8 == 7 ? "\n" : "  ");
        print (line);
        std::cout.flush();
        std::_Exit (0); // some plugins hang when closed
    }

    if (const auto target = value ("--scan"); target.isNotEmpty())
    {
        ScanOptions o;
        o.target = target;
        o.workers = value ("--workers").getIntValue();
        String lastStage;
        o.progress = [&] (const ScanProgress& p)
        {
            if (p.stage != lastStage || p.done == p.total) print (p.stage + ": " + String (p.done) + " of " + String (p.total));
            lastStage = p.stage;
        };
        ScanResult r;
        if (const auto error = runScan (o, r); error.isNotEmpty()) { print ("ERROR " + error); return 1; }
        const auto out = file (value ("--out"));
        out.getParentDirectory().createDirectory();
        if (! out.replaceWithText (JSON::toString (r.toVar(), true)) || ! saveTexts (out, r))
        { print ("ERROR couldn't save " + out.getFullPathName()); return 1; }
        print ("Done: " + String (r.tests) + " tests in " + String (r.seconds, 1) + " s, " + String (r.failures.size()) + " problems. Saved " + out.getFullPathName());
        return 0;
    }

    if (const auto saved = value ("--explain"); saved.isNotEmpty()) // again from a saved scan, without measuring
    {
        const auto in = file (saved);
        const auto r = ScanResult::fromVar (JSON::parse (in));
        if (r.settings.empty()) { print ("ERROR no scan in " + in.getFullPathName()); return 1; }
        saveTexts (in, r);
        return 0;
    }

    if (const auto saved = value ("--panel"); saved.isNotEmpty()) // the left side of the app, from a saved scan
    {
        const auto r = ScanResult::fromVar (JSON::parse (file (saved)));
        if (r.settings.empty()) { print ("ERROR no scan in " + file (saved).getFullPathName()); return 1; }
        printPanel (r);
        return 0;
    }

    if (const auto saved = value ("--check-saving"); saved.isNotEmpty()) // small file and dropped pairs must give the same text
    {
        auto r = ScanResult::fromVar (JSON::parse (file (saved)));
        const auto before = explain (r);
        const auto again = [&] { const auto e = explain (ScanResult::fromVar (JSON::parse (JSON::toString (r.toVar (true), true)))); return e.toText() == before.toText() && e.toGlance() == before.toGlance(); };
        const auto small = again();
        const auto began = Time::getMillisecondCounterHiRes();
        explain (r);
        const auto took = Time::getMillisecondCounterHiRes() - began;
        dropPairs (r, before);
        print ("small file: " + String (small ? "same" : "DIFFERENT") + ", without pairs: " + String (again() ? "same" : "DIFFERENT") + ", explaining takes " + String (took, 0) + " ms");
        return 0;
    }

    print ("ScanTool --list | --measure=TARGET [--set=0:0.5,1:1] | --scan=TARGET --out=FILE.json [--workers=N]");
    print ("ScanTool --explain=FILE.json (writes the texts again) | --panel=FILE.json (prints the left side of the app)");
    print ("TARGET is code:Name or \"C:\\path\\plugin.vst3\"");
    return 0;
}
