/*
 * Xournal++
 *
 * Renders a Markdown + KaTeX block to a transparent PNG using a headless Edge/Chromium.
 *
 * The rendered block is inserted as a normal Image element; the Markdown source is kept in a
 * private attribute by the caller so the block can be edited/re-rendered later.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <string>  // for string

class MarkdownRenderer {
public:
    struct Result {
        std::string png;
        int width = 0;   ///< cropped raster width
        int height = 0;  ///< cropped raster height
        int scale = 2;   ///< device scale used for the raster
        std::string error;
    };

    MarkdownRenderer() = delete;

    /**
     * Render Markdown (`$...$` / `$$...$$`) to a transparent PNG.
     *
     * @param markdown source text
     * @param cssWidth content width in CSS pixels (96 dpi reference)
     * @param textColor foreground CSS color, e.g. "#111111"
     * @param scale device scale factor (2 = 2x)
     */
    static auto render(const std::string& markdown, int cssWidth, const std::string& textColor, int scale = 2)
            -> Result;

    /// Start the persistent renderer in the background. Safe to call more than once.
    static void prewarm();

    /// Stop the persistent renderer (called when the application shuts down).
    static void shutdown();

    /// True when the KaTeX assets and a Chromium-based browser are available.
    static bool isAvailable();

    /// Human-readable reason when isAvailable() is false.
    static auto getAvailabilityError() -> std::string;
};
