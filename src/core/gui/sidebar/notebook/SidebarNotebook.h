/*
 * Xournal++
 *
 * OneNote-style notebook sidebar page (notebook > section > page > heading)
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <map>     // for map
#include <memory>  // for unique_ptr
#include <set>     // for set
#include <string>  // for string
#include <vector>  // for vector

#include <gtk/gtk.h>  // for GtkWidget, GdkEventButton

#include "filesystem.h"                       // for path
#include "gui/IconNameHelper.h"               // for IconNameHelper
#include "gui/sidebar/AbstractSidebarPage.h"  // for AbstractSidebarPage
#include "gui/sidebar/notebook/NotebookColors.h"  // for NotebookColors
#include "model/DocumentChangeType.h"         // for DocumentChangeType

class Control;

/**
 * Sidebar tab holding the notebook -> section -> page tree.
 *
 * P2: filesystem tree with nested GtkListBoxes + GtkRevealers.
 * P2.5: hash-derived colors (NotebookColors) rendered as GtkImage dots, with a
 *       right-click menu to override/reset one folder at a time.
 * P3: in-page headings are not implemented yet.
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
    void updateThemeColors();
    void updateCurrentRow();
    void openPage(const fs::path& path);
    fs::path currentDocumentPath() const;
    auto folderRelativeKey(const fs::path& folder) const -> std::string;

    FolderRow createFolderRow(const fs::path& dir, int level, ColorU8 color, const std::string& relativeKey);
    GtkWidget* createPageRow(const fs::path& file, int indent);
    GtkWidget* createColorDot(ColorU8 color, int diameter);
    void ensureDotCssClass(const std::string& cssClass, ColorU8 renderedColor, int diameter, GtkWidget* dot);
    void showFolderMenu(GtkWidget* row, GdkEventButton* event);
    void changeColorFor(const fs::path& folder, ColorU8 currentColor);
    void resetColorFor(const fs::path& folder);

    static std::vector<fs::path> listSubdirectories(const fs::path& dir);
    static std::vector<fs::path> listXoppFiles(const fs::path& dir);

    static void onFolderClicked(GtkButton* button, SidebarNotebook* self);
    static gboolean onFolderButtonPress(GtkWidget* widget, GdkEventButton* event, SidebarNotebook* self);
    static void onRowActivated(GtkListBox* box, GtkListBoxRow* row, SidebarNotebook* self);
    static void onRefreshClicked(GtkButton* button, SidebarNotebook* self);
    static void onChangeColorActivated(GtkMenuItem* item, SidebarNotebook* self);
    static void onResetColorActivated(GtkMenuItem* item, SidebarNotebook* self);

private:
    GtkWidget* root = nullptr;
    GtkWidget* hint = nullptr;
    GtkWidget* scroll = nullptr;
    GtkWidget* listBox = nullptr;
    GtkWidget* bottomBar = nullptr;
    IconNameHelper iconNameHelper;
    std::unique_ptr<NotebookColors> colors;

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

    /// Theme data captured once per rebuild; used only for rendering dots.
    ColorU8 sidebarBackground{0xF6, 0xF6, 0xF6};
    bool darkTheme = false;

    /// CSS classes already installed (rendered color + diameter -> class).
    std::set<std::string> dotCssClasses;

    bool initialExpansionApplied = false;
    bool rebuilding = false;
};
