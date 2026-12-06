#include "PersistenceService.h"

#include "control/jobs/Job.h"  // for Job

#include <utility>  // for move

PersistenceService::PersistenceService() = default;

PersistenceService::~PersistenceService() { stop(); }

void PersistenceService::start() {
    if (this->running) {
        return;
    }
    this->running = true;
    this->thread = g_thread_new("xopp-persistence", reinterpret_cast<GThreadFunc>(threadFunc), this);
}

void PersistenceService::stop() {
    if (!this->running) {
        return;
    }
    this->running = false;
    this->cond.notify_all();

    if (this->thread) {
        g_thread_join(this->thread);
        this->thread = nullptr;
    }

    // Drop jobs that were queued but never ran.
    std::deque<Job*> dropped;
    {
        std::lock_guard lock(this->mutex);
        dropped.swap(this->queue);
    }
    for (Job* job: dropped) {
        job->unref();
    }
}

void PersistenceService::submit(Job* job) {
    if (!job) {
        return;
    }
    {
        std::lock_guard lock(this->mutex);
        if (!this->running) {
            // Not started or stopping: do not silently lose the save request; run it
            // synchronously on the caller's thread would violate the no-UI-write rule,
            // so just drop it. Callers only submit while a document is open.
            this->cond.notify_all();
            job->unref();
            return;
        }
        this->queue.push_back(job);
    }
    this->cond.notify_all();
}

auto PersistenceService::pending() const -> size_t {
    std::lock_guard lock(this->mutex);
    return this->queue.size();
}

void PersistenceService::clearPending() {
    std::deque<Job*> dropped;
    {
        std::lock_guard lock(this->mutex);
        dropped.swap(this->queue);
    }
    for (Job* job: dropped) {
        job->unref();
    }
}

auto PersistenceService::threadFunc(PersistenceService* self) -> gpointer {
    while (true) {
        Job* job = nullptr;
        {
            std::unique_lock lock(self->mutex);
            self->cond.wait(lock, [self]() { return !self->running || !self->queue.empty(); });
            if (!self->running) {
                break;
            }
            job = self->queue.front();
            self->queue.pop_front();
        }

        if (job) {
            job->execute();
            job->unref();
        }
    }
    return nullptr;
}
