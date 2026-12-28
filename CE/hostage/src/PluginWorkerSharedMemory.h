#pragma once

#include "PluginWorkerDataPlane.h"

#include <string>

// Owns a platform shared mapping and the two wake endpoints used by one live plug-in
// worker. No wait is required on Hostage's audio thread: it reads a completed sequence if one is
// available, publishes the next slot, and signals inputReady. The worker may block on inputReady;
// its failure cannot block the host process.
//
// ported: the names, the layout and the wake flags are the same as the old build's, so the
// existing worker opens what this creates. Text is std::string (UTF-8).

namespace conspire::host::plugin_worker
{

struct SharedMemoryNames
{
    std::string mapping;
    std::string inputReady;
    std::string outputReady;
    std::string controlPipe;

    static SharedMemoryNames createUnique();
    bool isValid() const noexcept;
};

enum class WaitResult
{
    signalled,
    timedOut,
    failed
};

class SharedDataPlaneMapping
{
public:
    SharedDataPlaneMapping() = default;
    ~SharedDataPlaneMapping();

    SharedDataPlaneMapping (SharedDataPlaneMapping&&) noexcept;
    SharedDataPlaneMapping& operator= (SharedDataPlaneMapping&&) noexcept;

    SharedDataPlaneMapping (const SharedDataPlaneMapping&) = delete;
    SharedDataPlaneMapping& operator= (const SharedDataPlaneMapping&) = delete;

    /** Creates and initialises a host-owned mapping. Every name must be unique; accidentally
        attaching to a stale mapping is treated as failure rather than recovery. */
    bool createHost (const SharedMemoryNames&, const DataPlaneConfig&, std::uint32_t generation,
                     std::string& error);

    /** Opens an existing host mapping from the worker process and validates its complete header. */
    bool openWorker (const SharedMemoryNames&, std::string& error);

    void close() noexcept;
    bool isOpen() const noexcept { return static_cast<bool> (plane); }
    DataPlaneView dataPlane() const noexcept { return plane; }
    const SharedMemoryNames& names() const noexcept { return resourceNames; }

    bool signalInputReady() const noexcept;
    bool signalOutputReady() const noexcept;
    WaitResult waitForInput (int timeoutMs) const noexcept;
    WaitResult waitForOutput (int timeoutMs) const noexcept;

private:
    void moveFrom (SharedDataPlaneMapping&&) noexcept;

   #if defined (__APPLE__)
    bool mapMac (const SharedMemoryNames&, size_t bytesToCreate, std::string& error);
    bool ownsMacDirectory = false, ownsMacMapping = false;
    int macInput = -1, macOutput = -1;
   #endif
   #if defined (__linux__)
    bool mapLinux (const SharedMemoryNames&, size_t bytesToCreate, std::string& error);
    bool ownsLinuxName = false;
   #endif
    SharedMemoryNames resourceNames;
    void* mappingHandle = nullptr;
    void* inputEventHandle = nullptr;
    void* outputEventHandle = nullptr;
    void* mappedMemory = nullptr;
    size_t mappedBytes = 0;
    DataPlaneView plane;
};

} // namespace conspire::host::plugin_worker
