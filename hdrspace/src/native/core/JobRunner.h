#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <list>
#include <mutex>
#include <thread>
#include <utility>

namespace hdrspace {

class JobRunner {
public:
    JobRunner() = default;
    JobRunner(const JobRunner&) = delete;
    JobRunner& operator=(const JobRunner&) = delete;
    ~JobRunner();

    template <typename Work>
    bool start(Work&& work) {
        std::lock_guard<std::mutex> lock{mutex_};
        if (finishing_) {
            return false;
        }
        joinFinishedLocked();
        const auto job = jobs_.emplace(jobs_.end());
        try {
            job->thread = std::thread([this, job, work = std::forward<Work>(work)]() mutable {
                work();
                markDone(job);
            });
        } catch (...) {
            jobs_.erase(job);
            throw;
        }
        return true;
    }

    std::size_t finish(std::chrono::milliseconds timeout);

    std::size_t runningCount() const;

private:
    struct Job {
        std::thread thread;
        bool done = false;
    };

    void markDone(std::list<Job>::iterator job);
    void joinFinishedLocked();

    mutable std::mutex mutex_;
    std::condition_variable jobDone_;
    std::list<Job> jobs_;
    bool finishing_ = false;
};

}
