/*
 * Xournal++
 *
 * Persistent notebook-dock UI state: expanded folders and dock layout.
 * Stored as <config>/notebook-ui.ini next to the color overrides:
 *   [expanded]
 *   <escaped normalized relative path> = 1
 *   [dock]
 *   visible=true
 *   width=300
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

    /// Loads [expanded] and [dock]; corrupt/missing files fall back to defaults
    /// (all collapsed, dock visible, width 300).
    auto load() -> bool;
    /// Atomically writes both groups (temp + rename, like NotebookColors).
    auto save() const -> bool;

    auto isExpanded(const std::string& normalizedPath) const -> bool;
    void setExpanded(const std::string& normalizedPath, bool expanded);
    auto expandedPaths() const -> const std::set<std::string>&;
    auto configFilePath() const -> const fs::path&;

    static constexpr int kDefaultDockWidth = 300;
    static constexpr int kMinDockWidth = 200;
    static constexpr int kMaxDockWidth = 640;

    auto isDockVisible() const -> bool;
    void setDockVisible(bool visible);
    auto dockWidth() const -> int;
    void setDockWidth(int width);

private:
    fs::path configFile;
    std::set<std::string> expanded;
    bool dockVisible = true;
    int dockWidthPx = kDefaultDockWidth;
};
