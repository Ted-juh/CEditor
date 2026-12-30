#include "QueuedOutput.h"
#include "AlsaWrite.h"
#include <chrono>
#include <cstring>
#include <map>
#include <alsa/asoundlib.h>
#include <poll.h>
#include <thread>

namespace cm
{
std::string MidiSystem::apiName() { return "alsa_seq"; }
std::string MidiSystem::apiDisplayName() { return "ALSA Sequencer"; }

namespace nativeMidi
{
static int check (int rc)
{
    if (rc < 0) throw std::runtime_error (snd_strerror (rc));
    return rc;
}

// One sequencer handle and reader for all MidiSystem instances in the process.
// Never run application callbacks while holding the sequencer lock.
struct Slot
{
    std::recursive_mutex lock;
    std::function<void (snd_seq_event_t*)> receive;
    std::function<void (const std::string&)> report;   // the reader's own trouble, in words
};

struct Client
{
    std::unique_ptr<snd_seq_t, decltype (&snd_seq_close)> seq { nullptr, snd_seq_close };
    std::mutex lock;
    std::map<int, std::shared_ptr<Slot>> slots;
    std::jthread reader;

    explicit Client (const std::string& name)
    {
        snd_seq_t* s = nullptr;
        check (snd_seq_open (&s, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK));
        seq.reset (s);
        check (snd_seq_set_client_name (s, name.c_str()));
        std::vector<pollfd> fds (check (snd_seq_poll_descriptors_count (s, POLLIN)));
        check (snd_seq_poll_descriptors (s, fds.data(), fds.size(), POLLIN));
        reader = std::jthread ([this, fds = std::move (fds)] (std::stop_token stop) mutable
        {
            // Every MIDI input in the process comes through this thread. An error it does not
            // know used to end it, and with it all input, with nothing said: it tells each
            // listener once, waits a moment and carries on.
            bool told = false;
            const auto failed = [&] (const std::string& why)
            {
                if (! std::exchange (told, true))
                {
                    std::vector<std::shared_ptr<Slot>> listeners;
                    {
                        std::lock_guard guard (lock);
                        for (auto& entry : slots) listeners.push_back (entry.second);
                    }
                    for (auto& slot : listeners)
                    {
                        std::lock_guard delivery (slot->lock);
                        if (slot->report) slot->report ("MIDI input: " + why);
                    }
                }
                std::this_thread::sleep_for (std::chrono::milliseconds (50));
            };
            while (! stop.stop_requested())
            {
                int ready = poll (fds.data(), fds.size(), 50);
                if (ready < 0 && errno != EINTR) { failed (std::strerror (errno)); continue; }
                if (ready <= 0) continue;
                while (! stop.stop_requested())
                {
                    std::unique_lock guard (lock);
                    snd_seq_event_t* event = nullptr;
                    int rc = snd_seq_event_input (seq.get(), &event);
                    if (rc == -EAGAIN || rc == -EINTR) break;
                    if (rc == -ENOSPC) continue;
                    if (rc < 0)
                    {
                        guard.unlock();
                        failed (snd_strerror (rc));
                        break;
                    }
                    auto it = slots.find (event->dest.port);
                    if (it == slots.end()) continue;
                    auto slot = it->second;
                    guard.unlock();
                    // Only this reader calls event_input, so event is valid until next iteration.
                    std::lock_guard delivery (slot->lock);
                    if (slot->receive) slot->receive (event);
                }
            }
        });
    }
};

static std::shared_ptr<Client> sharedClient (const std::string& name)
{
    static std::mutex lock;
    static std::weak_ptr<Client> current;
    std::lock_guard guard (lock);
    auto client = current.lock();
    if (! client) current = client = std::make_shared<Client> (name);
    return client;
}

struct Connection
{
    std::shared_ptr<Client> client;
    std::shared_ptr<Slot> slot = std::make_shared<Slot>();
    int local;

    Connection (std::shared_ptr<Client> owner, const std::string& name, Id id,
                std::function<void (snd_seq_event_t*)> fn = {},
                std::function<void (const std::string&)> report = {}) : client (std::move (owner))
    {
        slot->receive = std::move (fn);
        slot->report = std::move (report);
        std::lock_guard guard (client->lock);
        auto s = client->seq.get();
        auto caps = slot->receive ? SND_SEQ_PORT_CAP_WRITE : SND_SEQ_PORT_CAP_READ;
        local = check (snd_seq_create_simple_port (s, name.c_str(), caps | SND_SEQ_PORT_CAP_NO_EXPORT,
                                                   SND_SEQ_PORT_TYPE_APPLICATION));
        int rc = slot->receive ? snd_seq_connect_from (s, local, id >> 8, id & 255)
                               : snd_seq_connect_to (s, local, id >> 8, id & 255);
        if (rc < 0) snd_seq_delete_simple_port (s, local);
        check (rc);
        if (slot->receive) client->slots.emplace (local, slot);
    }

    ~Connection()
    {
        {
            std::lock_guard guard (client->lock);
            client->slots.erase (local);
            snd_seq_delete_simple_port (client->seq.get(), local);
        }
        std::lock_guard delivery (slot->lock);
        slot->receive = {};
        slot->report = {};
    }
};

static auto codec()
{
    snd_midi_event_t* ptr = nullptr;
    check (snd_midi_event_new (1024, &ptr));
    snd_midi_event_no_status (ptr, 1);
    return std::unique_ptr<snd_midi_event_t, decltype (&snd_midi_event_free)> (ptr, snd_midi_event_free);
}

struct Listener final : Input
{
    decltype (codec()) decoder = codec();
    Stream stream;
    Connection connection;

    Listener (std::shared_ptr<Client> owner, const std::string& name, Id id, Receive fn, Report said)
        : stream (std::move (fn), said),
          connection (std::move (owner), name, id, [this] (snd_seq_event_t* e)
        {
            if (e->type == SND_SEQ_EVENT_SYSEX)
                stream.feed ({ static_cast<uint8_t*> (e->data.ext.ptr), e->data.ext.len });
            else
            {
                uint8_t bytes[16];
                auto n = snd_midi_event_decode (decoder.get(), bytes, sizeof bytes, e);
                if (n > 0) stream.feed ({ bytes, size_t (n) });
            }
        }, said) {}
};

struct Sender final : Output
{
    decltype (codec()) encoder = codec();
    SysExSend sysex;
    std::atomic<bool> cancelled { false };
    void cancelSend() override { cancelled = true; }

    Connection connection;
    Sender (std::shared_ptr<Client> owner, const std::string& name, Id id)
        : connection (std::move (owner), name, id) {}

    std::string send (std::span<const uint8_t> bytes) override
    {
        const bool fragment = sysex.fragment (bytes);
        while (! bytes.empty())
        {
            snd_seq_event_t e {};
            if (fragment)
            {
                // The ALSA byte encoder holds an unfinished SysEx until its
                // buffer fills. Submit each scheduled fragment immediately.
                auto n = std::min<size_t> (1024, bytes.size());
                snd_seq_ev_set_sysex (&e, n, const_cast<uint8_t*> (bytes.data()));
                bytes = bytes.subspan (n);
            }
            else
            {
                auto used = snd_midi_event_encode (encoder.get(), bytes.data(), bytes.size(), &e);
                if (used <= 0) return "Cannot encode MIDI data";
                bytes = bytes.subspan (used);
                if (e.type == SND_SEQ_EVENT_NONE) continue;
            }
            snd_seq_ev_set_source (&e, connection.local);
            snd_seq_ev_set_subs (&e);
            snd_seq_ev_set_direct (&e);
            const int rc = writeAlsaEvent (cancelled, [&]
            {
                std::lock_guard guard (connection.client->lock);
                return snd_seq_event_output_direct (connection.client->seq.get(), &e);
            });
            if (rc < 0)
            {
                sysex.active = false;
                return snd_strerror (rc);
            }
        }
        return {};
    }
};

struct Alsa final : System
{
    std::string name;
    std::shared_ptr<Client> client;
    Report said;
    std::unique_ptr<Connection> observer;

    Alsa (const std::string& title, Callbacks cb)
        : name (title), client (sharedClient (title)), said (cb.said)
    {
        if (! cb.inputsChanged && ! cb.outputsChanged) return;
        observer = std::make_unique<Connection> (client, name, SND_SEQ_PORT_SYSTEM_ANNOUNCE,
            [cb, in = scan (true), out = scan (false), owner = client.get()] (snd_seq_event_t* e) mutable
        {
            if (e->type != SND_SEQ_EVENT_PORT_START && e->type != SND_SEQ_EVENT_PORT_EXIT
                && e->type != SND_SEQ_EVENT_PORT_CHANGE && e->type != SND_SEQ_EVENT_CLIENT_CHANGE) return;
            // Private ports also cause announcements. Notify only on visible changes.
            update (in, list (*owner, true), cb.inputsChanged);
            update (out, list (*owner, false), cb.outputsChanged);
        });
    }

    static Ports list (Client& owner, bool input)
    {
        std::lock_guard guard (owner.lock);
        auto s = owner.seq.get();
        Ports result;
        unsigned need = input ? SND_SEQ_PORT_CAP_READ | SND_SEQ_PORT_CAP_SUBS_READ
                              : SND_SEQ_PORT_CAP_WRITE | SND_SEQ_PORT_CAP_SUBS_WRITE;
        snd_seq_client_info_t* c;
        snd_seq_port_info_t* p;
        snd_seq_client_info_alloca (&c);
        snd_seq_port_info_alloca (&p);
        snd_seq_client_info_set_client (c, -1);
        while (snd_seq_query_next_client (s, c) >= 0)
        {
            int id = snd_seq_client_info_get_client (c);
            if (id == SND_SEQ_CLIENT_SYSTEM) continue;
            snd_seq_port_info_set_client (p, id);
            snd_seq_port_info_set_port (p, -1);
            while (snd_seq_query_next_port (s, p) >= 0)
            {
                auto caps = snd_seq_port_info_get_capability (p);
                if ((caps & need) != need || (caps & SND_SEQ_PORT_CAP_NO_EXPORT)) continue;
                auto label = snd_seq_port_info_get_name (p);
                result.push_back (alsaPort (id, snd_seq_port_info_get_port (p),
                                        { label, label, snd_seq_client_info_get_name (c) }));
            }
        }
        return result;
    }
    Ports scan (bool input) const override
    {
        return list (*client, input);
    }
    std::unique_ptr<Input> listen (Id id, Receive fn) override
    {
        return std::make_unique<Listener> (client, name, id, std::move (fn), said);
    }
    std::unique_ptr<Output> connect (Id id) override
    {
        return std::make_unique<QueuedOutput> (std::make_unique<Sender> (client, name, id), said);
    }
};

std::unique_ptr<System> start (const std::string& name, MidiSystem::Callbacks cb)
{
    return std::make_unique<Alsa> (name, std::move (cb));
}
}
}
