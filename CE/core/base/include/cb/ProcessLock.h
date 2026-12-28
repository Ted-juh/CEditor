#pragma once
//
// cb/ProcessLock.h — a lock shared by every process on the machine that names it the same.
//
//   cb::ProcessLock lock ("HoSTageHardwareSurface-1a2b...");
//   if (! lock.enter (500)) return false;   // waited half a second and another process holds it
//   ...                                     // released by exit() or when `lock` goes
//
// Windows: a named mutex in the session's namespace. Elsewhere: an exclusive flock() on a file of
// that name in the temporary folder, which the system lets go when the holder dies. Not
// re-entrant: one process holds it once. Names are used as they are, so keep them to letters,
// digits, '-' and '_'.

#include <memory>
#include <string>

namespace cb
{

class ProcessLock
{
public:
    explicit ProcessLock (std::string name);
    ~ProcessLock();
    ProcessLock (const ProcessLock&) = delete;
    ProcessLock& operator= (const ProcessLock&) = delete;

    /** Takes the lock, waiting up to `timeoutMs` (0: try once, negative: wait as long as it takes).
        True when this object holds it now, also when it already did. */
    bool enter (int timeoutMs = -1);
    void exit();
    bool isHeld() const noexcept;

private:
    struct Handle;
    std::string name;
    std::unique_ptr<Handle> handle;
};

} // namespace cb
