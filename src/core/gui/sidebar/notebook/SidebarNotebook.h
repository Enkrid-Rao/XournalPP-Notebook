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

#include "filesystem.h"                           // for path
#include "gui/IconNameHelper.h"                   // for IconNameHelper
#include "gui/sidebar/AbstractSidebarPage.h"      // for AbstractSidebarPage
#include "gui/sidebar/notebook/NotebookColors.h"  // for NotebookColors
#include "gui/sidebar/notebook/NotebookUiState.h"  // for NotebookUiState
#include "model/DocumentChangeType.h"             // for DocumentChangeType

class Control;

/**
 * Sidebar tab holding the notebook -> section -> page tree.
 *
 * P2.7: one row factory (NotebookRow), a scoped card CSS system, header/footer.
 * P3: in-page heading outline below the tree.
 */
class SidebarNotebook: public AbstractSidebarPage {
public:
    explicit SidebarNotebook(Control* control);
    ~SidebarNotebook() override;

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
    void pageChanged(size_t page) override;

private:
    struct FolderRow {
        GtkWidget* row = nullptr;
        GtkWidget* childList = nullptr;
        GtkWidget* revealer = nullptr;
        GtkWidget* chevron = nullptr;
    };

    void initUi();
    /// Rebuild when the document's file path changes. DocumentChangeType has no SAVED
    /// value, so a document that gains a path on its first save is otherwise never noticed.
    void checkDocumentPathChanged();
    static gboolean onRootPollTick(gpointer data);
    void rebuildThemeCss(bool dark);
    void rebuild();
    void buildTree();
    void clearTree();
    void applyExpansionState();
    void setTreeVisible(bool visible);
    void setTreeCollapsed(bool collapsed);
    void updateThemeColors();
    void updateCurrentRow();
    void updateHeaderAndFooter();
    void refreshHeadings();
    void scheduleSearch();
    int logRowMetrics(const char* tag);
    int countSelectedHeaders() const;
    struct HeadingRowInfo {
        double y;
        int level;
        int depth;
        double parentY;
    };
    std::vector<HeadingRowInfo> collectHeadingRowInfos() const;
    int countVisibleHeadingRows() const;
    GtkWidget* findFirstHeadingRow(int level) const;
    bool syntheticClick(GtkWidget* widget);
    void setHeadingExpanded(GtkWidget* row, bool expanded);
    void toggleHeadingRow(GtkWidget* row);
    void connectHeadingListKeys(GtkWidget* list);
    static gboolean onHeadingChevronPressed(GtkWidget* widget, GdkEventButton* event, SidebarNotebook* self);
    static gboolean onHeadingKeyPress(GtkWidget* list, GdkEventKey* event, SidebarNotebook* self);
    void loadExpansionState();
    void saveExpansionState();
    void scheduleExpansionSave();
    static gboolean onExpansionSaveTick(gpointer data);
    void performA3Edit();
    static gboolean a3EditTick(gpointer data);
    void updateMetaVisibility(int width);
    static void onRootSizeAllocate(GtkWidget* widget, GdkRectangle* allocation, SidebarNotebook* self);
    void applySearchFilter();
    void clearSearchFilter();
    void focusSearchEntry();
    static void onSearchChanged(GtkSearchEntry* entry, SidebarNotebook* self);
    static gboolean onSearchDebounce(gpointer data);
    static gboolean onSearchKeyPress(GtkWidget* widget, GdkEventKey* event, SidebarNotebook* self);
    static void onSearchAccel(GtkAccelGroup* group, GObject* acceleratable, guint keyval, GdkModifierType modifier,
                              SidebarNotebook* self);
    static gboolean selfTestSearchPerfTick(gpointer data);
    void jumpToHeading(GtkWidget* row, double* expectedOut = nullptr, double* actualOut = nullptr,
                       size_t* currentOut = nullptr);
    void activateRow(GtkWidget* row);
    void openPage(const fs::path& path);
    fs::path currentDocumentPath() const;
    auto folderRelativeKey(const fs::path& folder) const -> std::string;

    FolderRow createFolderRow(const fs::path& dir, int level, ColorU8 color, const std::string& relativeKey);
    GtkWidget* createPageRow(const fs::path& file, int indent);
    GtkWidget* createColorDot(ColorU8 color, int diameter);
    auto registerDotClass(ColorU8 color, int diameter) -> std::string;
    void applyDotClass(GtkWidget* dot, ColorU8 color, int diameter);
    void applyDotProvider(GtkWidget* dot, const std::string& cssClass);
    void attachThemeProvider(GtkWidget* widget);
    void toggleFolderRow(GtkWidget* row);
    void showFolderMenu(GtkWidget* row, GdkEventButton* event);
    void changeColorFor(const fs::path& folder, ColorU8 currentColor);
    void applyManualOverride(const fs::path& folder, ColorU8 color);
    void resetColorFor(const fs::path& folder);

    static std::vector<fs::path> listSubdirectories(const fs::path& dir);
    static std::vector<fs::path> listXoppFiles(const fs::path& dir);

    static void onRowActivated(GtkListBox* box, GtkListBoxRow* row, SidebarNotebook* self);
    static gboolean onRowButtonPress(GtkWidget* row, GdkEventButton* event, SidebarNotebook* self);
    static void onRefreshClicked(GtkButton* button, SidebarNotebook* self);
    static void onHeaderCollapseClicked(GtkButton* button, SidebarNotebook* self);
    static void onChangeColorActivated(GtkMenuItem* item, SidebarNotebook* self);
    static void onResetColorActivated(GtkMenuItem* item, SidebarNotebook* self);

    static gboolean selfTestTick(gpointer data);
    static gboolean selfTestStart(gpointer data);
    static gboolean hoverCleanupTick(gpointer data);
    void runSelfTestStep();

private:
    GtkWidget* root = nullptr;
    GtkWidget* header = nullptr;
    GtkWidget* headerDot = nullptr;
    GtkWidget* headerLabel = nullptr;
    GtkWidget* headerCollapseButton = nullptr;
    GtkWidget* notebooksLabel = nullptr;
    GtkWidget* searchEntry = nullptr;
    GtkWidget* searchResultsLabel = nullptr;
    GtkWidget* hint = nullptr;
    GtkWidget* scroll = nullptr;
    GtkWidget* content = nullptr;
    GtkWidget* listBox = nullptr;
    GtkWidget* headingSection = nullptr;
    GtkWidget* headingList = nullptr;
    GtkWidget* headingEmpty = nullptr;
    GtkWidget* footer = nullptr;
    GtkWidget* itemCountLabel = nullptr;

    IconNameHelper iconNameHelper;
    std::unique_ptr<NotebookColors> colors;
    std::unique_ptr<NotebookUiState> uiState;
    GtkCssProvider* themeProvider = nullptr;
    std::map<std::string, GtkCssProvider*> dotProviders;

    /// Root of the scanned tree. Set from the first document path and kept while
    /// the user navigates inside it, otherwise a file opened from elsewhere resets it.
    fs::path workspaceRoot;
    /// In-memory only (P5 may persist it).
    std::set<std::string> expandedFolders;
    /// path-key -> row; used to highlight the current document.
    std::map<std::string, GtkWidget*> pageRows;
    std::vector<GtkWidget*> metaLabels;
    bool metaVisible = true;
    /// path-key -> row widgets; used to re-apply expansion state after a rebuild.
    std::map<std::string, FolderRow> folderWidgets;
    GtkWidget* selectedRow = nullptr;
    std::string selectedPathKey;

    /// Theme data captured once per rebuild; used only for rendering dots.
    ColorU8 sidebarBackground{0xF6, 0xF6, 0xF6};
    bool darkTheme = false;
    bool cssDarkBuilt = false;

    /// Rendered-color CSS classes already installed (attached to our own style context).
    std::set<std::string> dotCssClasses;

    int folderCount = 0;
    int pageCount = 0;
    fs::path uiStateRoot;
    guint expansionSaveSource = 0;
    guint rootPollSource = 0;
    fs::path lastDocPath;
    bool rebuilding = false;
    bool treeCollapsed = false;

    /// Env-driven self-test (P3); never runs without XOPP_NOTEBOOK_SELFTEST.
    std::string selfTestMode;
    int selfTestStep = 0;
    int selfTestWait = 0;
    int selfTestPass = 0;
    int selfTestFail = 0;
    fs::path selfTestPagePath;
    fs::path selfTestFolderPath;
    size_t selfTestHeadingPage = 0;
    bool sideEffectLogged = false;
    bool jumpingToHeading = false;
    GtkWidget* hoverFolderHeader = nullptr;
    GtkWidget* hoverHeadingHeader = nullptr;

    /// P5 search state. The debounce timer is cancelled in the destructor.
    GtkAccelGroup* searchAccelGroup = nullptr;
    guint searchDebounceSource = 0;
    std::string searchQuery;
    bool searchActive = false;
    int searchMatchCount = 0;
    int lastSearchMs = 0;
    int lastPitchMin = -1;
    int lastPitchMax = -1;
    int lastPitchRows = 0;
    bool searchTestNotebookExpanded = false;
    bool searchTestSectionExpanded = false;
    int a3EditsRemaining = 0;
    int a3EditIntervalMs = 3000;
    int a3EditIndex = 0;
    std::map<double, bool> headingExpanded;
    size_t headingStatePage = static_cast<size_t>(-1);
};
