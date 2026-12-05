#include "NotebookColors.h"

#include <algorithm>     // for replace
#include <cerrno>        // for errno
#include <cmath>         // for pow, round
#include <cstdio>        // for snprintf
#include <exception>     // for exception
#include <set>           // for set
#include <string_view>   // for string_view
#include <utility>       // for move
#include <vector>        // for vector

#include <glib.h>         // for g_warning, g_message
#include <glib/gstdio.h>  // for g_rename, g_unlink

#include "gui/toolbarMenubar/model/ColorPalette.h"  // for Palette (GPL reader, no GTK)
#include "util/StringUtils.h"                      // for char_cast

namespace {

/// Fallback if palettes/xournalpp.gpl cannot be loaded. Also readable on both themes
/// after the render-time contrast adjustment (see adjustForTheme).
constexpr ColorU8 FALLBACK_PALETTE[] = {
        {0x1F, 0x6F, 0xEB},  // blue
        {0x0E, 0x9F, 0x6E},  // green
        {0x8B, 0x5C, 0xF6},  // violet
        {0xD9, 0x77, 0x06},  // amber
        {0xDC, 0x26, 0x26},  // red
        {0x08, 0x91, 0xB2},  // cyan
        {0xDB, 0x27, 0x77},  // pink
        {0x65, 0xA3, 0x0D},  // lime
        {0x4F, 0x46, 0xE5},  // indigo
        {0xB4, 0x53, 0x09},  // brown
};

constexpr ColorU8 WHITE{0xFF, 0xFF, 0xFF};
constexpr ColorU8 BLACK{0x00, 0x00, 0x00};

/**
 * FNV-1a 64.
 *
 * Do NOT replace this with std::hash: its result is not specified to be stable across
 * standard library implementations or versions. A compiler/standard-library upgrade
 * would then silently recolor every notebook (decision 08 §4.2).
 */
auto fnv1a64(std::string_view data) -> uint64_t {
    uint64_t hash = 14695981039346656037ULL;
    for (const unsigned char byte: data) {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
    return hash;
}

auto absoluteUtf8(const fs::path& path) -> std::string {
    std::error_code ec;
    fs::path abs = fs::absolute(path, ec);
    if (ec) {
        abs = path;
    }
    return std::string(char_cast(abs.lexically_normal().u8string()));
}

auto isHexDigit(char c) -> bool {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

auto hexValue(char c) -> int {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    return 10 + (c - 'A');
}

/**
 * Minimal key escaping. GLib 2.90 has no g_key_file_escape_string() (08 §4.1 named a
 * function that does not exist), so we percent-escape only what would break the
 * key=value line: '%', '=', CR/LF/TAB, leading/trailing spaces, and a leading '#'/';'.
 * UTF-8 (Chinese) path components stay readable.
 */
auto escapeKeyImpl(std::string_view key) -> std::string {
    std::string out;
    out.reserve(key.size() + 8);
    for (size_t i = 0; i < key.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(key[i]);
        bool encode = c == '%' || c == '=' || c == '\n' || c == '\r' || c == '\t';
        if (c == ' ' && (i == 0 || i + 1 == key.size())) {
            encode = true;
        }
        if (i == 0 && (c == '#' || c == ';')) {
            encode = true;
        }
        if (encode) {
            char buffer[4];
            std::snprintf(buffer, sizeof(buffer), "%%%02X", static_cast<unsigned int>(c));
            out += buffer;
        } else {
            out += static_cast<char>(c);
        }
    }
    return out;
}

auto unescapeKeyImpl(std::string_view key) -> std::string {
    std::string out;
    out.reserve(key.size());
    for (size_t i = 0; i < key.size(); ++i) {
        if (key[i] == '%' && i + 2 < key.size() && isHexDigit(key[i + 1]) && isHexDigit(key[i + 2])) {
            const int value = (hexValue(key[i + 1]) << 4) | hexValue(key[i + 2]);
            out += static_cast<char>(value);
            i += 2;
        } else {
            out += key[i];
        }
    }
    return out;
}

auto parseHexColor(const std::string& value) -> std::optional<ColorU8> {
    unsigned int rgb = 0;
    if (value.size() != 7 || value[0] != '#' || std::sscanf(value.c_str() + 1, "%06x", &rgb) != 1) {
        return std::nullopt;
    }
    return ColorU8(static_cast<uint8_t>((rgb >> 16U) & 0xFFU), static_cast<uint8_t>((rgb >> 8U) & 0xFFU),
                   static_cast<uint8_t>(rgb & 0xFFU));
}

auto srgbToLinear(uint8_t channel) -> double {
    const double value = static_cast<double>(channel) / 255.0;
    return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}

auto relativeLuminance(ColorU8 color) -> double {
    return 0.2126 * srgbToLinear(color.red) + 0.7152 * srgbToLinear(color.green) +
           0.0722 * srgbToLinear(color.blue);
}

auto mix(ColorU8 from, ColorU8 to, double amount) -> ColorU8 {
    const auto channel = [amount](uint8_t a, uint8_t b) -> uint8_t {
        return static_cast<uint8_t>(std::lround(static_cast<double>(a) + (static_cast<double>(b) - a) * amount));
    };
    return ColorU8(channel(from.red, to.red), channel(from.green, to.green), channel(from.blue, to.blue));
}

auto pathExists(const fs::path& path) -> bool {
    std::error_code ec;
    return fs::exists(path, ec);
}

}  // namespace

NotebookColors::NotebookColors(fs::path configFile, fs::path paletteFile):
        configFile(std::move(configFile)), paletteFile(std::move(paletteFile)) {
    this->loadPalette();
    this->loadOverrides();
    g_message("XOPP-COLORS: config=\"%s\" overrides=%zu", absoluteUtf8(this->configFile).c_str(),
              this->overrides.size());
}

void NotebookColors::loadPalette() {
    this->palette.clear();
    this->paletteLabel = "embedded fallback";

    size_t rawCount = 0;
    try {
        // Plain C++ parser, no GTK: Palette::load() only throws on bad input.
        // We intentionally never call parseErrorDialog() (would open a modal dialog).
        Palette gpl(this->paletteFile);
        gpl.load();
        rawCount = gpl.size();
        for (size_t i = 0; i < gpl.size(); ++i) {
            const Color color = gpl.getColorAt(i).getColor();
            const auto maxChannel = std::max({color.red, color.green, color.blue});
            const auto minChannel = std::min({color.red, color.green, color.blue});
            // White/gray/black entries cannot stay distinguishable on both themes after the
            // render-time contrast correction (white and gray converge), so only chromatic
            // palette entries are used as identity colors. The GPL file is still the source.
            if (static_cast<int>(maxChannel) - static_cast<int>(minChannel) >= 40) {
                this->palette.emplace_back(color.red, color.green, color.blue);
            }
        }
        if (!this->palette.empty()) {
            this->paletteLabel = absoluteUtf8(this->paletteFile) + " (chromatic " +
                                 std::to_string(this->palette.size()) + "/" + std::to_string(rawCount) + ")";
        }
    } catch (const std::exception& e) {
        g_warning("XOPP-COLORS: cannot load palette \"%s\": %s; using embedded fallback",
                  absoluteUtf8(this->paletteFile).c_str(), e.what());
    }

    if (this->palette.size() < 5) {
        this->palette.clear();
        for (const ColorU8& color: FALLBACK_PALETTE) {
            this->palette.push_back(color);
        }
        this->paletteLabel = "embedded fallback (GPL palette unusable)";
    }

    g_message("XOPP-COLORS: palette source=\"%s\" size=%zu", this->paletteLabel.c_str(), this->palette.size());
}

void NotebookColors::loadOverrides() {
    this->overrides.clear();

    if (!pathExists(this->configFile)) {
        return;  // first run: all colors derived
    }

    const std::string configUtf8 = absoluteUtf8(this->configFile);
    GKeyFile* keyFile = g_key_file_new();
    GError* error = nullptr;
    if (!g_key_file_load_from_file(keyFile, configUtf8.c_str(), G_KEY_FILE_NONE, &error)) {
        g_warning("XOPP-COLORS: cannot read \"%s\": %s; all colors fall back to hash derivation", configUtf8.c_str(),
                  error ? error->message : "unknown error");
        if (error) {
            g_error_free(error);
        }
        g_key_file_unref(keyFile);
        return;
    }

    gsize keyCount = 0;
    GError* keysError = nullptr;
    gchar** keys = g_key_file_get_keys(keyFile, "colors", &keyCount, &keysError);
    if (!keys) {
        if (keysError) {
            g_warning("XOPP-COLORS: no usable [colors] group in \"%s\": %s", configUtf8.c_str(), keysError->message);
            g_error_free(keysError);
        }
        g_key_file_unref(keyFile);
        return;
    }

    for (gsize i = 0; i < keyCount; ++i) {
        const std::string key = unescapeKeyImpl(keys[i]);
        gchar* rawValue = g_key_file_get_string(keyFile, "colors", keys[i], nullptr);
        if (!rawValue) {
            continue;
        }
        const std::optional<ColorU8> color = parseHexColor(rawValue);
        if (!color) {
            g_warning("XOPP-COLORS: ignoring invalid color \"%s\" for \"%s\" (expected #RRGGBB)", rawValue, key.c_str());
        } else {
            this->overrides[key] = *color;
        }
        g_free(rawValue);
    }
    g_strfreev(keys);
    g_key_file_unref(keyFile);
}

auto NotebookColors::saveOverrides() const -> bool {
    GKeyFile* keyFile = g_key_file_new();
    for (const auto& [path, color]: this->overrides) {
        g_key_file_set_string(keyFile, "colors", escapeKeyImpl(path).c_str(), colorToHex(color).c_str());
    }

    gsize length = 0;
    GError* error = nullptr;
    gchar* data = nullptr;
    if (this->overrides.empty()) {
        // An empty GKeyFile serializes to zero bytes and would log "no [colors] group" on the
        // next load. Keep a valid, self-describing file instead.
        const std::string emptyFile =
                "# Manual notebook/section color overrides. Delete an entry to restore the derived color.\n"
                "[colors]\n";
        data = g_strndup(emptyFile.c_str(), emptyFile.size());
        length = emptyFile.size();
    } else {
        // The comment must be set after the group exists, otherwise GKeyFile drops it.
        g_key_file_set_comment(keyFile, "colors", nullptr,
                               "Manual notebook/section color overrides. Delete an entry to restore the derived color.",
                               nullptr);
        data = g_key_file_to_data(keyFile, &length, &error);
    }
    g_key_file_unref(keyFile);
    if (!data) {
        g_warning("XOPP-COLORS: cannot serialize overrides: %s", error ? error->message : "unknown error");
        if (error) {
            g_error_free(error);
        }
        return false;
    }

    std::error_code ec;
    fs::create_directories(this->configFile.parent_path(), ec);
    if (ec) {
        g_warning("XOPP-COLORS: cannot create \"%s\": %s", absoluteUtf8(this->configFile.parent_path()).c_str(),
                  ec.message().c_str());
    }

    const std::string configUtf8 = absoluteUtf8(this->configFile);
    const std::string tempUtf8 = configUtf8 + ".tmp";
    bool saved = false;

    GError* writeError = nullptr;
    if (g_file_set_contents(tempUtf8.c_str(), data, static_cast<gssize>(length), &writeError)) {
        // Atomic replace. g_rename() is backed by the platform rename; if the destination
        // exists and the platform refuses to replace it, fall back to g_file_set_contents()
        // (GLib writes a temporary file and replaces) so a manual override is never lost.
        if (g_rename(tempUtf8.c_str(), configUtf8.c_str()) == 0) {
            saved = true;
        } else {
            g_warning("XOPP-COLORS: atomic rename to \"%s\" failed (errno=%d); retrying with g_file_set_contents",
                      configUtf8.c_str(), errno);
            g_unlink(tempUtf8.c_str());
            GError* fallbackError = nullptr;
            saved = g_file_set_contents(configUtf8.c_str(), data, static_cast<gssize>(length), &fallbackError) != FALSE;
            if (!saved) {
                g_warning("XOPP-COLORS: cannot write \"%s\": %s", configUtf8.c_str(),
                          fallbackError ? fallbackError->message : "unknown error");
            }
            if (fallbackError) {
                g_error_free(fallbackError);
            }
        }
    } else {
        g_warning("XOPP-COLORS: cannot write \"%s\": %s", tempUtf8.c_str(),
                  writeError ? writeError->message : "unknown error");
    }
    if (writeError) {
        g_error_free(writeError);
    }
    g_free(data);
    return saved;
}

auto NotebookColors::resolveSiblingGroup(const std::vector<std::string>& normalizedPaths) -> std::vector<ColorU8> {
    std::vector<ColorU8> result(normalizedPaths.size());
    std::vector<bool> fixed(normalizedPaths.size(), false);
    std::set<size_t> usedSlots;

    if (this->palette.empty()) {
        return result;
    }

    // Manual overrides are fixed. If an override happens to equal a palette color, reserve
    // its slot so a derived sibling cannot land on the same color.
    for (size_t i = 0; i < normalizedPaths.size(); ++i) {
        const auto it = this->overrides.find(normalizedPaths[i]);
        if (it == this->overrides.end()) {
            continue;
        }
        result[i] = it->second;
        fixed[i] = true;
        for (size_t slot = 0; slot < this->palette.size(); ++slot) {
            const ColorU8& candidate = this->palette[slot];
            if (candidate.red == it->second.red && candidate.green == it->second.green &&
                candidate.blue == it->second.blue) {
                usedSlots.insert(slot);
                break;
            }
        }
    }

    for (size_t i = 0; i < normalizedPaths.size(); ++i) {
        if (fixed[i]) {
            continue;
        }
        const std::string& path = normalizedPaths[i];
        size_t slot = static_cast<size_t>(fnv1a64(path) % this->palette.size());
        uint64_t attempt = 1;
        while (usedSlots.count(slot) != 0) {
            const std::string probe = path + "#" + std::to_string(attempt);
            slot = static_cast<size_t>(fnv1a64(probe) % this->palette.size());
            ++attempt;
        }
        usedSlots.insert(slot);
        result[i] = this->palette[slot];
    }
    return result;
}

auto NotebookColors::hasOverride(const std::string& normalizedPath) const -> bool {
    return this->overrides.count(normalizedPath) != 0;
}

auto NotebookColors::overrideColor(const std::string& normalizedPath) const -> std::optional<ColorU8> {
    const auto it = this->overrides.find(normalizedPath);
    if (it == this->overrides.end()) {
        return std::nullopt;
    }
    return it->second;
}

auto NotebookColors::setOverride(const std::string& normalizedPath, ColorU8 color) -> bool {
    this->overrides[normalizedPath] = color;
    const bool saved = this->saveOverrides();
    if (!saved) {
        g_warning("XOPP-COLORS: override for \"%s\" kept in memory only (write failed)", normalizedPath.c_str());
    }
    return saved;
}

auto NotebookColors::clearOverride(const std::string& normalizedPath) -> bool {
    const bool existed = this->overrides.erase(normalizedPath) != 0;
    if (!this->saveOverrides()) {
        g_warning("XOPP-COLORS: could not persist removal of override for \"%s\"", normalizedPath.c_str());
    }
    return existed;
}

auto NotebookColors::paletteSize() const -> size_t { return this->palette.size(); }

auto NotebookColors::paletteSource() const -> const std::string& { return this->paletteLabel; }

auto NotebookColors::configFilePath() const -> const fs::path& { return this->configFile; }

auto NotebookColors::overrideCount() const -> size_t { return this->overrides.size(); }

auto NotebookColors::normalizeRelativePath(const fs::path& root, const fs::path& folder) -> std::string {
    std::error_code ec;
    fs::path relative = fs::relative(folder, root, ec);
    if (ec || relative.empty()) {
        relative = folder.filename();
    }
    std::string out(char_cast(relative.u8string()));
    std::replace(out.begin(), out.end(), '\\', '/');
#ifdef _WIN32
    for (char& c: out) {
        c = static_cast<char>(g_ascii_tolower(static_cast<guchar>(c)));
    }
#endif
    return out;
}

auto NotebookColors::escapeKey(std::string_view key) -> std::string { return escapeKeyImpl(key); }
auto NotebookColors::unescapeKey(std::string_view key) -> std::string { return unescapeKeyImpl(key); }
auto NotebookColors::colorToHex(ColorU8 color) -> std::string {
    char buffer[8];
    std::snprintf(buffer, sizeof(buffer), "#%02X%02X%02X", static_cast<unsigned int>(color.red),
                  static_cast<unsigned int>(color.green), static_cast<unsigned int>(color.blue));
    return buffer;
}

auto NotebookColors::colorToCss(ColorU8 color) -> std::string {
    char buffer[8];
    std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", static_cast<unsigned int>(color.red),
                  static_cast<unsigned int>(color.green), static_cast<unsigned int>(color.blue));
    return buffer;
}

auto NotebookColors::contrastRatio(ColorU8 a, ColorU8 b) -> double {
    const double luminanceA = relativeLuminance(a);
    const double luminanceB = relativeLuminance(b);
    const double lighter = std::max(luminanceA, luminanceB);
    const double darker = std::min(luminanceA, luminanceB);
    return (lighter + 0.05) / (darker + 0.05);
}

auto NotebookColors::blend(ColorU8 fg, ColorU8 bg, double alpha) -> ColorU8 {
    return mix(bg, fg, std::clamp(alpha, 0.0, 1.0));
}

auto NotebookColors::adjustForTheme(ColorU8 color, ColorU8 background, bool darkTheme) -> ColorU8 {
    // Render-only: dark themes always get the ~15% lightening from 07 §5.5, then both themes
    // are corrected in steps until the 3:1 contrast floor is met. The stored/derived value
    // is never changed.
    ColorU8 adjusted = darkTheme ? mix(color, WHITE, 0.15) : color;
    for (int step = 0; step < 8 && contrastRatio(adjusted, background) < 3.0; ++step) {
        adjusted = darkTheme ? mix(adjusted, WHITE, 0.15) : mix(adjusted, BLACK, 0.15);
    }
    return adjusted;
}
