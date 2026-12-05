/*
 * Xournal++
 *
 * Persistent notebook-sidebar UI state (P5): expanded folder paths only.
 * Stored as <config>/notebook-ui.ini next to the color overrides:
 *   [expanded]
 *   <escaped normalized relative path> = 1
 *
 * No scroll position is persisted in P5.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <set>     // for set
#include <string>  // for string

#include "filesystem.h"  // for path

class NotebookUiState {
public:
    explicit NotebookUiState(fs::path configFile);

    /// Loads [expanded]; corrupt/missing files are treated as "all collapsed".
    auto load() -> bool;
    /// Atomically writes the current set (temp + rename, like NotebookColors).
    auto save() const -> bool;

    auto isExpanded(const std::string& normalizedPath) const -> bool;
    void setExpanded(const std::string& normalizedPath, bool expanded);
    auto expandedPaths() const -> const std::set<std::string>&;
    auto configFilePath() const -> const fs::path&;

private:
    fs::path configFile;
    std::set<std::string> expanded;
};
