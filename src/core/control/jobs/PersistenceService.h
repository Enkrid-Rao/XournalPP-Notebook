/*
 * Xournal++
 *
 * Dedicated persistence worker for autosave / checkpoint writes.
 *
 * The rendering scheduler and the UI thread must never be blocked by a document
 * write: this service owns a single background thread that runs save jobs only.
 * It is intentionally independent from XournalScheduler (render/preview jobs stay
 * on that thread).
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <condition_variable>  // for condition_variable
#include <cstddef>             // for size_t
#include <deque>               // for deque
#include <functional>          // for function
#include <mutex>               // for mutex

#include <glib.h>  // for GThread

class Job;

class PersistenceService {
public:
    PersistenceService();
    ~PersistenceService();

    PersistenceService(const PersistenceService&) = delete;
    PersistenceService& operator=(const PersistenceService&) = delete;

    void start();

    /**
     * Stop the worker. A job that is currently running is waited for; queued jobs
     * are deleted without running (they would save a document that is going away).
     */
    void stop();

    /**
     * Queue a save job. Takes over one reference: the service unrefs the job after
     * it ran (or after dropping it on stop()).
     */
    void submit(Job* job);

    /**
     * Queue a plain task (journal flush, checkpoint bookkeeping) on the same persistence thread.
     * Tasks are dropped on stop() just like queued jobs.
     */
    void submitTask(std::function<void()> task);

    /**
     * Drop jobs that are queued but not yet running. Used when the document is being
     * replaced: a queued autosave would otherwise write the *new* document to the new
     * path, or race with the load.
     */
    void clearPending();

    /// Number of queued (not yet running) jobs. Diagnostics only.
    size_t pending() const;

private:
    static auto threadFunc(PersistenceService* self) -> gpointer;

private:
    mutable std::mutex mutex;
    std::condition_variable cond;
    std::deque<std::function<void()>> queue;
    GThread* thread = nullptr;
    bool running = false;
};
