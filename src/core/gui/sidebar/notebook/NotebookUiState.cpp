#include "NotebookUiState.h"

#include <cerrno>   // for errno
#include <utility>  // for move

#include <glib.h>
#include <glib/gstdio.h>  // for g_rename, g_unlink

#include "NotebookColors.h"  // for escapeKey()/unescapeKey() (single shared path)
#include "util/StringUtils.h"  // for char_cast

namespace {

auto configPathUtf8(const fs::path& path) -> std::string { return std::string(char_cast(path.u8string())); }

}  // namespace

NotebookUiState::NotebookUiState(fs::path configFile): configFile(std::move(configFile)) {}

auto NotebookUiState::load() -> bool {
    this->expanded.clear();
    GKeyFile* keyFile = g_key_file_new();
    GError* error = nullptr;
    const std::string pathUtf8 = configPathUtf8(this->configFile);
    if (!g_key_file_load_from_file(keyFile, pathUtf8.c_str(), G_KEY_FILE_NONE, &error)) {
        // Missing/corrupt both mean "all collapsed"; do not break the tree.
        if (error) {
            g_message("XOPP-UI: cannot load \"%s\" (%s); starting collapsed", pathUtf8.c_str(), error->message);
            g_error_free(error);
        }
        g_key_file_unref(keyFile);
        return false;
    }
    if (!g_key_file_has_group(keyFile, "expanded")) {
        g_key_file_unref(keyFile);
        return true;
    }
    gsize count = 0;
    GError* keysError = nullptr;
    gchar** keys = g_key_file_get_keys(keyFile, "expanded", &count, &keysError);
    if (!keys) {
        if (keysError) {
            g_message("XOPP-UI: cannot read [expanded] (%s); starting collapsed", keysError->message);
            g_error_free(keysError);
        }
        g_key_file_unref(keyFile);
        return false;
    }
    for (gsize i = 0; i < count; ++i) {
        if (g_key_file_get_boolean(keyFile, "expanded", keys[i], nullptr)) {
            this->expanded.insert(NotebookColors::unescapeKey(keys[i]));
        }
    }
    g_strfreev(keys);
    g_key_file_unref(keyFile);
    return true;
}

auto NotebookUiState::save() const -> bool {
    GKeyFile* keyFile = g_key_file_new();
    for (const std::string& path: this->expanded) {
        g_key_file_set_string(keyFile, "expanded", NotebookColors::escapeKey(path).c_str(), "1");
    }

    gsize length = 0;
    GError* error = nullptr;
    gchar* data = nullptr;
    if (this->expanded.empty()) {
        const std::string emptyFile =
                "# Expanded notebook folders. Delete this file to start with everything collapsed.\n"
                "[expanded]\n";
        data = g_strndup(emptyFile.c_str(), emptyFile.size());
        length = emptyFile.size();
    } else {
        g_key_file_set_comment(keyFile, "expanded", nullptr,
                               "Expanded notebook folders. Delete this file to start with everything collapsed.",
                               nullptr);
        data = g_key_file_to_data(keyFile, &length, &error);
    }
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
