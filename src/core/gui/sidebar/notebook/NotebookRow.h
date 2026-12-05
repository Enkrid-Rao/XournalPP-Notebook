/*
 * Xournal++
 *
 * One row of the notebook sidebar: notebook/section/page/heading.
 * Every row type is built here so P3 headings cannot grow their own layout.
 *
 * Structure per row:
 *   GtkListBoxRow
 *     GtkBox (vertical)
 *       GtkBox .lw-row-header   <- the 30 px card (baseline, hover/selected target)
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
    std::string label;
    std::string tooltip;
    int indent = 0;             // logical depth in px (0/14/28/42/56)
    int headingLevel = 0;       // 1..3 for Kind::Heading
    bool hasChevron = false;
    bool expanded = false;
    std::string dotClass;       // CSS class registered by SidebarNotebook; empty = no dot
    int dotDiameter = 0;
    std::string pageGlyph;      // stock icon name; empty = no glyph
    std::string leadingIcon;    // themed 16 px folder/notebook icon; empty = no icon
    std::string meta;           // optional muted trailing text
};

struct Widgets {
    GtkWidget* row = nullptr;
    GtkWidget* header = nullptr;
    GtkWidget* chevron = nullptr;
    GtkWidget* chevronButton = nullptr;
    GtkWidget* meta = nullptr;
    GtkWidget* dot = nullptr;
    GtkWidget* glyph = nullptr;
    GtkWidget* icon = nullptr;
    GtkWidget* label = nullptr;
    GtkWidget* children = nullptr;    // .lw-row-children: sibling of .lw-row-header
    GtkWidget* revealer = nullptr;
    GtkWidget* childList = nullptr;
};

/// Builds the row widget tree. The caller attaches paths, kinds and signals.
auto create(const Spec& spec) -> Widgets;

}  // namespace NotebookRow
