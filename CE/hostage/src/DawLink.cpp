#include "DawLink.h"
#include "HostService.h"

#include <cb/Time.h>
#include <cp/PerformanceEngine.h>
#include <cw/MessageLoop.h>

#include "../worker/WorkerCommon.h"

#include <cmath>
#include <cstdlib>
#include <utility>

#if defined (__linux__)
 #include <poll.h>
 #include <sys/syscall.h>
 #include <unistd.h>
#elif defined (__APPLE__)
 #include <cerrno>
 #include <csignal>
#endif

namespace conspire::host
{

using namespace plugin_worker;

namespace
{
constexpr float moved = 1.0e-4f;

/** Waits for the DAW's process to end, or for `ending`. True when it ended. */
bool waitForEndOf (std::uint32_t process, const std::atomic<bool>& ending)
{
   #if defined (_WIN32)
    const auto handle = OpenProcess (SYNCHRONIZE, FALSE, process);
    if (handle == nullptr)
        return false;
    bool ended = false;
    while (! ended && ! ending.load())
        ended = WaitForSingleObject (handle, 250) == WAIT_OBJECT_0;
    CloseHandle (handle);
    return ended;
   #elif defined (__linux__)
    const int fd = static_cast<int> (::syscall (SYS_pidfd_open, process, 0));
    if (fd < 0)
        return false;
    bool ended = false;
    while (! ended && ! ending.load())
    {
        pollfd event { fd, POLLIN, 0 };
        ended = ::poll (&event, 1, 250) > 0;
    }
    ::close (fd);
    return ended;
   #else
    while (! ending.load())
    {
        if (::kill (static_cast<pid_t> (process), 0) != 0 && errno == ESRCH)
            return true;
        std::this_thread::sleep_for (std::chrono::milliseconds (250));
    }
    return false;
   #endif
}

int intOf (const cv::Value& object, const char* key, int otherwise = 0)
{
    const auto* value = object.find (key);
    return value != nullptr && value->isNumber() ? static_cast<int> (std::lround (value->asNumber())) : otherwise;
}

double numberOf (const cv::Value& object, const char* key, double otherwise = 0.0)
{
    const auto* value = object.find (key);
    return value != nullptr && value->isNumber() ? value->asNumber() : otherwise;
}
}

bool DawArguments::parse (int argc, char** argv, DawArguments& out)
{
    if (argc != 8 || std::string (argv[1]) != "--daw")
        return false;
    out.generation = static_cast<std::uint32_t> (std::strtoul (argv[2], nullptr, 10));
    out.names = { argv[3], argv[4], argv[5], argv[6] };
    out.parentProcess = static_cast<std::uint32_t> (std::strtoul (argv[7], nullptr, 10));
    return out.generation != 0 && out.names.isValid() && out.parentProcess != 0;
}

DawLink::DawLink (const DawArguments& argumentsToUse, Window windowToUse)
    : arguments (argumentsToUse), window (std::move (windowToUse)) {}

DawLink::~DawLink() { stop(); }

bool DawLink::open (std::string& error)
{
    if (! mapping.openWorker (arguments.names, error) || ! control.openWorker (arguments.names.controlPipe, error))
        return false;
    // Nobody but the plug-in can end this program, so it ends with the DAW, whatever the rack or
    // the window is busy with by then.
    watchdog = std::thread ([this]
    {
        worker::nameThisThread ("HoSTage DAW");
        if (waitForEndOf (arguments.parentProcess, ending))
            std::_Exit (0);
    });
    return true;
}

void DawLink::start (InstrumentHostService& serviceToUse)
{
    service = &serviceToUse;
    readRack();
    toldLatency = service->reportedLatencySamples();
    toldTail = service->tailLengthSeconds();
    listener = std::thread ([this] { listen(); });
}

void DawLink::stop()
{
    *alive = false;
    ending.store (true);
    stopAudio();
    if (listener.joinable()) listener.join();
    if (watchdog.joinable()) watchdog.join();
    control.close();
    service = nullptr;
}

void DawLink::listen()
{
    worker::nameThisThread ("HoSTage link");
    while (! ending.load())
    {
        auto received = control.receive (200, [this] { return ending.load(); });
        if (! received || ! belongsToGeneration (received.message, arguments.generation))
            continue;
        cw::post ([this, still = std::weak_ptr<bool> (alive), message = std::move (received.message)]
        {
            if (const auto here = still.lock(); here != nullptr && *here)
                handle (message);
        });
    }
}

void DawLink::reply (const Message& to, cv::Value payload)
{
    std::string error;
    control.send (makeJsonMessage (to.type, arguments.generation, to.requestId, payload), 5000, error);
}

void DawLink::tell (MessageType type, cv::Value payload)
{
    std::string error;
    control.send (makeJsonMessage (type, arguments.generation, 0, payload), 1000, error);
}

cv::Value DawLink::parameters() const
{
    cv::Array values;
    for (const auto& value : hostValues)
        values.push_back (cv::Value (static_cast<double> (value.load())));
    return cv::Value (std::move (values));
}

cv::Value DawLink::timing() const
{
    return cv::Value (cv::Object { { "latency", cv::Value (static_cast<double> (toldLatency)) },
                                   { "tail", cv::Value (toldTail) } });
}

// The rack as it stands is what the DAW's parameters say: nothing moved.
void DawLink::readRack()
{
    for (int i = 0; i < daw::macros; ++i)
        settled[(size_t) i] = service->exposedMacroValue (i);
    settled[daw::masterLevel] = service->masterLevel();
    for (int i = 0; i < daw::parameterCount; ++i)
        if (i != daw::scene)
            hostValues[(size_t) i].store (settled[(size_t) i]);
}

// Main thread.
void DawLink::handle (const Message& message)
{
    std::string error;
    const auto payload = decodeJsonPayload (message, error);
    switch (message.type)
    {
        case MessageType::hello:
            reply (message, cv::Value (cv::Object { { "parameters", parameters() }, { "timing", timing() } }));
            break;

        case MessageType::prepare:
        {
            stopAudio();
            const auto rate = numberOf (payload, "sampleRate", 44100.0);
            const auto block = std::clamp (intOf (payload, "blockSize", 512), 1, (int) mapping.dataPlane().config().maxFrames);
            // A DAW stops and starts a plug-in for reasons of its own (a new latency, another track
            // armed). The plug-ins are only prepared again when something they are told changed.
            if (rate != sampleRate || block != blockSize)
                service->prepareRuntime (rate, block, daw::inputChannels);
            sampleRate = rate;
            blockSize = block;
            // Once a run, as the DAW says which kind it is: a bounce waits for every plug-in and
            // plays no hardware.
            if (const bool bounce = intOf (payload, "offline") != 0; bounce != offline)
            {
                offline = bounce;
                service->setOfflineRender (bounce);
            }
            toldLatency = service->reportedLatencySamples();
            toldTail = service->tailLengthSeconds();
            startAudio();
            reply (message, timing());
            break;
        }

        case MessageType::release:
            stopAudio();
            reply (message, {});
            break;

        case MessageType::getState:
            // The DAW's own automation may have moved something since the last tick.
            tick();
            reply (message, cv::Value (cv::Object { { "parameters", parameters() }, { "rack", service->captureStateVar() } }));
            break;

        case MessageType::setState:
            if (const auto* rack = payload.find ("rack"); rack != nullptr && rack->isObject())
                service->restoreFromVar (*rack);
            // The scene the project was saved on is in the rack already; it is not started again.
            if (const auto* saved = payload.find ("parameters"); saved != nullptr && saved->isArray()
                && saved->asArray().size() == (size_t) daw::parameterCount && saved->asArray()[daw::scene].isNumber())
            {
                const auto scene = (float) saved->asArray()[daw::scene].asNumber();
                hostValues[daw::scene].store (scene);
                settled[daw::scene] = scene;
            }
            readRack();
            quietTicks = 150;
            toldLatency = service->reportedLatencySamples();
            toldTail = service->tailLengthSeconds();
            reply (message, cv::Value (cv::Object { { "parameters", parameters() }, { "timing", timing() } }));
            break;

        case MessageType::setParameter:
            if (const auto index = intOf (payload, "index", -1); index >= 0 && index < daw::parameterCount)
                hostValues[(size_t) index].store ((float) numberOf (payload, "value"));
            break;

        case MessageType::editorOpen:
        {
            const auto parent = (std::int64_t) numberOf (payload, "parent");
            const bool shown = window.open && window.open (parent, intOf (payload, "width"), intOf (payload, "height"));
            reply (message, cv::Value (cv::Object { { "shown", cv::Value (shown) } }));
            break;
        }
        case MessageType::editorResize:
            if (window.resize)
                window.resize (intOf (payload, "width"), intOf (payload, "height"));
            break;
        case MessageType::editorClose:
            if (window.close)
                window.close();
            reply (message, {});
            break;

        case MessageType::shutdown:
            if (window.quit)
                window.quit();
            break;

        default:
            break;
    }
}

// Whoever moved last wins and the other follows: the DAW's automation writes into the rack, and a
// macro turned here goes back so that the DAW's lane shows it.
void DawLink::tick()
{
    if (service == nullptr)
        return;
    const auto follow = [this] (int index, float rackValue, auto&& writeToRack)
    {
        auto& last = settled[(size_t) index];
        const auto hostValue = hostValues[(size_t) index].load();
        if (std::abs (hostValue - last) > moved)
        {
            last = hostValue;
            writeToRack (hostValue);
            movedByDaw = true;
        }
        else if (std::abs (rackValue - last) > moved)
        {
            last = rackValue;
            hostValues[(size_t) index].store (rackValue);
            tell (MessageType::parameterChanged, cv::Value (cv::Object { { "index", cv::Value (static_cast<double> (index)) },
                                                                        { "value", cv::Value (static_cast<double> (rackValue)) } }));
        }
    };
    for (int i = 0; i < daw::macros; ++i)
        follow (i, service->exposedMacroValue (i), [this, i] (float value)
        {
            service->setExposedMacroValue (i, value);
            // A rack with fewer macros does nothing with it. Its 0 is then the settled value, so
            // the DAW's knob is left where it was put instead of being thrown back.
            settled[(size_t) i] = service->exposedMacroValue (i);
            auto heard = value;
            hostValues[(size_t) i].compare_exchange_strong (heard, settled[(size_t) i]);
        });
    follow (daw::masterLevel, service->masterLevel(), [this] (float value) { service->setMasterLevel (value); });

    // 0 is "no scene": a project that never touched the selector starts none.
    if (const auto value = hostValues[daw::scene].load(); std::abs (value - settled[daw::scene]) > 0.5f)
    {
        settled[daw::scene] = value;
        if (value > 0.5f)
            service->selectSceneByIndex ((int) std::lround (value) - 1);
    }

    // The page's knobs move with the automation, 15 times a second.
    if (evenTick = ! evenTick; evenTick && std::exchange (movedByDaw, false))
        service->emitDawValues();

    const auto latency = service->reportedLatencySamples();
    const auto tail = service->tailLengthSeconds();
    // A DAW stops the sound to take a new latency, so it hears of it once the figure has stood
    // still for half a second and not at every plug-in of a rack that is loading.
    latencyTicks = latency == seenLatency ? latencyTicks + 1 : 0;
    seenLatency = latency;
    const bool retimed = (latency != toldLatency && latencyTicks >= 15) || std::abs (tail - toldTail) > 0.01;
    const auto edits = service->rackEditCount();
    if (quietTicks > 0)
    {
        --quietTicks;
        toldEdits = edits;
    }
    const bool edited = edits != toldEdits;
    if (! retimed && ! edited)
        return;
    if (latencyTicks >= 15)
        toldLatency = latency;
    toldTail = tail;
    toldEdits = edits;
    auto news = timing();
    news.asObject().set ("edited", cv::Value (edited));
    tell (MessageType::rackChanged, std::move (news));
}

void DawLink::startAudio()
{
    audioEnding.store (false);
    audio = std::thread ([this] { renderAudio(); });
}

void DawLink::stopAudio()
{
    audioEnding.store (true);
    if (audio.joinable())
        audio.join();
}

void DawLink::renderAudio()
{
    worker::nameThisThread ("HoSTage audio");
    worker::raiseToAudioPriority();
    const worker::ScopedNoDenormals noDenormals;

    const auto plane = mapping.dataPlane();
    const auto config = plane.config();
    cr::AudioBuffer in ((int) config.maxInputChannels, (int) config.maxFrames);
    cr::AudioBuffer out ((int) config.maxOutputChannels, (int) config.maxFrames);
    cr::MidiEvents midi;
    midi.reserve ((int) (config.maxMidiBytes / 9 + 1), (int) config.maxMidiBytes);
    auto& graph = service->getGraph();
    auto& transport = service->getEngine().getTransport();

    auto last = plane.getHeader()->latestOutputSequence.load (std::memory_order_acquire);
    while (! audioEnding.load (std::memory_order_relaxed))
    {
        const auto wait = mapping.waitForInput (100);
        if (wait == WaitResult::failed)
            return;
        const auto sequence = plane.getHeader()->latestInputSequence.load (std::memory_order_acquire);
        // Not only on the signal: one that came while this thread was being replaced is gone.
        if (sequence == 0 || sequence == last)
            continue;
        last = sequence;

        const auto block = plane.slotForSequence (sequence);
        auto* header = block.getHeader();
        const auto frames = std::min (header->numFrames, config.maxFrames);
        for (std::uint32_t i = 0; i < std::min (header->inputParameterEvents, config.maxParameterEvents); ++i)
            if (const auto event = block.inputParameterCapacity()[i]; event.parameterIndex < (std::uint32_t) daw::parameterCount)
                hostValues[event.parameterIndex].store (event.normalizedValue);

        if (header->transportFlags & transportBpmValid)
        {
            const bool meter = (header->transportFlags & transportTimeSignatureValid) != 0;
            transport.applyHostPosition (header->bpm, meter ? (int) (header->timeSignature & 0xffffu) : 0,
                                         meter ? (int) (header->timeSignature >> 16) : 0, header->ppqPosition,
                                         (header->transportFlags & transportPlaying) != 0);
        }

        if (! decodeMidi ({ block.inputMidiCapacity().data(), std::min (header->inputMidiBytes, config.maxMidiBytes) }, midi, frames))
            midi.clear();
        const auto inputs = std::min (header->numInputChannels, config.maxInputChannels);
        for (std::uint32_t c = 0; c < inputs; ++c)
            std::copy_n (block.inputChannel (c), frames, in.channel ((int) c));
        out.clear();
        graph.process (in.block().data(), (int) inputs, out.block().data(), (int) config.maxOutputChannels, midi, (int) frames);
        for (std::uint32_t c = 0; c < config.maxOutputChannels; ++c)
            std::transform (out.channel ((int) c), out.channel ((int) c) + frames, block.outputChannel (c), [] (auto sample) { return static_cast<float> (sample); });

        block.finishOutput (sequence, 0);
        plane.getHeader()->latestOutputSequence.store (sequence, std::memory_order_release);
        mapping.signalOutputReady();
    }
}

} // namespace conspire::host
