#include "PersistenceService.h"

#include "control/jobs/Job.h"  // for Job

#include <deque>    // for deque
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

    // Drop tasks that were queued but never ran. Their lambdas release the job references.
    std::deque<std::function<void()>> dropped;
    {
        std::lock_guard lock(this->mutex);
        dropped.swap(this->queue);
    }
    dropped.clear();
}

void PersistenceService::submit(Job* job) {
    if (!job) {
        return;
    }
    this->submitTask([job]() {
        job->execute();
        job->unref();
    });
}

void PersistenceService::submitTask(std::function<void()> task) {
    if (!task) {
        return;
    }
    {
        std::lock_guard lock(this->mutex);
        if (!this->running) {
            // Not started or stopping: drop the task. Callers only submit while a document is
            // open, and the worker is stopped before teardown.
            this->cond.notify_all();
            return;
        }
        this->queue.push_back(std::move(task));
    }
    this->cond.notify_all();
}

auto PersistenceService::pending() const -> size_t {
    std::lock_guard lock(this->mutex);
    return this->queue.size();
}

void PersistenceService::clearPending() {
    std::deque<std::function<void()>> dropped;
    {
        std::lock_guard lock(this->mutex);
        dropped.swap(this->queue);
    }
    dropped.clear();
}

auto PersistenceService::threadFunc(PersistenceService* self) -> gpointer {
    while (true) {
        std::function<void()> task;
        {
            std::unique_lock lock(self->mutex);
            self->cond.wait(lock, [self]() { return !self->running || !self->queue.empty(); });
            if (!self->running) {
                break;
            }
            task = std::move(self->queue.front());
            self->queue.pop_front();
        }

        if (task) {
            task();
        }
    }
    return nullptr;
}
