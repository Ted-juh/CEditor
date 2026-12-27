#include "MidiOutputs.h"
#include "MidiInputs.h"

#include <libremidi/libremidi.hpp>

#include <algorithm>
#include <variant>

namespace informant
{

static PortName namesOf (const libremidi::output_port& p)
{
    return { p.display_name, p.port_name, p.device_name };
}

static std::string handleOf (const libremidi::output_port& p)
{
    return handleFor (static_cast<unsigned long long> (p.port), p.port_name);
}

// A client name of its own: JACK refuses a second client called "INFOrmant" (the inputs' observer)
// with an error, and the inputs' observer would then say JACK cannot be used. It also tells the
// output apart from the inputs in a patchbay.
static constexpr const char* clientName = "INFOrmant Out";

template <typename Variant>
static Variant withClientName (Variant config)
{
    std::visit ([] (auto& c)
    {
        if constexpr (requires { c.client_name = std::string(); })
            c.client_name = clientName;
    }, config);
    return config;
}

static std::string errorText (const stdx::error& e)
{
    auto message = e.message();
    return { message.data(), message.size() };
}

static std::string describeChangedBeforeSent()
{
    return "The output changed before the message went, so it was not sent.";
}

MidiOutputs::MidiOutputs (std::function<void()> changed, std::function<void (std::string)> sendDone)
    : portsChanged (std::move (changed)), pageSendDone (std::move (sendDone))
{
    sender = std::thread ([this] { runSender(); });
}

MidiOutputs::~MidiOutputs()
{
    {
        std::lock_guard guard (queueLock);
        stopping = true;
    }
    queueChanged.notify_all();
    sender.join();   // before the output goes: the sender may be sending to it
    close();
    observer.reset();
}

void MidiOutputs::runSender()
{
    std::optional<SendTime> releaseAt;
    std::unique_lock guard (queueLock);
    for (;;)
    {
        // Keep forwarding thru while the note sounds. A continuous stream must not
        // starve its release, and an empty queue must still wake for the deadline.
        auto ready = [this] { return stopping || ! queue.empty(); };
        if (releaseAt)
            queueChanged.wait_until (guard, *releaseAt, ready);
        else
            queueChanged.wait (guard, ready);
        if (stopping)
            return;
        if (releaseAt && std::chrono::steady_clock::now() >= *releaseAt)
        {
            releaseAt.reset();
            guard.unlock();
            releaseTestNote();
            guard.lock();
            continue;
        }

        auto next = std::move (queue.front());
        queue.pop_front();
        (next.fromPage ? pageBytes : queuedBytes) -= next.bytes.size();
        SendTime started {};
        auto done = [&] (std::string problem)
        {
            if (next.done)
                next.done (std::move (problem), started);
            else if (pageSendDone)
                pageSendDone (std::move (problem));
        };
        if (next.generation != generation)
        {
            if (next.fromPage)
            {
                guard.unlock();
                done (describeChangedBeforeSent());
                guard.lock();
            }
            continue;   // queued for an output that has since changed
        }
        guard.unlock();

        if (pauseAfterTake)
            pauseAfterTake();

        std::string error;
        {
            std::lock_guard sending (outLock);
            // The output may have changed between taking the message and taking the output: look
            // again now that it cannot. Every change goes through close(), which moves the
            // generation on before it touches the output, so an unchanged generation means this is
            // still the output the message was queued for. (outLock, then queueLock: close() and
            // install() never hold one while taking the other.)
            bool stillMeant;
            {
                std::lock_guard look (queueLock);
                stillMeant = next.generation == generation && outputOpen;
            }
            if (stillMeant && next.test && sounding)
                error = "A test note is already playing.";
            else if (stillMeant)
            {
                if (next.done)
                    started = std::chrono::steady_clock::now();
                error = sendNow (next.bytes);
                if (next.test && error.empty())
                {
                    sounding = std::move (next.done);
                    noteStarted = started;
                    releaseAt = std::chrono::steady_clock::now() + std::chrono::milliseconds (300);
                }
            }
            else
                error = describeChangedBeforeSent();
        }

        if (next.fromPage)
        {
            if (! next.test || ! error.empty())
                done (error.empty() ? error : "The output did not take the message: " + error);
            guard.lock();
            continue;
        }

        guard.lock();
        if (next.generation == generation)
            ++(error.empty() ? counts.sent : counts.failed);
    }
}

std::string MidiOutputs::sendNow (std::span<const uint8_t> bytes)
{
    if (sink)
        return sink (bytes);
    if (! out || ! out->is_port_open())
        return "not open";
    if (auto err = out->send_message (bytes.data(), bytes.size()); err.is_set())
        return errorText (err);
    return {};
}

void MidiOutputs::install (std::unique_ptr<libremidi::midi_out> opened, Sink testSink)
{
    {
        std::lock_guard sending (outLock);
        out = std::move (opened);
        sink = std::move (testSink);
    }
    std::lock_guard guard (queueLock);
    ++generation;
    outputOpen = true;
}

void MidiOutputs::openForTests (Sink testSink)
{
    close();
    install (nullptr, std::move (testSink));
    openHandle = "test";
}

std::string MidiOutputs::describeNothingChosen()
{
    return "No MIDI output is chosen. Pick one under Output first.";
}

std::string MidiOutputs::describeNotOpen (const std::string& label)
{
    return "The output \"" + label + "\" is not open now. It opens by itself when it is there again.";
}

std::string MidiOutputs::describeStillSending()
{
    return "The output is still sending what came before. Try again when it has gone.";
}

std::string MidiOutputs::describeHeld (const std::string& label)
{
    return "The \"" + label + "\" you picked has gone. INFOrmant did not switch to another output with the same name;"
           " pick this one if you want it.";
}

std::string MidiOutputs::setApi (const std::string& name)
{
    close();
    observer.reset();
    openError.clear();
    problem.clear();
    held = false;

    // As MidiInputs::setApi: the one asked for if it is built in; else the usual one; else the first.
    const auto compiled = libremidi::available_apis();
    auto isCompiled = [&] (libremidi::API a) { return std::find (compiled.begin(), compiled.end(), a) != compiled.end(); };
    auto api = name.empty() ? libremidi::API::UNSPECIFIED : libremidi::get_compiled_api_by_name (name);
    if (! isCompiled (api))
        api = libremidi::midi1::default_api();
    if (! isCompiled (api) && ! compiled.empty())
        api = compiled.front();
    apiName = std::string (libremidi::get_api_name (api));

    auto observerError = std::make_shared<std::string>();
    libremidi::observer_configuration config;
    config.on_error = [observerError] (std::string_view text, const libremidi::source_location&) { *observerError = std::string (text); };
    config.track_hardware = true;
    config.track_virtual = true;
    config.notify_in_constructor = false;
    config.output_added   = [this] (const libremidi::output_port&) { if (portsChanged) portsChanged(); };
    config.output_removed = [this] (const libremidi::output_port&) { if (portsChanged) portsChanged(); };

    try
    {
        observer = std::make_unique<libremidi::observer> (config, withClientName (libremidi::observer_configuration_for (api)));
    }
    catch (const std::exception& e)
    {
        observer.reset();
        problem = e.what();
    }
    if (problem.empty())
        problem = *observerError;
    if (! problem.empty())
    {
        problem = "The MIDI system \"" + std::string (libremidi::get_api_display_name (api))
                + "\" cannot be used for the output: " + problem;
        return problem;
    }

    reconcile();
    return {};
}

std::vector<LivePort> MidiOutputs::livePorts() const
{
    std::vector<LivePort> live;
    if (observer)
        for (auto& p : observer->get_output_ports())
            live.push_back ({ handleOf (p), namesOf (p) });
    return live;
}

std::string MidiOutputs::openPort (const LivePort& port)
{
    if (! observer)
        return problem;
    if (openHandle == port.handle)
        return {};
    close();

    auto available = observer->get_output_ports();
    auto found = std::find_if (available.begin(), available.end(), [&] (auto& p)
    {
        return handleOf (p) == port.handle && identityOf (namesOf (p)) == identityOf (port.name);
    });
    if (found == available.end())
        return {};   // gone since it was listed; opened when it comes back

    // The output keeps its callback for as long as it lives, so what it said is kept in a shared string.
    std::string detail;
    auto lastError = std::make_shared<std::string>();
    libremidi::output_configuration config;
    config.on_error = [lastError] (std::string_view text, const libremidi::source_location&) { *lastError = std::string (text); };

    std::unique_ptr<libremidi::midi_out> opened;
    try
    {
        opened = std::make_unique<libremidi::midi_out> (config, withClientName (libremidi::midi_out_configuration_for (*observer)));
        if (auto err = opened->open_port (*found, clientName); err.is_set())
            detail = errorText (err);
        else if (! opened->is_port_open())
            detail = lastError->empty() ? "the MIDI system did not open it" : *lastError;
    }
    catch (const std::exception& e)
    {
        detail = e.what();
    }

    if (! detail.empty() || ! opened || ! opened->is_port_open())
    {
        openError = MidiInputs::describeOpenFailure (apiName, MidiInputs::labelFor (port.name), detail);
        return openError;
    }

    install (std::move (opened), {});
    openHandle = port.handle;
    openError.clear();
    return {};
}

void MidiOutputs::releaseTestNote()
{
    Completion done;
    std::string error;
    SendTime started;
    {
        std::lock_guard sending (outLock);
        if (! sounding)
            return;
        done.swap (sounding);
        started = noteStarted;
        constexpr uint8_t off[] { 0x80, 60, 0 };
        error = sendNow (off);
    }
    done (error.empty() ? error : "Could not release the test note: " + error, started);
}

void MidiOutputs::close()
{
    {
        // What is still queued was meant for this output: it goes nowhere else.
        std::lock_guard guard (queueLock);
        ++generation;
        outputOpen = false;
        // A page message still queued is answered by the sender, which drops it as stale; the
        // queue is not cleared here so that it is answered.
        std::erase_if (queue, [] (const Queued& q) { return ! q.fromPage; });
        queuedBytes = 0;
    }
    // No new sends can start on this generation. Finish any sounding note on
    // the old output before replacing it. The sender's later timeout is harmless.
    releaseTestNote();
    // Waits for a message the sender is in the middle of, then closes.
    std::unique_ptr<libremidi::midi_out> closing;
    {
        std::lock_guard sending (outLock);
        closing = std::move (out);
        sink = {};
    }
    if (closing)
        closing->close_port();
    openHandle.clear();
}

std::string MidiOutputs::choose (const std::optional<PortName>& name, const std::string& handle)
{
    close();
    openError.clear();
    held = false;
    chosen = name;
    chosenHandle.clear();
    if (! chosen)
        return {};

    const auto live = livePorts();
    auto choice = choosePort (live, *chosen, handle);
    if (! handle.empty() && choice.port == nullptr)
        return MidiInputs::describeStaleTick (MidiInputs::labelFor (*chosen));
    if (choice.ambiguous)
        return openError = MidiInputs::describeAmbiguous (MidiInputs::labelFor (*chosen));
    if (choice.port == nullptr)
        return {};   // not here now; opened when it comes back
    chosenHandle = choice.port->handle;
    return openPort (*choice.port);
}

void MidiOutputs::reconcile()
{
    if (! observer || ! chosen)
        return;

    const auto live = livePorts();
    std::map<std::string, std::string> opened;
    if (! openHandle.empty())
        opened[openHandle] = identityOf (*chosen);
    std::set<std::string> heldBefore;
    if (held)
        heldBefore.insert (identityOf (*chosen));

    const auto plan = planReconcile (live, { *chosen }, opened, heldBefore);
    held = plan.held.count (identityOf (*chosen)) != 0;
    if (! plan.close.empty())
        close();

    // The person picked a port by its handle; while that one is listed, it is the one.
    if (! chosenHandle.empty())
        if (auto c = choosePort (live, *chosen, chosenHandle); c.port != nullptr)
        {
            if (openHandle.empty())
                openPort (*c.port);
            return;
        }
    chosenHandle.clear();

    openError = plan.ambiguous.empty() ? std::string() : MidiInputs::describeAmbiguous (MidiInputs::labelFor (*chosen));
    if (! plan.open.empty())
        if (openPort (*plan.open.front()).empty())
            chosenHandle = plan.open.front()->handle;
}

std::vector<OutputState> MidiOutputs::ports() const
{
    std::vector<OutputState> result;
    const auto live = livePorts();
    const auto chosenIdentity = chosen ? identityOf (*chosen) : std::string();
    const auto namesakes = chosen ? livePortsNamed (live, *chosen).size() : 0;

    for (auto& p : live)
    {
        OutputState s;
        s.displayName = p.name.displayName;
        s.portName = p.name.portName;
        s.deviceName = p.name.deviceName;
        s.handle = p.handle;
        s.present = true;
        s.open = p.handle == openHandle;
        const bool namedAsChosen = chosen && identityOf (p.name) == chosenIdentity;
        s.chosen = s.open || (namedAsChosen && (p.handle == chosenHandle || (namesakes == 1 && ! held)));
        if (namedAsChosen && ! s.open)
            s.error = held ? describeHeld (MidiInputs::labelFor (p.name)) : openError;
        result.push_back (std::move (s));
    }

    // The chosen output, while it is not here, so the person sees it is waited for.
    if (chosen && namesakes == 0)
    {
        OutputState waiting;
        waiting.displayName = chosen->displayName;
        waiting.portName = chosen->portName;
        waiting.deviceName = chosen->deviceName;
        waiting.chosen = true;
        result.push_back (std::move (waiting));
    }

    for (auto& s : result)
        s.label = MidiInputs::labelFor ({ s.displayName, s.portName, s.deviceName });
    return result;
}

void MidiOutputs::setThruInputs (std::set<int> ids)
{
    std::lock_guard guard (queueLock);
    thruIds = std::move (ids);
}

std::set<int> MidiOutputs::getThruInputs() const
{
    std::lock_guard guard (queueLock);
    return thruIds;
}

std::string MidiOutputs::send (std::span<const uint8_t> bytes, Completion done)
{
    return enqueue (bytes, std::move (done), false);
}

std::string MidiOutputs::testNote (Completion done)
{
    if (! done)
        return "Missing test note completion.";
    constexpr uint8_t on[] { 0x90, 60, 100 };
    return enqueue (on, std::move (done), true);
}

std::string MidiOutputs::enqueue (std::span<const uint8_t> bytes, Completion done, bool test)
{
    if (bytes.empty())
        return "There is nothing to send.";
    {
        std::lock_guard guard (queueLock);
        if (! outputOpen)
            return chosen ? describeNotOpen (MidiInputs::labelFor (*chosen)) : describeNothingChosen();
        if (pageBytes + bytes.size() > pageQueueBytes)
            return describeStillSending();
        queue.push_back ({ generation, std::vector<uint8_t> (bytes.begin(), bytes.end()), true, std::move (done), test });
        pageBytes += bytes.size();
    }
    queueChanged.notify_one();
    return {};
}

void MidiOutputs::forward (int inputId, std::span<const uint8_t> bytes)
{
    {
        std::lock_guard guard (queueLock);
        if (bytes.empty() || ! outputOpen || thruIds.count (inputId) == 0)
            return;
        if (queue.size() >= queueMessages || queuedBytes + bytes.size() > queueBytes)
        {
            ++counts.dropped;
            return;
        }
        queue.push_back ({ generation, std::vector<uint8_t> (bytes.begin(), bytes.end()) });
        queuedBytes += bytes.size();
    }
    queueChanged.notify_one();
}

MidiOutputs::Counts MidiOutputs::thruCounts() const
{
    std::lock_guard guard (queueLock);
    return counts;
}

} // namespace informant
