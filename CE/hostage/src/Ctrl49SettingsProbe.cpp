// CTRL49 settings probe: pings the keyboard and reads its device settings (04/02), with no
// display session. It tries buildPing, buildReadSetting and parseSettingReply on the keyboard
// itself, and checks the Advance's setting ids against the CTRL49: only 18, 22 and 23 were
// proven before (VIP shows them).
//
// Without arguments it is read-only: it sends only 06/02 and 04/02, each checked against the
// refuse list first. It reads every named setting once, then keeps re-reading the ones a player
// can change from the keyboard and prints each change as it happens, until Ctrl+C.
//
// `--set id=value` (repeatable) also writes those settings with buildSetSetting (04/01) after the
// first read, and reads each back. Only the named ids are accepted, and the refuse list still
// stands behind buildSetSetting. The tempo takes BPM (`--set 29=120`).
//
// Usage:  Ctrl49SettingsProbe [--set id=value]...
//
// Windows-only. Single-owner named mutex, shared with the other CTRL49 tools.

#ifdef _WIN32

#include "Ctrl49PrivateInput.h"
#include "Ctrl49Protocol.h"
#include "Ctrl49WinMmOutput.h"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace
{
using namespace conspire::ctrl49;
using Clock = std::chrono::steady_clock;

std::atomic<bool> g_quit { false };

BOOL WINAPI consoleHandler (DWORD signal)
{
    if (signal == CTRL_C_EVENT || signal == CTRL_CLOSE_EVENT)
    {
        g_quit.store (true);
        return TRUE;
    }
    return FALSE;
}

struct NamedSetting
{
    std::uint8_t id;
    const char* name;
};

// The named ids only: 9, 33, 36 and 37 save, reset or send a program, and are not read either.
const NamedSetting kSettings[] = {
    { setting::kCurrentPage, "current page" },        { setting::kBank, "bank" },
    { setting::kCursorPreset, "cursor preset" },      { setting::kActivePreset, "active preset" },
    { setting::kStopOrPlay, "stop or play" },         { setting::kArpState, "arp state" },
    { setting::kArpLatch, "arp latch" },              { setting::kNoteRepeat, "note repeat" },
    { setting::kPadFullLevel, "pad full level" },     { setting::kTimeDivState, "time div state" },
    { setting::kShiftButtonState, "shift button" },   { setting::kTimeDivValue, "time div value" },
    { setting::kFirmwareMode, "firmware mode" },      { setting::kRequestedMode, "requested mode" },
    { setting::kRequestedMode2, "requested mode 2" }, { setting::kDisableVipTimeout, "VIP timeout off" },
    { setting::kLuaHooks, "Lua hooks" },              { setting::kCommonChannel, "MIDI channel" },
    { setting::kNoteDisplayType, "note display" },    { setting::kScreenBrightness, "brightness" },
    { setting::kTransportFormat, "transport format" },{ setting::kOctave, "octave" },
    { setting::kTranspose, "transpose" },             { setting::kKeybedCurve, "keybed curve" },
    { setting::kKeybedSensitivity, "keybed sens." },  { setting::kPadThreshold, "pad threshold" },
    { setting::kPadCurve, "pad curve" },              { setting::kPadSensitivity, "pad sens." },
    { setting::kInternalTempo, "tempo" },             { setting::kTapAverage, "tap average" },
    { setting::kTempoLed, "tempo LED" },              { setting::kClockSource, "clock source" },
    { setting::kFirmwareVersion, "firmware version" },{ setting::kBootRomVersion, "boot ROM version" },
};

// What a player can change from the keyboard's own buttons and menus; re-read continuously.
const std::uint8_t kLiveIds[] = {
    setting::kCurrentPage, setting::kBank, setting::kActivePreset, setting::kStopOrPlay,
    setting::kArpState, setting::kArpLatch, setting::kNoteRepeat, setting::kShiftButtonState,
    setting::kTimeDivValue, setting::kCommonChannel, setting::kScreenBrightness, setting::kOctave,
    setting::kTranspose, setting::kInternalTempo, setting::kKeybedCurve, setting::kPadCurve,
};

const char* nameOf (std::uint8_t id)
{
    for (const auto& s : kSettings)
        if (s.id == id)
            return s.name;
    return "?";
}

struct SettingWrite
{
    std::uint8_t id;
    std::int32_t value;
};

// Parses "id=value" for a named id; the tempo's value is BPM. Throws on anything else.
SettingWrite parseWrite (const std::wstring& text)
{
    const auto equals = text.find (L'=');
    if (equals == std::wstring::npos)
        throw std::invalid_argument ("--set wants id=value");
    const int id = std::stoi (text.substr (0, equals));
    if (id < 0 || id > 255 || std::string (nameOf (static_cast<std::uint8_t> (id))) == "?")
        throw std::invalid_argument ("--set takes only a named setting id");
    const auto setting = static_cast<std::uint8_t> (id);
    if (setting == setting::kInternalTempo)
        return { setting, tempoToSettingValue (std::stod (text.substr (equals + 1))) };
    return { setting, std::stoi (text.substr (equals + 1)) };
}

std::string hex (const Bytes& bytes)
{
    std::string text;
    char cell[4];
    for (const auto b : bytes)
    {
        std::snprintf (cell, sizeof (cell), "%02X ", b);
        text += cell;
    }
    if (! text.empty())
        text.pop_back();
    return text;
}

std::string describe (std::uint8_t id, std::int32_t value)
{
    char text[96];
    if (id == setting::kInternalTempo)
        std::snprintf (text, sizeof (text), "%.2f BPM (raw %d)", settingValueToTempo (value), value);
    else if (id == setting::kFirmwareVersion || id == setting::kBootRomVersion)
        std::snprintf (text, sizeof (text), "%d (0x%08X)", value, static_cast<unsigned> (value));
    else
        std::snprintf (text, sizeof (text), "%d", value);
    return text;
}

double secondsSince (Clock::time_point start)
{
    return std::chrono::duration<double> (Clock::now() - start).count();
}

class Probe
{
public:
    Probe (Ctrl49WinMmOutput& output, Ctrl49PrivateInput& input, Clock::time_point start)
        : output_ (output), input_ (input), start_ (start) {}

    // Sends a frame once the refuse list passes it, then waits for the first message `match`
    // accepts. Anything else that arrives meanwhile is reported, not lost.
    std::optional<Bytes> ask (const Bytes& frame, const std::function<bool (const Bytes&)>& match,
                              int timeoutMs = 400)
    {
        if (const auto why = refusalReason (frame))
            throw std::invalid_argument ("refused to send " + *why);
        output_.sendSysEx (frame);

        const auto deadline = Clock::now() + std::chrono::milliseconds (timeoutMs);
        while (Clock::now() < deadline)
        {
            check();
            for (auto message = input_.dequeue(); message; message = input_.dequeue())
            {
                if (match (*message))
                    return message;
                other (*message);
            }
            std::this_thread::sleep_for (std::chrono::milliseconds (1));
        }
        return std::nullopt;
    }

    // 04/01 is not answered; the read after it says what the keyboard made of the write.
    void write (std::uint8_t id, std::int32_t value)
    {
        const Bytes frame = buildSetSetting (id, value);  // throws for a refused write
        if (const auto why = refusalReason (frame))
            throw std::invalid_argument ("refused to send " + *why);
        output_.sendSysEx (frame);
        std::this_thread::sleep_for (std::chrono::milliseconds (50));
        drain();
    }

    std::optional<std::int32_t> read (std::uint8_t id)
    {
        const auto reply = ask (buildReadSetting (id), [id] (const Bytes& m)
        {
            const auto value = parseSettingReply (m);
            return value && value->id == id;
        });
        if (! reply)
            return std::nullopt;
        return parseSettingReply (*reply)->value;
    }

    // Reports messages that are not an answer to the current question: SysEx in full, the
    // rest (encoders, pads, buttons) as a count, so a busy keyboard does not flood the log.
    void other (const Bytes& message)
    {
        if (! message.empty() && message.front() == 0xF0)
            std::printf ("[%7.2f s] other SysEx: %s\n", secondsSince (start_), hex (message).c_str());
        else
            ++controlMessages_;
    }

    void drain()
    {
        for (auto message = input_.dequeue(); message; message = input_.dequeue())
            other (*message);
    }

    void check() const
    {
        if (! input_.failure().empty())
            throw std::runtime_error (input_.failure());
        if (! input_.running())
            throw std::runtime_error ("hidden cable-2 capture stopped unexpectedly");
    }

    long controlMessages() const { return controlMessages_; }

private:
    Ctrl49WinMmOutput& output_;
    Ctrl49PrivateInput& input_;
    Clock::time_point start_;
    long controlMessages_ = 0;
};
} // namespace

int wmain (int argc, wchar_t** argv)
{
    std::vector<SettingWrite> writes;
    try
    {
        for (int i = 1; i < argc; ++i)
        {
            if (std::wstring (argv[i]) == L"--set" && i + 1 < argc)
                writes.push_back (parseWrite (argv[++i]));
            else
                throw std::invalid_argument ("usage: Ctrl49SettingsProbe [--set id=value]...");
        }
        for (const auto& w : writes)
            (void) buildSetSetting (w.id, w.value);  // refuse before anything is sent
    }
    catch (const std::exception& error)
    {
        std::printf ("%s\n", error.what());
        return 2;
    }

    HANDLE mutex = CreateMutexW (nullptr, TRUE, L"Local\\HoSTage_CTRL49_Bridge");
    if (mutex == nullptr || GetLastError() == ERROR_ALREADY_EXISTS)
    {
        std::printf ("A CTRL49 bridge is already running.\n");
        if (mutex != nullptr) CloseHandle (mutex);
        return 1;
    }

    SetConsoleCtrlHandler (consoleHandler, TRUE);

    try
    {
        const auto portId = Ctrl49WinMmOutput::findPort (Ctrl49WinMmOutput::kDefaultPortName);
        if (! portId)
            throw std::runtime_error ("output port 'CTRL49 USB' not found");
        const std::wstring devicePath = Ctrl49PrivateInput::discoverDevicePath();

        Ctrl49WinMmOutput output (*portId);
        Ctrl49PrivateInput input;
        std::printf ("Opening hidden cable-2 capture...\n");
        input.start (devicePath);

        const auto start = Clock::now();
        Probe probe (output, input, start);

        // The ping, three times: one lost answer should not read as a dead keyboard.
        for (int i = 1; i <= 3; ++i)
        {
            const auto sent = Clock::now();
            const bool answered = probe.ask (buildPing(), isPingReply).has_value();
            const auto ms = std::chrono::duration<double, std::milli> (Clock::now() - sent).count();
            if (answered)
                std::printf ("ping %d: answered in %.1f ms\n", i, ms);
            else
                std::printf ("ping %d: no answer in 400 ms\n", i);
        }

        std::printf ("\nEvery named setting, read once:\n");
        int answered = 0;
        for (const auto& s : kSettings)
        {
            const auto value = probe.read (s.id);
            if (value)
            {
                ++answered;
                std::printf ("  %2d  %-18s %s\n", s.id, s.name, describe (s.id, *value).c_str());
            }
            else
            {
                std::printf ("  %2d  %-18s no answer\n", s.id, s.name);
            }
        }
        std::printf ("%d of %zu answered.\n", answered, std::size (kSettings));

        if (! writes.empty())
            std::printf ("\nWrites:\n");
        for (const auto& w : writes)
        {
            probe.write (w.id, w.value);
            const auto back = probe.read (w.id);
            std::printf ("  %2d  %-18s wrote %s, reads back %s\n", w.id, nameOf (w.id),
                         describe (w.id, w.value).c_str(),
                         back ? describe (w.id, *back).c_str() : "no answer");
        }
        std::fflush (stdout);

        std::printf ("\nWatching the settings a player can change. Each change is printed. Ctrl+C to stop.\n");
        std::fflush (stdout);

        std::map<std::uint8_t, std::int32_t> last;
        for (const auto id : kLiveIds)
            if (const auto value = probe.read (id))
                last[id] = *value;

        while (! g_quit.load())
        {
            for (const auto id : kLiveIds)
            {
                if (g_quit.load())
                    break;
                const auto value = probe.read (id);
                if (! value)
                {
                    std::printf ("[%7.2f s] %-18s no answer\n", secondsSince (start), nameOf (id));
                    continue;
                }
                const auto previous = last.find (id);
                if (previous == last.end() || previous->second != *value)
                {
                    std::printf ("[%7.2f s] %-18s %s -> %s\n", secondsSince (start), nameOf (id),
                                 previous == last.end() ? "?" : describe (id, previous->second).c_str(),
                                 describe (id, *value).c_str());
                    last[id] = *value;
                }
            }
            std::fflush (stdout);
            probe.drain();
            std::this_thread::sleep_for (std::chrono::milliseconds (100));
        }

        std::printf ("Stopping (%ld control messages seen and ignored)...\n", probe.controlMessages());
        input.stop();
        std::printf ("Settings probe stopped cleanly.\n");
    }
    catch (const std::exception& error)
    {
        std::printf ("ERROR: %s\n", error.what());
        ReleaseMutex (mutex);
        CloseHandle (mutex);
        return 1;
    }

    ReleaseMutex (mutex);
    CloseHandle (mutex);
    return 0;
}

#else // _WIN32

#include <cstdio>
int main()
{
    std::printf ("Ctrl49SettingsProbe requires Windows.\n");
    return 0;
}

#endif // _WIN32
