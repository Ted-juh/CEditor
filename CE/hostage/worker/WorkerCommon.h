#pragma once

// WorkerCommon.h — the small pieces both worker programs share: UTF-16 text from the plug-in
// formats, a class id as hex, a shared library opened and closed, denormals off, a thread's
// priority. Ours, written for the two programs (Modus Operandi plan, step 14).

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <dlfcn.h>
 #include <pthread.h>
 #include <sched.h>
#endif

#if defined (__SSE__) || defined (_M_X64) || defined (_M_IX86)
 #include <xmmintrin.h>
 #define HOSTAGE_WORKER_SSE 1
#endif

namespace conspire::host::worker
{

namespace fs = std::filesystem;

/** UTF-16 (a plug-in format's 16-bit text) as UTF-8, up to the first zero or `maxUnits`. */
inline std::string utf8FromUtf16 (const char16_t* text, std::size_t maxUnits = 4096)
{
    std::string out;
    if (text == nullptr) return out;
    for (std::size_t i = 0; i < maxUnits && text[i] != 0; ++i)
    {
        std::uint32_t c = text[i];
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < maxUnits && text[i + 1] >= 0xdc00 && text[i + 1] < 0xe000)
        {
            c = 0x10000 + ((c - 0xd800) << 10) + (static_cast<std::uint32_t> (text[i + 1]) - 0xdc00);
            ++i;
        }
        else if (c >= 0xd800 && c < 0xe000)
            c = 0xfffd;
        if (c < 0x80) out += static_cast<char> (c);
        else if (c < 0x800) { out += static_cast<char> (0xc0 | (c >> 6)); out += static_cast<char> (0x80 | (c & 0x3f)); }
        else if (c < 0x10000) { out += static_cast<char> (0xe0 | (c >> 12)); out += static_cast<char> (0x80 | ((c >> 6) & 0x3f)); out += static_cast<char> (0x80 | (c & 0x3f)); }
        else { out += static_cast<char> (0xf0 | (c >> 18)); out += static_cast<char> (0x80 | ((c >> 12) & 0x3f)); out += static_cast<char> (0x80 | ((c >> 6) & 0x3f)); out += static_cast<char> (0x80 | (c & 0x3f)); }
    }
    return out;
}

/** UTF-8 as zero-terminated UTF-16 in `out` (`units` of room, the zero included). */
inline void utf16FromUtf8 (std::string_view text, char16_t* out, std::size_t units)
{
    if (units == 0) return;
    std::size_t w = 0;
    for (std::size_t i = 0; i < text.size() && w + 1 < units;)
    {
        const auto b = static_cast<unsigned char> (text[i]);
        std::uint32_t c = 0xfffd;
        int extra = 0;
        if (b < 0x80) c = b;
        else if ((b & 0xe0) == 0xc0) { c = b & 0x1f; extra = 1; }
        else if ((b & 0xf0) == 0xe0) { c = b & 0x0f; extra = 2; }
        else if ((b & 0xf8) == 0xf0) { c = b & 0x07; extra = 3; }
        ++i;
        for (int k = 0; k < extra && i < text.size(); ++k, ++i)
            c = (c << 6) | (static_cast<unsigned char> (text[i]) & 0x3f);
        if (c >= 0x10000)
        {
            if (w + 2 >= units) break;
            c -= 0x10000;
            out[w++] = static_cast<char16_t> (0xd800 + (c >> 10));
            out[w++] = static_cast<char16_t> (0xdc00 + (c & 0x3ff));
        }
        else
            out[w++] = static_cast<char16_t> (c);
    }
    out[w] = 0;
}

inline std::string hexOf (std::uint64_t value, int digits)
{
    static const char* const digitsText = "0123456789abcdef";
    std::string out (static_cast<std::size_t> (digits), '0');
    for (int i = digits - 1; i >= 0; --i, value >>= 4)
        out[static_cast<std::size_t> (i)] = digitsText[value & 15];
    return out;
}

/** Text that is a path, as a path (UTF-8 on every platform). */
inline fs::path pathOfUtf8 (const std::string& text)
{
   #if defined (_WIN32)
    return fs::path (std::u8string (reinterpret_cast<const char8_t*> (text.data()), text.size()));
   #else
    return fs::path (text);
   #endif
}

inline std::string utf8OfPath (const fs::path& path)
{
   #if defined (_WIN32)
    const auto u8 = path.u8string();
    return std::string (reinterpret_cast<const char*> (u8.data()), u8.size());
   #else
    return path.string();
   #endif
}

/** A shared library, opened from a path and closed when this goes. */
class SharedLibrary
{
public:
    SharedLibrary() = default;
    ~SharedLibrary() { close(); }
    SharedLibrary (const SharedLibrary&) = delete;
    SharedLibrary& operator= (const SharedLibrary&) = delete;

    bool open (const fs::path& file, std::string& error)
    {
        close();
       #if defined (_WIN32)
        handle = (void*) LoadLibraryW (file.wstring().c_str());
        if (handle == nullptr)
            error = "could not load " + utf8OfPath (file) + " (error " + std::to_string (GetLastError()) + ")";
       #else
        handle = dlopen (file.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (handle == nullptr)
        {
            const char* reason = dlerror();
            error = "could not load " + utf8OfPath (file) + (reason != nullptr ? std::string (": ") + reason : std::string());
        }
       #endif
        return handle != nullptr;
    }

    void* symbol (const char* name) const
    {
        if (handle == nullptr) return nullptr;
       #if defined (_WIN32)
        return (void*) GetProcAddress ((HMODULE) handle, name);
       #else
        return dlsym (handle, name);
       #endif
    }

    void close()
    {
        if (handle == nullptr) return;
       #if defined (_WIN32)
        FreeLibrary ((HMODULE) handle);
       #else
        dlclose (handle);
       #endif
        handle = nullptr;
    }

    bool isOpen() const noexcept { return handle != nullptr; }

private:
    void* handle = nullptr;
};

/** Flushes denormals to zero on this thread while it lives, as an audio thread wants. */
class ScopedNoDenormals
{
public:
    ScopedNoDenormals() noexcept
    {
       #if HOSTAGE_WORKER_SSE
        previous = _mm_getcsr();
        _mm_setcsr (previous | 0x8040);   // flush-to-zero and denormals-are-zero
       #elif defined (__aarch64__)
        asm volatile ("mrs %0, fpcr" : "=r" (previous));
        const std::uint64_t next = previous | (1ull << 24);
        asm volatile ("msr fpcr, %0" : : "r" (next));
       #endif
    }
    ~ScopedNoDenormals()
    {
       #if HOSTAGE_WORKER_SSE
        _mm_setcsr (static_cast<unsigned> (previous));
       #elif defined (__aarch64__)
        asm volatile ("msr fpcr, %0" : : "r" (previous));
       #endif
    }

private:
   #if defined (__aarch64__)
    std::uint64_t previous = 0;
   #else
    unsigned previous = 0;
   #endif
};

/** Raises the calling thread to the priority an audio thread wants. Best effort: a process
    that may not ask for real-time scheduling keeps the priority it had. */
inline void raiseToAudioPriority() noexcept
{
   #if defined (_WIN32)
    SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
   #else
    sched_param parameters {};
    parameters.sched_priority = std::max (1, sched_get_priority_max (SCHED_FIFO) - 10);
    pthread_setschedparam (pthread_self(), SCHED_FIFO, &parameters);
   #endif
}

/** Names the calling thread, for a debugger and a crash report. */
inline void nameThisThread (const char* name) noexcept
{
   #if defined (__linux__)
    char shortName[16] {};
    std::strncpy (shortName, name, sizeof (shortName) - 1);
    pthread_setname_np (pthread_self(), shortName);
   #elif defined (__APPLE__)
    pthread_setname_np (name);
   #else
    (void) name;
   #endif
}

} // namespace conspire::host::worker
