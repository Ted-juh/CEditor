// Hidden cable-2 input: receives the CTRL49's VIP-layer controls (encoders, pads,
// buttons) and SysEx replies through the stock signed M-Audio driver's private
// KSPROPERTY capture interface. This class is the single exotic piece of the transport
// layer — every byte of vendor-private knowledge stays inside it.
//
// Proven mechanics (handoff section 5, exercised live by the PowerShell tools):
//   - device path discovered from HKLM\SOFTWARE\WOW6432Node\inMusic\Audio\Drivers
//     (child with DriverName "CTRL49", first LastPath value in its subtree);
//   - CreateFileW on the topology path, then IOCTL_KS_PROPERTY (0x002F0003) against the
//     vendor property set {A0634132-2F7F-4FDA-93BA-EA6D7D1BDD0D}:
//       SET 5 uint32(0)  open private capture index 0
//       GET 11           ready-input bitmask (bit 0 = data waiting)
//       GET 12           receive raw bytes (48-byte request, 16-byte result)
//       SET 7 uint32(0)  close capture
//   - a message is complete on the result's completion flag, an empty chunk, or a
//     trailing 0xF7.
//
// The private capture behaves as a single logical consumer: exactly one process (and in
// it, one instance) may own it. Open failure here is the backstop that keeps a bridge
// from starting a talk-only session (design record: docs/design/screen-builder-design.md).
// Windows-only.

#pragma once

#ifdef _WIN32

#include "Ctrl49Protocol.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace conspire::ctrl49
{

class Ctrl49PrivateInput
{
public:
    Ctrl49PrivateInput() = default;
    ~Ctrl49PrivateInput();

    Ctrl49PrivateInput (const Ctrl49PrivateInput&) = delete;
    Ctrl49PrivateInput& operator= (const Ctrl49PrivateInput&) = delete;

    // Finds the private topology-device path in the registry. Throws std::runtime_error
    // if the CTRL49 driver entry or its LastPath is missing.
    static std::wstring discoverDevicePath();

    // Opens the device and private capture on a worker thread; blocks until the capture
    // is confirmed open (or throws on failure/timeout). Refuses if already running.
    void start (const std::wstring& devicePath);

    // Requests the worker to close capture and exit; throws std::runtime_error on
    // join timeout. Safe to call when not running.
    void stop (int timeoutMilliseconds = 5000);

    // Dequeues one complete MIDI message (3-byte CC / poly pressure, or a full SysEx
    // reply), or nullopt when the queue is empty.
    std::optional<Bytes> dequeue();

    // Optional: sees every complete message as it arrives, on the capture thread, before it is
    // queued. For diagnostics (arrival times are otherwise lost in the queue). Set before start().
    void setObserver (std::function<void (const Bytes&)> observerToUse) { observer_ = std::move (observerToUse); }

    bool running() const { return state_->running.load(); }
    std::string failure() const;

private:
    // Everything the capture thread touches. The thread holds it too, so a thread left behind
    // (the driver never came back from a call, and stop() gave up waiting) still has its flags,
    // its queue and its mutexes when this object is gone. Each start() makes a new one, so a
    // thread left behind never shares one with the thread that follows it.
    struct State
    {
        std::atomic<bool> running { false };
        std::atomic<bool> stopRequested { false };
        std::atomic<bool> finished { false };       // the thread has done everything but return
        std::atomic<unsigned long> threadId { 0 };

        std::mutex queueMutex;
        std::deque<Bytes> messages;

        std::mutex observerMutex;                   // held while the observer is called
        std::function<void (const Bytes&)> observer;

        std::mutex failureMutex;
        std::string failure;

        // Signals when the worker has either opened capture (running) or failed.
        std::mutex startMutex;
        std::condition_variable startSignal;
        bool startResolved = false;
    };

    static void captureLoop (std::shared_ptr<State> state, std::wstring devicePath);
    static void setFailure (State& state, const std::string& text);
    bool finishWorker (int timeoutMilliseconds);

    std::thread worker_;
    std::shared_ptr<State> state_ = std::make_shared<State>();
    std::function<void (const Bytes&)> observer_;
};

} // namespace conspire::ctrl49

#endif // _WIN32
