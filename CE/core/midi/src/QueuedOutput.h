#pragma once
#include "Native.h"
#include <condition_variable>
#include <deque>
#include <future>
#include <thread>

namespace cm::nativeMidi
{
// One FIFO per destination. Include the in-flight message in the byte limit.
// Keep the driver alive until the worker has released its last buffer.
class QueuedOutput final : public Output
{
public:
    QueuedOutput (std::unique_ptr<Output> device, Report report)
        : driver (std::move (device)), said (std::move (report)),
          worker ([this] { run(); }) {}

    ~QueuedOutput() override
    {
        {
            std::lock_guard guard (lock);
            closing = true;
        }
        ready.notify_one();
        driver->cancelSend();
        worker.join();
    }

    std::string send (std::span<const uint8_t> bytes) override { return enqueue (bytes, nullptr); }

    std::string sendAndWait (std::span<const uint8_t> bytes) override
    {
        auto completion = std::make_shared<std::promise<std::string>>();
        auto result = completion->get_future();
        auto error = enqueue (bytes, completion);
        return error.empty() ? result.get() : error;
    }

private:
    struct Job
    {
        std::vector<uint8_t> bytes;
        std::shared_ptr<std::promise<std::string>> completion;
    };

    std::string enqueue (std::span<const uint8_t> bytes, std::shared_ptr<std::promise<std::string>> completion)
    {
        std::lock_guard guard (lock);
        if (closing || bytes.size() > 8 * 1024 * 1024 - pending || jobs.size() >= 65536)
            return "output busy";
        jobs.push_back ({ { bytes.begin(), bytes.end() }, completion });
        pending += bytes.size();
        ready.notify_one();
        return {};
    }

    void run()
    {
        for (;;)
        {
            std::unique_lock guard (lock);
            ready.wait (guard, [this] { return closing || ! jobs.empty(); });
            if (closing)
            {
                for (auto& job : jobs)
                    if (job.completion) job.completion->set_value ("output closed");
                return;
            }
            auto job = std::move (jobs.front());
            jobs.pop_front();
            guard.unlock();
            auto error = driver->send (job.bytes);
            guard.lock();
            pending -= job.bytes.size();
            guard.unlock();
            if (job.completion) job.completion->set_value (std::move (error));
            else if (! error.empty() && said) said (error);
        }
    }

    std::unique_ptr<Output> driver;
    Report said;
    std::mutex lock;
    std::condition_variable ready;
    std::deque<Job> jobs;
    size_t pending = 0;
    bool closing = false;
    std::thread worker;   // the last member: everything it uses is there before it starts
};
}
