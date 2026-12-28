#include "cb/ProcessLock.h"

#include <chrono>
#include <filesystem>
#include <thread>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <fcntl.h>
 #include <sys/file.h>
 #include <unistd.h>
#endif

namespace cb
{

struct ProcessLock::Handle
{
   #if defined (_WIN32)
    HANDLE mutex = nullptr;
   #else
    int fd = -1;
   #endif
    bool held = false;
};

ProcessLock::ProcessLock (std::string nameToUse) : name (std::move (nameToUse)), handle (std::make_unique<Handle>()) {}

ProcessLock::~ProcessLock()
{
    exit();
   #if defined (_WIN32)
    if (handle->mutex != nullptr) CloseHandle (handle->mutex);
   #else
    if (handle->fd >= 0) close (handle->fd);
   #endif
}

bool ProcessLock::isHeld() const noexcept { return handle->held; }

bool ProcessLock::enter (int timeoutMs)
{
    if (handle->held)
        return true;

   #if defined (_WIN32)
    if (handle->mutex == nullptr)
    {
        const auto wide = std::filesystem::path (std::u8string (name.begin(), name.end())).wstring();
        handle->mutex = CreateMutexW (nullptr, FALSE, (L"Local\\" + wide).c_str());
        if (handle->mutex == nullptr)
            return false;
    }
    const auto result = WaitForSingleObject (handle->mutex, timeoutMs < 0 ? INFINITE : static_cast<DWORD> (timeoutMs));
    handle->held = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;   // abandoned: its holder died
    return handle->held;
   #else
    if (handle->fd < 0)
    {
        std::error_code error;
        const auto file = std::filesystem::temp_directory_path (error) / (name + ".lock");
        handle->fd = open (file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0666);
        if (handle->fd < 0)
            return false;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds (timeoutMs < 0 ? 0 : timeoutMs);
    for (;;)
    {
        if (flock (handle->fd, LOCK_EX | LOCK_NB) == 0)
            return handle->held = true;
        if (timeoutMs >= 0 && std::chrono::steady_clock::now() >= deadline)
            return false;
        std::this_thread::sleep_for (std::chrono::milliseconds (5));
    }
   #endif
}

void ProcessLock::exit()
{
    if (! handle->held)
        return;
   #if defined (_WIN32)
    ReleaseMutex (handle->mutex);
   #else
    flock (handle->fd, LOCK_UN);
   #endif
    handle->held = false;
}

} // namespace cb
