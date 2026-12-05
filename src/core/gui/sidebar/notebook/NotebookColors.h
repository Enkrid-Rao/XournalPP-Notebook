/*
 * Xournal++
 *
 * Hash-derived notebook/section colors, plus the manual override store.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstdint>  // for uint8_t
#include <map>      // for map
#include <optional> // for optional
#include <string>   // for string
#include <string_view>  // for string_view
#include <vector>   // for vector

#include "filesystem.h"  // for path

#include "util/Color.h"  // for ColorU8

/**
 * Color model for the notebook tree (decision 08 / 01 D6 revision).
 *
 * Default colors are a pure function of the normalized relative path:
 *   h = FNV-1a 64 (UTF-8 bytes of the path)
 *   slot = h % palette.size()
 *   on a same-level collision: probe fnv1a(path + "#" + attempt), attempt = 1, 2, ...
 * Nothing is stored for derived colors; only manual overrides go to
 * <config>/notebook-colors.ini (GKeyFile, flat [colors] group).
 *
 * The class deliberately has no GTK widget logic: SidebarNotebook owns the
 * GtkImage/GtkCssProvider rendering. Colors passed to the UI are still the
 * stored/derived values; adjustForTheme() is a render-only transformation.
 */
class NotebookColors {
public:
    NotebookColors(fs::path configFile, fs::path paletteFile);

    /// Resolves one sibling group (notebooks of the root, or sections of one notebook).
    /// @param normalizedPaths output of normalizeRelativePath(), in display order.
    auto resolveSiblingGroup(const std::vector<std::string>& normalizedPaths) -> std::vector<ColorU8>;

    auto hasOverride(const std::string& normalizedPath) const -> bool;
    auto overrideColor(const std::string& normalizedPath) const -> std::optional<ColorU8>;
    auto setOverride(const std::string& normalizedPath, ColorU8 color) -> bool;
    auto clearOverride(const std::string& normalizedPath) -> bool;

    auto paletteSize() const -> size_t;
    auto paletteSource() const -> const std::string&;
    auto configFilePath() const -> const fs::path&;
    auto overrideCount() const -> size_t;

    /// Relative path with '/' separators, ASCII-lowercased on Windows (08 §4.1/§5).
    static auto normalizeRelativePath(const fs::path& root, const fs::path& folder) -> std::string;

    /// Shared GKeyFile key escaping (also used by NotebookUiState; 08 §4.1).
    static auto escapeKey(std::string_view key) -> std::string;
    static auto unescapeKey(std::string_view key) -> std::string;

    static auto colorToHex(ColorU8 color) -> std::string;
    static auto colorToCss(ColorU8 color) -> std::string;
    static auto contrastRatio(ColorU8 a, ColorU8 b) -> double;

    /// Alpha-composites fg over bg in sRGB (render-only). GTK3 CSS has no color-mix(),
    /// so tile/wash shades are precomputed by the sidebar.
    static auto blend(ColorU8 fg, ColorU8 bg, double alpha) -> ColorU8;

    /// Render-time-only contrast adjustment. The stored/derived color is untouched (07 §5.5).
    static auto adjustForTheme(ColorU8 color, ColorU8 background, bool darkTheme) -> ColorU8;

private:
    void loadPalette();
    void loadOverrides();
    auto saveOverrides() const -> bool;

private:
    fs::path configFile;
    fs::path paletteFile;
    std::vector<ColorU8> palette;
    std::string paletteLabel;
    std::map<std::string, ColorU8> overrides;
};
