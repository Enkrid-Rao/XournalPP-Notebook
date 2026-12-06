/*
 * Xournal++
 *
 * Persistent list of notebook directories shown by the notebook dock.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <string>  // for string
#include <vector>  // for vector

#include "filesystem.h"  // for fs

/**
 * Registry of notebook directories (absolute paths), persisted in notebooks.ini.
 *
 * The registry intentionally has no GTK dependency: it is loaded by SidebarNotebook and can be
 * exercised by the self-tests without a window.
 */
class NotebookRegistry {
public:
    enum class AddResult { Added, AlreadyPresent, Invalid };

    struct Entry {
        fs::path path;       ///< absolute, normalized for display/storage
        bool missing = false;///< path does not exist or is not a directory
    };

    struct SectionEntry {
        fs::path path;      ///< absolute section directory
        fs::path notebook;  ///< owning recorded notebook (absolute)
        bool missing = false;
    };

    explicit NotebookRegistry(fs::path configFile);
    ~NotebookRegistry();

    NotebookRegistry(const NotebookRegistry&) = delete;
    NotebookRegistry& operator=(const NotebookRegistry&) = delete;

    /// Reads notebooks.ini. Returns false when the file is missing/corrupt (the registry stays empty).
    auto load() -> bool;
    /// Writes notebooks.ini atomically. Returns false on I/O errors (logged).
    auto save() const -> bool;

    /// Re-stat every entry and update Entry::missing.
    void refreshMissing();

    /// Entries in display order (file name, g_utf8_collate; ties by path).
    auto entries() const -> const std::vector<Entry>&;

    /// Adds an existing directory. Does not save.
    auto add(const fs::path& path) -> AddResult;
    /// Removes an entry (the directory itself is never touched). Does not save.
    auto remove(const fs::path& path) -> bool;
    auto contains(const fs::path& path) const -> bool;

    /// Recorded sections (only directories explicitly added by the user).
    auto sections() const -> const std::vector<SectionEntry>&;
    /// Sections of one notebook, sorted by display name.
    auto sectionsFor(const fs::path& notebook) const -> std::vector<SectionEntry>;
    /** Adds a section directory that must be inside a recorded notebook. Does not save. */
    auto addSection(const fs::path& notebook, const fs::path& section) -> AddResult;
    auto removeSection(const fs::path& section) -> bool;
    auto containsSection(const fs::path& section) const -> bool;

    /// Updates the recorded path after the section directory was renamed; also updates nested sections.
    auto renameSection(const fs::path& oldPath, const fs::path& newPath) -> bool;
    /// Updates the notebook and every recorded section/nested notebook below it after a directory rename.
    auto renameNotebook(const fs::path& oldPath, const fs::path& newPath) -> bool;

    void clear();

    auto configFilePath() const -> const fs::path&;

    auto isMigrationDone() const -> bool;
    void setMigrationDone(bool done);

    /// Absolute, lexically-normal, generic UTF-8 key; ASCII-lowercased on Windows for comparisons.
    static auto normalizeKey(const fs::path& path) -> std::string;

private:
    void sortEntries();

    fs::path configFile;
    std::vector<Entry> items;
    std::vector<SectionEntry> sectionEntries;
    bool migrationDone = false;
};
