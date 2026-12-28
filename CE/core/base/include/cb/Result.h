#pragma once
//
// cb/Result.h — whether something worked, and if not, why, in words a person reads.
//
//   cb::Result::ok()           worked
//   cb::Result::fail ("why")   did not; an empty reason is still a failure ("Failed")
//   r.wasOk(), r.failed(), r.getErrorMessage(), and `if (r)` for wasOk.

#include <string>
#include <utility>

namespace cb
{

class Result
{
public:
    static Result ok() { return Result(); }
    static Result fail (std::string why)
    {
        Result r;
        r.failure = true;
        r.message = why.empty() ? std::string ("Failed") : std::move (why);
        return r;
    }

    bool wasOk() const noexcept                       { return ! failure; }
    bool failed() const noexcept                      { return failure; }
    explicit operator bool() const noexcept           { return ! failure; }
    const std::string& getErrorMessage() const noexcept { return message; }

    bool operator== (const Result& other) const       { return failure == other.failure && message == other.message; }

private:
    Result() = default;
    bool failure = false;
    std::string message;
};

} // namespace cb
