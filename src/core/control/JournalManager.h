/*
 * Xournal++
 *
 * Page-level change journal for crash recovery.
 *
 * Every modification of a page is serialized to a sidecar journal (page-level XML snapshot)
 * by the persistence worker. On the next start, a journal that still matches the base .xopp
 * file is replayed into a temporary document before loading, so a crash only loses the last
 * few hundred milliseconds.
 *
 * Structural changes (page insert/delete/move) cannot be represented by page snapshots: the
 * journal is dropped and a full checkpoint is requested instead.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstddef>  // for size_t
#include <cstdint>  // for uint64_t
#include <fstream>  // for ofstream
#include <map>      // for map
#include <mutex>    // for mutex
#include <string>   // for string

#include "filesystem.h"  // for path

class Control;

class JournalManager {
public:
    explicit JournalManager(Control* control);
    ~JournalManager();

    JournalManager(const JournalManager&) = delete;
    JournalManager& operator=(const JournalManager&) = delete;

    /**
     * Start (or adopt) the journal for `docPath`. A journal whose header matches the current
     * base file is continued, so a recovered document stays protected until the next checkpoint.
     */
    void start(const fs::path& docPath);

    /// Close the journal file without deleting it.
    void stop();

    /// Close and delete the journal file (document closed / autosave disabled).
    void discard();

    /// Mark a page dirty and schedule a journal flush.
    void markPage(size_t index);

    /// A structural change happened: drop the journal and ask for a full checkpoint.
    void markStructureChanged();

    /// Flush pending page snapshots; runs on the persistence worker.
    void flush();

    /// Called right before a full save starts.
    void checkpointStarting();

    /// Called after a full save successfully replaced the base file.
    void checkpointCompleted();

    bool isActive() const;

    /**
     * If a valid journal exists for `docPath`, assemble a recovered document in a temporary
     * `<doc>.journal-recovered-<time>.xopp` next to it and return that path.
     * Returns an empty path when there is nothing (valid) to recover.
     */
    static fs::path tryRecoverToTemp(const fs::path& docPath);

    /// Remove a recovery file and the attachment files copied next to it.
    static void cleanupRecoveryFiles(const fs::path& recoveredPath);

private:
    void closeFileLocked();
    void scheduleFlushLocked(bool& schedule);
    bool appendRecordLocked(size_t index, const std::string& payload);

private:
    Control* control = nullptr;

    mutable std::mutex mutex;
    fs::path docPath;
    fs::path journalPath;
    std::ofstream out;
    bool active = false;
    bool flushQueued = false;
    uint64_t seq = 0;
    uint64_t generation = 0;
    uint64_t checkpointStartGeneration = 0;
    size_t journalBytes = 0;
    bool checkpointRequested = false;
    std::string baseHash;
    size_t basePageCount = 0;
    std::map<size_t, uint64_t> dirty;
};
