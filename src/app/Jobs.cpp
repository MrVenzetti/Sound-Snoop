#include "Jobs.h"

using namespace juce;

namespace
{
bool save (const ScanResult& r, const File& file)
{
    MemoryOutputStream packed;
    {
        GZIPCompressorOutputStream zip (packed, 6);
        zip << JSON::toString (r.toVar (true), true);
    }
    return file.getParentDirectory().createDirectory().wasOk() && file.replaceWithData (packed.getData(), packed.getDataSize());
}

std::shared_ptr<ScanResult> read (const File& file)
{
    FileInputStream in (file);
    if (! in.openedOk()) return {};
    GZIPDecompressorInputStream zip (in);
    auto r = std::make_shared<ScanResult> (ScanResult::fromVar (JSON::parse (zip.readEntireStreamAsString())));
    if (r->knobs.empty() || r->start.size() != r->knobs.size()) return {}; // damaged
    return r;
}
} // namespace

void ScanJob::deliver (FinishedScan f)
{
    const std::lock_guard lock (mutex);
    finished = std::move (f);
    scanning = false;
    loading = false;
}

void ScanJob::scan (const String& path, const File& saveTo)
{
    cancel();
    finishThread();
    cancelled = false;
    finished.reset();
    progress = { "Starting", 0, 0, 0.0, -1.0 };
    scanning = true;
    thread = std::thread ([this, path, saveTo]
    {
        FinishedScan f;
        f.pluginPath = path;
        f.wasScan = true;
        ScanOptions o;
        o.target = path;
        o.cancel = &cancelled;
        o.progress = [this] (const ScanProgress& p) { const std::lock_guard lock (mutex); progress = p; };
        auto r = std::make_shared<ScanResult>();
        f.error = runScan (o, *r);
        if (f.error.isEmpty())
        {
            if (const auto before = read (saveTo); before != nullptr && before->fileStamp == r->fileStamp)
            {
                r->comparedWithLast = true;
                r->differsFromLast = compareScans (*before, *r);
            }
            f.explanation = std::make_shared<Explanation> (explain (*r));
            if (r->tests > 5000) dropPairs (*r, *f.explanation);
            if (! save (*r, saveTo)) f.note = "This scan couldn't be saved, so it will be gone when you close the app.";
            f.result = r;
        }
        deliver (std::move (f));
    });
}

void ScanJob::load (const String& path, const File& file)
{
    finishThread();
    finished.reset();
    if (! file.existsAsFile()) return;
    loading = true;
    thread = std::thread ([this, path, file]
    {
        FinishedScan f;
        f.pluginPath = path;
        if (auto r = read (file))
        {
            f.explanation = std::make_shared<Explanation> (explain (*r));
            f.result = r;
        }
        else
            f.error = "The saved scan couldn't be read. Press Scan to make a new one.";
        deliver (std::move (f));
    });
}

ScanProgress ScanJob::getProgress()
{
    const std::lock_guard lock (mutex);
    return progress;
}

std::optional<FinishedScan> ScanJob::takeFinished()
{
    const std::lock_guard lock (mutex);
    return std::exchange (finished, std::nullopt);
}

//==============================================================================
SettingsSummary::SettingsSummary (const String& path)
{
    options.target = path;
    options.cancel = &stop;
    thread = std::thread ([this] { run(); });
}

SettingsSummary::~SettingsSummary()
{
    {
        const std::lock_guard lock (mutex);
        stop = true;
    }
    wake.notify_all();
    thread.join();
}

void SettingsSummary::measure (uint32 id, std::vector<float> values, File state)
{
    {
        const std::lock_guard lock (mutex);
        request = Request { id, std::move (values), std::move (state) };
    }
    wake.notify_all();
}

std::optional<SettingsSummary::Answer> SettingsSummary::takeAnswer()
{
    const std::lock_guard lock (mutex);
    return std::exchange (answer, std::nullopt);
}

void SettingsSummary::run()
{
    SettingsMeter meter (options);
    for (;;)
    {
        Request now;
        {
            std::unique_lock lock (mutex);
            wake.wait (lock, [this] { return stop || request.has_value(); });
            if (stop) return;
            now = std::move (*request);
            request.reset();
        }
        Answer a;
        a.id = now.id;
        a.error = meter.measure (now.values, now.state, a.m);
        const std::lock_guard lock (mutex);
        answer = std::move (a);
    }
}
