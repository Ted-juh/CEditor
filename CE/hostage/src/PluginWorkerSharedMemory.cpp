#include "PluginWorkerSharedMemory.h"
#include <utility>
#include <cmath>
#include "PluginWorkerMacTransport.h"

#include <cb/Files.h>
#include <cb/Uuid.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif defined (__linux__)
 #include <fcntl.h>
 #include <linux/futex.h>
 #include <sys/mman.h>
 #include <sys/stat.h>
 #include <sys/syscall.h>
 #include <unistd.h>
#endif

namespace conspire::host::plugin_worker
{

#if defined (_WIN32)
namespace
{
/** A name as Windows' wide-character calls take it. */
std::wstring wideName (const std::string& utf8) { return cb::pathFromUtf8 (utf8).wstring(); }
}
#endif

SharedMemoryNames SharedMemoryNames::createUnique()
{
   #if defined (__APPLE__)
    // Darwin POSIX shared-memory names have a small limit. Keep the UUID's 96-bit
    // prefix and use a separate, owner-only directory for FIFO/control endpoints.
    const auto id = cb::uuidHex().substr (0, 24);
    const auto directory = std::filesystem::temp_directory_path() / ("hostage-" + id);
    return { "hs-" + id, cb::utf8FromPath (directory / "input"),
             cb::utf8FromPath (directory / "output"),
             cb::utf8FromPath (directory / "control") };
   #else
    const auto id = cb::uuidHex();
   #if defined (__linux__)
    const auto stem = "HostagePlugin-" + id;
   #else
    const auto stem = "Local\\HostagePlugin-" + id;
   #endif
   #if defined (__linux__)
    const auto* runtimeVariable = std::getenv ("XDG_RUNTIME_DIR");
    std::string runtimeDir = runtimeVariable != nullptr ? runtimeVariable : "";
    if (runtimeDir.empty()) runtimeDir = "/run/user/" + std::to_string (static_cast<int> (getuid()));
    struct stat status {};
    if (runtimeDir.front() != '/' || stat (runtimeDir.c_str(), &status) != 0
        || ! S_ISDIR (status.st_mode) || status.st_uid != getuid() || (status.st_mode & 0077) != 0)
        return {};
    while (runtimeDir.size() > 1 && runtimeDir.back() == '/') runtimeDir.pop_back();
    const auto pipe = runtimeDir + "/" + stem + "-control";
   #else
    const auto pipe = stem + "-control";
   #endif
    return { stem + "-data", stem + "-input", stem + "-output", pipe };
   #endif
}

bool SharedMemoryNames::isValid() const noexcept
{
    return ! mapping.empty() && ! inputReady.empty() && ! outputReady.empty()
        && ! controlPipe.empty()
        && mapping != inputReady && mapping != outputReady && inputReady != outputReady
        && controlPipe != mapping && controlPipe != inputReady && controlPipe != outputReady;
}

SharedDataPlaneMapping::~SharedDataPlaneMapping()
{
    close();
}

SharedDataPlaneMapping::SharedDataPlaneMapping (SharedDataPlaneMapping&& other) noexcept
{
    moveFrom (std::move (other));
}

SharedDataPlaneMapping& SharedDataPlaneMapping::operator= (SharedDataPlaneMapping&& other) noexcept
{
    if (this != &other)
    {
        close();
        moveFrom (std::move (other));
    }
    return *this;
}

void SharedDataPlaneMapping::moveFrom (SharedDataPlaneMapping&& other) noexcept
{
    resourceNames = std::move (other.resourceNames);
    mappingHandle = std::exchange (other.mappingHandle, nullptr);
    inputEventHandle = std::exchange (other.inputEventHandle, nullptr);
    outputEventHandle = std::exchange (other.outputEventHandle, nullptr);
    mappedMemory = std::exchange (other.mappedMemory, nullptr);
    mappedBytes = std::exchange (other.mappedBytes, 0);
   #if defined (__linux__)
    ownsLinuxName = std::exchange (other.ownsLinuxName, false);
   #endif
   #if defined (__APPLE__)
    ownsMacDirectory = std::exchange (other.ownsMacDirectory, false);
    ownsMacMapping = std::exchange (other.ownsMacMapping, false);
    macInput = std::exchange (other.macInput, -1);
    macOutput = std::exchange (other.macOutput, -1);
   #endif
    plane = other.plane;
    other.plane = {};
}

#if defined (_WIN32)
namespace
{
std::string windowsError (const char* action)
{
    return std::string (action) + " (Windows error "
         + std::to_string (static_cast<int> (GetLastError())) + ")";
}

HANDLE handleOf (void* value) noexcept { return static_cast<HANDLE> (value); }

size_t mappedRegionBytes (void* memory) noexcept
{
    MEMORY_BASIC_INFORMATION info {};
    return VirtualQuery (memory, &info, sizeof (info)) == sizeof (info) ? info.RegionSize : 0;
}

WaitResult waitFor (void* handle, int timeoutMs) noexcept
{
    if (handle == nullptr)
        return WaitResult::failed;
    const auto timeout = timeoutMs < 0 ? INFINITE : static_cast<DWORD> (timeoutMs);
    switch (WaitForSingleObject (handleOf (handle), timeout))
    {
        case WAIT_OBJECT_0: return WaitResult::signalled;
        case WAIT_TIMEOUT:  return WaitResult::timedOut;
        default:            return WaitResult::failed;
    }
}
} // namespace
#endif

#if defined (__linux__)
namespace
{
// Keep both binary wake flags ahead of the aligned, platform-independent audio layout.
constexpr size_t linuxEventBytes = 64;

bool signalLinux (void* flag) noexcept
{
    if (! flag) return false;
    auto* word = static_cast<unsigned*> (flag);
    if (__atomic_exchange_n (word, 1u, __ATOMIC_RELEASE) == 0)
        return ::syscall (SYS_futex, word, FUTEX_WAKE, 1, nullptr, nullptr, 0) >= 0;
    return true;
}

WaitResult waitLinux (void* flag, int timeoutMs) noexcept
{
    if (! flag) return WaitResult::failed;
    auto* word = static_cast<unsigned*> (flag);
    timespec deadline {};
    if (timeoutMs >= 0)
    {
        clock_gettime (CLOCK_MONOTONIC, &deadline);
        deadline.tv_nsec += (timeoutMs % 1000) * 1000000L;
        deadline.tv_sec += timeoutMs / 1000 + deadline.tv_nsec / 1000000000L;
        deadline.tv_nsec %= 1000000000L;
    }
    while (! __atomic_exchange_n (word, 0u, __ATOMIC_ACQUIRE))
    {
        if (::syscall (SYS_futex, word, FUTEX_WAIT_BITSET, 0, timeoutMs < 0 ? nullptr : &deadline,
                       nullptr, FUTEX_BITSET_MATCH_ANY) == 0 || errno == EAGAIN || errno == EINTR)
            continue;
        return errno == ETIMEDOUT ? WaitResult::timedOut : WaitResult::failed;
    }
    return WaitResult::signalled;
}
}

bool SharedDataPlaneMapping::mapLinux (const SharedMemoryNames& names, size_t bytesToCreate,
                                       std::string& error)
{
    resourceNames = names;
    const auto path = "/" + names.mapping;
    const int flags = bytesToCreate ? O_CREAT | O_EXCL : 0;
    int fd = shm_open (path.c_str(), O_RDWR | O_CLOEXEC | flags, 0600);
    if (fd >= 0)
    {
        ownsLinuxName = bytesToCreate != 0;
        struct stat info {};
        if ((! bytesToCreate || ftruncate (fd, static_cast<off_t> (bytesToCreate + linuxEventBytes)) == 0)
            && fstat (fd, &info) == 0 && info.st_size >= static_cast<off_t> (linuxEventBytes + sizeof (DataPlaneHeader)))
        {
            mappedBytes = static_cast<size_t> (info.st_size);
            auto* base = mmap (nullptr, mappedBytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            if (base != MAP_FAILED)
            {
                mappedMemory = base;
                inputEventHandle = base;
                outputEventHandle = static_cast<unsigned*> (base) + 1;
                if (! bytesToCreate) shm_unlink (path.c_str());
            }
        }
        ::close (fd);
    }
    if (mappedMemory != nullptr) return true;
    error = "Could not map Linux plug-in shared memory: " + std::string (std::strerror (errno));
    close();
    return false;
}
#endif

#if defined (__APPLE__)
bool SharedDataPlaneMapping::mapMac (const SharedMemoryNames& names, size_t bytesToCreate,
                                     std::string& error)
{
    resourceNames = names;
    const auto parentOf = [] (const std::string& path) { return cb::pathFromUtf8 (path).parent_path(); };
    const auto directory = parentOf (names.inputReady);
    // All paths must remain in the same private directory, including the control pipe's two
    // FIFOs. Never remove a path supplied outside that directory.
    if (names.mapping.size() > 27 || names.mapping.rfind ("hs-", 0) != 0
        || names.mapping.find_first_of ("/\\") != std::string::npos
        || directory != parentOf (names.outputReady)
        || directory != parentOf (names.controlPipe))
    {
        error = "Invalid macOS worker endpoint names";
        return false;
    }
    const auto fail = [&] (const char* action)
    {
        error = std::string (action) + ": " + std::string (std::strerror (errno));
        close();
        return false;
    };
    const auto dir = cb::utf8FromPath (directory);
    if (bytesToCreate)
    {
        if (::mkdir (dir.c_str(), 0700) != 0) return fail ("Create worker directory");
        ownsMacDirectory = true;
    }
    struct stat info {};
    if (::lstat (dir.c_str(), &info) != 0 || ! S_ISDIR (info.st_mode)
        || info.st_uid != ::getuid() || (info.st_mode & 0077) != 0)
        return fail ("Validate worker directory");

    const auto path = "/" + names.mapping;
    const int fd = ::shm_open (path.c_str(), O_RDWR | (bytesToCreate ? O_CREAT | O_EXCL : 0), 0600);
    if (fd < 0) return fail ("Open worker shared memory");
    ownsMacMapping = bytesToCreate != 0;
    ::fcntl (fd, F_SETFD, FD_CLOEXEC);
    const auto valid = (! bytesToCreate || ::ftruncate (fd, static_cast<off_t> (bytesToCreate)) == 0)
        && ::fstat (fd, &info) == 0 && info.st_uid == ::getuid()
        && info.st_size >= static_cast<off_t> (sizeof (DataPlaneHeader));
    if (valid)
    {
        mappedBytes = static_cast<size_t> (info.st_size);
        auto* memory = ::mmap (nullptr, mappedBytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (memory != MAP_FAILED) mappedMemory = memory;
    }
    const auto savedErrno = errno;
    ::close (fd);
    errno = savedErrno;
    if (! mappedMemory) return fail ("Map worker shared memory");
    const auto openWake = [&] (const std::string& name)
    {
        if (bytesToCreate && ::mkfifo (name.c_str(), 0600) != 0) return -1;
        const auto wake = ::open (name.c_str(), O_RDWR | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
        struct stat fifo {};
        if (wake >= 0 && (::fstat (wake, &fifo) != 0 || ! S_ISFIFO (fifo.st_mode)
                         || fifo.st_uid != ::getuid()))
        {
            ::close (wake);
            return -1;
        }
        return wake;
    };
    macInput = openWake (names.inputReady);
    macOutput = openWake (names.outputReady);
    if (macInput < 0 || macOutput < 0) return fail ("Open worker wake FIFO");
    return true;
}
#endif

bool SharedDataPlaneMapping::createHost (const SharedMemoryNames& namesToUse,
                                         const DataPlaneConfig& config,
                                         std::uint32_t generation,
                                         std::string& error)
{
    close();
    error.clear();
    const auto bytes = requiredDataPlaneBytes (config);
    if (! namesToUse.isValid() || generation == 0 || bytes == 0)
    {
        error = "invalid live-worker mapping configuration";
        return false;
    }

#if defined (_WIN32)
    resourceNames = namesToUse;
    mappingHandle = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                        static_cast<DWORD> (bytes >> 32),
                                        static_cast<DWORD> (bytes & 0xffffffffu),
                                        wideName (resourceNames.mapping).c_str());
    if (mappingHandle == nullptr)
    {
        error = windowsError ("could not create plug-in shared memory");
        close();
        return false;
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        error = "refused a stale plug-in shared-memory name";
        close();
        return false;
    }

    mappedMemory = MapViewOfFile (handleOf (mappingHandle), FILE_MAP_ALL_ACCESS, 0, 0, bytes);
    if (mappedMemory == nullptr)
    {
        error = windowsError ("could not map plug-in shared memory");
        close();
        return false;
    }
    mappedBytes = bytes;

    inputEventHandle = CreateEventW (nullptr, FALSE, FALSE,
                                     wideName (resourceNames.inputReady).c_str());
    if (inputEventHandle == nullptr || GetLastError() == ERROR_ALREADY_EXISTS)
    {
        error = inputEventHandle == nullptr ? windowsError ("could not create input event")
                                            : "refused a stale plug-in input-event name";
        close();
        return false;
    }
    outputEventHandle = CreateEventW (nullptr, FALSE, FALSE,
                                      wideName (resourceNames.outputReady).c_str());
    if (outputEventHandle == nullptr || GetLastError() == ERROR_ALREADY_EXISTS)
    {
        error = outputEventHandle == nullptr ? windowsError ("could not create output event")
                                             : "refused a stale plug-in output-event name";
        close();
        return false;
    }

    plane = DataPlaneView::initialise (mappedMemory, mappedBytes, config, generation);
    if (! plane)
    {
        error = "could not initialise plug-in shared-memory layout";
        close();
        return false;
    }
    return true;
#elif defined (__APPLE__)
    if (! mapMac (namesToUse, bytes, error)) return false;
    plane = DataPlaneView::initialise (mappedMemory, mappedBytes, config, generation);
    if (plane) return true;
    error = "Invalid macOS worker data layout";
    close();
    return false;
#elif defined (__linux__)
    if (! mapLinux (namesToUse, bytes, error)) return false;
    plane = DataPlaneView::initialise (static_cast<char*> (mappedMemory) + linuxEventBytes, bytes, config, generation);
    if (plane) return true;
    error = "Invalid Linux worker data layout";
    close();
    return false;
#else
    (void) namesToUse; (void) config; (void) generation; (void) bytes;
    error = "live plug-in worker mappings are unavailable on this platform";
    return false;
#endif
}

bool SharedDataPlaneMapping::openWorker (const SharedMemoryNames& namesToUse, std::string& error)
{
    close();
    error.clear();
    if (! namesToUse.isValid())
    {
        error = "invalid live-worker mapping names";
        return false;
    }

#if defined (_WIN32)
    resourceNames = namesToUse;
    mappingHandle = OpenFileMappingW (FILE_MAP_ALL_ACCESS, FALSE,
                                      wideName (resourceNames.mapping).c_str());
    if (mappingHandle == nullptr)
    {
        error = windowsError ("could not open plug-in shared memory");
        close();
        return false;
    }
    mappedMemory = MapViewOfFile (handleOf (mappingHandle), FILE_MAP_ALL_ACCESS, 0, 0, 0);
    if (mappedMemory == nullptr)
    {
        error = windowsError ("could not map worker shared memory");
        close();
        return false;
    }
    mappedBytes = mappedRegionBytes (mappedMemory);
    if (mappedBytes < sizeof (DataPlaneHeader))
    {
        error = "plug-in shared-memory region is too short";
        close();
        return false;
    }

    inputEventHandle = OpenEventW (SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE,
                                   wideName (resourceNames.inputReady).c_str());
    outputEventHandle = OpenEventW (SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE,
                                    wideName (resourceNames.outputReady).c_str());
    if (inputEventHandle == nullptr || outputEventHandle == nullptr)
    {
        error = windowsError ("could not open plug-in wake events");
        close();
        return false;
    }

    plane = DataPlaneView::attach (mappedMemory, mappedBytes);
    if (! plane)
    {
        error = "plug-in worker refused the shared-memory layout";
        close();
        return false;
    }
    return true;
#elif defined (__APPLE__)
    if (! mapMac (namesToUse, 0, error)) return false;
    plane = DataPlaneView::attach (mappedMemory, mappedBytes);
    if (plane)
    {
        // Both processes have mapped it: a crash no longer leaves a named object.
        ::shm_unlink (("/" + resourceNames.mapping).c_str());
        return true;
    }
    error = "Invalid macOS worker data layout";
    close();
    return false;
#elif defined (__linux__)
    if (! mapLinux (namesToUse, 0, error)) return false;
    plane = DataPlaneView::attach (static_cast<char*> (mappedMemory) + linuxEventBytes, mappedBytes - linuxEventBytes);
    if (plane) return true;
    error = "Invalid Linux worker data layout";
    close();
    return false;
#else
    (void) namesToUse;
    error = "live plug-in worker mappings are unavailable on this platform";
    return false;
#endif
}

void SharedDataPlaneMapping::close() noexcept
{
#if defined (_WIN32)
    if (mappedMemory != nullptr)
        UnmapViewOfFile (mappedMemory);
    if (outputEventHandle != nullptr)
        CloseHandle (handleOf (outputEventHandle));
    if (inputEventHandle != nullptr)
        CloseHandle (handleOf (inputEventHandle));
    if (mappingHandle != nullptr)
        CloseHandle (handleOf (mappingHandle));
#elif defined (__APPLE__)
    if (mappedMemory) ::munmap (mappedMemory, mappedBytes);
    if (macInput >= 0) ::close (macInput);
    if (macOutput >= 0) ::close (macOutput);
    macInput = macOutput = -1;
    if (ownsMacMapping) ::shm_unlink (("/" + resourceNames.mapping).c_str());
    if (ownsMacDirectory)
    {
        ::unlink (resourceNames.inputReady.c_str());
        ::unlink (resourceNames.outputReady.c_str());
        // Normally the control channel has already removed its two FIFOs.
        ::unlink ((resourceNames.controlPipe + "_in").c_str());
        ::unlink ((resourceNames.controlPipe + "_out").c_str());
        ::rmdir (cb::utf8FromPath (cb::pathFromUtf8 (resourceNames.inputReady).parent_path()).c_str());
    }
    ownsMacMapping = ownsMacDirectory = false;
#elif defined (__linux__)
    if (mappedMemory) munmap (mappedMemory, mappedBytes);
    if (ownsLinuxName) shm_unlink (("/" + resourceNames.mapping).c_str());
    ownsLinuxName = false;
#endif
    mappingHandle = nullptr;
    inputEventHandle = nullptr;
    outputEventHandle = nullptr;
    mappedMemory = nullptr;
    mappedBytes = 0;
    plane = {};
    resourceNames = {};
}

bool SharedDataPlaneMapping::signalInputReady() const noexcept
{
#if defined (_WIN32)
    return inputEventHandle != nullptr && SetEvent (handleOf (inputEventHandle)) != FALSE;
#elif defined (__APPLE__)
    return macTransport::signal (macInput);
#elif defined (__linux__)
    return signalLinux (inputEventHandle);
#else
    return false;
#endif
}

bool SharedDataPlaneMapping::signalOutputReady() const noexcept
{
#if defined (_WIN32)
    return outputEventHandle != nullptr && SetEvent (handleOf (outputEventHandle)) != FALSE;
#elif defined (__APPLE__)
    return macTransport::signal (macOutput);
#elif defined (__linux__)
    return signalLinux (outputEventHandle);
#else
    return false;
#endif
}

WaitResult SharedDataPlaneMapping::waitForInput (int timeoutMs) const noexcept
{
#if defined (_WIN32)
    return waitFor (inputEventHandle, timeoutMs);
#elif defined (__APPLE__)
    return macTransport::wait (macInput, timeoutMs);
#elif defined (__linux__)
    return waitLinux (inputEventHandle, timeoutMs);
#else
    (void) timeoutMs;
    return WaitResult::failed;
#endif
}

WaitResult SharedDataPlaneMapping::waitForOutput (int timeoutMs) const noexcept
{
#if defined (_WIN32)
    return waitFor (outputEventHandle, timeoutMs);
#elif defined (__APPLE__)
    return macTransport::wait (macOutput, timeoutMs);
#elif defined (__linux__)
    return waitLinux (outputEventHandle, timeoutMs);
#else
    (void) timeoutMs;
    return WaitResult::failed;
#endif
}

} // namespace conspire::host::plugin_worker
