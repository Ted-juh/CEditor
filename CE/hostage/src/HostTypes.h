#pragma once
//
// HostTypes.h — what every HoSTage source file shares: our replacements for the old framework's
// small types and free functions (CE/hostage/PORTING.md has the whole map), and Box, the member
// that holds a type somebody else is porting.

#include <cb/Files.h>
#include <cb/Result.h>
#include <cb/Text.h>
#include <cb/Time.h>
#include <cb/Uuid.h>
#include <cb/Values.h>
#include <cm/MidiMessage.h>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <limits>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace conspire::host
{

namespace fs = std::filesystem;

// textOf, intOf, boolOf, prop, propOr, hasProp, list, toJson, fromJson, clampTo, roundToInt...
// unqualified, as the scripting runtime reads them (cb/Values.h).
using namespace conspire::values;

using StringList = std::vector<std::string>;

/** Runs `work` later on the controlling thread (the message thread in the app). Each program
    provides one; a test runs the work inline or queues it. */
using Post = std::function<void (std::function<void()> work)>;

/** 0 <= value < upper. */
template <typename T, typename U>
constexpr bool isPositiveAndBelow (T value, U upper) noexcept
{
    return value >= T {} && static_cast<std::common_type_t<T, U>> (value) < static_cast<std::common_type_t<T, U>> (upper);
}

/** Equal within a few units in the last place, or both within a tiny absolute distance of zero. */
template <typename T, typename = std::enable_if_t<std::is_floating_point_v<T>>>
inline bool approximatelyEqual (T a, T b) noexcept
{
    if (a == b) return true;
    const auto difference = std::abs (a - b);
    if (difference <= std::numeric_limits<T>::min()) return true;
    const auto scale = std::max (std::abs (a), std::abs (b));
    return difference <= scale * std::numeric_limits<T>::epsilon() * T (4);
}
template <typename T, typename U, typename = std::enable_if_t<! std::is_same_v<T, U>>>
inline bool approximatelyEqual (T a, U b) noexcept
{
    using C = std::common_type_t<T, U, float>;
    return approximatelyEqual (static_cast<C> (a), static_cast<C> (b));
}

/** Is there a file, a folder, anything at this path? These never throw: a drive that is not
    ready, a share that has gone or a folder we may not read counts as "not there". The
    one-argument std::filesystem calls throw on those, and a throw on a scan thread or in posted
    work ends the program. */
inline bool fileExists (const fs::path& path) noexcept
{
    std::error_code error;
    return fs::is_regular_file (path, error) && ! error;
}
inline bool folderExists (const fs::path& path) noexcept
{
    std::error_code error;
    return fs::is_directory (path, error) && ! error;
}
inline bool pathExists (const fs::path& path) noexcept
{
    std::error_code error;
    return fs::exists (path, error) && ! error;
}

/** Sets `target` to `value` for a scope and puts the old value back at its end. */
template <typename T>
class ScopedValueSetter
{
public:
    ScopedValueSetter (T& targetToUse, T value) : target (targetToUse), original (targetToUse) { target = std::move (value); }
    ~ScopedValueSetter() { target = std::move (original); }
    ScopedValueSetter (const ScopedValueSetter&) = delete;
    ScopedValueSetter& operator= (const ScopedValueSetter&) = delete;
private:
    T& target;
    T original;
};

/** Runs a function at the end of its scope, however the scope ends. */
class ScopeGuard
{
public:
    explicit ScopeGuard (std::function<void()> onExitToUse) : onExit (std::move (onExitToUse)) {}
    ~ScopeGuard() { if (onExit) onExit(); }
    ScopeGuard (const ScopeGuard&) = delete;
    ScopeGuard& operator= (const ScopeGuard&) = delete;
private:
    std::function<void()> onExit;
};

/** A member whose type is declared here and defined by another port (PORTING.md, "Box").
    It holds its T on the heap so this header compiles with T only declared, and it is a value
    all the same: made with T's own arguments, copied by copying T, moved by moving the pointer.
    Each of those is instantiated where it is used, in a .cpp that has T's whole definition.
    Read it as a pointer: box->member, *box. */
template <typename T>
class Box
{
public:
    Box() : held (std::make_unique<T>()) {}
    template <typename First, typename... Rest,
              typename = std::enable_if_t<! std::is_same_v<std::decay_t<First>, Box>>>
    explicit Box (First&& first, Rest&&... rest)
        : held (std::make_unique<T> (std::forward<First> (first), std::forward<Rest> (rest)...)) {}
    Box (const Box& other) : held (std::make_unique<T> (*other.held)) {}
    Box (Box&&) noexcept = default;
    Box& operator= (const Box& other) { *held = *other.held; return *this; }
    Box& operator= (Box&&) noexcept = default;
    ~Box() = default;

    T* operator->() noexcept             { return held.get(); }
    const T* operator->() const noexcept { return held.get(); }
    T& operator*() noexcept              { return *held; }
    const T& operator*() const noexcept  { return *held; }
    T& get() noexcept                    { return *held; }
    const T& get() const noexcept        { return *held; }

private:
    std::unique_ptr<T> held;
};

/** One background thread that runs the jobs given to it, one after another, in order (what a
    one-thread pool was). The destructor lets the running job finish and drops the rest. */
class JobThread
{
public:
    JobThread() : worker ([this] { run(); }) {}
    ~JobThread()
    {
        {
            const std::scoped_lock lock (mutex);
            stopping = true;
            jobs.clear();
        }
        wake.notify_all();
        worker.join();
    }
    JobThread (const JobThread&) = delete;
    JobThread& operator= (const JobThread&) = delete;

    void addJob (std::function<void()> job)
    {
        {
            const std::scoped_lock lock (mutex);
            jobs.push_back (std::move (job));
        }
        wake.notify_one();
    }

private:
    void run()
    {
        for (;;)
        {
            std::function<void()> job;
            {
                std::unique_lock lock (mutex);
                wake.wait (lock, [this] { return stopping || ! jobs.empty(); });
                if (stopping) return;
                job = std::move (jobs.front());
                jobs.pop_front();
            }
            job();
        }
    }

    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::function<void()>> jobs;
    bool stopping = false;
    std::thread worker;   // last, so it starts after everything it reads
};

/** Where a MIDI message came from: what the old input object's name and identifier were. */
struct MidiSource
{
    std::string name, identifier;
    const std::string& getName() const noexcept       { return name; }
    const std::string& getIdentifier() const noexcept { return identifier; }
};

/** A file's whole text, or "" when it is not there or cannot be read. */
inline std::string loadFileAsString (const fs::path& file)
{
    return cb::readFile (file).value_or (std::string());
}

/** Writes over `file` only once the whole text has landed (cb::writeFileAtomically). */
inline bool writeTextAtomically (const fs::path& file, std::string_view text)
{
    return cb::writeFileAtomically (file, text);
}

/** A path as UTF-8 text, the way the page and the saved files spell it. */
inline std::string pathText (const fs::path& file) { return cb::utf8FromPath (file); }

} // namespace conspire::host
