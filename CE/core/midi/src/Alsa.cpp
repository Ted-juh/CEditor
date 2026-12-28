#include "Native.h"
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

struct Client
{
    std::unique_ptr<snd_seq_t, decltype (&snd_seq_close)> seq { nullptr, snd_seq_close };
    int local = 0;

    Client (const std::string& name, int caps)
    {
        snd_seq_t* s = nullptr;
        check (snd_seq_open (&s, "default", SND_SEQ_OPEN_DUPLEX, SND_SEQ_NONBLOCK));
        seq.reset (s);
        check (snd_seq_set_client_name (s, name.c_str()));
        if (caps)
            local = check (snd_seq_create_simple_port (s, name.c_str(), caps | SND_SEQ_PORT_CAP_NO_EXPORT,
                                                      SND_SEQ_PORT_TYPE_APPLICATION));
    }

    // Only the worker accesses this connection until the jthread joins.
    template<class Fn>
    std::jthread read (Fn fn)
    {
        std::vector<pollfd> fds (check (snd_seq_poll_descriptors_count (seq.get(), POLLIN)));
        check (snd_seq_poll_descriptors (seq.get(), fds.data(), fds.size(), POLLIN));
        return std::jthread ([this, fn, fds = std::move (fds)] (std::stop_token stop) mutable
        {
            while (! stop.stop_requested())
            {
                int ready = poll (fds.data(), fds.size(), 50);
                if (ready < 0 && errno != EINTR) break;
                if (ready <= 0) continue;
                while (! stop.stop_requested())
                {
                    snd_seq_event_t* event = nullptr;
                    int rc = snd_seq_event_input (seq.get(), &event);
                    if (rc == -EAGAIN || rc == -EINTR) break;
                    if (rc == -ENOSPC) continue;
                    if (rc < 0) return;
                    fn (event);
                }
            }
        });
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
    Client client;
    decltype (codec()) decoder = codec();
    Stream stream;
    std::jthread worker;

    Listener (const std::string& name, Id id, Receive fn)
        : client (name, SND_SEQ_PORT_CAP_WRITE), stream (std::move (fn))
    {
        check (snd_seq_connect_from (client.seq.get(), client.local, id >> 8, id & 255));
        worker = client.read ([this] (snd_seq_event_t* e)
        {
            if (e->type == SND_SEQ_EVENT_SYSEX)
                stream.feed ({ static_cast<uint8_t*> (e->data.ext.ptr), e->data.ext.len });
            else
            {
                uint8_t bytes[16];
                auto n = snd_midi_event_decode (decoder.get(), bytes, sizeof bytes, e);
                if (n > 0) stream.feed ({ bytes, size_t (n) });
            }
        });
    }
};

struct Sender final : Output
{
    Client client;
    decltype (codec()) encoder = codec();

    Sender (const std::string& name, Id id) : client (name, SND_SEQ_PORT_CAP_READ)
    {
        check (snd_seq_connect_to (client.seq.get(), client.local, id >> 8, id & 255));
        check (snd_seq_nonblock (client.seq.get(), 0));
    }

    std::string send (std::span<const uint8_t> bytes) override
    {
        while (! bytes.empty())
        {
            snd_seq_event_t e {};
            auto used = snd_midi_event_encode (encoder.get(), bytes.data(), bytes.size(), &e);
            if (used <= 0) return "Cannot encode MIDI data";
            bytes = bytes.subspan (used);
            if (e.type == SND_SEQ_EVENT_NONE) continue;
            snd_seq_ev_set_source (&e, client.local);
            snd_seq_ev_set_subs (&e);
            snd_seq_ev_set_direct (&e);
            int rc = snd_seq_event_output_direct (client.seq.get(), &e);
            if (rc < 0) return snd_strerror (rc);
        }
        return {};
    }
};

struct Alsa final : System
{
    std::string name;
    Client listing;
    std::unique_ptr<Client> observer;
    std::jthread worker;

    Alsa (const std::string& title, Callbacks cb) : name (title), listing (name, 0)
    {
        if (! cb.inputsChanged && ! cb.outputsChanged) return;
        observer = std::make_unique<Client> (name, SND_SEQ_PORT_CAP_WRITE);
        check (snd_seq_connect_from (observer->seq.get(), observer->local,
                                     SND_SEQ_CLIENT_SYSTEM, SND_SEQ_PORT_SYSTEM_ANNOUNCE));
        worker = observer->read ([cb, in = scan (true), out = scan (false), this] (snd_seq_event_t* e) mutable
        {
            if (e->type != SND_SEQ_EVENT_PORT_START && e->type != SND_SEQ_EVENT_PORT_EXIT
                && e->type != SND_SEQ_EVENT_PORT_CHANGE && e->type != SND_SEQ_EVENT_CLIENT_CHANGE) return;
            // Our private input/output clients also cause announcements.
            update (in, enumerate (observer->seq.get(), true), cb.inputsChanged);
            update (out, enumerate (observer->seq.get(), false), cb.outputsChanged);
        });
    }

    static Ports enumerate (snd_seq_t* s, bool input)
    {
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
    Ports scan (bool input) const override { return enumerate (listing.seq.get(), input); }
    std::unique_ptr<Input> listen (Id id, Receive fn) override { return std::make_unique<Listener> (name, id, std::move (fn)); }
    std::unique_ptr<Output> connect (Id id) override { return std::make_unique<Sender> (name, id); }
};

std::unique_ptr<System> start (const std::string& name, MidiSystem::Callbacks cb)
{
    return std::make_unique<Alsa> (name, std::move (cb));
}
}
}
