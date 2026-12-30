#include "VendorPreset.h"
#include "SonicAnalysisJob.h"

#include <cmath>
#include <limits>

// GCC 13 at -O2 reports the moved-from alternatives of a value's variant as maybe uninitialised
// once writeProfile is inlined into analysisFindingLine. They are not read; the report is the
// optimiser's, not the code's.
#if defined (__GNUC__) && ! defined (__clang__)
 #pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif

namespace conspire::host
{

namespace
{

void writeProfile (cv::Object& element, const SonicProfile& profile)
{
    element.set ("measured", profile.measured ? 1 : 0);
    element.set ("silent", profile.silent ? 1 : 0);
    element.set ("brightness", profile.brightness);
    element.set ("centroidHz", profile.centroidHz);
    element.set ("attack", profile.attack);
    element.set ("attackSeconds", profile.attackSeconds);
    element.set ("tail", profile.tail);
    element.set ("tailSeconds", profile.tailSeconds);
    element.set ("width", profile.width);
    element.set ("noisiness", profile.noisiness);
    element.set ("dynamics", profile.dynamics);
    element.set ("peak", profile.peak);
    element.set ("cost", profile.cost);
    element.set ("costPercent", profile.costPercent);
    element.set ("latencySamples", profile.latencySamples);

    // The envelope is the tile's drawn waveform: 48 peaks, three decimals each, which is all
    // a 190-pixel tile can show and keeps a finding on one readable line. (ported: a list of
    // numbers now, where the XML attribute was one comma-separated string.)
    cv::Array points;
    for (const auto value : profile.envelope)
        points.push_back (std::round ((double) value * 1000.0) / 1000.0);
    element.set ("envelope", std::move (points));
}

SonicProfile readProfile (const cv::Value& element)
{
    SonicProfile profile;
    profile.measured = intOf (prop (element, "measured")) != 0;
    profile.silent = intOf (prop (element, "silent")) != 0;
    profile.brightness = (float) doubleOf (prop (element, "brightness"));
    profile.centroidHz = (float) doubleOf (prop (element, "centroidHz"));
    profile.attack = (float) doubleOf (prop (element, "attack"));
    profile.attackSeconds = (float) doubleOf (prop (element, "attackSeconds"));
    profile.tail = (float) doubleOf (prop (element, "tail"));
    profile.tailSeconds = (float) doubleOf (prop (element, "tailSeconds"));
    profile.width = (float) doubleOf (prop (element, "width"));
    profile.noisiness = (float) doubleOf (prop (element, "noisiness"));
    profile.dynamics = (float) doubleOf (prop (element, "dynamics"));
    profile.peak = (float) doubleOf (prop (element, "peak"));
    profile.cost = (float) doubleOf (prop (element, "cost"));
    profile.costPercent = (float) doubleOf (prop (element, "costPercent"));
    profile.latencySamples = intOf (prop (element, "latencySamples"));

    if (const auto* points = arrayOf (prop (element, "envelope")))
        for (const auto& point : *points)
            if (point.isNumber())
                profile.envelope.push_back ((float) point.asNumber());

    return profile;
}

/** One object, one line. The compact form has no line breaks, which is what makes a line
    protocol possible at all — a pretty one would wrap and the reader would see fragments. */
std::string oneLine (cv::Object element)
{
    return toJson (cv::Value (std::move (element)));
}

/** A number from the job, or `fallback` when it is not there (was the attribute's default). */
double numberOr (const cv::Value& object, const char* key, double fallback)
{
    return hasProp (object, key) ? doubleOf (prop (object, key)) : fallback;
}

} // namespace

std::string analysisJobToJson (const AnalysisJob& job)
{
    cv::Object root;
    root.set ("kind", "AUDITIONJOB");
    root.set ("ceId", job.targetCeId);
    root.set ("description", job.descriptionXml);
    root.set ("sampleRate", job.spec.sampleRate);
    root.set ("blockSize", job.spec.blockSize);
    root.set ("note", job.spec.note);
    root.set ("velocity", job.spec.velocity);
    root.set ("quietVelocity", job.spec.quietVelocity);
    root.set ("settleWallMs", job.spec.settleWallMs);
    root.set ("settleMinBlocks", job.spec.settleMinBlocks);
    root.set ("holdSeconds", job.spec.holdSeconds);
    root.set ("tailSeconds", job.spec.tailSeconds);
    root.set ("snapshotDir", pathText (job.snapshotDirectory));

    cv::Array presets;
    for (const auto& preset : job.presets)
    {
        cv::Object element;
        element.set ("recordId", preset.recordId);
        element.set ("fingerprint", preset.fingerprint);
        element.set ("name", preset.name);
        element.set ("sourceType", preset.sourceType);
        element.set ("sourceLocator", preset.sourceLocator);
        element.set ("state", preset.stateBlobBase64);
        presets.push_back (cv::Value (std::move (element)));
    }
    root.set ("presets", std::move (presets));

    return toJson (cv::Value (std::move (root)));
}

bool analysisJobFromJson (const std::string& json, AnalysisJob& job)
{
    const auto parsed = fromJson (json);
    if (! parsed.isObject() || textOf (prop (parsed, "kind")) != "AUDITIONJOB")
        return false;

    job = {};
    job.targetCeId = textOf (prop (parsed, "ceId"));
    job.descriptionXml = textOf (prop (parsed, "description"));
    // A whole number from the job. One that no int holds (or that is no number at all) becomes
    // -1, which no field accepts, in place of a conversion whose result nothing defines.
    const auto whole = [&parsed] (const char* key, int fallback)
    {
        const auto value = numberOr (parsed, key, fallback);
        return value >= 0.0 && value <= 1.0e9 ? (int) value : -1;
    };
    job.spec.sampleRate = numberOr (parsed, "sampleRate", 44100.0);
    job.spec.blockSize = whole ("blockSize", 512);
    job.spec.note = whole ("note", 60);
    job.spec.velocity = whole ("velocity", 100);
    job.spec.quietVelocity = whole ("quietVelocity", 40);
    job.spec.holdSeconds = numberOr (parsed, "holdSeconds", 1.2);
    job.spec.tailSeconds = numberOr (parsed, "tailSeconds", 0.8);

    job.spec.settleWallMs = numberOr (parsed, "settleWallMs", job.spec.settleWallMs);
    job.spec.settleMinBlocks = whole ("settleMinBlocks", job.spec.settleMinBlocks);
    // The ranges are the probe's own (ProbeSpec::usable): a job it would refuse is no job.
    if (! job.spec.usable())
        return false;

    if (const auto dir = textOf (prop (parsed, "snapshotDir")); ! dir.empty())
        job.snapshotDirectory = cb::pathFromUtf8 (dir);

    if (const auto* presets = arrayOf (prop (parsed, "presets")))
        for (const auto& element : *presets)
        {
            if (! element.isObject())
                continue;
            AnalysisPreset preset;
            preset.recordId = textOf (prop (element, "recordId"));
            preset.fingerprint = textOf (prop (element, "fingerprint"));
            preset.name = textOf (prop (element, "name"));
            preset.sourceType = textOf (prop (element, "sourceType"));
            preset.sourceLocator = textOf (prop (element, "sourceLocator"));
            preset.stateBlobBase64 = textOf (prop (element, "state"));
            job.presets.push_back (std::move (preset));
        }

    return true;
}

std::string analysisTryingLine (const std::string& recordId)
{
    cv::Object element;
    element.set ("event", "TRYING");
    element.set ("recordId", recordId);
    return oneLine (std::move (element));
}

std::string analysisFindingLine (const AnalysisFinding& finding)
{
    cv::Object element;
    element.set ("event", "FINDING");
    element.set ("recordId", finding.recordId);
    element.set ("fingerprint", finding.fingerprint);
    if (! finding.problem.empty())
        element.set ("problem", finding.problem);
    writeProfile (element, finding.profile);
    return oneLine (std::move (element));
}

std::string analysisFatalLine (const std::string& detail)
{
    cv::Object element;
    element.set ("event", "FATAL");
    element.set ("detail", detail);
    return oneLine (std::move (element));
}

std::string analysisDoneLine()
{
    cv::Object element;
    element.set ("event", "DONE");
    return oneLine (std::move (element));
}

AnalysisEvent analysisEventFromLine (const std::string& line)
{
    AnalysisEvent event;

    const auto trimmed = txt::trim (line);
    if (! txt::startsWith (trimmed, "{"))
        return event;

    const auto parsed = fromJson (trimmed);
    if (! parsed.isObject())
        return event;

    const auto tag = textOf (prop (parsed, "event"));
    if (tag == "TRYING")
    {
        event.kind = AnalysisEvent::Kind::trying;
        event.recordId = textOf (prop (parsed, "recordId"));
    }
    else if (tag == "FINDING")
    {
        event.kind = AnalysisEvent::Kind::finding;
        event.finding.recordId = textOf (prop (parsed, "recordId"));
        event.finding.fingerprint = textOf (prop (parsed, "fingerprint"));
        event.finding.problem = textOf (prop (parsed, "problem"));
        event.finding.profile = readProfile (parsed);
    }
    else if (tag == "FATAL")
    {
        event.kind = AnalysisEvent::Kind::fatal;
        event.detail = textOf (prop (parsed, "detail"));
    }
    else if (tag == "DONE")
    {
        event.kind = AnalysisEvent::Kind::done;
    }

    return event;
}

std::string applyPresetStatePlain (AuditionTarget& instrument, const AnalysisPreset& preset)
{
    if (isVendorPresetSource (preset.sourceType))
        return "Vendor preset loading is not available here.";

    if (preset.sourceType == "programList")
    {
        const auto index = presetProgramIndex (preset.sourceLocator);
        if (index < 0 || index >= instrument.getNumPrograms())
            return "The plug-in no longer has this program: " + preset.name;
        instrument.setCurrentProgram (index);
        return {};
    }

    const auto decoded = cb::fromBase64 (preset.stateBlobBase64);
    if (! decoded.has_value())
        return "The captured state for " + preset.name + " is damaged.";

    instrument.setStateInformation (decoded->data(), (int) decoded->size());
    return {};
}

void measurePresets (const AnalysisJob& job,
                     AuditionTarget& instrument,
                     const std::function<std::string (AuditionTarget&, const AnalysisPreset&)>& applyState,
                     const std::function<void (const AnalysisEvent&)>& onEvent,
                     const std::function<bool()>& shouldContinue,
                     const KeepRender& keepRender)
{
    const bool keepingSnapshots = ! job.snapshotDirectory.empty() && keepRender != nullptr;

    for (const auto& preset : job.presets)
    {
        if (shouldContinue != nullptr && ! shouldContinue())
            return;

        // Named before it is touched, so a process that dies here is a preset somebody can
        // point at rather than a plug-in that has to be written off whole.
        AnalysisEvent trying;
        trying.kind = AnalysisEvent::Kind::trying;
        trying.recordId = preset.recordId;
        onEvent (trying);

        AnalysisEvent result;
        result.kind = AnalysisEvent::Kind::finding;
        result.finding.recordId = preset.recordId;
        result.finding.fingerprint = preset.fingerprint;

        if (const auto refusal = applyState (instrument, preset); ! refusal.empty())
        {
            result.finding.problem = refusal;
            onEvent (result);
            continue;
        }

        // The two passes by hand rather than through probeProcessor(), because the loud render
        // is not only measured — it is KEPT, and that is what makes the next click on this
        // preset instant instead of a four-second wait for a plug-in.
        const auto loud = renderProbe (instrument, job.spec, job.spec.velocity);
        const auto quiet = renderProbe (instrument, job.spec, job.spec.quietVelocity);
        result.finding.profile = analyseProbe (loud, quiet, job.spec);

        if (keepingSnapshots)
            keepRender (preset, loud, result.finding.profile.silent);

        onEvent (result);
    }
}

} // namespace conspire::host
