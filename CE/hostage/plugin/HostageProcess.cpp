#include "HostageProcess.h"

#include <cb/Files.h>
#include <cb/Time.h>

#include <random>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX   // or windows.h makes macros of min and max
 #endif
 #include <windows.h>
#else
 #include <unistd.h>
#endif

namespace conspire::host
{

using namespace plugin_worker;

namespace
{
std::uint32_t thisProcess()
{
   #if defined (_WIN32)
    return GetCurrentProcessId();
   #else
    return static_cast<std::uint32_t> (::getpid());
   #endif
}

// The DAW's window waits in here while HoSTage puts its own inside it, and Windows has the one send
// the other messages for that: they are served, and nothing else is, or the two would wait for each
// other until the time ran out.
void serveSentMessages()
{
   #if defined (_WIN32)
    MSG message;
    PeekMessageW (&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
   #endif
}
}

fs::path HostageProcess::findProgram()
{
   #if defined (_WIN32)
    const char* const name = "HoSTage.exe";
   #else
    const char* const name = "HoSTage";
   #endif
    std::error_code e;
    if (auto named = cb::pathFromEnvironment ("HOSTAGE_PROGRAM"); ! named.empty())
        return fs::is_regular_file (named, e) ? named : fs::path();

    // A build's own: the plug-in is a few folders down from where CMake put the program.
    auto folder = cb::programFolder();
    for (int i = 0; i < 8 && ! folder.empty() && folder != folder.parent_path(); ++i, folder = folder.parent_path())
        for (const auto& candidate : { folder / name, folder / "CE" / "hostage" / name, folder / "CE" / "hostage" / "Release" / name })
            if (fs::is_regular_file (candidate, e))
                return candidate;

   #if defined (_WIN32)
    // The installer writes down where it put HoSTage.
    wchar_t path[1024];
    DWORD bytes = sizeof (path);
    if (RegGetValueW (HKEY_LOCAL_MACHINE, L"Software\\Modus Operandi\\HoSTage", L"Program",
                      RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, path, &bytes) == ERROR_SUCCESS
        && fs::is_regular_file (fs::path (path), e))
        return path;
    if (const auto programs = cb::pathFromEnvironment ("ProgramW6432"); ! programs.empty())
        if (const auto usual = programs / "Modus Operandi" / "HoSTage" / name; fs::is_regular_file (usual, e))
            return usual;
   #else
    for (const auto* usual : { "/usr/lib/hostage/HoSTage", "/usr/lib/conspire-suite/HoSTage" })
        if (fs::is_regular_file (usual, e))
            return usual;
   #endif
    return {};
}

HostageProcess::HostageProcess (News newsToUse) : news (std::move (newsToUse)) {}

HostageProcess::~HostageProcess()
{
    if (isAlive())
        send (MessageType::shutdown, {});
    ending.store (true);
    if (listener.joinable())
        listener.join();
    if (process.processId() != 0 && ! process.waitForProcessToFinish (4000))
        process.kill();   // its plug-ins' workers end when it does
    control.close();
    mapping.close();
}

double HostageProcess::secondsAlive() const { return (cb::counterMs() - startedMs) / 1000.0; }

bool HostageProcess::start (const fs::path& program, std::string& error)
{
    generation = std::max (1u, static_cast<std::uint32_t> (std::random_device {}()));
    const auto names = SharedMemoryNames::createUnique();
    if (! mapping.createHost (names, daw::dataPlaneConfig(), generation, error) || ! control.createHost (names.controlPipe, error))
        return false;
    if (! process.start ({ cb::utf8FromPath (program), "--daw", std::to_string (generation), names.mapping, names.inputReady,
                           names.outputReady, names.controlPipe, std::to_string (thisProcess()) }, false))
    {
        error = "could not start " + cb::utf8FromPath (program);
        return false;
    }
    startedMs = cb::counterMs();
    alive.store (true);
    listener = std::thread ([this] { listen(); });

    const auto hello = request (MessageType::hello, {}, 30000);
    if (! hello)
    {
        error = process.isRunning() ? "HoSTage started but does not answer" : "HoSTage ended as soon as it started";
        alive.store (false);
        return false;
    }
    if (const auto* timing = hello->find ("timing"))
        readTiming (*timing);
    return true;
}

void HostageProcess::readTiming (const cv::Value& timing)
{
    if (const auto* latency = timing.find ("latency"); latency != nullptr && latency->isNumber())
        latencySamples.store (static_cast<int> (latency->asNumber()));
    if (const auto* tail = timing.find ("tail"); tail != nullptr && tail->isNumber())
        tailSeconds.store (tail->asNumber());
}

void HostageProcess::listen()
{
    while (! ending.load())
    {
        auto received = control.receive (200, [this] { return ending.load() || ! process.isRunning(); });
        if (! received)
        {
            if (process.isRunning() || ending.load())
                continue;
            alive.store (false);
            answered.notify_all();
            if (news.ended) news.ended();
            return;
        }
        if (! belongsToGeneration (received.message, generation))
            continue;
        std::string error;
        auto payload = decodeJsonPayload (received.message, error);
        if (received.message.requestId != 0)
        {
            const std::scoped_lock lock (answersLock);
            if (auto asked = answers.find (received.message.requestId); asked != answers.end())
                asked->second = std::move (payload);
            answered.notify_all();
            continue;
        }
        if (received.message.type == MessageType::parameterChanged)
        {
            const auto* index = payload.find ("index");
            const auto* value = payload.find ("value");
            if (index != nullptr && value != nullptr && index->isNumber() && value->isNumber() && news.parameter)
                news.parameter (static_cast<int> (index->asNumber()), static_cast<float> (value->asNumber()));
        }
        else if (received.message.type == MessageType::rackChanged)
        {
            readTiming (payload);
            const auto* edited = payload.find ("edited");
            if (news.rack) news.rack (edited != nullptr && edited->isBool() && edited->asBool());
        }
    }
}

std::optional<cv::Value> HostageProcess::request (MessageType type, cv::Value payload, int timeoutMs)
{
    if (! isAlive())
        return {};
    std::unique_lock lock (answersLock);
    const auto id = ++nextRequest;
    answers[id];
    lock.unlock();
    std::string error;
    const bool sent = control.send (makeJsonMessage (type, generation, id, payload), timeoutMs, error,
                                    [this] { return ! process.isRunning(); });
    lock.lock();
    const auto deadline = cb::counterMs() + timeoutMs;
    while (sent && ! answers[id] && isAlive() && cb::counterMs() < deadline)
    {
        answered.wait_for (lock, std::chrono::milliseconds (10));
        lock.unlock();
        serveSentMessages();
        lock.lock();
    }
    auto answer = std::move (answers[id]);
    answers.erase (id);
    return answer;
}

void HostageProcess::send (MessageType type, cv::Value payload)
{
    std::string error;
    if (isAlive())
        control.send (makeJsonMessage (type, generation, 0, payload), 1000, error, [this] { return ! process.isRunning(); });
}

bool HostageProcess::exchange (const Block& block, cr::MidiEvents& midi, bool& taken) noexcept
{
    const auto silent = [&block]
    {
        for (int c = 0; c < daw::outputChannels; ++c)
            if (block.out[c] != nullptr)
                std::fill_n (block.out[c], block.frames, 0.0f);
        return false;
    };
    const auto plane = mapping.dataPlane();
    if (! isAlive() || ! plane)
        return silent();

    auto* shared = plane.getHeader();
    // A program that stopped answering is not waited for at every block: the DAW plays on, and
    // HoSTage joins in again when it has caught up.
    const auto deadline = cb::counterMs() + (missed > 20 && block.waitMs < 1000 ? 0 : block.waitMs);
    const auto returned = [&]
    {
        for (;;)
        {
            if (shared->latestOutputSequence.load (std::memory_order_acquire) == sequence)
                return true;
            const auto left = deadline - cb::counterMs();
            if (left <= 0.0 || ! isAlive())
                return false;
            mapping.waitForOutput (std::max (1, static_cast<int> (std::min (left, 50.0))));
        }
    };
    if (! returned())   // the block before this one is still being played
    {
        ++missed;
        return silent();
    }

    const auto slot = plane.slotForSequence (sequence + 1);
    if (! slot.beginInput (sequence + 1, block.frames, daw::inputChannels, daw::outputChannels))
        return silent();
    auto* header = slot.getHeader();
    for (std::uint32_t c = 0; c < (std::uint32_t) daw::inputChannels; ++c)
    {
        if (block.in[c] != nullptr) std::copy_n (block.in[c], block.frames, slot.inputChannel (c));
        else std::fill_n (slot.inputChannel (c), block.frames, 0.0);
    }
    header->inputMidiBytes = encodeMidiKeepingReleases (midi, slot.inputMidiCapacity()).bytes;
    midi.clear();
    const auto count = std::min (block.parameters.size(), slot.inputParameterCapacity().size());
    std::copy_n (block.parameters.begin(), count, slot.inputParameterCapacity().begin());
    header->inputParameterEvents = static_cast<std::uint32_t> (count);
    header->transportFlags = block.transportFlags;
    header->ppqPosition = block.ppq;
    header->bpm = block.bpm;
    header->timeSignature = static_cast<std::uint32_t> (block.numerator) | static_cast<std::uint32_t> (block.denominator) << 16;
    ++sequence;
    shared->latestInputSequence.store (sequence, std::memory_order_release);
    taken = true;
    if (! mapping.signalInputReady() || ! returned())
    {
        ++missed;
        return silent();
    }
    missed = 0;
    for (std::uint32_t c = 0; c < (std::uint32_t) daw::outputChannels; ++c)
        if (block.out[c] != nullptr)
        {
            const auto* from = slot.outputChannel (c);
            for (std::uint32_t f = 0; f < block.frames; ++f)
                block.out[c][f] = static_cast<float> (from[f]);
        }
    return true;
}

} // namespace conspire::host
