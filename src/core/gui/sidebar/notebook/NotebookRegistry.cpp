/*
 * Xournal++
 *
 * Persistent list of notebook directories shown by the notebook dock.
 *
 * @license GNU GPLv2 or later
 */

#include "NotebookRegistry.h"

#include <algorithm>     // for any_of, find_if, sort
#include <cerrno>        // for errno
#include <exception>     // for exception
#include <set>           // for set
#include <string>        // for string
#include <system_error>  // for error_code
#include <utility>       // for move
#include <vector>        // for vector

#include <glib.h>         // for g_key_file_*, g_utf8_collate, g_message
#include <glib/gstdio.h>  // for g_rename, g_unlink

#include "NotebookColors.h"    // for escapeKey()/unescapeKey()
#include "util/StringUtils.h"  // for char_cast
#include "util/utf8_view.h"    // for xoj::util::utf8

namespace {

/// GKeyFile adds the leading '#', so the extra space yields "# Notebook directories ...".
constexpr const char* kFileComment =
        " Notebook directories shown in the sidebar. Removing a line only forgets the directory.";

constexpr const char* kNotebooksGroup = "notebooks";
constexpr const char* kSectionsGroup = "sections";
constexpr const char* kMetaGroup = "meta";
constexpr const char* kMigratedKey = "migrated";

auto pathUtf8(const fs::path& path) -> std::string { return std::string(char_cast(path.u8string())); }

/// Drops a redundant trailing separator ("C:/notes/" -> "C:/notes"); a drive/file-system root
/// ("C:/", "/") keeps it. lexically_normal() keeps the separator for paths ending in "..", which
/// would otherwise give an empty filename() and a storage key distinct from the same directory.
auto stripTrailingSeparator(fs::path path) -> fs::path {
    while (path.has_relative_path() && path.filename().empty()) {
        path = path.parent_path();
    }
    return path;
}

/// Absolute, lexically normal, native-separator UTF-8 form used as the persistent key.
auto absoluteUtf8(const fs::path& path) -> std::string {
    std::error_code ec;
    fs::path absolute = fs::absolute(path, ec);
    if (ec) {
        absolute = path;
    }
    return std::string(char_cast(stripTrailingSeparator(absolute.lexically_normal()).u8string()));
}

auto replacePathPrefix(const fs::path& path, const fs::path& oldPrefix, const fs::path& newPrefix, bool* changed)
        -> fs::path {
    if (NotebookRegistry::normalizeKey(path) == NotebookRegistry::normalizeKey(oldPrefix)) {
        *changed = true;
        return newPrefix;
    }
    std::error_code ec;
    const fs::path relative = fs::relative(path, oldPrefix, ec);
    if (ec || relative.empty()) {
        return path;
    }
    const std::string text = relative.generic_string();
    if (text == ".." || text.rfind("../", 0) == 0) {
        return path;
    }
    *changed = true;
    return (newPrefix / relative).lexically_normal();
}

auto isPathInside(const fs::path& child, const fs::path& parent) -> bool {
    std::error_code ec;
    const fs::path relative = fs::relative(child, parent, ec);
    if (ec || relative.empty()) {
        return false;
    }
    const std::string text = relative.generic_string();
    return text != ".." && text.rfind("../", 0) != 0;
}

auto fileNameUtf8(const fs::path& path) -> std::string {
    return std::string(char_cast(path.filename().u8string()));
}

/// Absolute canonical path for storage. weakly_canonical() resolves existing components (and
/// symlinks); when the path cannot be resolved, the lexically normal absolute path is kept.
auto makeAbsolute(const fs::path& path) -> fs::path {
    std::error_code ec;
    fs::path absolute = fs::absolute(path, ec);
    if (ec) {
        absolute = path;
    }
    fs::path canonical = fs::weakly_canonical(absolute, ec);
    if (ec) {
        canonical = absolute.lexically_normal();
    }
    return stripTrailingSeparator(canonical);
}

/// GKeyFile offers no way to create an empty group. A placeholder key that is removed right
/// away keeps "[notebooks]" in the file even when no notebook is registered.
void ensureGroupExists(GKeyFile* keyFile, const char* group) {
    g_key_file_set_string(keyFile, group, "placeholder", "1");
    g_key_file_remove_key(keyFile, group, "placeholder", nullptr);
}

}  // namespace

NotebookRegistry::NotebookRegistry(fs::path configFile): configFile(std::move(configFile)) {}

NotebookRegistry::~NotebookRegistry() = default;

auto NotebookRegistry::load() -> bool {
    this->items.clear();
    this->sectionEntries.clear();
    this->migrationDone = false;

    const std::string configUtf8 = pathUtf8(this->configFile);
    GKeyFile* keyFile = g_key_file_new();
    GError* error = nullptr;
    if (!g_key_file_load_from_file(keyFile, configUtf8.c_str(), G_KEY_FILE_NONE, &error)) {
        // A missing file is the normal first-run case; anything else is a corrupt/unreadable file.
        const bool missing = g_error_matches(error, G_FILE_ERROR, G_FILE_ERROR_NOENT) != FALSE;
        if (!missing) {
            g_message("XOPP-REGISTRY: cannot read \"%s\" (%s); starting empty", configUtf8.c_str(),
                      error ? error->message : "unknown error");
        }
        if (error) {
            g_error_free(error);
        }
        g_key_file_unref(keyFile);
        return false;
    }

    if (g_key_file_has_group(keyFile, kMetaGroup) && g_key_file_has_key(keyFile, kMetaGroup, kMigratedKey, nullptr)) {
        this->migrationDone = g_key_file_get_boolean(keyFile, kMetaGroup, kMigratedKey, nullptr) != FALSE;
    }

    std::set<std::string> seenKeys;
    if (g_key_file_has_group(keyFile, kNotebooksGroup)) {
        gsize keyCount = 0;
        GError* keysError = nullptr;
        gchar** keys = g_key_file_get_keys(keyFile, kNotebooksGroup, &keyCount, &keysError);
        if (!keys) {
            if (keysError) {
                g_message("XOPP-REGISTRY: cannot read [%s] in \"%s\" (%s)", kNotebooksGroup, configUtf8.c_str(),
                          keysError->message);
                g_error_free(keysError);
            }
        } else {
            this->items.reserve(static_cast<size_t>(keyCount));
            for (gsize i = 0; i < keyCount; ++i) {
                const std::string storedPath = NotebookColors::unescapeKey(keys[i]);
                if (storedPath.empty()) {
                    continue;  // empty key: nothing to remember
                }
                fs::path path;
                try {
                    // The header promises normalized entries; a hand-edited file may not be.
                    path = stripTrailingSeparator(fs::path(xoj::util::utf8(storedPath)).lexically_normal());
                } catch (const std::exception& e) {
                    g_message("XOPP-REGISTRY: skipping invalid path \"%s\" (%s)", storedPath.c_str(), e.what());
                    continue;
                }
                if (path.empty() || !path.is_absolute()) {
                    g_message("XOPP-REGISTRY: skipping non-absolute path \"%s\"", storedPath.c_str());
                    continue;
                }
                const std::string normalized = normalizeKey(path);
                if (!seenKeys.insert(normalized).second) {
                    g_message("XOPP-REGISTRY: ignoring duplicate notebook \"%s\"", storedPath.c_str());
                    continue;
                }
                this->items.push_back(Entry{std::move(path), false});
            }
            g_strfreev(keys);
        }
    }

    if (g_key_file_has_group(keyFile, kSectionsGroup)) {
        gsize keyCount = 0;
        GError* keysError = nullptr;
        gchar** keys = g_key_file_get_keys(keyFile, kSectionsGroup, &keyCount, &keysError);
        if (!keys) {
            if (keysError) {
                g_message("XOPP-REGISTRY: cannot read [%s] in \"%s\" (%s)", kSectionsGroup, configUtf8.c_str(),
                          keysError->message);
                g_error_free(keysError);
            }
        } else {
            std::set<std::string> seenSections;
            for (gsize i = 0; i < keyCount; ++i) {
                const std::string storedSection = NotebookColors::unescapeKey(keys[i]);
                gchar* notebookValue = g_key_file_get_string(keyFile, kSectionsGroup, keys[i], nullptr);
                if (storedSection.empty() || !notebookValue) {
                    g_free(notebookValue);
                    continue;
                }
                const std::string notebookKey = notebookValue;
                g_free(notebookValue);

                auto notebookIt = std::find_if(this->items.begin(), this->items.end(), [&](const Entry& entry) {
                    return normalizeKey(entry.path) == notebookKey;
                });
                if (notebookIt == this->items.end()) {
                    g_message("XOPP-REGISTRY: section \"%s\" belongs to unknown notebook \"%s\"",
                              storedSection.c_str(), notebookKey.c_str());
                    continue;
                }
                fs::path section;
                try {
                    section = stripTrailingSeparator(fs::path(xoj::util::utf8(storedSection)).lexically_normal());
                } catch (const std::exception& e) {
                    g_message("XOPP-REGISTRY: skipping invalid section \"%s\" (%s)", storedSection.c_str(), e.what());
                    continue;
                }
                if (section.empty() || !section.is_absolute() || !contains(section)) {
                    // contains(section) is here false for a notebook itself; sections must be distinct.
                    if (section.empty() || !section.is_absolute()) {
                        continue;
                    }
                }
                if (!isPathInside(section, notebookIt->path) || normalizeKey(section) == normalizeKey(notebookIt->path)) {
                    g_message("XOPP-REGISTRY: skipping section outside notebook \"%s\"",
                              absoluteUtf8(section).c_str());
                    continue;
                }
                const std::string key = normalizeKey(section);
                if (!seenSections.insert(key).second) {
                    g_message("XOPP-REGISTRY: ignoring duplicate section \"%s\"", absoluteUtf8(section).c_str());
                    continue;
                }
                this->sectionEntries.push_back(SectionEntry{std::move(section), notebookIt->path, false});
            }
            g_strfreev(keys);
        }
    }

    this->refreshMissing();
    this->sortEntries();
    g_key_file_unref(keyFile);

    size_t missingCount = 0;
    for (const Entry& entry: this->items) {
        missingCount += entry.missing ? 1U : 0U;
    }
    g_message("XOPP-REGISTRY: load \"%s\" entries=%zu sections=%zu missing=%zu migrated=%d", configUtf8.c_str(),
              this->items.size(), this->sectionEntries.size(), missingCount, this->migrationDone ? 1 : 0);
    return true;
}

auto NotebookRegistry::save() const -> bool {
    GKeyFile* keyFile = g_key_file_new();
    for (const Entry& entry: this->items) {
        // Store the absolute path in its original casing: the key is only a map key, the entry
        // path itself must keep the on-disk casing for display and collation.
        const std::string storageKey = NotebookColors::escapeKey(absoluteUtf8(entry.path));
        g_key_file_set_string(keyFile, kNotebooksGroup, storageKey.c_str(), "1");
    }
    if (this->items.empty()) {
        ensureGroupExists(keyFile, kNotebooksGroup);
    }
    for (const SectionEntry& section: this->sectionEntries) {
        const std::string storageKey = NotebookColors::escapeKey(absoluteUtf8(section.path));
        g_key_file_set_string(keyFile, kSectionsGroup, storageKey.c_str(), normalizeKey(section.notebook).c_str());
    }
    g_key_file_set_comment(keyFile, nullptr, nullptr, kFileComment, nullptr);
    // "1"/"0" instead of g_key_file_set_boolean(): the documented format is "migrated=1".
    g_key_file_set_string(keyFile, kMetaGroup, kMigratedKey, this->migrationDone ? "1" : "0");

    gsize length = 0;
    GError* error = nullptr;
    gchar* data = g_key_file_to_data(keyFile, &length, &error);
    g_key_file_unref(keyFile);
    if (!data) {
        g_warning("XOPP-REGISTRY: cannot serialize notebook list: %s", error ? error->message : "unknown error");
        if (error) {
            g_error_free(error);
        }
        return false;
    }

    const fs::path parent = this->configFile.parent_path();
    if (!parent.empty()) {
        std::error_code ec;
        fs::create_directories(parent, ec);
        if (ec) {
            g_warning("XOPP-REGISTRY: cannot create \"%s\": %s", absoluteUtf8(parent).c_str(), ec.message().c_str());
        }
    }

    const std::string configUtf8 = pathUtf8(this->configFile);
    const std::string tempUtf8 = configUtf8 + ".tmp";
    bool saved = false;
    GError* writeError = nullptr;
    if (g_file_set_contents(tempUtf8.c_str(), data, static_cast<gssize>(length), &writeError)) {
        if (g_rename(tempUtf8.c_str(), configUtf8.c_str()) == 0) {
            saved = true;
        } else {
            // Windows refuses to replace an existing destination; fall back to
            // g_file_set_contents(), which replaces the file through its own temporary file.
            g_warning("XOPP-REGISTRY: atomic rename to \"%s\" failed (errno=%d); retrying", configUtf8.c_str(), errno);
            g_unlink(tempUtf8.c_str());
            GError* fallbackError = nullptr;
            saved = g_file_set_contents(configUtf8.c_str(), data, static_cast<gssize>(length), &fallbackError) != FALSE;
            if (!saved) {
                g_warning("XOPP-REGISTRY: cannot write \"%s\": %s", configUtf8.c_str(),
                          fallbackError ? fallbackError->message : "unknown error");
            }
            if (fallbackError) {
                g_error_free(fallbackError);
            }
        }
    } else {
        g_warning("XOPP-REGISTRY: cannot write \"%s\": %s", tempUtf8.c_str(),
                  writeError ? writeError->message : "unknown error");
    }
    if (writeError) {
        g_error_free(writeError);
    }
    g_free(data);
    return saved;
}

void NotebookRegistry::refreshMissing() {
    // Keep the current order: the dock re-sorts on its own terms, add()/load() sort explicitly.
    for (Entry& entry: this->items) {
        std::error_code ec;
        entry.missing = !fs::is_directory(entry.path, ec);
    }
    for (SectionEntry& section: this->sectionEntries) {
        std::error_code ec;
        section.missing = !fs::is_directory(section.path, ec);
    }
}

auto NotebookRegistry::entries() const -> const std::vector<Entry>& { return this->items; }

auto NotebookRegistry::add(const fs::path& path) -> AddResult {
    if (path.empty()) {
        return AddResult::Invalid;
    }
    const fs::path canonical = makeAbsolute(path);
    std::error_code ec;
    if (!fs::is_directory(canonical, ec)) {
        return AddResult::Invalid;
    }

    const std::string key = normalizeKey(canonical);
    for (const Entry& entry: this->items) {
        if (normalizeKey(entry.path) == key) {
            return AddResult::AlreadyPresent;
        }
    }

    this->items.push_back(Entry{canonical, false});
    this->sortEntries();
    return AddResult::Added;
}

auto NotebookRegistry::remove(const fs::path& path) -> bool {
    const std::string key = normalizeKey(path);
    const auto it = std::find_if(this->items.begin(), this->items.end(),
                                 [&key](const Entry& entry) { return normalizeKey(entry.path) == key; });
    if (it == this->items.end()) {
        return false;
    }
    this->items.erase(it);
    return true;
}

auto NotebookRegistry::contains(const fs::path& path) const -> bool {
    const std::string key = normalizeKey(path);
    return std::any_of(this->items.begin(), this->items.end(),
                       [&key](const Entry& entry) { return normalizeKey(entry.path) == key; });
}

auto NotebookRegistry::sections() const -> const std::vector<SectionEntry>& { return this->sectionEntries; }

auto NotebookRegistry::sectionsFor(const fs::path& notebook) const -> std::vector<SectionEntry> {
    std::vector<SectionEntry> result;
    const std::string key = normalizeKey(notebook);
    for (const SectionEntry& section: this->sectionEntries) {
        if (normalizeKey(section.notebook) == key) {
            result.push_back(section);
        }
    }
    std::sort(result.begin(), result.end(), [](const SectionEntry& a, const SectionEntry& b) {
        return g_utf8_collate(fileNameUtf8(a.path).c_str(), fileNameUtf8(b.path).c_str()) < 0;
    });
    return result;
}

auto NotebookRegistry::addSection(const fs::path& notebook, const fs::path& section) -> AddResult {
    if (notebook.empty() || section.empty() || !this->contains(notebook)) {
        return AddResult::Invalid;
    }
    const fs::path notebookPath = makeAbsolute(notebook);
    const fs::path sectionPath = makeAbsolute(section);
    std::error_code ec;
    if (!fs::is_directory(notebookPath, ec) || !fs::is_directory(sectionPath, ec)) {
        return AddResult::Invalid;
    }
    if (!isPathInside(sectionPath, notebookPath) || normalizeKey(sectionPath) == normalizeKey(notebookPath)) {
        return AddResult::Invalid;
    }
    if (this->containsSection(sectionPath)) {
        return AddResult::AlreadyPresent;
    }
    this->sectionEntries.push_back(SectionEntry{sectionPath, notebookPath, false});
    return AddResult::Added;
}

auto NotebookRegistry::removeSection(const fs::path& section) -> bool {
    const std::string key = normalizeKey(section);
    const auto it = std::find_if(this->sectionEntries.begin(), this->sectionEntries.end(),
                                 [&key](const SectionEntry& entry) { return normalizeKey(entry.path) == key; });
    if (it == this->sectionEntries.end()) {
        return false;
    }
    this->sectionEntries.erase(it);
    return true;
}

auto NotebookRegistry::containsSection(const fs::path& section) const -> bool {
    const std::string key = normalizeKey(section);
    return std::any_of(this->sectionEntries.begin(), this->sectionEntries.end(),
                       [&key](const SectionEntry& entry) { return normalizeKey(entry.path) == key; });
}

auto NotebookRegistry::renameSection(const fs::path& oldPath, const fs::path& newPath) -> bool {
    bool found = false;
    for (SectionEntry& section: this->sectionEntries) {
        bool changed = false;
        const fs::path updated = replacePathPrefix(section.path, oldPath, newPath, &changed);
        if (changed) {
            section.path = updated;
            section.missing = false;
            found = true;
        }
    }
    return found;
}

auto NotebookRegistry::renameNotebook(const fs::path& oldPath, const fs::path& newPath) -> bool {
    bool found = false;
    for (Entry& entry: this->items) {
        bool changed = false;
        const fs::path updated = replacePathPrefix(entry.path, oldPath, newPath, &changed);
        if (changed) {
            entry.path = updated;
            entry.missing = false;
            found = true;
        }
    }
    for (SectionEntry& section: this->sectionEntries) {
        bool changedPath = false;
        const fs::path updatedPath = replacePathPrefix(section.path, oldPath, newPath, &changedPath);
        if (changedPath) {
            section.path = updatedPath;
            section.missing = false;
            found = true;
        }
        bool changedNotebook = false;
        const fs::path updatedNotebook = replacePathPrefix(section.notebook, oldPath, newPath, &changedNotebook);
        if (changedNotebook) {
            section.notebook = updatedNotebook;
            found = true;
        }
    }
    return found;
}

void NotebookRegistry::clear() {
    this->items.clear();
    this->sectionEntries.clear();
    this->migrationDone = false;
}

auto NotebookRegistry::configFilePath() const -> const fs::path& { return this->configFile; }

auto NotebookRegistry::isMigrationDone() const -> bool { return this->migrationDone; }

void NotebookRegistry::setMigrationDone(bool done) { this->migrationDone = done; }

auto NotebookRegistry::normalizeKey(const fs::path& path) -> std::string {
    if (path.empty()) {
        return {};
    }

    std::error_code ec;
    fs::path absolute = fs::absolute(path, ec);
    if (ec) {
        absolute = path;
    }

    std::string key(char_cast(stripTrailingSeparator(absolute.lexically_normal()).u8string()));
#ifdef _WIN32
    // Generic form plus ASCII case folding: Windows compares paths case-insensitively, so
    // "D:/Notes" and "d:\\notes" must map to the same key.
    std::replace(key.begin(), key.end(), '\\', '/');
    for (char& c: key) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
#endif
    return key;
}

void NotebookRegistry::sortEntries() {
    std::sort(this->items.begin(), this->items.end(), [](const Entry& lhs, const Entry& rhs) {
        const std::string lhsName = fileNameUtf8(lhs.path);
        const std::string rhsName = fileNameUtf8(rhs.path);
        const gint byName = g_utf8_collate(lhsName.c_str(), rhsName.c_str());
        if (byName != 0) {
            return byName < 0;
        }
        return normalizeKey(lhs.path) < normalizeKey(rhs.path);
    });
}
