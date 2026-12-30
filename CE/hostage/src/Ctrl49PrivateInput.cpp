#ifdef _WIN32

#include "Ctrl49PrivateInput.h"

#include <windows.h>

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace conspire::ctrl49
{

namespace
{
    constexpr DWORD kIoctlKsProperty = 0x002F0003;
    constexpr DWORD kKsPropertyGet   = 0x00000001;
    constexpr DWORD kKsPropertySet   = 0x00000002;

    constexpr DWORD kPropOpenCapture  = 5;
    constexpr DWORD kPropCloseCapture = 7;
    constexpr DWORD kPropReadyInputs  = 11;
    constexpr DWORD kPropReceive      = 12;

    constexpr int kReceiveCapacity = 1024;

    // No message the keyboard sends comes near this; one that passes it has lost its end and is
    // dropped. And the most messages kept for a reader that has stopped reading: the oldest go.
    constexpr std::size_t kMaxMessageBytes  = 1024 * 1024;
    constexpr std::size_t kMaxQueuedMessages = 4096;

    // A REG_SZ as read: the registry does not promise the terminating zero, so the text is
    // what the size says, up to a zero if there is one.
    std::wstring registryText (const wchar_t* value, DWORD sizeInBytes)
    {
        std::size_t length = 0;
        const std::size_t limit = sizeInBytes / sizeof (wchar_t);
        while (length < limit && value[length] != L'\0')
            ++length;
        return std::wstring (value, length);
    }

    // Vendor private property set {A0634132-2F7F-4FDA-93BA-EA6D7D1BDD0D}.
    const GUID kPropertySet = { 0xA0634132, 0x2F7F, 0x4FDA,
        { 0x93, 0xBA, 0xEA, 0x6D, 0x7D, 0x1B, 0xDD, 0x0D } };

    // A KSPROPERTY request: 16-byte GUID, uint32 property id, uint32 flags, then extra.
    std::vector<std::uint8_t> makeProperty (DWORD propertyId, DWORD flags, int length)
    {
        std::vector<std::uint8_t> request (static_cast<std::size_t> (length), 0);
        std::memcpy (request.data(), &kPropertySet, 16);
        std::memcpy (request.data() + 16, &propertyId, 4);
        std::memcpy (request.data() + 20, &flags, 4);
        return request;
    }

    void setUInt32 (HANDLE device, DWORD propertyId, std::uint32_t value)
    {
        auto request = makeProperty (propertyId, kKsPropertySet, 24);
        DWORD returned = 0;
        if (! DeviceIoControl (device, kIoctlKsProperty,
                               request.data(), static_cast<DWORD> (request.size()),
                               &value, sizeof (value), &returned, nullptr))
            throw std::runtime_error ("KSPROPERTY SET " + std::to_string (propertyId)
                                      + " failed, GetLastError=" + std::to_string (GetLastError()));
    }

    std::uint32_t getUInt32 (HANDLE device, DWORD propertyId)
    {
        auto request = makeProperty (propertyId, kKsPropertyGet, 24);
        std::uint32_t value = 0;
        DWORD returned = 0;
        if (! DeviceIoControl (device, kIoctlKsProperty,
                               request.data(), static_cast<DWORD> (request.size()),
                               &value, sizeof (value), &returned, nullptr))
            throw std::runtime_error ("KSPROPERTY GET " + std::to_string (propertyId)
                                      + " failed, GetLastError=" + std::to_string (GetLastError()));
        if (returned < 4)
            throw std::runtime_error ("KSPROPERTY GET " + std::to_string (propertyId)
                                      + " returned fewer than four bytes");
        return value;
    }

    // One receive: 48-byte request (24-byte header + port index + reserved + user buffer
    // pointer + capacity), 16-byte result (timestamp + bytes copied + completion flag).
    struct ReceiveChunk
    {
        Bytes data;
        std::uint32_t completeFlag = 0;
    };

    ReceiveChunk receive (HANDLE device, std::uint8_t* buffer)
    {
        auto request = makeProperty (kPropReceive, kKsPropertyGet, 48);
        const std::uint32_t portIndex = 0;
        const auto bufferPtr = reinterpret_cast<std::uint64_t> (buffer);
        const std::uint32_t capacity = kReceiveCapacity;
        std::memcpy (request.data() + 24, &portIndex, 4);
        std::memcpy (request.data() + 32, &bufferPtr, 8);
        std::memcpy (request.data() + 40, &capacity, 4);

        std::uint8_t result[16] {};
        DWORD returned = 0;
        if (! DeviceIoControl (device, kIoctlKsProperty,
                               request.data(), static_cast<DWORD> (request.size()),
                               result, sizeof (result), &returned, nullptr))
            throw std::runtime_error ("KSPROPERTY receive failed, GetLastError="
                                      + std::to_string (GetLastError()));
        if (returned < 16)
            throw std::runtime_error ("KSPROPERTY receive returned fewer than 16 result bytes");

        std::uint32_t byteCount = 0;
        std::memcpy (&byteCount, result + 8, 4);
        if (byteCount > kReceiveCapacity)
            throw std::runtime_error ("KSPROPERTY receive reported more data than the buffer holds");

        ReceiveChunk chunk;
        chunk.data.assign (buffer, buffer + byteCount);
        std::memcpy (&chunk.completeFlag, result + 12, 4);
        return chunk;
    }

    struct RegistryKey
    {
        HKEY handle = nullptr;
        ~RegistryKey() { if (handle != nullptr) RegCloseKey (handle); }
    };

    // Depth-first search under a driver key for the first LastPath value.
    bool findLastPath (HKEY parent, std::wstring& out)
    {
        {
            wchar_t value[1024];
            DWORD size = sizeof (value);
            DWORD type = 0;
            if (RegQueryValueExW (parent, L"LastPath", nullptr, &type,
                                  reinterpret_cast<LPBYTE> (value), &size) == ERROR_SUCCESS
                && type == REG_SZ)
            {
                out = registryText (value, size);
                if (! out.empty())
                    return true;
            }
        }

        DWORD subKeyCount = 0;
        if (RegQueryInfoKeyW (parent, nullptr, nullptr, nullptr, &subKeyCount,
                              nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr)
            != ERROR_SUCCESS)
            return false;

        for (DWORD i = 0; i < subKeyCount; ++i)
        {
            wchar_t name[256];
            DWORD nameSize = 256;
            if (RegEnumKeyExW (parent, i, name, &nameSize, nullptr, nullptr, nullptr, nullptr)
                != ERROR_SUCCESS)
                continue;
            RegistryKey child;
            if (RegOpenKeyExW (parent, name, 0, KEY_READ, &child.handle) != ERROR_SUCCESS)
                continue;
            if (findLastPath (child.handle, out))
                return true;
        }
        return false;
    }
} // namespace

std::wstring Ctrl49PrivateInput::discoverDevicePath()
{
    RegistryKey root;
    if (RegOpenKeyExW (HKEY_LOCAL_MACHINE,
                       L"SOFTWARE\\WOW6432Node\\inMusic\\Audio\\Drivers",
                       0, KEY_READ, &root.handle) != ERROR_SUCCESS)
        throw std::runtime_error ("inMusic audio-driver registry key not found");

    DWORD subKeyCount = 0;
    if (RegQueryInfoKeyW (root.handle, nullptr, nullptr, nullptr, &subKeyCount,
                          nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr)
        != ERROR_SUCCESS)
        throw std::runtime_error ("could not enumerate inMusic driver subkeys");

    for (DWORD i = 0; i < subKeyCount; ++i)
    {
        wchar_t name[256];
        DWORD nameSize = 256;
        if (RegEnumKeyExW (root.handle, i, name, &nameSize, nullptr, nullptr, nullptr, nullptr)
            != ERROR_SUCCESS)
            continue;

        RegistryKey driver;
        if (RegOpenKeyExW (root.handle, name, 0, KEY_READ, &driver.handle) != ERROR_SUCCESS)
            continue;

        wchar_t driverName[256];
        DWORD size = sizeof (driverName);
        DWORD type = 0;
        if (RegQueryValueExW (driver.handle, L"DriverName", nullptr, &type,
                              reinterpret_cast<LPBYTE> (driverName), &size) != ERROR_SUCCESS
            || type != REG_SZ
            || registryText (driverName, size) != L"CTRL49")
            continue;

        std::wstring path;
        if (findLastPath (driver.handle, path))
            return path;
    }

    throw std::runtime_error ("CTRL49 private topology-device path not found");
}

Ctrl49PrivateInput::~Ctrl49PrivateInput()
{
    try { stop(); } catch (...) {}
}

std::string Ctrl49PrivateInput::failure() const
{
    std::lock_guard<std::mutex> lock (state_->failureMutex);
    return state_->failure;
}

void Ctrl49PrivateInput::setFailure (State& state, const std::string& text)
{
    std::lock_guard<std::mutex> lock (state.failureMutex);
    state.failure = text;
}

void Ctrl49PrivateInput::start (const std::wstring& devicePath)
{
    if (worker_.joinable())
        throw std::logic_error ("private cable-2 capture is already running");
    if (devicePath.empty())
        throw std::invalid_argument ("a private topology-device path is required");

    // A state of its own for this run (the header says why).
    state_ = std::make_shared<State>();
    state_->observer = observer_;

    worker_ = std::thread (&Ctrl49PrivateInput::captureLoop, state_, devicePath);

    std::unique_lock<std::mutex> lock (state_->startMutex);
    if (! state_->startSignal.wait_for (lock, std::chrono::seconds (5),
                                        [this] { return state_->startResolved; }))
    {
        lock.unlock();
        // Not a plain join: the thread is stuck opening the device, and may stay so.
        finishWorker (1000);
        throw std::runtime_error ("timed out opening private cable-2 capture");
    }
    lock.unlock();

    if (! state_->running.load())
    {
        finishWorker (1000);
        const std::string why = failure();
        throw std::runtime_error ("private cable-2 capture could not start"
                                  + (why.empty() ? std::string() : ": " + why));
    }
}

void Ctrl49PrivateInput::captureLoop (std::shared_ptr<State> state, std::wstring devicePath)
{
    state->threadId.store (GetCurrentThreadId());
    auto resolveStart = [&state] { std::lock_guard<std::mutex> lock (state->startMutex);
                                   state->startResolved = true; state->startSignal.notify_all(); };

    HANDLE device = CreateFileW (devicePath.c_str(),
                                 GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 nullptr, OPEN_EXISTING, 0, nullptr);
    if (device == INVALID_HANDLE_VALUE)
    {
        setFailure (*state, "opening the CTRL49 topology interface failed, GetLastError="
                            + std::to_string (GetLastError()));
        resolveStart();
        state->finished.store (true);
        return;
    }

    bool captureOpen = false;

    try
    {
        std::vector<std::uint8_t> receiveBuffer (kReceiveCapacity);
        Bytes message;
        bool tooLong = false;   // the message being put together passed the limit: skip to its end

        setUInt32 (device, kPropOpenCapture, 0);
        captureOpen = true;
        state->running.store (true);
        resolveStart();

        while (! state->stopRequested.load())
        {
            const std::uint32_t ready = getUInt32 (device, kPropReadyInputs);
            if ((ready & 1) == 0)
            {
                std::this_thread::sleep_for (std::chrono::milliseconds (2));
                continue;
            }

            const ReceiveChunk chunk = receive (device, receiveBuffer.data());
            if (! chunk.data.empty() && ! tooLong)
                message.insert (message.end(), chunk.data.begin(), chunk.data.end());
            if (message.size() > kMaxMessageBytes)
            {
                tooLong = true;
                message.clear();
            }

            const bool complete = chunk.completeFlag != 0
                                  || chunk.data.empty()
                                  || chunk.data.back() == 0xF7;
            if (! complete)
                continue;

            if (! message.empty() && ! tooLong)
            {
                {
                    std::lock_guard<std::mutex> lock (state->observerMutex);
                    if (state->observer != nullptr)
                        state->observer (message);
                }
                std::lock_guard<std::mutex> lock (state->queueMutex);
                if (state->messages.size() >= kMaxQueuedMessages)
                    state->messages.pop_front();
                state->messages.push_back (message);
            }
            message.clear();
            tooLong = false;
        }
    }
    catch (const std::exception& error)
    {
        setFailure (*state, error.what());
        resolveStart();  // no-op if already resolved
    }

    if (captureOpen)
    {
        try { setUInt32 (device, kPropCloseCapture, 0); }
        catch (...) {}
    }
    CloseHandle (device);
    state->running.store (false);
    state->finished.store (true);
}

// Ends the worker within the time given: true when it finished and was joined. A thread that
// does not finish is inside a driver call that has not come back (the keyboard unplugged at the
// wrong moment). The call is cancelled, and if the thread still does not finish it is left to
// itself with the state it shares, which nothing else then reads. It closes the device when the
// driver lets it go.
bool Ctrl49PrivateInput::finishWorker (int timeoutMilliseconds)
{
    if (! worker_.joinable())
        return true;

    state_->stopRequested.store (true);
    const auto finishedBy = [this] (std::chrono::steady_clock::time_point deadline)
    {
        while (! state_->finished.load() && std::chrono::steady_clock::now() < deadline)
            std::this_thread::sleep_for (std::chrono::milliseconds (2));
        return state_->finished.load();
    };

    // The loop sees the flag within one 2 ms poll.
    bool finished = finishedBy (std::chrono::steady_clock::now()
                                + std::chrono::milliseconds (timeoutMilliseconds));
    if (! finished)
    {
        if (const DWORD id = state_->threadId.load(); id != 0)
        {
            if (HANDLE thread = OpenThread (THREAD_TERMINATE, FALSE, id))
            {
                CancelSynchronousIo (thread);
                CloseHandle (thread);
            }
        }
        finished = finishedBy (std::chrono::steady_clock::now() + std::chrono::milliseconds (500));
    }

    if (finished)
    {
        worker_.join();
        return true;
    }

    {
        // Whoever was watching the messages may not outlive this object.
        std::lock_guard<std::mutex> lock (state_->observerMutex);
        state_->observer = nullptr;
    }
    worker_.detach();
    return false;
}

void Ctrl49PrivateInput::stop (int timeoutMilliseconds)
{
    if (! finishWorker (timeoutMilliseconds))
        throw std::runtime_error ("timed out closing private cable-2 capture");
}

std::optional<Bytes> Ctrl49PrivateInput::dequeue()
{
    std::lock_guard<std::mutex> lock (state_->queueMutex);
    if (state_->messages.empty())
        return std::nullopt;
    Bytes front = std::move (state_->messages.front());
    state_->messages.pop_front();
    return front;
}

} // namespace conspire::ctrl49

#endif // _WIN32
