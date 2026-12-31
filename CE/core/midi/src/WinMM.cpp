#include "QueuedOutput.h"
#include <atomic>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <array>
#include <deque>
#include <mutex>
#include <map>
#include <memory>
#include <thread>
#include <vector>

namespace cm
{
std::string MidiSystem::apiName() { return "winmm"; }
std::string MidiSystem::apiDisplayName() { return "Windows Multimedia"; }

namespace nativeMidi
{
static std::string utf8 (const wchar_t* text)
{
    int n = WideCharToMultiByte (CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (! n) return {};
    std::string value (n, 0);
    WideCharToMultiByte (CP_UTF8, 0, text, -1, value.data(), n, nullptr, nullptr);
    value.pop_back();
    return value;
}

static void check (MMRESULT rc)
{
    if (rc != MMSYSERR_NOERROR)
    {
        wchar_t text[MAXERRORLENGTH] {};
        if (midiInGetErrorTextW (rc, text, MAXERRORLENGTH) == MMSYSERR_NOERROR)
            throw std::runtime_error (utf8 (text));
        throw std::runtime_error ("WinMM error " + std::to_string (rc));
    }
}

struct Event
{
    HANDLE handle = CreateEventW (nullptr, FALSE, FALSE, nullptr);
    Event() { if (! handle) throw std::runtime_error ("Cannot create MIDI event"); }
    ~Event() { CloseHandle (handle); }
};

struct Listener final : Input
{
    struct Buffer { MIDIHDR header {}; char data[16384]; };
    std::array<Buffer, 4> buffers;
    HMIDIIN device {};
    Event event;
    Stream stream;
    std::mutex lock;
    std::deque<std::pair<UINT, DWORD_PTR>> queue;
    std::jthread worker;

    // WinMM forbids multimedia calls (including requeueing) in its callback.
    static void CALLBACK arrived (HMIDIIN, UINT kind, DWORD_PTR context, DWORD_PTR data, DWORD_PTR)
    {
        if (kind != MIM_DATA && kind != MIM_LONGDATA && kind != MIM_LONGERROR && kind != MIM_ERROR) return;
        auto& self = *reinterpret_cast<Listener*> (context);
        {
            std::lock_guard guard (self.lock);
            self.queue.emplace_back (kind, data);
        }
        SetEvent (self.event.handle);
    }

    Listener (Receive fn, Report said) : stream (std::move (fn), std::move (said)) {}

    void open (Id id)
    {
        check (midiInOpen (&device, id, reinterpret_cast<DWORD_PTR> (&arrived),
                           reinterpret_cast<DWORD_PTR> (this), CALLBACK_FUNCTION));
        for (auto& b : buffers)
        {
            b.header.lpData = b.data;
            b.header.dwBufferLength = sizeof b.data;
            check (midiInPrepareHeader (device, &b.header, sizeof (MIDIHDR)));
            check (midiInAddBuffer (device, &b.header, sizeof (MIDIHDR)));
        }
        check (midiInStart (device));
        worker = std::jthread ([this] (std::stop_token stop)
        {
            while (! stop.stop_requested())
            {
                WaitForSingleObject (event.handle, INFINITE);
                decltype (queue) pending;
                {
                    std::lock_guard guard (lock);
                    pending.swap (queue);
                }
                for (auto [kind, data] : pending)
                {
                    if (stop.stop_requested()) return;
                    if (kind == MIM_DATA)
                        stream.feed ({ reinterpret_cast<const uint8_t*> (&data), length (uint8_t (data)) });
                    else if (kind == MIM_ERROR)
                        stream.reset();
                    else
                    {
                        auto h = reinterpret_cast<MIDIHDR*> (data);
                        if (kind == MIM_LONGDATA)
                            stream.feed ({ reinterpret_cast<uint8_t*> (h->lpData), h->dwBytesRecorded });
                        else
                            stream.reset();
                        h->dwBytesRecorded = 0;
                        midiInAddBuffer (device, h, sizeof (MIDIHDR));
                    }
                }
            }
        });
    }

    ~Listener() override
    {
        if (worker.joinable())
        {
            worker.request_stop();
            SetEvent (event.handle);
            worker.join();
        }
        if (! device) return;
        midiInStop (device);
        midiInReset (device);
        for (auto& b : buffers)
            if (b.header.dwFlags & MHDR_PREPARED)
                midiInUnprepareHeader (device, &b.header, sizeof (MIDIHDR));
        midiInClose (device);
    }
};

struct Sender final : Output
{
    Event event;
    HMIDIOUT device {};
    SysExSend sysex;
    std::atomic<bool> cancelled { false };
    void cancelSend() override { cancelled = true; SetEvent (event.handle); }
    explicit Sender (Id id)
    {
        check (midiOutOpen (&device, id, reinterpret_cast<DWORD_PTR> (event.handle), 0, CALLBACK_EVENT));
    }
    ~Sender() override { midiOutClose (device); }

    std::string send (std::span<const uint8_t> bytes) override
    {
        if (bytes.empty()) return {};
        MMRESULT rc;
        if (sysex.fragment (bytes))
        {
            if (bytes.size() > MAXDWORD) return "SysEx exceeds WinMM buffer size";
            // The driver owns both header and data until it returns the buffer. Both are on
            // the heap (the data as a copy), so that a driver which never returns them can be
            // left holding them: see below.
            struct Long
            {
                MIDIHDR header {};
                std::vector<uint8_t> data;
            };
            auto held = std::make_unique<Long>();
            held->data.assign (bytes.begin(), bytes.end());
            auto& h = held->header;
            h.lpData = reinterpret_cast<char*> (held->data.data());
            h.dwBufferLength = static_cast<DWORD> (held->data.size());
            rc = midiOutPrepareHeader (device, &h, sizeof h);
            if (rc == MMSYSERR_NOERROR)
            {
                rc = midiOutLongMsg (device, &h, sizeof h);
                // Allow for a 31.25 kbit/s DIN link (10 bits per byte) plus driver slack.
                const auto timeout = DWORD (30000 + bytes.size() * 10 / 31);
                MMRESULT released;
                int retries = 0;
                while ((released = midiOutUnprepareHeader (device, &h, sizeof h)) == MIDIERR_STILLPLAYING)
                {
                    if (rc == MMSYSERR_NOERROR)
                    {
                        if (! cancelled && WaitForSingleObject (event.handle, timeout) == WAIT_OBJECT_0 && ! cancelled)
                            continue;
                        midiOutReset (device);
                        rc = MMSYSERR_ERROR; // Still wait for ownership before freeing h.
                        continue;
                    }
                    // Reset, and the buffer should come back at once. A driver that has not
                    // returned it after two seconds is not going to, and waiting on would hang
                    // whoever is closing this output: the buffer is left with the driver (it
                    // may still write to it) and never freed.
                    if (++retries > 40)
                    {
                        (void) held.release();
                        sysex.active = false;
                        return "The MIDI driver did not give back a SysEx buffer";
                    }
                    WaitForSingleObject (event.handle, 50);
                    midiOutReset (device);
                }
                if (! rc) rc = released;
            }
        }
        else
        {
            if (bytes.size() != length (bytes.front())) return "Invalid short MIDI message";
            DWORD word = 0;
            for (size_t i = 0; i < bytes.size(); ++i) word |= DWORD (bytes[i]) << (8 * i);
            rc = midiOutShortMsg (device, word);
        }
        if (! rc) return {};
        sysex.active = false;
        wchar_t text[MAXERRORLENGTH] {};
        midiOutGetErrorTextW (rc, text, MAXERRORLENGTH);
        return *text ? utf8 (text) : "WinMM send failed";
    }
};

struct WinMM final : System
{
    std::jthread worker;

    static Ports list (bool input)
    {
        Ports result;
        // Saved WinMM display names include a one-based occurrence, even for a single port.
        std::map<std::string, unsigned> occurrences;
        UINT count = input ? midiInGetNumDevs() : midiOutGetNumDevs();
        for (UINT i = 0; i < count; ++i)
        {
            MIDIINCAPSW in {};
            MIDIOUTCAPSW out {};
            if (input ? midiInGetDevCapsW (i, &in, sizeof in) : midiOutGetDevCapsW (i, &out, sizeof out)) continue;
            auto name = utf8 (input ? in.szPname : out.szPname);
            auto display = name + " " + std::to_string (++occurrences[name]);
            result.push_back (port (i, { display, name, {} }, i));
        }
        return result;
    }

    Report said;
    explicit WinMM (Callbacks cb) : said (cb.said)
    {
        if (! cb.inputsChanged && ! cb.outputsChanged) return;
        worker = std::jthread ([cb, in = list (true), out = list (false)] (std::stop_token stop) mutable
        {
            while (! stop.stop_requested())
            {
                for (int i = 0; i < 10; ++i)
                {
                    Sleep (50);
                    if (stop.stop_requested()) return;
                }
                update (in, list (true), cb.inputsChanged);
                update (out, list (false), cb.outputsChanged);
            }
        });
    }
    Ports scan (bool input) const override { return list (input); }
    std::unique_ptr<Input> listen (Id id, Receive fn) override
    {
        auto input = std::make_unique<Listener> (std::move (fn), said);
        input->open (id);
        return input;
    }
    std::unique_ptr<Output> connect (Id id) override { return std::make_unique<QueuedOutput> (std::make_unique<Sender> (id), said); }
};

std::unique_ptr<System> start (const std::string&, MidiSystem::Callbacks cb)
{
    return std::make_unique<WinMM> (std::move (cb));
}
}
}
