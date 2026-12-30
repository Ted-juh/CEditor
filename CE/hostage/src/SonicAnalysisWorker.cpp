#include "SonicAnalysisWorker.h"

#include "ChildProcess.h"
#include "HostTypes.h"

#include <cb/Time.h>
#include <cb/Uuid.h>

#include <atomic>
#include <chrono>
#include <set>
#include <string>
#include <thread>

namespace conspire::host
{

SonicAnalysisWorker::SonicAnalysisWorker (Options optionsToUse)
    : options (std::move (optionsToUse))
{
}

SonicAnalysisWorker::Pass
SonicAnalysisWorker::runOnePass (const AnalysisJob& job,
                                 const std::function<void (const AnalysisFinding&)>& onFinding,
                                 const std::function<bool()>& shouldContinue)
{
    Pass pass;

    std::error_code fileError;
    auto directory = ! options.jobDirectory.empty() ? options.jobDirectory
                                                    : fs::temp_directory_path (fileError);
    fs::create_directories (directory, fileError);

    // Job documents are deleted as each pass ends, but "as each pass ends" is a promise this
    // process cannot keep if it is killed mid-analysis — and one job can be a hundred presets
    // of base64, so the leftovers are not small. Anything older than a day is from a run that
    // is not coming back.
    {
        const auto cutoff = fs::file_time_type::clock::now() - std::chrono::hours (24);
        for (fs::directory_iterator it (directory, fileError), end; ! fileError && it != end; it.increment (fileError))
        {
            const auto name = pathText (it->path().filename());
            if (! it->is_regular_file (fileError) || name.rfind ("ce-audition", 0) != 0
                || cb::lowerExtension (it->path()) != "json")
                continue;
            std::error_code timeError;
            if (const auto written = fs::last_write_time (it->path(), timeError); ! timeError && written < cutoff)
                fs::remove (it->path(), timeError);
        }
        fileError.clear();
    }

    // The job goes in a file rather than on the command line: a captured state is eighteen
    // kilobytes of base64 and there can be hundreds of them in one job, which is orders past
    // what any platform will accept as an argument.
    const auto jobFile = directory / ("ce-audition-" + cb::uuidHex() + ".json");
    if (! writeTextAtomically (jobFile, analysisJobToJson (job)))
    {
        pass.fatal = "could not write the audition job to " + pathText (jobFile);
        return pass;
    }

    const ScopeGuard removeJobFile { [&jobFile] { std::error_code ignored; fs::remove (jobFile, ignored); } };

    StringList args;
    args.push_back (pathText (options.workerExecutable));
    args.push_back ("--audition");
    args.push_back (pathText (jobFile));

    ChildProcess child;
    if (! child.start (args, true))
    {
        pass.fatal = "could not start " + pathText (options.workerExecutable);
        return pass;
    }

    // The watchdog exists because there is no read-with-timeout: a hung plug-in would otherwise
    // block this thread on a pipe that will never produce another byte. Killing the child is
    // what makes the read return, so the timeout is enforced from beside the loop rather than
    // inside it.
    std::atomic<double> lastOutput { cb::counterMs() };
    std::atomic<bool> readingFinished { false };
    std::atomic<bool> killedByWatchdog { false };
    std::atomic<bool> seenOutput { false };

    std::thread watchdog ([&]
    {
        while (! readingFinished.load())
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (100));
            if (readingFinished.load())
                return;

            const auto limit = seenOutput.load() ? options.quietTimeoutMs : options.startupTimeoutMs;
            const auto quietFor = cb::counterMs() - lastOutput.load();

            const auto cancelled = shouldContinue != nullptr && ! shouldContinue();
            if (cancelled || quietFor > limit)
            {
                killedByWatchdog = ! cancelled;
                child.kill();
                return;
            }
        }
    });

    // ported: read in blocks and cut into lines here; a read returns whatever the worker has
    // flushed, so a progress line is handled as soon as it is written.
    std::string pending;
    char buffer[4096];
    for (int read; (read = child.readProcessOutput (buffer, (int) sizeof (buffer))) > 0;)
    {
        pending.append (buffer, (size_t) read);

        for (size_t newline; (newline = pending.find ('\n')) != std::string::npos;)
        {
            auto line = pending.substr (0, newline);
            pending.erase (0, newline + 1);
            if (! line.empty() && line.back() == '\r')
                line.pop_back();

            // A plug-in that prints to stdout on load is common enough that it must not be able
            // to derail the run: anything that is not one of our lines is simply not one of our
            // lines.
            const auto event = analysisEventFromLine (line);

            if (event.kind != AnalysisEvent::Kind::unknown)
            {
                lastOutput = cb::counterMs();
                seenOutput = true;
            }
            switch (event.kind)
            {
                case AnalysisEvent::Kind::trying:
                    pass.onThePlate = event.recordId;
                    break;

                case AnalysisEvent::Kind::finding:
                    pass.onThePlate.clear();
                    pass.measuredIds.push_back (event.finding.recordId);
                    if (onFinding != nullptr)
                        onFinding (event.finding);
                    break;

                case AnalysisEvent::Kind::fatal:
                    pass.fatal = event.detail;
                    break;

                case AnalysisEvent::Kind::done:
                    pass.sawDone = true;
                    break;

                case AnalysisEvent::Kind::unknown:
                default:
                    break;
            }
        }
    }

    readingFinished = true;
    watchdog.join();

    child.waitForProcessToFinish (2000);
    pass.sawAnyOutput = seenOutput.load();
    pass.timedOut = killedByWatchdog.load();
    return pass;
}

SonicAnalysisWorker::Outcome
SonicAnalysisWorker::run (const AnalysisJob& job,
                          const std::function<void (const AnalysisFinding&)>& onFinding,
                          const std::function<bool()>& shouldContinue)
{
    Outcome outcome;

    std::error_code fileError;
    if (! fs::is_regular_file (options.workerExecutable, fileError))
    {
        outcome.moduleFailed = true;
        outcome.detail = "audition worker not found: " + pathText (options.workerExecutable);
        return outcome;
    }

    auto remaining = job;

    for (;;)
    {
        if (remaining.presets.empty())
            return outcome;
        if (shouldContinue != nullptr && ! shouldContinue())
            return outcome;

        const auto pass = runOnePass (remaining, [&] (const AnalysisFinding& finding)
        {
            if (finding.problem.empty())
                ++outcome.measured;
            if (onFinding != nullptr)
                onFinding (finding);
        }, shouldContinue);

        // Everything it reported, whether measured or refused, is done with.
        const std::set<std::string> handled (pass.measuredIds.begin(), pass.measuredIds.end());
        std::vector<AnalysisPreset> left;
        for (auto& preset : remaining.presets)
            if (handled.find (preset.recordId) == handled.end())
                left.push_back (std::move (preset));
        remaining.presets = std::move (left);

        if (remaining.presets.empty())
            return outcome;

        if (shouldContinue != nullptr && ! shouldContinue())
            return outcome;

        if (pass.sawDone)
        {
            outcome.moduleFailed = true;
            outcome.detail = "The audition worker finished without reporting "
                           + std::to_string (remaining.presets.size()) + " requested sounds.";
            return outcome;
        }

        // It never got as far as playing anything: the plug-in did not load. Report it and
        // leave the presets alone — a load failure is usually the machine that day, and
        // stamping five hundred presets unmeasurable because of it would be the worse mistake.
        if (! pass.sawAnyOutput || (! pass.fatal.empty() && pass.onThePlate.empty()))
        {
            outcome.moduleFailed = true;
            outcome.detail = ! pass.fatal.empty()
                               ? pass.fatal
                               : (pass.timedOut ? std::string ("the plug-in did not answer in time")
                                                : std::string ("the plug-in would not load"));
            if (options.log != nullptr)
                options.log ("audition: " + remaining.targetCeId + " — " + outcome.detail);
            return outcome;
        }

        // It died with a preset on the plate. That preset is named, blamed and recorded so the
        // next run does not walk into it again; the rest get a fresh process.
        if (! pass.onThePlate.empty())
        {
            const auto blamedId = pass.onThePlate;
            const auto reason = pass.timedOut
                                  ? std::string ("The plug-in stopped responding while playing this sound.")
                                  : std::string ("The plug-in crashed while playing this sound.");

            for (auto it = remaining.presets.begin(); it != remaining.presets.end(); ++it)
                if (it->recordId == blamedId)
                {
                    AnalysisFinding blamed;
                    blamed.recordId = it->recordId;
                    blamed.fingerprint = it->fingerprint;
                    blamed.problem = reason;
                    if (onFinding != nullptr)
                        onFinding (blamed);

                    ++outcome.blamed;
                    remaining.presets.erase (it);
                    break;
                }

            if (options.log != nullptr)
                options.log ("audition: " + remaining.targetCeId + " — " + reason
                               + " (" + blamedId + ")");
        }

        if (remaining.presets.empty())
            return outcome;

        if (outcome.relaunches >= options.maxRelaunches)
        {
            outcome.detail = "gave up after " + std::to_string (outcome.relaunches)
                               + " crashes; " + std::to_string (remaining.presets.size())
                               + " sounds were not measured";
            if (options.log != nullptr)
                options.log ("audition: " + remaining.targetCeId + " — " + outcome.detail);
            return outcome;
        }

        ++outcome.relaunches;
    }
}

} // namespace conspire::host
