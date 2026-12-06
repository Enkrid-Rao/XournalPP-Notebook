/*
 * Xournal++
 *
 * OneNote-style notebook dock (notebook > section > page > heading).
 * Previously a tab of Xournal++'s built-in Sidebar; now a standalone dock owned
 * by Control and packed by MainWindow.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <functional>  // for function
#include <map>         // for map
#include <memory>      // for unique_ptr
#include <set>         // for set
#include <string>      // for string
#include <vector>      // for vector

#include <gtk/gtk.h>  // for GtkWidget, GdkEventButton

#include "filesystem.h"                           // for path
#include "gui/IconNameHelper.h"                   // for IconNameHelper
#include "gui/sidebar/AbstractSidebarPage.h"      // for AbstractSidebarPage
#include "gui/sidebar/notebook/NotebookColors.h"  // for NotebookColors
#include "gui/sidebar/notebook/NotebookFs.h"      // for PageTemplate
#include "gui/sidebar/notebook/NotebookRegistry.h"  // for NotebookRegistry
#include "gui/sidebar/notebook/NotebookUiState.h"  // for NotebookUiState
#include "model/DocumentChangeType.h"             // for DocumentChangeType

class Control;

/**
 * Standalone notebook dock: header + search + tree + heading outline + footer.
 *
 * P9: extracted from the built-in Sidebar; V2 appearance (Fluent icons, colour
 * tiles, 36/40 px two-line rows, guide rails, H1/H2/H3 outline glyphs).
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

    // Dock state (persisted in notebook-ui.ini; MainWindow packs/unpacks the widget)
    void setOnDockClose(std::function<void()> callback);
    auto isDockVisible() const -> bool;
    void setDockVisible(bool visible);
    auto getDockWidth() const -> int;
    void setDockWidth(int width);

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
    void rebuildColorCss();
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
    static gboolean a3ClearSelection(gpointer data);
    void updateMetaVisibility(int width);
    void updatePageMetaText();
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
    auto notebookRootFor(const fs::path& path) const -> fs::path;
    auto colorKeyFor(const fs::path& notebookRoot, const fs::path& folder) const -> std::string;
    auto pageTemplate() const -> NotebookFs::PageTemplate;

    // Notebook library actions
    void openNotebookChooser();
    void openFirstPageFor(const fs::path& folder);
    void newSectionFor(const fs::path& notebook);
    void addExistingSectionFor(const fs::path& notebook);
    void removeSectionFor(const fs::path& section);
    void newPageFor(const fs::path& folder);
    void deletePageFor(const fs::path& page);
    void renamePageFor(const fs::path& page);
    void renameSectionFor(const fs::path& section);
    void renameNotebookFor(const fs::path& notebook);
    auto currentDocumentInside(const fs::path& folder) const -> bool;
    void migrateColorOverride(const std::string& oldKey, const std::string& newKey);
    void removeNotebookFromList(const fs::path& notebook);
    void scrollToRow(GtkWidget* row);

    FolderRow createFolderRow(const fs::path& dir, const fs::path& notebookRoot, int level, ColorU8 color,
                              const std::string& colorKey);
    GtkWidget* createPageRow(const fs::path& file, int depth, ColorU8 color, const std::string& parentName,
                             const fs::path& notebookRoot);
    /// Registers a rendered colour for the generated tile/wash/accent CSS and returns its key.
    auto registerColor(ColorU8 color) -> std::string;
    /// Attaches the theme + generated colour providers to a widget subtree (providers do not inherit).
    void attachProviders(GtkWidget* widget);
    void toggleFolderRow(GtkWidget* row);
    void showFolderMenu(GtkWidget* row, GdkEventButton* event);
    void showPageMenu(GtkWidget* row, GdkEventButton* event);
    void addContextItem(GtkWidget* box, const char* iconName, const std::string& label,
                        std::function<void()> action, bool sensitive = true);
    void closeContextPopover();
    void changeColorFor(const fs::path& folder, ColorU8 currentColor);
    void applyManualOverride(const fs::path& folder, ColorU8 color);
    void resetColorFor(const fs::path& folder);

    static std::vector<fs::path> listSubdirectories(const fs::path& dir);
    static std::vector<fs::path> listXoppFiles(const fs::path& dir);

    static void onRowActivated(GtkListBox* box, GtkListBoxRow* row, SidebarNotebook* self);
    static gboolean onRowButtonPress(GtkWidget* header, GdkEventButton* event, SidebarNotebook* self);
    static gboolean onRowButtonRelease(GtkWidget* header, GdkEventButton* event, SidebarNotebook* self);
    static gboolean clearPressedTick(gpointer data);
    bool handleRowPress(GtkWidget* row, GdkEventButton* event);
    static void onRefreshClicked(GtkButton* button, SidebarNotebook* self);
    static void onHeaderCollapseClicked(GtkButton* button, SidebarNotebook* self);
    static void onDockCloseClicked(GtkButton* button, SidebarNotebook* self);
    static void onHeaderOpenClicked(GtkButton* button, SidebarNotebook* self);
    static void onChangeColorActivated(GtkMenuItem* item, SidebarNotebook* self);
    static void onResetColorActivated(GtkMenuItem* item, SidebarNotebook* self);
    static void onToggleFolderActivated(GtkMenuItem* item, SidebarNotebook* self);
    static void onNewSectionActivated(GtkMenuItem* item, SidebarNotebook* self);
    static void onAddSectionActivated(GtkMenuItem* item, SidebarNotebook* self);
    static void onRemoveSectionActivated(GtkMenuItem* item, SidebarNotebook* self);
    static void onNewPageActivated(GtkMenuItem* item, SidebarNotebook* self);
    static void onOpenFirstPageActivated(GtkMenuItem* item, SidebarNotebook* self);
    static void onRemoveNotebookActivated(GtkMenuItem* item, SidebarNotebook* self);

    static gboolean selfTestTick(gpointer data);
    static gboolean selfTestStart(gpointer data);
    static gboolean hoverCleanupTick(gpointer data);
    void runSelfTestStep();

private:
    GtkWidget* root = nullptr;
    GtkWidget* header = nullptr;
    GtkWidget* headerIcon = nullptr;
    GtkWidget* headerLabel = nullptr;
    GtkWidget* headerOpenButton = nullptr;
    GtkWidget* headerCollapseButton = nullptr;
    GtkWidget* headerCloseButton = nullptr;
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
    std::unique_ptr<NotebookRegistry> registry;
    GtkCssProvider* themeProvider = nullptr;
    /// Per-rebuild colour rules for tiles, selection wash/strip and accent glyphs.
    GtkCssProvider* colorProvider = nullptr;
    std::map<std::string, ColorU8> usedColors;

    std::function<void()> onDockClose;

    std::set<std::string> expandedFolders;
    /// path-key -> row; used to highlight the current document.
    std::map<std::string, GtkWidget*> pageRows;
    /// Folder count labels (hidden on narrow docks, as in P8).
    std::vector<GtkWidget*> metaLabels;
    /// Page second-line labels; full/short text lives in GObject data.
    std::vector<GtkWidget*> pageMetaLabels;
    bool metaVisible = true;
    /// path-key -> row widgets; used to re-apply expansion state after a rebuild.
    std::map<std::string, FolderRow> folderWidgets;
    GtkWidget* selectedRow = nullptr;
    std::string selectedPathKey;

    /// Theme data captured once per rebuild; used only for rendering tiles/guides.
    ColorU8 sidebarBackground{0xF6, 0xF6, 0xF6};
    bool darkTheme = false;
    bool cssDarkBuilt = false;

    GtkWidget* contextPopover = nullptr;
    int notebookCount = 0;
    int folderCount = 0;
    int pageCount = 0;
    guint expansionSaveSource = 0;
    guint rootPollSource = 0;
    fs::path lastDocPath;
    bool rebuilding = false;
    bool treeCollapsed = false;

    /// Env-driven self-test; never runs without XOPP_NOTEBOOK_SELFTEST.
    std::string selfTestMode;
    int selfTestStep = 0;
    int selfTestWait = 0;
    int selfTestPass = 0;
    int selfTestFail = 0;
    fs::path selfTestPagePath;
    fs::path selfTestFolderPath;
    fs::path selfTestNotebookRoot;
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
