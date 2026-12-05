/*
 * Xournal++
 *
 * OneNote-style notebook sidebar page (notebook > section > page > heading)
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <map>     // for map
#include <set>     // for set
#include <string>  // for string
#include <vector>  // for vector

#include <gtk/gtk.h>  // for GtkWidget

#include "filesystem.h"                        // for path
#include "gui/IconNameHelper.h"                // for IconNameHelper
#include "gui/sidebar/AbstractSidebarPage.h"   // for AbstractSidebarPage
#include "model/DocumentChangeType.h"          // for DocumentChangeType

class Control;

/**
 * Sidebar tab holding the notebook -> section -> page tree.
 *
 * P2: the tree is read from the filesystem (root = directory of the current
 * document while navigating inside it) and rendered with nested GtkListBoxes +
 * GtkRevealers. Colors (P2.5) and in-page headings (P3) are not implemented yet.
 */
class SidebarNotebook: public AbstractSidebarPage {
public:
    explicit SidebarNotebook(Control* control);
    ~SidebarNotebook() override = default;

public:
    void enableSidebar() override;
    void disableSidebar() override;

    void layout() override;

    std::string getName() override;
    std::string getIconName() override;
    bool hasData() override;
    GtkWidget* getWidget() override;

public:
    // DocumentListener interface
    void documentChanged(DocumentChangeType type) override;
    void pageSelected(size_t page) override;

private:
    struct FolderRow {
        GtkWidget* row = nullptr;
        GtkWidget* childList = nullptr;
        GtkWidget* revealer = nullptr;
        GtkWidget* chevron = nullptr;
    };

    void rebuild();
    void buildTree();
    void clearTree();
    void applyExpansionState();
    void setTreeVisible(bool visible);
    void updateCurrentRow();
    void openPage(const fs::path& path);
    fs::path currentDocumentPath() const;

    FolderRow createFolderRow(const fs::path& dir, int level);
    GtkWidget* createPageRow(const fs::path& file);

    static std::vector<fs::path> listSubdirectories(const fs::path& dir);
    static std::vector<fs::path> listXoppFiles(const fs::path& dir);

    static void onFolderClicked(GtkButton* button, SidebarNotebook* self);
    static void onRowActivated(GtkListBox* box, GtkListBoxRow* row, SidebarNotebook* self);
    static void onRefreshClicked(GtkButton* button, SidebarNotebook* self);

private:
    GtkWidget* root = nullptr;
    GtkWidget* hint = nullptr;
    GtkWidget* scroll = nullptr;
    GtkWidget* listBox = nullptr;
    GtkWidget* bottomBar = nullptr;
    IconNameHelper iconNameHelper;

    /// Root of the scanned tree. Set from the first document path and kept while
    /// the user navigates inside it, otherwise a file opened from elsewhere resets it.
    fs::path workspaceRoot;
    /// In-memory only (P5 may persist it).
    std::set<std::string> expandedFolders;
    /// path-key -> row; used to highlight the current document.
    std::map<std::string, GtkWidget*> pageRows;
    /// path-key -> revealer/chevron; used to re-apply expansion state after a rebuild.
    std::map<std::string, FolderRow> folderWidgets;
    GtkWidget* selectedRow = nullptr;
    std::string selectedPathKey;

    bool initialExpansionApplied = false;
    bool rebuilding = false;
};
