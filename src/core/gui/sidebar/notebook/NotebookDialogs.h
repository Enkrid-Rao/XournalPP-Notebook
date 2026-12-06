/*
 * Xournal++
 *
 * GTK dialogs used by the notebook dock (open notebook, new section, new page).
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <string>  // for string

#include <gtk/gtk.h>  // for GtkWindow

#include "filesystem.h"  // for fs

namespace NotebookDialogs {

struct NewPageRequest {
    enum class Mode { Blank, Copy, Pdf };

    Mode mode = Mode::Blank;
    std::string name;  ///< blank mode: base name (without .xopp)
    fs::path source;   ///< copy mode: existing .xopp
    fs::path pdf;      ///< pdf mode: source PDF
};

/// Folder chooser (SELECT_FOLDER). Returns true and an absolute path when accepted.
auto chooseNotebookDirectory(GtkWindow* parent, fs::path* out) -> bool;

/// Folder chooser for an existing section directory, starting inside the notebook.
auto chooseSectionDirectory(GtkWindow* parent, const fs::path& notebook, fs::path* out) -> bool;

/// Name dialog for a new section. Validates with NotebookFs::validateName.
auto askSectionName(GtkWindow* parent, const std::string& notebookName, std::string* out) -> bool;

/// Rename dialog (page/section/notebook). Validates with NotebookFs::validateName.
auto askRename(GtkWindow* parent, const std::string& title, const std::string& currentName, std::string* out)
        -> bool;

/// Dialog with the two page modes (blank / copy existing). Validates before accepting.
auto askNewPage(GtkWindow* parent, const fs::path& folder, NewPageRequest* out) -> bool;

/// "Remove from list" confirmation; explicitly states that no file is deleted.
auto confirmRemoveNotebook(GtkWindow* parent, const fs::path& path) -> bool;

/// "Remove section from notebook" confirmation; only the record is removed.
auto confirmRemoveSection(GtkWindow* parent, const fs::path& path) -> bool;

/// "Delete page file" confirmation; the file is moved to the recycle bin.
auto confirmDeletePage(GtkWindow* parent, const fs::path& path) -> bool;

/// Wallet for filesystem/dialog errors.
void showError(GtkWindow* parent, const std::string& title, const std::string& message);

}  // namespace NotebookDialogs
