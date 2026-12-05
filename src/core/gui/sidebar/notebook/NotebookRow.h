/*
 * Xournal++
 *
 * One row of the notebook dock: notebook/section/page/heading.
 * Every row type is built here so the page tree and the outline cannot grow
 * separate layout code.
 *
 * Structure per row:
 *   GtkListBoxRow
 *     GtkBox (vertical)
 *       GtkBox .lw-row-header          <- hover/selected target
 *         [indent: depth x (8 px + 1 px guide + 15 px)]
 *         [folder chevron 16 px + 8 px gap]
 *         [24 px icon slot or colour tile]
 *         8 px gap
 *         GtkBox (vertical) [title label, optional meta label]
 *         [trailing muted text]
 *         [heading collapse chevron]
 *       GtkRevealer > GtkListBox (folders only; nested rows are separate rows)
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <string>  // for string

#include <gtk/gtk.h>  // for GtkWidget

namespace NotebookRow {

enum class Kind { Notebook, Section, Page, Heading };

struct Spec {
    Kind kind = Kind::Page;
    std::string label;         // title (single line, ellipsized)
    std::string secondLine;    // optional muted second line (page meta)
    std::string tooltip;
    int depth = 0;             // 24 px indent per level, one 1 px guide per level
    int headingLevel = 0;      // 1..3 for Kind::Heading
    bool hasChevron = false;   // folders: left chevron; headings: right collapse chevron
    bool expanded = false;
    std::string iconName;      // themed symbolic icon for the 24 px slot / tile
    int iconSize = 16;         // 16 for page/folder, 18 for H glyphs
    std::string tileClass;     // colour-tile CSS class (V2 folder rows); empty = plain slot
    std::string trailingText;  // right-aligned muted text (folder direct page count)
};

struct Widgets {
    GtkWidget* row = nullptr;
    GtkWidget* header = nullptr;
    GtkWidget* chevron = nullptr;
    GtkWidget* chevronButton = nullptr;
    GtkWidget* tile = nullptr;
    GtkWidget* icon = nullptr;
    GtkWidget* label = nullptr;
    GtkWidget* meta = nullptr;
    GtkWidget* trailing = nullptr;
    GtkWidget* children = nullptr;  // .lw-row-children: sibling of the header
    GtkWidget* revealer = nullptr;
    GtkWidget* childList = nullptr;
};

/// Builds the row widget tree. The caller attaches paths, kinds and signals.
auto create(const Spec& spec) -> Widgets;

}  // namespace NotebookRow
