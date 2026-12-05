#include "NotebookUiState.h"

#include <algorithm>  // for clamp
#include <cerrno>     // for errno
#include <utility>    // for move

#include <glib.h>
#include <glib/gstdio.h>  // for g_rename, g_unlink

#include "NotebookColors.h"     // for escapeKey()/unescapeKey() (single shared path)
#include "util/StringUtils.h"   // for char_cast

namespace {

auto configPathUtf8(const fs::path& path) -> std::string { return std::string(char_cast(path.u8string())); }

constexpr const char* kExpandedComment =
        "Expanded notebook folders. Delete this file to start with everything collapsed.";
constexpr const char* kDockComment = "Notebook dock layout. Ctrl+B toggles the dock; width is in logical px.";

}  // namespace

NotebookUiState::NotebookUiState(fs::path configFile): configFile(std::move(configFile)) {}

auto NotebookUiState::load() -> bool {
    this->expanded.clear();
    this->dockVisible = true;
    this->dockWidthPx = kDefaultDockWidth;

    GKeyFile* keyFile = g_key_file_new();
    GError* error = nullptr;
    const std::string pathUtf8 = configPathUtf8(this->configFile);
    if (!g_key_file_load_from_file(keyFile, pathUtf8.c_str(), G_KEY_FILE_NONE, &error)) {
        // Missing/corrupt both mean defaults; do not break the tree.
        if (error) {
            g_message("XOPP-UI: cannot load \"%s\" (%s); using defaults", pathUtf8.c_str(), error->message);
            g_error_free(error);
        }
        g_key_file_unref(keyFile);
        return false;
    }

    if (g_key_file_has_group(keyFile, "expanded")) {
        gsize count = 0;
        GError* keysError = nullptr;
        gchar** keys = g_key_file_get_keys(keyFile, "expanded", &count, &keysError);
        if (!keys) {
            if (keysError) {
                g_message("XOPP-UI: cannot read [expanded] (%s); starting collapsed", keysError->message);
                g_error_free(keysError);
            }
        } else {
            for (gsize i = 0; i < count; ++i) {
                if (g_key_file_get_boolean(keyFile, "expanded", keys[i], nullptr)) {
                    this->expanded.insert(NotebookColors::unescapeKey(keys[i]));
                }
            }
            g_strfreev(keys);
        }
    }

    if (g_key_file_has_group(keyFile, "dock")) {
        if (g_key_file_has_key(keyFile, "dock", "visible", nullptr)) {
            this->dockVisible = g_key_file_get_boolean(keyFile, "dock", "visible", nullptr) != FALSE;
        }
        if (g_key_file_has_key(keyFile, "dock", "width", nullptr)) {
            const int width = g_key_file_get_integer(keyFile, "dock", "width", nullptr);
            if (width > 0) {
                this->dockWidthPx = std::clamp(width, kMinDockWidth, kMaxDockWidth);
            }
        }
    }

    g_key_file_unref(keyFile);
    g_message("XOPP-UI: load \"%s\" expanded=%zu dockVisible=%d dockWidth=%d", pathUtf8.c_str(),
              this->expanded.size(), this->dockVisible ? 1 : 0, this->dockWidthPx);
    return true;
}

auto NotebookUiState::save() const -> bool {
    GKeyFile* keyFile = g_key_file_new();
    for (const std::string& path: this->expanded) {
        g_key_file_set_string(keyFile, "expanded", NotebookColors::escapeKey(path).c_str(), "1");
    }
    g_key_file_set_comment(keyFile, "expanded", nullptr, kExpandedComment, nullptr);

    g_key_file_set_boolean(keyFile, "dock", "visible", this->dockVisible ? TRUE : FALSE);
    g_key_file_set_integer(keyFile, "dock", "width", this->dockWidthPx);
    g_key_file_set_comment(keyFile, "dock", nullptr, kDockComment, nullptr);

    gsize length = 0;
    GError* error = nullptr;
    gchar* data = g_key_file_to_data(keyFile, &length, &error);
    g_key_file_unref(keyFile);
    if (!data) {
        g_warning("XOPP-UI: cannot serialize UI state: %s", error ? error->message : "unknown error");
        if (error) {
            g_error_free(error);
        }
        return false;
    }

    std::error_code ec;
    fs::create_directories(this->configFile.parent_path(), ec);
    if (ec) {
        g_warning("XOPP-UI: cannot create \"%s\": %s", configPathUtf8(this->configFile.parent_path()).c_str(),
                  ec.message().c_str());
    }

    const std::string configUtf8 = configPathUtf8(this->configFile);
    const std::string tempUtf8 = configUtf8 + ".tmp";
    bool saved = false;
    GError* writeError = nullptr;
    if (g_file_set_contents(tempUtf8.c_str(), data, static_cast<gssize>(length), &writeError)) {
        if (g_rename(tempUtf8.c_str(), configUtf8.c_str()) == 0) {
            saved = true;
        } else {
            g_warning("XOPP-UI: atomic rename to \"%s\" failed (errno=%d); retrying", configUtf8.c_str(), errno);
            g_unlink(tempUtf8.c_str());
            GError* fallbackError = nullptr;
            saved = g_file_set_contents(configUtf8.c_str(), data, static_cast<gssize>(length), &fallbackError) != FALSE;
            if (!saved) {
                g_warning("XOPP-UI: cannot write \"%s\": %s", configUtf8.c_str(),
                          fallbackError ? fallbackError->message : "unknown error");
            }
            if (fallbackError) {
                g_error_free(fallbackError);
            }
        }
    } else {
        g_warning("XOPP-UI: cannot write \"%s\": %s", tempUtf8.c_str(),
                  writeError ? writeError->message : "unknown error");
    }
    if (writeError) {
        g_error_free(writeError);
    }
    g_free(data);
    return saved;
}

auto NotebookUiState::isExpanded(const std::string& normalizedPath) const -> bool {
    return this->expanded.count(normalizedPath) != 0;
}

void NotebookUiState::setExpanded(const std::string& normalizedPath, bool expanded) {
    if (expanded) {
        this->expanded.insert(normalizedPath);
    } else {
        this->expanded.erase(normalizedPath);
    }
}

auto NotebookUiState::expandedPaths() const -> const std::set<std::string>& { return this->expanded; }

auto NotebookUiState::configFilePath() const -> const fs::path& { return this->configFile; }

auto NotebookUiState::isDockVisible() const -> bool { return this->dockVisible; }

void NotebookUiState::setDockVisible(bool visible) { this->dockVisible = visible; }

auto NotebookUiState::dockWidth() const -> int { return this->dockWidthPx; }

void NotebookUiState::setDockWidth(int width) {
    this->dockWidthPx = std::clamp(width, kMinDockWidth, kMaxDockWidth);
}
