#include "Scan.h"
#include "Judge.h"
#include "../WindowsApi.h"

#include <juce_events/juce_events.h>
#include <deque>
#include <mutex>
#include <set>
#include <thread>

using namespace juce;

namespace
{
const char* const mark = "@@"; // our lines start with this, in case a plugin prints something itself

template <typename T>
var listOf (const std::vector<T>& items)
{
    Array<var> a;
    for (const auto& i : items) a.add (var (i));
    return a;
}

std::vector<float> floatsFrom (const var& v)
{
    std::vector<float> out;
    if (auto* a = v.getArray()) for (auto& i : *a) out.push_back ((float) i);
    return out;
}

std::vector<int> intsFrom (const var& v)
{
    std::vector<int> out;
    if (auto* a = v.getArray()) for (auto& i : *a) out.push_back ((int) i);
    return out;
}

//==============================================================================
// One hidden process with one copy of the effect. Text lines go in and out.
class Worker
{
public:
    enum class Answer { ok, crashed, frozen, cancelled };

    Worker (const ScanOptions& o) : options (o) {}
    ~Worker() { stop(); }

    bool isRunning() const { return process != nullptr; }

    Answer start (var& info)
    {
        stop();
        SECURITY_ATTRIBUTES inherit { sizeof (inherit), nullptr, TRUE };
        HANDLE childIn = nullptr, childOut = nullptr;
        CreatePipe (&childIn, &toChild, &inherit, 1 << 16);
        CreatePipe (&fromChild, &childOut, &inherit, 1 << 20);
        SetHandleInformation (toChild, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation (fromChild, HANDLE_FLAG_INHERIT, 0);

        job = CreateJobObjectW (nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits {};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject (job, JobObjectExtendedLimitInformation, &limits, sizeof (limits));

        const auto exe = File::getSpecialLocation (File::currentExecutableFile).getFullPathName();
        const auto command = "\"" + exe + "\" --scan-worker \"--target=" + options.target + "\"";
        std::wstring line (command.toWideCharPointer());

        // Hand over only these two pipe ends, so workers started at the same moment don't hold on to each other's
        SIZE_T size = 0;
        InitializeProcThreadAttributeList (nullptr, 1, 0, &size);
        HeapBlock<char> memory (size);
        auto* list = (LPPROC_THREAD_ATTRIBUTE_LIST) memory.getData();
        InitializeProcThreadAttributeList (list, 1, 0, &size);
        HANDLE shared[] { childIn, childOut };
        UpdateProcThreadAttribute (list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, shared, sizeof (shared), nullptr, nullptr);

        STARTUPINFOEXW si {};
        si.StartupInfo.cb = sizeof (si);
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = childIn;
        si.StartupInfo.hStdOutput = childOut;
        si.lpAttributeList = list;
        PROCESS_INFORMATION pi {};
        const auto made = CreateProcessW (exe.toWideCharPointer(), line.data(), nullptr, nullptr, TRUE,
                                          CREATE_SUSPENDED | CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | EXTENDED_STARTUPINFO_PRESENT,
                                          nullptr, nullptr, &si.StartupInfo, &pi);
        DeleteProcThreadAttributeList (list);
        CloseHandle (childIn);
        CloseHandle (childOut);
        if (! made)
            return Answer::crashed;
        AssignProcessToJobObject (job, pi.hProcess);
        ResumeThread (pi.hThread);
        CloseHandle (pi.hThread);
        process = pi.hProcess;
        return read (info, [] { return 90.0; });
    }

    Answer ask (const std::vector<float>& values, var& result, const std::function<double()>& timeout, const File& state = {})
    {
        auto* o = new DynamicObject();
        o->setProperty ("values", listOf (values));
        if (state != File()) o->setProperty ("state", state.getFullPathName());
        const auto text = JSON::toString (var (o), true) + "\n";
        DWORD written = 0;
        if (! WriteFile (toChild, text.toRawUTF8(), (DWORD) text.getNumBytesAsUTF8(), &written, nullptr))
            return fail (Answer::crashed);
        return read (result, timeout);
    }

    void stop()
    {
        if (process != nullptr) TerminateProcess (process, 0);
        for (auto* h : { &process, &job, &toChild, &fromChild })
            if (*h != nullptr) { CloseHandle (*h); *h = nullptr; }
        received.clear();
    }

private:
    Answer fail (Answer a) { stop(); return a; }

    // The time limit is asked for again and again, because it gets shorter once other tests have finished
    Answer read (var& result, const std::function<double()>& timeout)
    {
        const auto start = Time::getMillisecondCounterHiRes();
        for (;;)
        {
            for (auto lineEnd = received.find ('\n'); lineEnd != std::string::npos; lineEnd = received.find ('\n'))
            {
                const auto line = String::fromUTF8 (received.data(), (int) lineEnd);
                received.erase (0, lineEnd + 1);
                if (line.startsWith (mark))
                {
                    result = JSON::parse (line.substring (2));
                    return Answer::ok;
                }
            }
            DWORD available = 0;
            if (! PeekNamedPipe (fromChild, nullptr, 0, nullptr, &available, nullptr))
                return fail (Answer::crashed);
            if (available > 0)
            {
                std::string part (available, 0);
                DWORD got = 0;
                ReadFile (fromChild, part.data(), available, &got, nullptr);
                received.append (part.data(), got);
                continue;
            }
            if (options.cancel != nullptr && *options.cancel)
                return fail (Answer::cancelled);
            if (Time::getMillisecondCounterHiRes() - start > timeout() * 1000.0)
                return fail (Answer::frozen);
            WaitForSingleObject (process, 2);
        }
    }

    const ScanOptions& options;
    HANDLE process = nullptr, job = nullptr, toChild = nullptr, fromChild = nullptr;
    std::string received;
};

//==============================================================================
struct Test
{
    ScanPoint* result = nullptr;
    std::vector<int> settings; // which settings to blame if it goes wrong
};

class Runner
{
public:
    Runner (const ScanOptions& o, ScanResult& r) : options (o), result (r)
    {
        const auto wanted = howMany (o);
        for (int i = 0; i < wanted; ++i)
            workers.push_back (std::make_unique<Worker> (options));
    }

    static int howMany (const ScanOptions& o) { return o.workers > 0 ? o.workers : jlimit (1, 12, SystemStats::getNumPhysicalCpus() - 2); }

    int later = 0; // a guess of how many tests follow after the current stage, for the time estimate

    String open (var& info)
    {
        const auto a = workers[0]->start (info);
        if (a == Worker::Answer::crashed) return "The plugin crashed while it was being opened.";
        if (a == Worker::Answer::frozen)  return "The plugin froze while it was being opened.";
        if (a != Worker::Answer::ok)      return "Cancelled";
        return info["error"].toString();
    }

    // Runs all tests, sharing them out over the workers. False = cancelled
    bool run (const String& stage, const std::vector<Test>& tests)
    {
        std::atomic<size_t> next { 0 };
        std::atomic<int> done { 0 };
        std::vector<std::thread> threads;
        const auto report = [&]
        {
            if (! options.progress) return;
            const auto all = finished + done, total = finished + (int) tests.size() + later;
            const auto seconds = (Time::getMillisecondCounterHiRes() - began) / 1000.0;
            const auto enough = all >= jmax (5, 2 * (int) workers.size());
            options.progress ({ stage, done, (int) tests.size(), (double) all / jmax (1, total), enough ? seconds / all * (total - all) : -1.0 });
        };
        if (began <= 0) began = Time::getMillisecondCounterHiRes();
        for (auto& w : workers)
            threads.emplace_back ([&, worker = w.get()]
            {
                for (;;)
                {
                    const auto i = next++;
                    if (i >= tests.size() || cancelled()) return;
                    doOne (*worker, tests[i]);
                    ++done;
                }
            });
        for (auto& t : threads)
        {
            // Report progress while waiting
            while (WaitForSingleObject ((HANDLE) t.native_handle(), 200) == WAIT_TIMEOUT)
                report();
            t.join();
        }
        result.tests += (int) tests.size();
        report();
        finished += (int) tests.size();
        return ! cancelled();
    }

    bool isBlamed (int setting) const { return blamed.count (setting) != 0; }

private:
    bool cancelled() const { return options.cancel != nullptr && *options.cancel; }

    void doOne (Worker& worker, const Test& test)
    {
        {
            const std::lock_guard lock (mutex);
            for (auto k : test.settings)
                if (blamed.count (k) != 0) return;            // already caused a crash or freeze twice
            if (blamedTogether.count (test.settings) != 0) return;
        }
        String what;
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            var answer;
            if (! worker.isRunning())
                if (const auto a = worker.start (answer); a != Worker::Answer::ok || answer["error"].toString().isNotEmpty())
                {
                    if (a == Worker::Answer::cancelled) return;
                    what = "the plugin couldn't be opened again";
                    worker.stop();
                    continue;
                }

            const auto asked = Time::getMillisecondCounterHiRes();
            const auto a = worker.ask (test.result->values, answer, [this] { return timeLimit.load(); });
            if (a == Worker::Answer::ok)
            {
                {
                    // Frozen = far longer than tests of this plugin usually take
                    const std::lock_guard lock (mutex);
                    secondsUsed += (Time::getMillisecondCounterHiRes() - asked) / 1000.0;
                    timeLimit = jmax (20.0, 15.0 * secondsUsed / ++testsTimed);
                }
                test.result->m = Measurement::fromVar (answer);
                test.result->ok = true;
                return;
            }
            if (a == Worker::Answer::cancelled) return;
            what = a == Worker::Answer::crashed ? "the plugin crashed" : "the plugin froze";
        }
        const std::lock_guard lock (mutex);
        const auto already = test.settings.size() == 1 ? ! blamed.insert (test.settings[0]).second : ! blamedTogether.insert (test.settings).second;
        if (already) return; // two workers ran into the same problem at the same moment
        result.failures.push_back ({ test.settings, what });
    }

    const ScanOptions& options;
    ScanResult& result;
    std::vector<std::unique_ptr<Worker>> workers;
    std::mutex mutex;
    std::set<int> blamed;
    std::set<std::vector<int>> blamedTogether;
    int finished = 0;
    double began = 0;
    std::atomic<double> timeLimit { 60.0 };
    double secondsUsed = 0;
    int testsTimed = 0;
};

std::vector<Test> testsFor (std::vector<SettingRun>& runs)
{
    std::vector<Test> tests;
    for (auto& r : runs)
        for (auto& p : r.points)
            tests.push_back ({ &p, { r.setting } });
    return tests;
}

std::vector<SettingRun> makeRuns (const ScanResult& r, const std::vector<float>& others)
{
    std::vector<SettingRun> runs;
    for (int k = 0; k < (int) r.settings.size(); ++k)
    {
        if (r.settings[(size_t) k].skip.isNotEmpty()) continue;
        SettingRun run;
        run.setting = k;
        for (auto position : r.settings[(size_t) k].positions)
        {
            ScanPoint p;
            p.values = others;
            p.values[(size_t) k] = position;
            run.points.push_back (p);
        }
        runs.push_back (run);
    }
    return runs;
}

// Finds values where the plugin's main effect clearly works, changing as few settings as possible
bool findWorking (Runner& runner, ScanResult& r)
{
    const auto compresses = [] (const Measurement& m) { return compressionOf (m) >= 3.0 && m["gain_m"] > -40.0; };
    const auto finish = [&] (const std::vector<float>& values, const Measurement& m, bool compression)
    {
        r.working = values;
        r.atWorking = m;
        r.workingFound = true;
        r.workingCompresses = compression;
        r.workingIsStart = values == r.start;
    };
    if (compresses (r.atStart))
    {
        finish (r.start, r.atStart, true);
        return true;
    }

    std::vector<ScanPoint> tried;
    for (auto& run : r.alone)
        for (auto& p : run.points)
            if (p.ok) tried.push_back (p);
    {
        ScanPoint s;
        s.values = r.start;
        s.m = r.atStart;
        tried.push_back (s);
    }
    const auto better = [&] (const Measurement& a, const Measurement& b)
    {
        // Clear but not extreme compression first, then the biggest change
        const auto ca = compresses (a), cb = compresses (b);
        if (ca != cb) return ca;
        if (ca) return std::abs (compressionOf (a) - 10.0) < std::abs (compressionOf (b) - 10.0);
        return amountOfChange (a) > amountOfChange (b);
    };
    const auto bestOf = [&] (std::vector<ScanPoint>& list) { return *std::min_element (list.begin(), list.end(), [&] (auto& a, auto& b) { return better (a.m, b.m); }); };
    auto best = bestOf (tried);

    if (! compresses (best.m) && r.alone.size() > 1)
    {
        // No single setting starts compression, so try mixed settings too
        Random random (99);
        std::vector<ScanPoint> mixed ((size_t) jlimit (24, 96, 12 * (int) r.alone.size()));
        std::vector<Test> tests;
        for (size_t i = 0; i < mixed.size(); ++i)
        {
            mixed[i].values = r.start;
            for (auto& run : r.alone)
            {
                if (runner.isBlamed (run.setting)) continue; // leave a setting that crashes the plugin where it was
                const auto& p = r.settings[(size_t) run.setting].positions;
                const auto pick = i == 0 ? p.size() - 1 : i == 1 ? 0 : (size_t) random.nextInt ((int) p.size());
                mixed[i].values[(size_t) run.setting] = p[pick];
            }
            tests.push_back ({ &mixed[i], {} });
        }
        if (! runner.run ("Finding a setting where the main effect works", tests)) return false;
        std::erase_if (mixed, [] (auto& p) { return ! p.ok; });
        if (! mixed.empty())
            if (auto other = bestOf (mixed); compresses (other.m) || amountOfChange (other.m) > amountOfChange (best.m) * 1.3)
                best = other;

        // Put back every setting that isn't needed
        for (auto& run : r.alone)
        {
            const auto k = (size_t) run.setting;
            if (juce::exactlyEqual (best.values[k], r.start[k])) continue;
            ScanPoint simpler;
            simpler.values = best.values;
            simpler.values[k] = r.start[k];
            if (! runner.run ("Finding a setting where the main effect works", { { &simpler, {} } })) return false;
            if (simpler.ok && (compresses (best.m) ? compresses (simpler.m) : amountOfChange (simpler.m) >= amountOfChange (best.m) * 0.8))
                best = simpler;
        }
    }
    if (compresses (best.m) || amountOfChange (best.m) >= 0.5)
        finish (best.values, best.m, compresses (best.m));
    return true;
}
} // namespace

//==============================================================================
String fileStampOf (const String& target)
{
    const File f (target.startsWith ("code:") ? String() : target);
    if (! f.exists()) return {};
    auto newest = f.getLastModificationTime();
    int64 size = f.isDirectory() ? 0 : f.getSize();
    if (f.isDirectory())
        for (auto& i : f.findChildFiles (File::findFiles, true))
        {
            newest = jmax (newest, i.getLastModificationTime());
            size += i.getSize();
        }
    return String (size) + " " + newest.toISO8601 (false);
}

// Measures the built-in effect with the same tests, before the real scan
static bool checkItself (const ScanOptions& options, ScanResult& r)
{
    auto own = options;
    own.target = SelfCheck::target;
    own.workers = jmin (Runner::howMany (options), SelfCheck::numModes());
    own.progress = [&] (const ScanProgress& p) { if (options.progress) options.progress ({ p.stage, p.done, p.total, 0.0, -1.0 }); };
    ScanResult dummy;
    Runner runner (own, dummy);
    std::vector<ScanPoint> points ((size_t) SelfCheck::numModes());
    std::vector<Test> tests;
    for (size_t i = 0; i < points.size(); ++i)
    {
        points[i].values = { (float) i / (float) (points.size() - 1) };
        tests.push_back ({ &points[i], { (int) i } });
    }
    if (! runner.run ("Checking the scanner itself", tests)) return false;
    std::vector<Measurement> m;
    for (auto& p : points)
    {
        if (! p.ok) r.selfCheckError = "The built-in test effect could not be measured.";
        m.push_back (p.m);
    }
    if (r.selfCheckError.isEmpty()) r.selfCheck = SelfCheck::judge (m);
    return true;
}

String runScan (const ScanOptions& options, ScanResult& r)
{
    const auto began = Time::getMillisecondCounterHiRes();
    r = {};
    r.target = options.target;
    r.date = Time::getCurrentTime().toISO8601 (true);
    r.fileStamp = fileStampOf (options.target);
    if (! checkItself (options, r)) return "Cancelled";
    Runner runner (options, r);
    var info;
    if (const auto error = runner.open (info); error.isNotEmpty())
        return error;
    r.name = info["name"];
    if (auto* a = info["settings"].getArray())
        for (auto& k : *a) r.settings.push_back (SettingInfo::fromVar (k));
    for (auto& k : r.settings) r.start.push_back (k.start);

    // First round, with the unchanged starting settings measured several times in between
    r.alone = makeRuns (r, r.start);
    std::vector<ScanPoint> repeats (8);
    for (auto& p : repeats) p.values = r.start;
    auto tests = testsFor (r.alone);
    for (size_t i = 0; i < 5; ++i)
        tests.insert (tests.begin() + (std::ptrdiff_t) (i * tests.size() / 5), Test { &repeats[i], {} });
    const auto few = [&] (int k)
    {
        const auto n = (int) r.settings[(size_t) k].positions.size();
        if (n <= 3) { std::vector<int> all; for (int i = 0; i < n; ++i) all.push_back (i); return all; }
        return std::vector<int> { 0, n / 2, n - 1 };
    };
    int inPairs = 3;
    for (size_t i = 0; i < r.alone.size(); ++i)
        for (size_t j = i + 1; j < r.alone.size(); ++j) inPairs += (int) (few (r.alone[i].setting).size() * few (r.alone[j].setting).size());
    runner.later = inPairs + (int) tests.size();
    if (! runner.run ("Testing each setting alone", tests)) return "Cancelled";
    if (! repeats[0].ok) return "The plugin could not be measured: it crashed or froze at its starting settings.";
    r.atStart = repeats[0].m;

    if (! findWorking (runner, r)) return "Cancelled";
    if (r.workingFound && r.workingIsStart)
        r.whileWorking = r.alone;
    else if (r.workingFound)
    {
        r.whileWorking = makeRuns (r, r.working);
        runner.later = inPairs;
        if (! runner.run ("Testing each setting while the main effect works", testsFor (r.whileWorking))) return "Cancelled";
    }

    // Every pair at a few positions
    const auto& base = r.workingFound ? r.working : r.start;
    for (size_t i = 0; i < r.alone.size(); ++i)
        for (size_t j = i + 1; j < r.alone.size(); ++j)
        {
            if (runner.isBlamed (r.alone[i].setting) || runner.isBlamed (r.alone[j].setting)) continue;
            PairRun p;
            p.a = r.alone[i].setting;
            p.b = r.alone[j].setting;
            p.positionsA = few (p.a);
            p.positionsB = few (p.b);
            for (auto a : p.positionsA)
                for (auto b : p.positionsB)
                {
                    ScanPoint s;
                    s.values = base;
                    s.values[(size_t) p.a] = r.settings[(size_t) p.a].positions[(size_t) a];
                    s.values[(size_t) p.b] = r.settings[(size_t) p.b].positions[(size_t) b];
                    p.points.push_back (s);
                }
            r.pairs.push_back (p);
        }
    tests.clear();
    for (auto& p : r.pairs)
        for (auto& s : p.points) tests.push_back ({ &s, { p.a, p.b } });
    for (size_t i = 5; i < repeats.size(); ++i)
        tests.insert (tests.begin() + (std::ptrdiff_t) ((i - 4) * tests.size() / 4), Test { &repeats[i], {} });
    runner.later = 0;
    if (! runner.run ("Testing pairs of settings", tests)) return "Cancelled";
    if (tests.size() > 5000) // saves a lot of memory
        for (auto& p : r.pairs)
            for (auto& s : p.points) std::vector<float>().swap (s.values);

    for (auto& p : repeats)
        if (p.ok) r.repeats.push_back (p.m);
    for (size_t i = 0; i < r.variation.values.size(); ++i)
    {
        double low = r.repeats[0].values[i], high = low;
        for (auto& m : r.repeats) { low = jmin (low, m.values[i]); high = jmax (high, m.values[i]); }
        r.variation.values[i] = high - low;
    }
    r.seconds = (Time::getMillisecondCounterHiRes() - began) / 1000.0;
    return {};
}

//==============================================================================
// Compact: without the values, which follow from the positions
static var pointToVar (const ScanPoint& p, bool compact)
{
    if (compact)
        return p.ok ? p.m.toVar (true) : var (false);
    auto* o = new DynamicObject();
    o->setProperty ("values", listOf (p.values));
    o->setProperty ("ok", p.ok);
    if (p.ok) o->setProperty ("m", p.m.toVar());
    return o;
}

static ScanPoint pointFrom (const var& v)
{
    ScanPoint p;
    if (! v.isObject() || v.isArray()) // compact
    {
        p.ok = v.isArray();
        if (p.ok) p.m = Measurement::fromVar (v);
        return p;
    }
    p.values = floatsFrom (v["values"]);
    p.ok = v["ok"];
    if (p.ok) p.m = Measurement::fromVar (v["m"]);
    return p;
}

// The quoted names in here are the ones in scans already saved on disk. Changing them would stop those loading
var ScanResult::toVar (bool compact) const
{
    auto runs = [compact] (const std::vector<SettingRun>& list)
    {
        Array<var> a;
        for (auto& r : list)
        {
            auto* o = new DynamicObject();
            o->setProperty ("knob", r.setting);
            Array<var> points;
            for (auto& p : r.points) points.add (pointToVar (p, compact));
            o->setProperty ("points", points);
            a.add (o);
        }
        return a;
    };
    auto* o = new DynamicObject();
    o->setProperty ("format", 1);
    o->setProperty ("target", target);
    o->setProperty ("name", name);
    o->setProperty ("date", date);
    o->setProperty ("seconds", seconds);
    o->setProperty ("tests", tests);
    o->setProperty ("fileStamp", fileStamp);
    o->setProperty ("selfCheckError", selfCheckError);
    Array<var> sc;
    for (auto& i : selfCheck) sc.add (i.toVar());
    o->setProperty ("selfCheck", sc);
    o->setProperty ("comparedWithLast", comparedWithLast);
    o->setProperty ("differsFromLast", differsFromLast.joinIntoString ("\n"));
    Array<var> k, rep, pr, fl;
    for (auto& i : settings) k.add (i.toVar());
    o->setProperty ("knobs", k);
    o->setProperty ("start", listOf (start));
    o->setProperty ("atStart", atStart.toVar());
    for (auto& i : repeats) rep.add (i.toVar());
    o->setProperty ("repeats", rep);
    o->setProperty ("variation", variation.toVar());
    o->setProperty ("alone", runs (alone));
    o->setProperty ("workingFound", workingFound);
    o->setProperty ("workingCompresses", workingCompresses);
    o->setProperty ("workingIsStart", workingIsStart);
    if (workingFound)
    {
        o->setProperty ("working", listOf (working));
        o->setProperty ("atWorking", atWorking.toVar());
        if (! workingIsStart) o->setProperty ("whileWorking", runs (whileWorking));
    }
    for (auto& p : pairs)
    {
        auto* x = new DynamicObject();
        x->setProperty ("a", p.a);
        x->setProperty ("b", p.b);
        x->setProperty ("positionsA", listOf (p.positionsA));
        x->setProperty ("positionsB", listOf (p.positionsB));
        Array<var> points;
        for (auto& s : p.points) points.add (pointToVar (s, compact));
        x->setProperty ("points", points);
        pr.add (x);
    }
    o->setProperty ("pairs", pr);
    o->setProperty ("pairsDropped", pairsDropped);
    o->setProperty ("pairTexts", pairTexts.joinIntoString ("\n"));
    o->setProperty ("pairGlances", pairGlances.joinIntoString ("\n"));
    for (auto& f : failures)
    {
        auto* x = new DynamicObject();
        x->setProperty ("knobs", listOf (f.settings));
        x->setProperty ("what", f.what);
        fl.add (x);
    }
    o->setProperty ("failures", fl);
    return o;
}

ScanResult ScanResult::fromVar (const var& v)
{
    auto each = [] (const var& list, auto&& f) { if (auto* a = list.getArray()) for (auto& i : *a) f (i); };
    auto runs = [&] (const var& list)
    {
        std::vector<SettingRun> out;
        each (list, [&] (const var& i)
        {
            SettingRun r;
            r.setting = i["knob"];
            each (i["points"], [&] (const var& p) { r.points.push_back (pointFrom (p)); });
            out.push_back (r);
        });
        return out;
    };
    ScanResult r;
    r.target = v["target"];
    r.name = v["name"];
    r.date = v["date"];
    r.seconds = v["seconds"];
    r.tests = v["tests"];
    r.fileStamp = v["fileStamp"];
    r.selfCheckError = v["selfCheckError"];
    each (v["selfCheck"], [&] (const var& i) { r.selfCheck.push_back (SelfCheckItem::fromVar (i)); });
    r.comparedWithLast = v["comparedWithLast"];
    r.differsFromLast.addLines (v["differsFromLast"].toString());
    each (v["knobs"], [&] (const var& i) { r.settings.push_back (SettingInfo::fromVar (i)); });
    r.start = floatsFrom (v["start"]);
    r.atStart = Measurement::fromVar (v["atStart"]);
    each (v["repeats"], [&] (const var& i) { r.repeats.push_back (Measurement::fromVar (i)); });
    r.variation = Measurement::fromVar (v["variation"]);
    r.alone = runs (v["alone"]);
    r.workingFound = v["workingFound"];
    r.workingCompresses = v["workingCompresses"];
    r.workingIsStart = v["workingIsStart"];
    if (r.workingFound)
    {
        r.working = floatsFrom (v["working"]);
        r.atWorking = Measurement::fromVar (v["atWorking"]);
        r.whileWorking = r.workingIsStart ? r.alone : runs (v["whileWorking"]);
    }
    each (v["pairs"], [&] (const var& i)
    {
        PairRun p;
        p.a = i["a"];
        p.b = i["b"];
        p.positionsA = intsFrom (i["positionsA"]);
        p.positionsB = intsFrom (i["positionsB"]);
        each (i["points"], [&] (const var& s) { p.points.push_back (pointFrom (s)); });
        r.pairs.push_back (p);
    });
    r.pairsDropped = v["pairsDropped"];
    r.pairTexts.addLines (v["pairTexts"].toString());
    r.pairGlances.addLines (v["pairGlances"].toString());
    each (v["failures"], [&] (const var& i) { r.failures.push_back ({ intsFrom (i["knobs"]), i["what"].toString() }); });
    return r;
}

//==============================================================================
struct SettingsMeter::Impl
{
    explicit Impl (const ScanOptions& o) : options (o), worker (options) {}
    ScanOptions options;
    Worker worker;
};

SettingsMeter::SettingsMeter (const ScanOptions& o) : impl (std::make_unique<Impl> (o)) {}
SettingsMeter::~SettingsMeter() = default;

String SettingsMeter::measure (const std::vector<float>& values, const File& state, Measurement& m)
{
    const auto say = [] (Worker::Answer a) { return a == Worker::Answer::cancelled ? "Cancelled" : a == Worker::Answer::frozen ? "The hidden copy of the plugin froze at these settings." : "The hidden copy of the plugin crashed at these settings."; };
    var answer;
    if (! impl->worker.isRunning())
    {
        if (const auto a = impl->worker.start (answer); a != Worker::Answer::ok) return say (a);
        if (const auto error = answer["error"].toString(); error.isNotEmpty()) { impl->worker.stop(); return error; }
    }
    if (const auto a = impl->worker.ask (values, answer, [] { return 60.0; }, state); a != Worker::Answer::ok) return say (a);
    m = Measurement::fromVar (answer);
    return {};
}

//==============================================================================
bool runAsScanWorker (const StringArray& arguments)
{
    if (! arguments.contains ("--scan-worker"))
        return false;

    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    _set_abort_behavior (0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    const auto in = GetStdHandle (STD_INPUT_HANDLE), out = GetStdHandle (STD_OUTPUT_HANDLE);
    String target;
    for (auto& a : arguments)
    {
        if (a.startsWith ("--target=")) target = a.fromFirstOccurrenceOf ("=", false, false);
    }

    const auto send = [&] (const var& v)
    {
        const auto text = mark + JSON::toString (v, true) + "\n";
        DWORD written = 0;
        WriteFile (out, text.toRawUTF8(), (DWORD) text.getNumBytesAsUTF8(), &written, nullptr);
    };
    const auto leave = [] { TerminateProcess (GetCurrentProcess(), 0); }; // some plugins hang when closed; nothing here needs saving

    String error;
    auto effect = Target::open (target, error);
    auto* info = new DynamicObject();
    info->setProperty ("error", error);
    if (effect != nullptr)
    {
        info->setProperty ("name", effect->getName());
        Array<var> settings;
        for (auto& k : effect->getSettings()) settings.add (k.toVar());
        info->setProperty ("settings", settings);
    }
    send (info);
    if (effect == nullptr) leave();

    // For testing the self-check: makes one reading wrong on purpose, e.g. "gain_m=1.5"
    const auto fault = SystemStats::getEnvironmentVariable ("SOUND_SNOOP_TEST_FAULT", {});

    Measurer measurer;
    std::string received;
    for (;;)
    {
        // Keep Windows messages moving while waiting, because plugins rely on them
        pumpWindowsMessages();

        DWORD available = 0;
        if (! PeekNamedPipe (in, nullptr, 0, nullptr, &available, nullptr)) leave(); // the main program is gone
        if (available == 0)
        {
            MsgWaitForMultipleObjects (0, nullptr, FALSE, 2, QS_ALLINPUT);
            continue;
        }
        std::string part (available, 0);
        DWORD got = 0;
        ReadFile (in, part.data(), available, &got, nullptr);
        received.append (part.data(), got);
        if (const auto end = received.find ('\n'); end != std::string::npos)
        {
            const auto request = JSON::parse (String::fromUTF8 (received.data(), (int) end));
            received.erase (0, end + 1);
            if (MemoryBlock state; request["state"].toString().isNotEmpty() && File (request["state"].toString()).loadFileAsData (state))
                effect->restoreState (state);
            auto values = floatsFrom (request["values"]);
            for (size_t i = values.size(); i < effect->getSettings().size(); ++i) values.push_back (effect->getSettings()[i].start);
            auto result = measurer.measure (*effect, values);
            if (fault.isNotEmpty()) result.at (fault.upToFirstOccurrenceOf ("=", false, false)) += fault.fromFirstOccurrenceOf ("=", false, false).getDoubleValue();
            send (result.toVar());
        }
    }
}
