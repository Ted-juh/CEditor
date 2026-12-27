#include "PluginWorkerSharedMemory.h"
#include <utility>
#include <cmath>
#include "PluginWorkerMacTransport.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#elif JUCE_LINUX
 #include <fcntl.h>
 #include <linux/futex.h>
 #include <sys/mman.h>
 #include <sys/stat.h>
 #include <sys/syscall.h>
 #include <unistd.h>
#endif

namespace conspire::host::plugin_worker
{

SharedMemoryNames SharedMemoryNames::createUnique()
{
   #if JUCE_MAC
    // Darwin POSIX shared-memory names have a small limit. Keep the UUID's 96-bit
    // prefix and use a separate, owner-only directory for FIFO/control endpoints.
    const auto id = juce::Uuid().toString().removeCharacters ("-").substring (0, 24);
    const auto directory = juce::File::getSpecialLocation (juce::File::tempDirectory)
        .getChildFile ("hostage-" + id);
    return { "hs-" + id, directory.getChildFile ("input").getFullPathName(),
             directory.getChildFile ("output").getFullPathName(),
             directory.getChildFile ("control").getFullPathName() };
   #else
    const auto id = juce::Uuid().toString().removeCharacters ("-");
   #if JUCE_LINUX
    const auto stem = "HostagePlugin-" + id;
   #else
    const auto stem = "Local\\HostagePlugin-" + id;
   #endif
   #if JUCE_LINUX
    auto runtimeDir = juce::SystemStats::getEnvironmentVariable ("XDG_RUNTIME_DIR", {});
    if (runtimeDir.isEmpty()) runtimeDir = "/run/user/" + juce::String (static_cast<int> (getuid()));
    struct stat status {};
    if (! juce::File::isAbsolutePath (runtimeDir) || stat (runtimeDir.toRawUTF8(), &status) != 0
        || ! S_ISDIR (status.st_mode) || status.st_uid != getuid() || (status.st_mode & 0077) != 0)
        return {};
    const auto pipe = juce::File (runtimeDir).getChildFile (stem + "-control").getFullPathName();
   #else
    const auto pipe = stem + "-control";
   #endif
    return { stem + "-data", stem + "-input", stem + "-output", pipe };
   #endif
}

bool SharedMemoryNames::isValid() const noexcept
{
    return mapping.isNotEmpty() && inputReady.isNotEmpty() && outputReady.isNotEmpty()
        && controlPipe.isNotEmpty()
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
   #if JUCE_LINUX
    ownsLinuxName = std::exchange (other.ownsLinuxName, false);
   #endif
   #if JUCE_MAC
    ownsMacDirectory = std::exchange (other.ownsMacDirectory, false);
    ownsMacMapping = std::exchange (other.ownsMacMapping, false);
    macInput = std::exchange (other.macInput, -1);
    macOutput = std::exchange (other.macOutput, -1);
   #endif
    plane = other.plane;
    other.plane = {};
}

#if JUCE_WINDOWS
namespace
{
juce::String windowsError (const char* action)
{
    return juce::String (action) + " (Windows error "
         + juce::String (static_cast<int> (GetLastError())) + ")";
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

#if JUCE_LINUX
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
                                       juce::String& error)
{
    resourceNames = names;
    const auto path = "/" + names.mapping;
    const int flags = bytesToCreate ? O_CREAT | O_EXCL : 0;
    int fd = shm_open (path.toRawUTF8(), O_RDWR | O_CLOEXEC | flags, 0600);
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
                if (! bytesToCreate) shm_unlink (path.toRawUTF8());
            }
        }
        ::close (fd);
    }
    if (mappedMemory != nullptr) return true;
    error = "Could not map Linux plug-in shared memory: " + juce::String (strerror (errno));
    close();
    return false;
}
#endif

#if JUCE_MAC
bool SharedDataPlaneMapping::mapMac (const SharedMemoryNames& names, size_t bytesToCreate,
                                     juce::String& error)
{
    resourceNames = names;
    const auto directory = juce::File (names.inputReady).getParentDirectory();
    // All paths must remain in the same private directory, including JUCE's two
    // control FIFOs. Never remove a path supplied outside that directory.
    if (names.mapping.length() > 27 || ! names.mapping.startsWith ("hs-")
        || names.mapping.containsAnyOf ("/\\")
        || directory != juce::File (names.outputReady).getParentDirectory()
        || directory != juce::File (names.controlPipe).getParentDirectory())
    {
        error = "Invalid macOS worker endpoint names";
        return false;
    }
    const auto fail = [&] (const char* action)
    {
        error = juce::String (action) + ": " + juce::String (strerror (errno));
        close();
        return false;
    };
    const auto dir = directory.getFullPathName();
    if (bytesToCreate)
    {
        if (::mkdir (dir.toRawUTF8(), 0700) != 0) return fail ("Create worker directory");
        ownsMacDirectory = true;
    }
    struct stat info {};
    if (::lstat (dir.toRawUTF8(), &info) != 0 || ! S_ISDIR (info.st_mode)
        || info.st_uid != ::getuid() || (info.st_mode & 0077) != 0)
        return fail ("Validate worker directory");

    const auto path = "/" + names.mapping;
    const int fd = ::shm_open (path.toRawUTF8(), O_RDWR | (bytesToCreate ? O_CREAT | O_EXCL : 0), 0600);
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
    const auto openWake = [&] (const juce::String& name)
    {
        if (bytesToCreate && ::mkfifo (name.toRawUTF8(), 0600) != 0) return -1;
        const auto wake = ::open (name.toRawUTF8(), O_RDWR | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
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
                                         juce::uint32 generation,
                                         juce::String& error)
{
    close();
    error.clear();
    const auto bytes = requiredDataPlaneBytes (config);
    if (! namesToUse.isValid() || generation == 0 || bytes == 0)
    {
        error = "invalid live-worker mapping configuration";
        return false;
    }

#if JUCE_WINDOWS
    resourceNames = namesToUse;
    mappingHandle = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                        static_cast<DWORD> (bytes >> 32),
                                        static_cast<DWORD> (bytes & 0xffffffffu),
                                        resourceNames.mapping.toWideCharPointer());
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
                                     resourceNames.inputReady.toWideCharPointer());
    if (inputEventHandle == nullptr || GetLastError() == ERROR_ALREADY_EXISTS)
    {
        error = inputEventHandle == nullptr ? windowsError ("could not create input event")
                                            : "refused a stale plug-in input-event name";
        close();
        return false;
    }
    outputEventHandle = CreateEventW (nullptr, FALSE, FALSE,
                                      resourceNames.outputReady.toWideCharPointer());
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
#elif JUCE_MAC
    if (! mapMac (namesToUse, bytes, error)) return false;
    plane = DataPlaneView::initialise (mappedMemory, mappedBytes, config, generation);
    if (plane) return true;
    error = "Invalid macOS worker data layout";
    close();
    return false;
#elif JUCE_LINUX
    if (! mapLinux (namesToUse, bytes, error)) return false;
    plane = DataPlaneView::initialise (static_cast<char*> (mappedMemory) + linuxEventBytes, bytes, config, generation);
    if (plane) return true;
    error = "Invalid Linux worker data layout";
    close();
    return false;
#else
    juce::ignoreUnused (namesToUse, config, generation, bytes);
    error = "live plug-in worker mappings are unavailable on this platform";
    return false;
#endif
}

bool SharedDataPlaneMapping::openWorker (const SharedMemoryNames& namesToUse, juce::String& error)
{
    close();
    error.clear();
    if (! namesToUse.isValid())
    {
        error = "invalid live-worker mapping names";
        return false;
    }

#if JUCE_WINDOWS
    resourceNames = namesToUse;
    mappingHandle = OpenFileMappingW (FILE_MAP_ALL_ACCESS, FALSE,
                                      resourceNames.mapping.toWideCharPointer());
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
                                   resourceNames.inputReady.toWideCharPointer());
    outputEventHandle = OpenEventW (SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE,
                                    resourceNames.outputReady.toWideCharPointer());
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
#elif JUCE_MAC
    if (! mapMac (namesToUse, 0, error)) return false;
    plane = DataPlaneView::attach (mappedMemory, mappedBytes);
    if (plane)
    {
        // Both processes have mapped it: a crash no longer leaves a named object.
        ::shm_unlink (("/" + resourceNames.mapping).toRawUTF8());
        return true;
    }
    error = "Invalid macOS worker data layout";
    close();
    return false;
#elif JUCE_LINUX
    if (! mapLinux (namesToUse, 0, error)) return false;
    plane = DataPlaneView::attach (static_cast<char*> (mappedMemory) + linuxEventBytes, mappedBytes - linuxEventBytes);
    if (plane) return true;
    error = "Invalid Linux worker data layout";
    close();
    return false;
#else
    juce::ignoreUnused (namesToUse);
    error = "live plug-in worker mappings are unavailable on this platform";
    return false;
#endif
}

void SharedDataPlaneMapping::close() noexcept
{
#if JUCE_WINDOWS
    if (mappedMemory != nullptr)
        UnmapViewOfFile (mappedMemory);
    if (outputEventHandle != nullptr)
        CloseHandle (handleOf (outputEventHandle));
    if (inputEventHandle != nullptr)
        CloseHandle (handleOf (inputEventHandle));
    if (mappingHandle != nullptr)
        CloseHandle (handleOf (mappingHandle));
#elif JUCE_MAC
    if (mappedMemory) ::munmap (mappedMemory, mappedBytes);
    if (macInput >= 0) ::close (macInput);
    if (macOutput >= 0) ::close (macOutput);
    macInput = macOutput = -1;
    if (ownsMacMapping) ::shm_unlink (("/" + resourceNames.mapping).toRawUTF8());
    if (ownsMacDirectory)
    {
        ::unlink (resourceNames.inputReady.toRawUTF8());
        ::unlink (resourceNames.outputReady.toRawUTF8());
        // Normally the control channel has already removed its two FIFOs.
        ::unlink ((resourceNames.controlPipe + "_in").toRawUTF8());
        ::unlink ((resourceNames.controlPipe + "_out").toRawUTF8());
        ::rmdir (juce::File (resourceNames.inputReady).getParentDirectory().getFullPathName().toRawUTF8());
    }
    ownsMacMapping = ownsMacDirectory = false;
#elif JUCE_LINUX
    if (mappedMemory) munmap (mappedMemory, mappedBytes);
    if (ownsLinuxName) shm_unlink (("/" + resourceNames.mapping).toRawUTF8());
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
#if JUCE_WINDOWS
    return inputEventHandle != nullptr && SetEvent (handleOf (inputEventHandle)) != FALSE;
#elif JUCE_MAC
    return macTransport::signal (macInput);
#elif JUCE_LINUX
    return signalLinux (inputEventHandle);
#else
    return false;
#endif
}

bool SharedDataPlaneMapping::signalOutputReady() const noexcept
{
#if JUCE_WINDOWS
    return outputEventHandle != nullptr && SetEvent (handleOf (outputEventHandle)) != FALSE;
#elif JUCE_MAC
    return macTransport::signal (macOutput);
#elif JUCE_LINUX
    return signalLinux (outputEventHandle);
#else
    return false;
#endif
}

WaitResult SharedDataPlaneMapping::waitForInput (int timeoutMs) const noexcept
{
#if JUCE_WINDOWS
    return waitFor (inputEventHandle, timeoutMs);
#elif JUCE_MAC
    return macTransport::wait (macInput, timeoutMs);
#elif JUCE_LINUX
    return waitLinux (inputEventHandle, timeoutMs);
#else
    juce::ignoreUnused (timeoutMs);
    return WaitResult::failed;
#endif
}

WaitResult SharedDataPlaneMapping::waitForOutput (int timeoutMs) const noexcept
{
#if JUCE_WINDOWS
    return waitFor (outputEventHandle, timeoutMs);
#elif JUCE_MAC
    return macTransport::wait (macOutput, timeoutMs);
#elif JUCE_LINUX
    return waitLinux (outputEventHandle, timeoutMs);
#else
    juce::ignoreUnused (timeoutMs);
    return WaitResult::failed;
#endif
}

} // namespace conspire::host::plugin_worker
