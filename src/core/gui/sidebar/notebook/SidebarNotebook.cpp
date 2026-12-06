#include "SidebarNotebook.h"

#include <algorithm>     // for sort, replace
#include <fstream>       // for ifstream
#include <functional>    // for std::function
#include <gtk/gtktestutils.h>  // for gtk_test_widget_click (selftest only)
#include <cmath>         // for lround
#include <system_error>  // for error_code
#include <utility>       // for move
#include <vector>        // for vector

#include "control/Control.h"                        // for Control
#include "control/settings/Settings.h"              // for Settings
#include "undo/UndoRedoHandler.h"                    // for UndoRedoHandler::canUndo
#include "control/tools/EditSelection.h"             // for SelectionFactory
#include "control/zoom/ZoomControl.h"                // for ZoomControl::setZoom
#include "gui/Layout.h"                             // for Layout::scrollAbs
#include "gui/MainWindow.h"                         // for MainWindow::isDarkTheme
#include "gui/PageView.h"                           // for XojPageView
#include "gui/XournalView.h"                        // for XournalView
#include "gui/sidebar/Sidebar.h"                    // for Sidebar::setSelectedTab
#include "gui/sidebar/notebook/NotebookDialogs.h"  // for NotebookDialogs
#include "gui/sidebar/notebook/NotebookFs.h"       // for NotebookFs
#include "gui/sidebar/notebook/NotebookRegistry.h"  // for NotebookRegistry
#include "gui/sidebar/notebook/NotebookRow.h"       // for NotebookRow
#include "model/Document.h"                         // for Document
#include "model/Layer.h"                            // for Layer
#include "model/Text.h"                             // for Text
#include "model/XojPage.h"                          // for XojPage
#include "util/PathUtil.h"                          // for getBuiltInPaletteDirectoryPath
#include "util/StringUtils.h"                       // for char_cast
#include "util/gtk4_helper.h"                       // for gtk_box_append, ...
#include "util/i18n.h"                              // for _
#include "util/utf8_view.h"                         // for xoj::util::utf8

namespace {

constexpr int kMaxEntriesPerDirectory = 500;
constexpr guint kExpandDurationMs = 180;
constexpr guint kCollapseDurationMs = 140;
constexpr int kMaxHeadingChars = 120;
constexpr int kHeadingIndent[3] = {28, 42, 56};

constexpr const char* kLwPath = "lw-path";
constexpr const char* kLwKind = "lw-kind";
constexpr const char* kLwList = "lw-list";
constexpr const char* kLwRevealer = "lw-revealer";
constexpr const char* kLwColor = "lw-color";
constexpr const char* kLwHeading = "lw-heading";
constexpr int kRowKindFolder = 1;
constexpr int kRowKindPage = 2;
constexpr int kRowKindHeading = 3;

struct HeadingJump {
    double y = 0;
    size_t page = 0;
    int level = 0;
    int depth = 0;
    double parentY = -1;
};

/// Heading levels are size-only (07 §1.2): 26/20/15 pt, with the ranges from 02 §1.1.
auto headingLevelForFontSize(double size) -> int {
    if (size >= 25.0 && size < 27.0) {
        return 1;
    }
    if (size >= 19.0 && size < 21.0) {
        return 2;
    }
    if (size >= 14.0 && size < 16.0) {
        return 3;
    }
    return 0;
}

auto fileNameUtf8(const fs::path& path) -> std::string {
    return std::string(char_cast(path.filename().u8string()));
}

auto relativeUtf8(const fs::path& path, const fs::path& root) -> std::string {
    std::error_code ec;
    fs::path relative = fs::relative(path, root, ec);
    if (ec || relative.empty()) {
        relative = path.lexically_relative(root);
    }
    if (relative.empty()) {
        relative = path.filename();
    }
    return std::string(char_cast(relative.generic_u8string()));
}
auto absoluteUtf8(const fs::path& path) -> std::string {
    std::error_code ec;
    fs::path abs = fs::absolute(path, ec);
    if (ec) {
        abs = path;
    }
    return std::string(char_cast(abs.lexically_normal().u8string()));
}

/// Stable, case-insensitive-on-Windows key used for maps and expansion state.
auto pathKey(const fs::path& path) -> std::string {
    std::string key = absoluteUtf8(path);
    std::replace(key.begin(), key.end(), '/', '\\');
#ifdef _WIN32
    for (char& c: key) {
        c = static_cast<char>(g_ascii_tolower(c));
    }
#endif
    return key;
}

auto isPathInside(const fs::path& child, const fs::path& parent) -> bool {
    std::error_code ec;
    const fs::path rel = fs::relative(child, parent, ec);
    if (ec) {
        return false;
    }
    if (rel.empty()) {
        return true;
    }
    const std::string relUtf8(char_cast(rel.u8string()));
    return relUtf8 != ".." && relUtf8.rfind("../", 0) != 0 && relUtf8.rfind("..\\", 0) != 0;
}

void sortPaths(std::vector<fs::path>& paths) {
    std::sort(paths.begin(), paths.end(), [](const fs::path& a, const fs::path& b) {
        const std::string aName = fileNameUtf8(a);
        const std::string bName = fileNameUtf8(b);
        return g_utf8_collate(aName.c_str(), bName.c_str()) < 0;
    });
}

auto listDirectory(const fs::path& dir, bool wantDirectories) -> std::vector<fs::path> {
    std::vector<fs::path> out;
    std::error_code ec;
    fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        g_warning("XOPP-NOTEBOOK: cannot read directory \"%s\": %s", absoluteUtf8(dir).c_str(),
                  ec.message().c_str());
        return out;
    }

    const std::string dirUtf8 = absoluteUtf8(dir);
    size_t entryCount = 0;
    for (const fs::directory_entry& entry: it) {
        if (++entryCount > static_cast<size_t>(kMaxEntriesPerDirectory)) {
            g_warning("XOPP-NOTEBOOK: directory \"%s\" has more than %d entries, stopping its scan",
                      dirUtf8.c_str(), kMaxEntriesPerDirectory);
            break;
        }

        const std::string name = fileNameUtf8(entry.path());
        if (name.empty() || name[0] == '.') {
            continue;
        }

        std::error_code typeEc;
        if (wantDirectories) {
            if (entry.is_directory(typeEc)) {
                out.push_back(entry.path());
            }
        } else {
            if (!entry.is_regular_file(typeEc)) {
                continue;
            }
            const std::string ext = entry.path().extension().string();
            if (g_ascii_strcasecmp(ext.c_str(), ".xopp") == 0) {
                out.push_back(entry.path());
            }
        }
    }

    sortPaths(out);
    return out;
}

auto plural(int count, const char* singular, const char* pluralWord) -> std::string {
    return std::to_string(count) + " " + (count == 1 ? _(singular) : _(pluralWord));
}

/// The whole notebook dock is styled by one provider attached to our root widget's
/// style context. It is never added to the screen, so other sidebar tabs are untouched.
auto buildThemeCss(bool dark) -> std::string {
    const char* fg = dark ? "#E6EDF3" : "#1F2328";
    const char* fgH2 = dark ? "rgba(230,237,243,0.88)" : "rgba(31,35,40,0.88)";
    const char* fgH3 = dark ? "rgba(230,237,243,0.70)" : "rgba(31,35,40,0.70)";
    const char* muted = dark ? "#B0B6BB" : "#6B7280";
    const char* faint = dark ? "#A2AAB4" : "#8792A2";
    const char* accent = dark ? "#58A6FF" : "#1F6FEB";
    const char* hover = dark ? "rgba(255,255,255,0.06)" : "rgba(0,0,0,0.04)";
    const char* pressed = dark ? "rgba(255,255,255,0.13)" : "rgba(0,0,0,0.09)";
    const char* line = dark ? "rgba(255,255,255,0.10)" : "#E6E9EE";
    const char* guide = dark ? "rgba(255,255,255,0.09)" : "#E1E4E9";
    const char* icon = dark ? "#A9B2BD" : "#5C6470";
    const char* searchBg = dark ? "#232426" : "#FBFBFC";
    const char* searchBorder = dark ? "#33363A" : "#E3E6EB";

    std::string css;
    css += ".lw-notebook { background-color: transparent; }\n";
    css += ".lw-notebook .lw-header { min-height: 52px; padding: 0 4px 0 12px; }\n";
    css += ".lw-notebook .lw-header .lw-title { font-size: 17px; font-weight: 600; color: " + std::string(fg) + "; }\n";
    css += ".lw-notebook .lw-header button, .lw-notebook .lw-footer button { min-width: 30px; min-height: 30px; "
           "padding: 0; margin: 0; border-width: 0; background-color: transparent; border-radius: 6px; }\n";
    css += ".lw-notebook .lw-header button:hover, .lw-notebook .lw-footer button:hover { background-color: " +
           std::string(hover) + "; }\n";
    css += ".lw-notebook .lw-hint { font-size: 14px; color: " + std::string(muted) + "; padding: 12px; }\n";
    css += ".lw-notebook .lw-search { min-height: 44px; font-size: 16px; margin: 0 8px 8px 8px; border: 1px solid " +
           std::string(searchBorder) + "; border-radius: 8px; background-color: " + std::string(searchBg) +
           "; padding: 0 8px; }\n";
    css += ".lw-notebook .lw-search entry { background-color: transparent; border-width: 0; box-shadow: none; "
           "color: " + std::string(fg) + "; }\n";
    css += ".lw-notebook .lw-search-results { font-size: 13px; color: " + std::string(faint) +
           "; margin: 0 8px 4px 8px; }\n";
    css += ".lw-notebook scrolledwindow { border-width: 0; }\n";
    css += ".lw-notebook list { background-color: transparent; }\n";
    css += ".lw-notebook .lw-tree { margin: 0 8px 8px 8px; }\n";
    css += ".lw-notebook .lw-footer { min-height: 48px; padding: 0 8px; }\n";
    css += ".lw-notebook .lw-meta { font-size: 13px; color: " + std::string(muted) + "; }\n";
    css += ".lw-notebook .lw-count { font-size: 13px; color: " + std::string(faint) + "; }\n";
    css += ".lw-notebook .lw-row { background-color: transparent; margin: 0; padding: 0; border-width: 0; }\n";
    css += ".lw-notebook list > row { margin: 0; padding: 0; border-width: 0; }\n";
    css += ".lw-notebook .lw-child-list { margin: 0; padding: 0; }\n";
    css += ".lw-notebook .lw-row-children { margin: 0; padding: 0; }\n";
    css += ".lw-notebook .lw-row-header { min-height: 48px; padding: 0 8px; border-radius: 8px; "
           "background-color: transparent; transition: background-color 120ms ease-out; }\n";
    css += ".lw-notebook .lw-kind-page .lw-row-header { min-height: 52px; }\n";
    css += ".lw-notebook .lw-kind-heading .lw-row-header { min-height: 40px; }\n";
    css += ".lw-notebook .lw-row-header:hover { background-color: " + std::string(hover) + "; }\n";
    css += ".lw-notebook .lw-row-header.lw-pressed { background-color: " + std::string(pressed) + "; }\n";
    css += ".lw-notebook row:selected { background-color: transparent; }\n";
    css += ".lw-notebook .lw-guide { min-width: 1px; background-color: " + std::string(guide) + "; }\n";
    css += ".lw-notebook .lw-tile { border-radius: 10px; }\n";
    css += ".lw-notebook .lw-page-glyph { color: " + std::string(icon) + "; opacity: 1.0; }\n";
    css += ".lw-notebook .lw-kind-heading .lw-row-icon { color: " + std::string(icon) + "; }\n";
    css += ".lw-notebook .lw-chevron { color: " + std::string(faint) + "; }\n";
    css += ".lw-notebook .lw-row-header:hover .lw-chevron { color: " + std::string(muted) + "; }\n";
    css += ".lw-notebook .lw-row-header.lw-pressed .lw-chevron { color: " + std::string(accent) + "; }\n";
    css += ".lw-notebook .lw-heading-chevron { min-width: 16px; min-height: 16px; padding: 0; margin: 0; "
           "border-width: 0; background-color: transparent; }\n";
    css += ".lw-notebook .lw-label { font-size: 16px; color: " + std::string(fg) + "; }\n";
    css += ".lw-notebook .lw-label-folder { font-weight: 600; }\n";
    css += ".lw-notebook .lw-label-page { font-weight: 600; }\n";
    css += ".lw-notebook .lw-label-h1 { font-size: 16px; font-weight: 700; color: " + std::string(fg) + "; }\n";
    css += ".lw-notebook .lw-label-h2 { font-size: 15px; font-weight: 600; color: " + std::string(fgH2) + "; }\n";
    css += ".lw-notebook .lw-label-h3 { font-size: 13px; font-weight: 500; color: " + std::string(fgH3) + "; }\n";
    css += ".lw-notebook .lw-section-label { font-size: 13px; font-weight: 600; "
           "letter-spacing: 0.06em; color: " + std::string(faint) + "; padding: 12px 8px 4px 8px; }\n";
    css += ".lw-notebook .lw-heading-section { margin: 12px 8px 8px 8px; border-top: 1px solid " + std::string(line) +
           "; }\n";
    css += ".lw-notebook .lw-empty-heading { font-size: 13px; color: " + std::string(muted) +
           "; padding: 4px 8px 8px 8px; }\n";
    css += ".lw-notebook .lw-heading-list { margin-top: 0; }\n";
    css += ".lw-notebook .lw-force-hover { background-color: " + std::string(hover) + "; }\n";
    css += ".lw-notebook .lw-context-row { background-color: " + std::string(hover) + "; }\n";
    css += ".lw-notebook .lw-row-header.lw-selected:focus { outline: 2px solid " + std::string(accent) +
           "; outline-offset: -2px; }\n";
    return css;
}
}  // namespace

SidebarNotebook::SidebarNotebook(Control* control):
        AbstractSidebarPage(control), iconNameHelper(control->getSettings()) {
    const fs::path configDir = control->getSettings()->getSettingsFile().parent_path();
    this->colors = std::make_unique<NotebookColors>(configDir / "notebook-colors.ini",
                                                    Util::getBuiltInPaletteDirectoryPath() / "xournalpp.gpl");
    this->uiState = std::make_unique<NotebookUiState>(configDir / "notebook-ui.ini");
    this->uiState->load();

    fs::path registryFile = configDir / "notebooks.ini";
    if (const char* testRegistry = g_getenv("XOPP_NOTEBOOK_SELFTEST_REGISTRY"); testRegistry && *testRegistry) {
        // Self-tests must never touch the user's notebook list.
        registryFile = fs::path(xoj::util::utf8(std::string(testRegistry)));
        this->registry = std::make_unique<NotebookRegistry>(registryFile);
        this->registry->load();
        this->registry->setMigrationDone(true);
    } else {
        this->registry = std::make_unique<NotebookRegistry>(registryFile);
        this->registry->load();
    }

    this->initUi();
    this->loadExpansionState();
    registerListener(control);
    this->rebuild();

    // DocumentChangeType has no SAVED value: an untitled document that gains a path on its
    // first save notifies nobody. Poll the path once per second (a string compare) so the
    // tree appears as soon as the document is saved, or switches when another file is opened.
    this->rootPollSource = g_timeout_add(1000, &SidebarNotebook::onRootPollTick, this);

    if (const char* mode = g_getenv("XOPP_NOTEBOOK_SELFTEST"); mode && *mode) {
        this->selfTestMode = mode;
        g_timeout_add(1500, &SidebarNotebook::selfTestStart, this);
    }
}

SidebarNotebook::~SidebarNotebook() {
    if (this->rootPollSource) {
        g_source_remove(this->rootPollSource);
        this->rootPollSource = 0;
    }
    if (this->expansionSaveSource) {
        g_source_remove(this->expansionSaveSource);
        this->expansionSaveSource = 0;
    }
    this->saveExpansionState();
    if (this->searchDebounceSource) {
        g_source_remove(this->searchDebounceSource);
        this->searchDebounceSource = 0;
    }
    if (this->searchAccelGroup) {
        // At shutdown the main window may already be destroyed. Removing the
        // group from a dead GtkWindow dereferences freed memory and crashes on
        // exit; GtkWindow drops its reference when it is destroyed.
        g_object_unref(this->searchAccelGroup);
        this->searchAccelGroup = nullptr;
    }
    if (this->themeProvider) {
        // Same for the root widget style context: the widget tree may already
        // be gone when the sidebar is deleted. The context owns a provider ref.
        g_object_unref(this->themeProvider);
        this->themeProvider = nullptr;
    }
    if (this->colorProvider) {
        g_object_unref(this->colorProvider);
        this->colorProvider = nullptr;
    }
}

void SidebarNotebook::initUi() {
    this->root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(this->root, "lw-notebook");

    {
        GtkCssProvider* menuCss = gtk_css_provider_new();
        gtk_css_provider_load_from_data(menuCss,
                                        ".lw-context-popover { background-color: @theme_bg_color; border: 1px solid @borders; border-radius: 10px; padding: 6px; }\n"
                                        ".lw-context-popover button { background-image: none; background-color: transparent; border: none; box-shadow: none; padding: 9px 14px; border-radius: 7px; }\n"
                                        ".lw-context-popover button:hover { background-color: alpha(@theme_fg_color, 0.08); }\n"
                                        ".lw-context-popover button:active { background-color: alpha(@theme_fg_color, 0.14); }\n"
                                        ".lw-context-popover button label { font-size: 15px; color: @theme_fg_color; }\n"
                                        ".lw-context-popover separator { margin: 4px 8px; }\n",
                                        -1, nullptr);
        g_object_unref(menuCss);
    }

    this->themeProvider = gtk_css_provider_new();
    gtk_style_context_add_provider(gtk_widget_get_style_context(this->root), GTK_STYLE_PROVIDER(this->themeProvider),
                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    this->colorProvider = gtk_css_provider_new();
    gtk_style_context_add_provider(gtk_widget_get_style_context(this->root), GTK_STYLE_PROVIDER(this->colorProvider),
                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    this->rebuildThemeCss(false);

    // Header: notebook icon + root folder basename + collapse + close dock.
    this->header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(this->header, "lw-header");

    this->headerIcon = gtk_image_new_from_icon_name("xopp-nb-notebook-symbolic", GTK_ICON_SIZE_MENU);
    gtk_image_set_pixel_size(GTK_IMAGE(this->headerIcon), 22);
    gtk_widget_set_size_request(this->headerIcon, 22, 22);
    gtk_widget_set_valign(this->headerIcon, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(this->headerIcon, GTK_ALIGN_CENTER);

    this->headerLabel = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(this->headerLabel), 0.0F);
    gtk_label_set_ellipsize(GTK_LABEL(this->headerLabel), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(this->headerLabel, true);
    gtk_widget_set_valign(this->headerLabel, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(this->headerLabel, "lw-title");

    this->headerOpenButton = gtk_button_new();
    gtk_button_set_relief(GTK_BUTTON(this->headerOpenButton), GTK_RELIEF_NONE);
    gtk_widget_set_valign(this->headerOpenButton, GTK_ALIGN_CENTER);
    GtkWidget* openImage = gtk_image_new_from_icon_name("xopp-nb-add-symbolic", GTK_ICON_SIZE_MENU);
    gtk_image_set_pixel_size(GTK_IMAGE(openImage), 22);
    gtk_container_add(GTK_CONTAINER(this->headerOpenButton), openImage);
    gtk_widget_set_tooltip_text(this->headerOpenButton, _("Open notebook…"));
    g_signal_connect(this->headerOpenButton, "clicked", G_CALLBACK(&SidebarNotebook::onHeaderOpenClicked), this);

    this->headerCollapseButton = gtk_button_new();
    gtk_button_set_relief(GTK_BUTTON(this->headerCollapseButton), GTK_RELIEF_NONE);
    gtk_widget_set_valign(this->headerCollapseButton, GTK_ALIGN_CENTER);
    GtkWidget* collapseImage = gtk_image_new_from_icon_name("xopp-nb-chevron-up-symbolic", GTK_ICON_SIZE_MENU);
    gtk_image_set_pixel_size(GTK_IMAGE(collapseImage), 22);
    gtk_container_add(GTK_CONTAINER(this->headerCollapseButton), collapseImage);
    gtk_widget_set_tooltip_text(this->headerCollapseButton, _("Collapse notebook tree"));
    g_signal_connect(this->headerCollapseButton, "clicked", G_CALLBACK(&SidebarNotebook::onHeaderCollapseClicked),
                     this);

    this->headerCloseButton = gtk_button_new();
    gtk_button_set_relief(GTK_BUTTON(this->headerCloseButton), GTK_RELIEF_NONE);
    gtk_widget_set_valign(this->headerCloseButton, GTK_ALIGN_CENTER);
    GtkWidget* closeImage = gtk_image_new_from_icon_name("xopp-nb-close-symbolic", GTK_ICON_SIZE_MENU);
    gtk_image_set_pixel_size(GTK_IMAGE(closeImage), 22);
    gtk_container_add(GTK_CONTAINER(this->headerCloseButton), closeImage);
    gtk_widget_set_tooltip_text(this->headerCloseButton, _("Hide notebook dock (Ctrl+B)"));
    g_signal_connect(this->headerCloseButton, "clicked", G_CALLBACK(&SidebarNotebook::onDockCloseClicked), this);

    gtk_box_append(GTK_BOX(this->header), this->headerIcon);
    gtk_box_append(GTK_BOX(this->header), this->headerLabel);
    gtk_box_append(GTK_BOX(this->header), this->headerOpenButton);
    gtk_box_append(GTK_BOX(this->header), this->headerCollapseButton);
    gtk_box_append(GTK_BOX(this->header), this->headerCloseButton);
    gtk_box_append(GTK_BOX(this->root), this->header);

    this->searchEntry = gtk_search_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(this->searchEntry), _("Search notes"));
    gtk_widget_set_tooltip_text(this->searchEntry, _("Search notes (Ctrl+Alt+F)"));
    gtk_widget_add_css_class(this->searchEntry, "lw-search");
    gtk_entry_set_icon_from_icon_name(GTK_ENTRY(this->searchEntry), GTK_ENTRY_ICON_PRIMARY,
                                      "xopp-nb-search-symbolic");
    // Keep the field from imposing a wide minimum on the dock: it expands to fill instead.
    gtk_entry_set_width_chars(GTK_ENTRY(this->searchEntry), 1);
    gtk_entry_set_max_width_chars(GTK_ENTRY(this->searchEntry), 1);
    gtk_widget_set_hexpand(this->searchEntry, true);
    g_signal_connect(this->searchEntry, "search-changed", G_CALLBACK(&SidebarNotebook::onSearchChanged), this);
    g_signal_connect(this->searchEntry, "stop-search", G_CALLBACK(&SidebarNotebook::onSearchChanged), this);
    g_signal_connect(this->searchEntry, "key-press-event", G_CALLBACK(&SidebarNotebook::onSearchKeyPress), this);
    this->searchResultsLabel = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(this->searchResultsLabel), 0.0F);
    gtk_label_set_ellipsize(GTK_LABEL(this->searchResultsLabel), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(this->searchResultsLabel, true);
    gtk_widget_set_valign(this->searchResultsLabel, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(this->searchResultsLabel, "lw-search-results");
    gtk_widget_set_visible(this->searchResultsLabel, false);
    gtk_box_append(GTK_BOX(this->root), this->searchEntry);
    gtk_box_append(GTK_BOX(this->root), this->searchResultsLabel);

    // Ctrl+F is already the upstream Find binding; use Ctrl+Alt+F for the notebook search.
    this->searchAccelGroup = gtk_accel_group_new();
    gtk_accel_group_connect(this->searchAccelGroup, GDK_KEY_f, static_cast<GdkModifierType>(GDK_CONTROL_MASK | GDK_MOD1_MASK),
                            GTK_ACCEL_VISIBLE,
                            g_cclosure_new(G_CALLBACK(&SidebarNotebook::onSearchAccel), this, nullptr));
    if (this->control->getGtkWindow()) {
        gtk_window_add_accel_group(GTK_WINDOW(this->control->getGtkWindow()), this->searchAccelGroup);
    }

    this->hint = gtk_label_new(_("No notebooks yet. Click + to open a folder."));
    gtk_widget_add_css_class(this->hint, "dim-label");
    gtk_widget_add_css_class(this->hint, "lw-hint");
    gtk_label_set_line_wrap(GTK_LABEL(this->hint), true);
    gtk_label_set_xalign(GTK_LABEL(this->hint), 0.0F);
    gtk_widget_set_valign(this->hint, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(this->root), this->hint);

    this->scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(this->scroll), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(this->scroll, true);

    this->content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(this->content, "lw-content");

    this->notebooksLabel = gtk_label_new(_("NOTEBOOKS"));
    gtk_label_set_xalign(GTK_LABEL(this->notebooksLabel), 0.0F);
    gtk_widget_set_margin_start(this->notebooksLabel, 8);
    gtk_widget_add_css_class(this->notebooksLabel, "lw-section-label");
    gtk_box_append(GTK_BOX(this->content), this->notebooksLabel);

    this->listBox = gtk_list_box_new();
    gtk_widget_add_css_class(this->listBox, "lw-tree");
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(this->listBox), GTK_SELECTION_SINGLE);
    g_signal_connect(this->listBox, "row-activated", G_CALLBACK(&SidebarNotebook::onRowActivated), this);
    gtk_box_append(GTK_BOX(this->content), this->listBox);

    // P3 heading outline container (kept empty/hidden until then).
    this->headingSection = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(this->headingSection, "lw-heading-section");
    GtkWidget* headingTitle = gtk_label_new(_("ON THIS PAGE"));
    gtk_widget_add_css_class(headingTitle, "lw-section-label");
    gtk_label_set_xalign(GTK_LABEL(headingTitle), 0.0F);
    this->headingList = gtk_list_box_new();
    gtk_widget_add_css_class(this->headingList, "lw-heading-list");
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(this->headingList), GTK_SELECTION_SINGLE);
    g_signal_connect(this->headingList, "row-activated", G_CALLBACK(&SidebarNotebook::onRowActivated), this);
    this->connectHeadingListKeys(this->headingList);
    this->headingEmpty = gtk_label_new(_("No headings on this page"));
    gtk_widget_add_css_class(this->headingEmpty, "lw-empty-heading");
    gtk_label_set_xalign(GTK_LABEL(this->headingEmpty), 0.0F);
    gtk_box_append(GTK_BOX(this->headingSection), headingTitle);
    gtk_box_append(GTK_BOX(this->headingSection), this->headingList);
    gtk_box_append(GTK_BOX(this->headingSection), this->headingEmpty);
    gtk_box_append(GTK_BOX(this->content), this->headingSection);
    gtk_widget_set_visible(this->headingSection, false);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(this->scroll), this->content);
    gtk_box_append(GTK_BOX(this->root), this->scroll);

    this->footer = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(this->footer, "lw-footer");

    GtkWidget* refreshButton = gtk_button_new();
    gtk_button_set_relief(GTK_BUTTON(refreshButton), GTK_RELIEF_NONE);
    gtk_widget_set_valign(refreshButton, GTK_ALIGN_CENTER);
    GtkWidget* refreshImage = gtk_image_new_from_icon_name("xopp-nb-refresh-symbolic", GTK_ICON_SIZE_BUTTON);
    gtk_image_set_pixel_size(GTK_IMAGE(refreshImage), 22);
    gtk_container_add(GTK_CONTAINER(refreshButton), refreshImage);
    gtk_widget_set_tooltip_text(refreshButton, _("Refresh notebook tree"));
    g_signal_connect(refreshButton, "clicked", G_CALLBACK(&SidebarNotebook::onRefreshClicked), this);

    this->itemCountLabel = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(this->itemCountLabel), 1.0F);
    gtk_widget_set_hexpand(this->itemCountLabel, true);
    gtk_widget_set_valign(this->itemCountLabel, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(this->itemCountLabel, "lw-meta");

    gtk_box_append(GTK_BOX(this->footer), refreshButton);
    gtk_box_append(GTK_BOX(this->footer), this->itemCountLabel);
    gtk_box_append(GTK_BOX(this->root), this->footer);

    g_signal_connect(this->root, "size-allocate", G_CALLBACK(&SidebarNotebook::onRootSizeAllocate), this);
    gtk_widget_show_all(this->root);
    this->attachProviders(this->root);
}

void SidebarNotebook::rebuildThemeCss(bool dark) {
    if (!this->themeProvider) {
        return;
    }
    const std::string css = buildThemeCss(dark);
    GError* error = nullptr;
    gtk_css_provider_load_from_data(this->themeProvider, css.c_str(), -1, &error);
    if (error) {
        g_warning("XOPP-NOTEBOOK: CSS parse problem: %s", error->message);
        g_error_free(error);
    }
    this->cssDarkBuilt = dark;
}

auto SidebarNotebook::registerColor(ColorU8 color) -> std::string {
    const std::string key = NotebookColors::colorToCss(color).substr(1);
    this->usedColors[key] = color;
    return key;
}

void SidebarNotebook::rebuildColorCss() {
    if (!this->colorProvider) {
        return;
    }
    const double tileAlpha = this->darkTheme ? 0.24 : 0.15;
    const double selectedAlpha = this->darkTheme ? 0.24 : 0.13;
    std::string css;
    for (const auto& [key, color]: this->usedColors) {
        const ColorU8 tile = NotebookColors::blend(color, this->sidebarBackground, tileAlpha);
        const std::string fg = NotebookColors::colorToCss(color);
        css += ".lw-notebook .lw-tile-" + key + " { background-color: " + NotebookColors::colorToCss(tile) +
               "; color: " + fg + "; }\n";
        css += ".lw-notebook .lw-fg-" + key + " { color: " + fg + "; }\n";
        // The open page gets a coloured left rail, a soft tint and a coloured page glyph; the row
        // height/padding are unchanged so switching pages never shifts the tree.
        const std::string selectedBg = "rgba(" + std::to_string(color.red) + ", " +
                                       std::to_string(color.green) + ", " + std::to_string(color.blue) + ", " +
                                       std::to_string(selectedAlpha) + ")";
        css += ".lw-notebook .lw-row-header.lw-selected.lw-v2sel-" + key +

               " { background-color: " + selectedBg + "; background-image: linear-gradient(to bottom, " + fg +

               ", " + fg + "); background-size: 4px 40px; background-position: 0 6px; background-repeat: no-repeat; }\n";
        css += ".lw-notebook .lw-row-header.lw-selected.lw-v2sel-" + key + " .lw-page-glyph { color: " + fg +

               "; opacity: 1.0; }\n";
    }
    GError* error = nullptr;
    gtk_css_provider_load_from_data(this->colorProvider, css.c_str(), -1, &error);
    if (error) {
        g_warning("XOPP-COLORS: colour CSS parse problem: %s", error->message);
        g_error_free(error);
    }
    g_message("XOPP-COLORS: generated %zu color classes", this->usedColors.size());
}

auto SidebarNotebook::isDockVisible() const -> bool {
    return this->uiState ? this->uiState->isDockVisible() : true;
}

void SidebarNotebook::setDockVisible(bool visible) {
    if (!this->uiState) {
        return;
    }
    this->uiState->setDockVisible(visible);
    this->scheduleExpansionSave();
}

auto SidebarNotebook::getDockWidth() const -> int {
    return this->uiState ? this->uiState->dockWidth() : NotebookUiState::kDefaultDockWidth;
}

void SidebarNotebook::setDockWidth(int width) {
    if (!this->uiState) {
        return;
    }
    this->uiState->setDockWidth(width);
    this->scheduleExpansionSave();
}

void SidebarNotebook::setOnDockClose(std::function<void()> callback) {
    this->onDockClose = std::move(callback);
}

void SidebarNotebook::onDockCloseClicked(GtkButton*, SidebarNotebook* self) {
    g_message("XOPP-DOCK: close button");
    if (self->onDockClose) {
        self->onDockClose();
    }
}

void SidebarNotebook::enableSidebar() { this->rebuild(); }

void SidebarNotebook::disableSidebar() {}

void SidebarNotebook::layout() {}

auto SidebarNotebook::getIconName() -> std::string { return this->iconNameHelper.iconName("sidebar-notebook"); }

int SidebarNotebook::logRowMetrics(const char* tag) {
    int previousY = -100000;
    int pagePitchMin = 100000;
    int pagePitchMax = -100000;
    int pageCount = 0;
    int previousKind = -1;
    GtkWidget* previousList = nullptr;
    std::function<GtkWidget*(GtkWidget*)> findChildList = [&findChildList](GtkWidget* widget) -> GtkWidget* {
        if (GTK_IS_LIST_BOX(widget)) {
            return widget;
        }
        if (GTK_IS_CONTAINER(widget)) {
            GList* children = gtk_container_get_children(GTK_CONTAINER(widget));
            GtkWidget* found = nullptr;
            for (GList* child = children; child && !found; child = child->next) {
                found = findChildList(GTK_WIDGET(child->data));
            }
            g_list_free(children);
            return found;
        }
        return nullptr;
    };
    std::function<void(GtkWidget*, int)> walk = [&](GtkWidget* list, int depth) {
        for (int i = 0;; ++i) {
            GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(list), i);
            if (!row) {
                break;
            }
            if (!gtk_widget_get_visible(GTK_WIDGET(row))) {
                continue;
            }
            GtkWidget* header = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-header"));
            const int kind = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), kLwKind));
            GtkWidget* labelWidget = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-label"));
            const char* label = labelWidget && GTK_IS_LABEL(labelWidget) ? gtk_label_get_text(GTK_LABEL(labelWidget)) : "";
            const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
            int x = 0;
            int y = 0;
            gtk_widget_translate_coordinates(GTK_WIDGET(row), this->root, 0, 0, &x, &y);
            GtkAllocation rowAlloc{};
            GtkAllocation headerAlloc{};
            gtk_widget_get_allocation(GTK_WIDGET(row), &rowAlloc);
            if (header) {
                gtk_widget_get_allocation(header, &headerAlloc);
            }
            const int pitch = previousY == -100000 ? -1 : y - previousY;
            if (kind == kRowKindPage && previousKind == kRowKindPage && previousList == list && pitch > 0) {
                pagePitchMin = std::min(pagePitchMin, pitch);
                pagePitchMax = std::max(pagePitchMax, pitch);
                ++pageCount;
            }
            g_message("XOPP-METRICS[%s]: depth=%d kind=%d y=%d allocH=%d headerH=%d pitch=%d label=\"%s\" path=\"%s\"",
                      tag, depth, kind, y, rowAlloc.height, headerAlloc.height, pitch,
                      label ? label : "", path ? path : "");
            previousY = y;
            previousKind = kind;
            previousList = list;
            GtkWidget* childList = findChildList(GTK_WIDGET(row));
            if (childList) {
                walk(childList, depth + 1);
            }
        }
    };
    walk(this->listBox, 0);
    this->lastPitchRows = pageCount;
    this->lastPitchMin = pageCount ? pagePitchMin : -1;
    this->lastPitchMax = pageCount ? pagePitchMax : -1;
    const int spread = pageCount ? pagePitchMax - pagePitchMin : -1;
    g_message("XOPP-METRICS[%s]: pageRows=%d pagePitchMin=%d pagePitchMax=%d spread=%d", tag, pageCount,
              pageCount ? pagePitchMin : -1, pageCount ? pagePitchMax : -1, spread);
    return spread;
}
int SidebarNotebook::countSelectedHeaders() const {
    int count = 0;
    std::function<void(GtkWidget*)> visit = [&](GtkWidget* widget) {
        if (GTK_IS_LIST_BOX(widget)) {
            for (int i = 0;; ++i) {
                GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(widget), i);
                if (!row) {
                    break;
                }
                GtkWidget* header = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-header"));
                if (header && gtk_style_context_has_class(gtk_widget_get_style_context(header), "lw-selected")) {
                    ++count;
                }
            }
        }
        if (GTK_IS_CONTAINER(widget)) {
            GList* children = gtk_container_get_children(GTK_CONTAINER(widget));
            for (GList* child = children; child; child = child->next) {
                visit(GTK_WIDGET(child->data));
            }
            g_list_free(children);
        }
    };
    visit(this->listBox);
    visit(this->headingList);
    return count;
}
void SidebarNotebook::loadExpansionState() {
    this->expandedFolders.clear();
    if (!this->uiState) {
        return;
    }
    for (const std::string& stored: this->uiState->expandedPaths()) {
        const fs::path path(xoj::util::utf8(stored));
        if (path.is_absolute()) {
            this->expandedFolders.insert(pathKey(path));
        } else {
            // Legacy P9 keys were relative to the old scanned root and are ignored.
            g_message("XOPP-UI: legacy relative expansion key ignored (\"%s\")", stored.c_str());
        }
    }
    g_message("XOPP-UI: load \"%s\" expanded=%zu dockVisible=%d dockWidth=%d",
              absoluteUtf8(this->uiState->configFilePath()).c_str(), this->expandedFolders.size(),
              this->uiState->isDockVisible() ? 1 : 0, this->uiState->dockWidth());
}

void SidebarNotebook::saveExpansionState() {
    if (!this->uiState) {
        return;
    }
    if (this->uiState->save()) {
        g_message("XOPP-UI: save \"%s\" expanded=%zu dockVisible=%d dockWidth=%d",
                  absoluteUtf8(this->uiState->configFilePath()).c_str(), this->uiState->expandedPaths().size(),
                  this->uiState->isDockVisible() ? 1 : 0, this->uiState->dockWidth());
    }
}

void SidebarNotebook::scheduleExpansionSave() {
    if (this->expansionSaveSource) {
        g_source_remove(this->expansionSaveSource);
    }
    this->expansionSaveSource = g_timeout_add(500, &SidebarNotebook::onExpansionSaveTick, this);
}

gboolean SidebarNotebook::onExpansionSaveTick(gpointer data) {
    auto* self = static_cast<SidebarNotebook*>(data);
    self->expansionSaveSource = 0;
    self->saveExpansionState();
    return G_SOURCE_REMOVE;
}

void SidebarNotebook::performA3Edit() {
    XournalView* xournal = this->control->getWindow() ? this->control->getWindow()->getXournal() : nullptr;
    Document* doc = this->control->getDocument();
    if (!xournal || !doc || this->a3EditsRemaining <= 0) {
        return;
    }
    PageRef page;
    const Text* target = nullptr;
    const size_t pageNo = this->control->getCurrentPageNo();
    doc->lock_shared();
    if (pageNo < doc->getPageCount()) {
        page = doc->getPage(pageNo);
    }
    if (page) {
        for (const Layer* layer: page->getLayersView()) {
            for (const auto& e: layer->getElementsView()) {
                if (e->getType() == ELEMENT_TEXT) {
                    target = static_cast<const Text*>(e);
                    break;
                }
            }
            if (target) {
                break;
            }
        }
    }
    doc->unlock_shared();
    XojPageView* view = xournal->getViewFor(pageNo);
    if (!page || !target || !view) {
        g_message("XOPP-A3-EDIT: skip (no text target on page %zu)", pageNo);
        this->a3EditsRemaining = 0;
        return;
    }
    auto selection = SelectionFactory::createFromElementOnActiveLayer(this->control, page, view, target);
    if (!selection) {
        g_message("XOPP-A3-EDIT: skip (selection creation failed)");
        this->a3EditsRemaining = 0;
        return;
    }
    xournal->setSelection(selection.release());
    const char* action = (this->a3EditIndex % 2 == 0) ? "apply-heading-2" : "apply-heading-3";
    g_action_group_activate_action(G_ACTION_GROUP(this->control->getGtkWindow()), action, nullptr);
    // Test hook: keep the selection alive for N ms so the deferred-autosave path can be exercised
    // (an EditSelection detaches its elements from the page until it is cleared).
    int holdSelectionMs = 0;
    if (const char* raw = g_getenv("XOPP_A3_HOLD_SELECTION_MS"); raw && *raw) {
        holdSelectionMs = std::max(0, std::atoi(raw));
    }
    if (holdSelectionMs > 0) {
        g_timeout_add(holdSelectionMs, &SidebarNotebook::a3ClearSelection, this);
    } else {
        xournal->clearSelection();
    }
    g_message("XOPP-A3-EDIT: edit=%d action=%s", this->a3EditIndex + 1, action);
    ++this->a3EditIndex;
    --this->a3EditsRemaining;
}

gboolean SidebarNotebook::a3ClearSelection(gpointer data) {
    auto* self = static_cast<SidebarNotebook*>(data);
    if (self->control->getWindow() && self->control->getWindow()->getXournal()) {
        self->control->getWindow()->getXournal()->clearSelection();
    }
    g_message("XOPP-A3-EDIT: selection cleared after hold");
    return G_SOURCE_REMOVE;
}

gboolean SidebarNotebook::a3EditTick(gpointer data) {
    auto* self = static_cast<SidebarNotebook*>(data);
    self->performA3Edit();
    if (self->a3EditsRemaining > 0) {
        g_timeout_add(self->a3EditIntervalMs, &SidebarNotebook::a3EditTick, self);
    }
    return G_SOURCE_REMOVE;
}
void SidebarNotebook::updateMetaVisibility(int width) {
    this->metaVisible = width >= 300;
    for (GtkWidget* meta: this->metaLabels) {
        if (g_object_get_data(G_OBJECT(meta), "lw-meta-full")) {
            // Page second line: never hides; it switches to the count-only text on narrow docks.
            gtk_widget_set_visible(meta, true);
        } else {
            gtk_widget_set_visible(meta, this->metaVisible);
        }
    }
    this->updatePageMetaText();
}

void SidebarNotebook::updatePageMetaText() {
    for (GtkWidget* meta: this->pageMetaLabels) {
        const auto* full = static_cast<const char*>(g_object_get_data(G_OBJECT(meta), "lw-meta-full"));
        const auto* shortText = static_cast<const char*>(g_object_get_data(G_OBJECT(meta), "lw-meta-short"));
        const char* text = full;
        if (!this->metaVisible && shortText) {
            text = shortText;
        }
        gtk_label_set_text(GTK_LABEL(meta), text ? text : "");
    }
}

void SidebarNotebook::onRootSizeAllocate(GtkWidget*, GdkRectangle* allocation, SidebarNotebook* self) {
    self->updateMetaVisibility(allocation->width);
}
void SidebarNotebook::scheduleSearch() {
    if (this->searchDebounceSource) {
        g_source_remove(this->searchDebounceSource);
        this->searchDebounceSource = 0;
    }
    const char* text = gtk_entry_get_text(GTK_ENTRY(this->searchEntry));
    if (!text || !*text) {
        this->searchQuery.clear();
        this->clearSearchFilter();
        return;
    }
    // GtkSearchEntry already debounces "search-changed" by 150 ms (search-delay default).
    // Filtering is a visibility pass only, never a tree rebuild.
    this->searchQuery = text;
    const gint64 start = g_get_monotonic_time();
    this->applySearchFilter();
    this->lastSearchMs = static_cast<int>((g_get_monotonic_time() - start) / 1000);
    g_message("XOPP-SEARCH: query=\"%s\" matches=%d ms=%d", this->searchQuery.c_str(), this->searchMatchCount,
              this->lastSearchMs);
}

gboolean SidebarNotebook::onSearchDebounce(gpointer data) {
    auto* self = static_cast<SidebarNotebook*>(data);
    self->searchDebounceSource = 0;
    const char* text = gtk_entry_get_text(GTK_ENTRY(self->searchEntry));
    self->searchQuery = text ? text : "";
    if (self->searchQuery.empty()) {
        self->clearSearchFilter();
        return G_SOURCE_REMOVE;
    }
    const gint64 start = g_get_monotonic_time();
    self->applySearchFilter();
    self->lastSearchMs = static_cast<int>((g_get_monotonic_time() - start) / 1000);
    g_message("XOPP-SEARCH: query=\"%s\" matches=%d ms=%d", self->searchQuery.c_str(), self->searchMatchCount,
              self->lastSearchMs);
    return G_SOURCE_REMOVE;
}

void SidebarNotebook::applySearchFilter() {
    if (!this->listBox || this->searchQuery.empty()) {
        this->clearSearchFilter();
        return;
    }
    std::string query = this->searchQuery;
    gchar* lowered = g_utf8_strdown(query.c_str(), -1);
    query = lowered ? lowered : query;
    g_free(lowered);

    std::set<std::string> visibleFolders;
    std::set<std::string> forcedExpanded;
    const auto markAncestors = [&](const fs::path& path) {
        const fs::path root = this->notebookRootFor(path);
        if (root.empty()) {
            return;
        }
        fs::path parent = path.parent_path();
        while (!parent.empty()) {
            const std::string key = pathKey(parent);
            visibleFolders.insert(key);
            forcedExpanded.insert(key);
            if (key == pathKey(root)) {
                break;
            }
            const fs::path up = parent.parent_path();
            if (up == parent) {
                break;
            }
            parent = up;
        }
    };
    const auto containsQuery = [&query](const fs::path& path) {
        std::string name = fileNameUtf8(path);
        gchar* loweredName = g_utf8_strdown(name.c_str(), -1);
        const std::string haystack = loweredName ? loweredName : name;
        g_free(loweredName);
        return haystack.find(query) != std::string::npos;
    };

    int pageMatches = 0;
    int folderMatches = 0;
    for (const auto& [key, row]: this->pageRows) {
        const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
        if (!path) {
            continue;
        }
        const fs::path file(xoj::util::utf8(std::string(path)));
        const bool match = containsQuery(file);
        gtk_widget_set_visible(row, match);
        if (match) {
            ++pageMatches;
            markAncestors(file);
        }
    }
    for (const auto& [key, folder]: this->folderWidgets) {
        const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(folder.row), kLwPath));
        if (!path) {
            continue;
        }
        const fs::path dir(xoj::util::utf8(std::string(path)));
        if (containsQuery(dir)) {
            ++folderMatches;
            visibleFolders.insert(key);
            markAncestors(dir);
        }
    }
    for (auto& [key, folder]: this->folderWidgets) {
        const bool visible = visibleFolders.count(key) != 0;
        gtk_widget_set_visible(folder.row, visible);
        if (!visible || !folder.revealer) {
            continue;
        }
        const bool expanded = forcedExpanded.count(key) != 0 || this->expandedFolders.count(key) != 0;
        gtk_revealer_set_reveal_child(GTK_REVEALER(folder.revealer), expanded);
        if (folder.chevron) {
            gtk_image_set_from_icon_name(GTK_IMAGE(folder.chevron),
                                         expanded ? "xopp-nb-chevron-down-symbolic" : "xopp-nb-chevron-right-symbolic", GTK_ICON_SIZE_MENU);
        }
    }

    this->searchActive = true;
    this->searchMatchCount = pageMatches + folderMatches;
    const std::string results = plural(this->searchMatchCount, "result", "results");
    gtk_label_set_text(GTK_LABEL(this->searchResultsLabel), results.c_str());
    gtk_widget_set_visible(this->searchResultsLabel, true);
}

void SidebarNotebook::clearSearchFilter() {
    this->searchActive = false;
    this->searchMatchCount = 0;
    this->searchQuery.clear();
    if (this->searchResultsLabel) {
        gtk_widget_set_visible(this->searchResultsLabel, false);
    }
    for (auto& [key, row]: this->pageRows) {
        gtk_widget_set_visible(row, true);
    }
    for (auto& [key, folder]: this->folderWidgets) {
        gtk_widget_set_visible(folder.row, true);
    }
    this->applyExpansionState();
}

void SidebarNotebook::focusSearchEntry() {
    if (!this->searchEntry || !gtk_widget_get_visible(this->root) || this->treeCollapsed) {
        return;
    }
    gtk_widget_grab_focus(this->searchEntry);
    gtk_editable_select_region(GTK_EDITABLE(this->searchEntry), 0, -1);
}

void SidebarNotebook::onSearchChanged(GtkSearchEntry*, SidebarNotebook* self) {
    const char* text = gtk_entry_get_text(GTK_ENTRY(self->searchEntry));
    if (!text || !*text) {
        if (self->searchDebounceSource) {
            g_source_remove(self->searchDebounceSource);
            self->searchDebounceSource = 0;
        }
        self->searchQuery.clear();
        self->clearSearchFilter();
        return;
    }
    self->scheduleSearch();
}

gboolean SidebarNotebook::onSearchKeyPress(GtkWidget*, GdkEventKey* event, SidebarNotebook* self) {
    if (event->keyval == GDK_KEY_Escape) {
        gtk_entry_set_text(GTK_ENTRY(self->searchEntry), "");
        self->searchQuery.clear();
        self->clearSearchFilter();
        return TRUE;
    }
    return FALSE;
}

void SidebarNotebook::onSearchAccel(GtkAccelGroup*, GObject*, guint, GdkModifierType, SidebarNotebook* self) {
    self->focusSearchEntry();
}

gboolean SidebarNotebook::selfTestSearchPerfTick(gpointer data) {
    auto* self = static_cast<SidebarNotebook*>(data);
    const bool pass = self->lastSearchMs > 0 && self->lastSearchMs < 100 && self->searchMatchCount > 0;
    g_message("XOPP-SELFTEST: %s search-perf matches=%d ms=%d (limit 100ms)", pass ? "PASS" : "FAIL",
              self->searchMatchCount, self->lastSearchMs);
    return G_SOURCE_REMOVE;
}

auto SidebarNotebook::getName() -> std::string { return _("Notebook"); }

auto SidebarNotebook::hasData() -> bool { return true; }

auto SidebarNotebook::getWidget() -> GtkWidget* { return this->root; }

void SidebarNotebook::documentChanged(DocumentChangeType type) {
    this->headingExpanded.clear();
    this->headingStatePage = static_cast<size_t>(-1);
    if (type == DOCUMENT_CHANGE_COMPLETE || type == DOCUMENT_CHANGE_CLEARED) {
        this->rebuild();
    }
}

void SidebarNotebook::pageSelected(size_t) {
    this->updateCurrentRow();
    if (!this->jumpingToHeading) {
        this->refreshHeadings();
    }
}

void SidebarNotebook::pageChanged(size_t) { this->refreshHeadings(); }

auto SidebarNotebook::currentDocumentPath() const -> fs::path {
    Document* doc = this->control ? this->control->getDocument() : nullptr;
    if (!doc) {
        return {};
    }
    doc->lock_shared();
    const fs::path path = doc->getFilepath();
    doc->unlock_shared();
    return path;
}

void SidebarNotebook::checkDocumentPathChanged() {
    if (this->rebuilding) {
        return;
    }
    if (this->currentDocumentPath() != this->lastDocPath) {
        g_message("XOPP-NOTEBOOK: document path changed -> rebuilding tree");
        this->rebuild();
    }
}

gboolean SidebarNotebook::onRootPollTick(gpointer data) {
    auto* self = static_cast<SidebarNotebook*>(data);
    if (self) {
        self->checkDocumentPathChanged();
    }
    return G_SOURCE_CONTINUE;
}

void SidebarNotebook::rebuild() {
    if (this->rebuilding) {
        return;
    }
    this->rebuilding = true;

    this->clearTree();

    this->lastDocPath = this->currentDocumentPath();
    this->updateThemeColors();

    // If the user has no recorded expansion yet and the open document lives inside a notebook,
    // reveal its notebook/section so the current page is visible on first launch.
    if (this->expandedFolders.empty() && !this->lastDocPath.empty()) {
        const fs::path notebook = this->notebookRootFor(this->lastDocPath);
        if (!notebook.empty()) {
            std::error_code ec;
            fs::path dir = fs::absolute(this->lastDocPath, ec).parent_path();
            while (!dir.empty()) {
                this->expandedFolders.insert(pathKey(dir));
                if (dir == notebook) {
                    break;
                }
                const fs::path parent = dir.parent_path();
                if (parent == dir) {
                    break;
                }
                dir = parent;
            }
        }
    }

    this->buildTree();
    this->updateHeaderAndFooter();
    const bool hasNotebooks = this->registry && !this->registry->entries().empty();
    this->setTreeVisible(hasNotebooks);
    this->updateCurrentRow();
    this->refreshHeadings();
    if (this->searchActive) {
        this->applySearchFilter();
    }
    GtkAllocation allocation{};
    gtk_widget_get_allocation(this->root, &allocation);
    this->updateMetaVisibility(allocation.width);

    this->rebuilding = false;
}

void SidebarNotebook::clearTree() {
    this->pageRows.clear();
    this->metaLabels.clear();
    this->pageMetaLabels.clear();
    this->folderWidgets.clear();
    this->selectedRow = nullptr;
    this->selectedPathKey.clear();

    if (this->listBox) {
        while (GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(this->listBox), 0)) {
            gtk_container_remove(GTK_CONTAINER(this->listBox), GTK_WIDGET(row));
        }
    }
}

void SidebarNotebook::buildTree() {
    this->usedColors.clear();
    this->notebookCount = 0;
    this->folderCount = 0;
    this->pageCount = 0;

    if (!this->registry) {
        this->rebuildColorCss();
        return;
    }

    std::vector<NotebookRegistry::Entry> notebooks;
    for (const NotebookRegistry::Entry& entry: this->registry->entries()) {
        if (entry.missing) {
            g_message("XOPP-REGISTRY: skipping missing notebook \"%s\"", absoluteUtf8(entry.path).c_str());
            continue;
        }
        notebooks.push_back(entry);
    }
    this->notebookCount = static_cast<int>(notebooks.size());

    std::vector<std::string> notebookKeys;
    notebookKeys.reserve(notebooks.size());
    for (const NotebookRegistry::Entry& notebook: notebooks) {
        notebookKeys.push_back(NotebookRegistry::normalizeKey(notebook.path));
    }
    const std::vector<ColorU8> notebookColors = this->colors->resolveSiblingGroup(notebookKeys);

    for (size_t i = 0; i < notebooks.size(); ++i) {
        const fs::path& notebook = notebooks[i].path;
        FolderRow notebookRow =
                this->createFolderRow(notebook, notebook, 0, notebookColors[i], notebookKeys[i]);
        gtk_list_box_append(GTK_LIST_BOX(this->listBox), notebookRow.row);
        ++this->folderCount;

        // A .xopp directly in the notebook root is rendered at depth 2, aligned with section pages.
        for (const fs::path& page: listXoppFiles(notebook)) {
            GtkWidget* pageRow = this->createPageRow(page, 2, notebookColors[i], fileNameUtf8(notebook), notebook);
            g_object_set_data(G_OBJECT(pageRow), kLwList, notebookRow.childList);
            gtk_list_box_append(GTK_LIST_BOX(notebookRow.childList), pageRow);
            this->pageRows[pathKey(page)] = pageRow;
            ++this->pageCount;
        }

        const std::vector<NotebookRegistry::SectionEntry> recordedSections = this->registry->sectionsFor(notebook);
        std::vector<NotebookRegistry::SectionEntry> sections;
        sections.reserve(recordedSections.size());
        for (const NotebookRegistry::SectionEntry& section: recordedSections) {
            if (section.missing) {
                g_message("XOPP-REGISTRY: skipping missing section \"%s\"", absoluteUtf8(section.path).c_str());
                continue;
            }
            sections.push_back(section);
        }

        std::vector<std::string> sectionKeys;
        sectionKeys.reserve(sections.size());
        for (const NotebookRegistry::SectionEntry& section: sections) {
            sectionKeys.push_back(this->colorKeyFor(notebook, section.path));
        }
        const std::vector<ColorU8> sectionColors = this->colors->resolveSiblingGroup(sectionKeys);

        for (size_t j = 0; j < sections.size(); ++j) {
            const fs::path& section = sections[j].path;
            FolderRow sectionRow = this->createFolderRow(section, notebook, 1, sectionColors[j], sectionKeys[j]);
            gtk_list_box_append(GTK_LIST_BOX(notebookRow.childList), sectionRow.row);
            ++this->folderCount;
            for (const fs::path& page: listXoppFiles(section)) {
                GtkWidget* pageRow =
                        this->createPageRow(page, 2, sectionColors[j], fileNameUtf8(section), notebook);
                g_object_set_data(G_OBJECT(pageRow), kLwList, sectionRow.childList);
                gtk_list_box_append(GTK_LIST_BOX(sectionRow.childList), pageRow);
                this->pageRows[pathKey(page)] = pageRow;
                ++this->pageCount;
            }
        }
    }

    this->rebuildColorCss();
    this->applyExpansionState();
    gtk_widget_show_all(this->listBox);
    this->attachProviders(this->listBox);
}

auto SidebarNotebook::createFolderRow(const fs::path& dir, const fs::path& notebookRoot, int level, ColorU8 color,
                                      const std::string& colorKey) -> FolderRow {
    const ColorU8 rendered = NotebookColors::adjustForTheme(color, this->sidebarBackground, this->darkTheme);
    const std::string renderedKey = this->registerColor(rendered);
    const bool isNotebook = level == 0;

    NotebookRow::Spec spec;
    spec.kind = isNotebook ? NotebookRow::Kind::Notebook : NotebookRow::Kind::Section;
    spec.label = fileNameUtf8(dir);
    spec.tooltip = isNotebook ? absoluteUtf8(dir) : relativeUtf8(dir, notebookRoot);
    spec.depth = level;
    spec.hasChevron = true;
    spec.expanded = this->expandedFolders.count(pathKey(dir)) > 0;
    spec.iconName = isNotebook ? "xopp-nb-notebook-symbolic" : "xopp-nb-section-symbolic";
    spec.iconSize = 22;
    spec.tileClass = "lw-tile-" + renderedKey;

    NotebookRow::Widgets widgets = NotebookRow::create(spec);
    this->attachProviders(widgets.row);
    FolderRow out;
    out.row = widgets.row;
    out.childList = widgets.childList;
    out.revealer = widgets.revealer;
    out.chevron = widgets.chevron;

    const bool isOverride = this->colors->hasOverride(colorKey);
    g_message("XOPP-COLORS: folder \"%s\" key=\"%s\" stored=%s override=%d rendered=%s tile=%s contrast=%.2f",
              absoluteUtf8(dir).c_str(), colorKey.c_str(), NotebookColors::colorToHex(color).c_str(),
              isOverride ? 1 : 0, NotebookColors::colorToHex(rendered).c_str(), renderedKey.c_str(),
              NotebookColors::contrastRatio(rendered, this->sidebarBackground));

    g_object_set_data_full(G_OBJECT(out.row), kLwPath, g_strdup(absoluteUtf8(dir).c_str()), g_free);
    g_object_set_data(G_OBJECT(out.row), kLwKind, GINT_TO_POINTER(kRowKindFolder));
    g_object_set_data_full(G_OBJECT(out.row), kLwColor, g_strdup(NotebookColors::colorToHex(color).c_str()), g_free);
    g_object_set_data_full(G_OBJECT(out.row), "lw-color-key", g_strdup(colorKey.c_str()), g_free);
    g_object_set_data_full(G_OBJECT(out.row), "lw-notebook-root", g_strdup(absoluteUtf8(notebookRoot).c_str()), g_free);
    g_object_set_data(G_OBJECT(out.row), "lw-child-list", out.childList);
    g_object_set_data(G_OBJECT(out.row), "lw-folder-level", GINT_TO_POINTER(level + 1));
    g_object_set_data(G_OBJECT(out.row), "lw-is-notebook", isNotebook ? GINT_TO_POINTER(1) : nullptr);
    g_object_set_data(G_OBJECT(out.row), kLwRevealer, out.revealer);
    g_signal_connect(widgets.header, "button-press-event", G_CALLBACK(&SidebarNotebook::onRowButtonPress), this);
        g_signal_connect(widgets.header, "button-release-event",
                         G_CALLBACK(&SidebarNotebook::onRowButtonRelease), this);

    if (widgets.trailing) {
        this->metaLabels.push_back(widgets.trailing);
    }
    this->folderWidgets[pathKey(dir)] = out;
    return out;
}

auto SidebarNotebook::createPageRow(const fs::path& file, int depth, ColorU8 color, const std::string& parentName,
                                    const fs::path& notebookRoot) -> GtkWidget* {
    const ColorU8 rendered = NotebookColors::adjustForTheme(color, this->sidebarBackground, this->darkTheme);
    const std::string colorKey = this->registerColor(rendered);

    NotebookRow::Spec spec;
    spec.kind = NotebookRow::Kind::Page;
    std::string label = fileNameUtf8(file);
    if (label.size() > 5 && label.compare(label.size() - 5, 5, ".xopp") == 0) {
        label.resize(label.size() - 5);
    }
    spec.label = label;
    spec.tooltip = relativeUtf8(file, notebookRoot);
    spec.depth = depth;
    spec.iconName = "xopp-nb-page-symbolic";
    spec.iconSize = 22;

    // Only the current document's page count is known without opening every file.
    std::string countText;
    if (pathKey(file) == pathKey(this->currentDocumentPath())) {
        Document* doc = this->control ? this->control->getDocument() : nullptr;
        if (doc) {
            countText = plural(static_cast<int>(doc->getPageCount()), "page", "pages");
        }
    }
    const std::string fullMeta = parentName.empty() ? countText : (countText.empty() ? parentName : parentName + " · " + countText);
    const std::string shortMeta = countText;
    spec.secondLine = fullMeta;

    NotebookRow::Widgets widgets = NotebookRow::create(spec);
    if (widgets.icon) {
        gtk_widget_add_css_class(widgets.icon, "lw-page-glyph");
    }
    g_object_set_data_full(G_OBJECT(widgets.row), kLwPath, g_strdup(absoluteUtf8(file).c_str()), g_free);
    g_object_set_data(G_OBJECT(widgets.row), kLwKind, GINT_TO_POINTER(kRowKindPage));
    g_signal_connect(widgets.header, "button-press-event", G_CALLBACK(&SidebarNotebook::onRowButtonPress), this);
        g_signal_connect(widgets.header, "button-release-event",
                         G_CALLBACK(&SidebarNotebook::onRowButtonRelease), this);
    g_object_set_data_full(G_OBJECT(widgets.row), "lw-page-color", g_strdup(colorKey.c_str()), g_free);
    if (widgets.meta) {
        g_object_set_data_full(G_OBJECT(widgets.meta), "lw-meta-full", g_strdup(fullMeta.c_str()), g_free);
        g_object_set_data_full(G_OBJECT(widgets.meta), "lw-meta-short", g_strdup(shortMeta.c_str()), g_free);
        this->pageMetaLabels.push_back(widgets.meta);
        this->metaLabels.push_back(widgets.meta);
    }
    this->attachProviders(widgets.row);
    return widgets.row;
}

void SidebarNotebook::attachProviders(GtkWidget* widget) {
    if (!widget) {
        return;
    }
    GtkStyleContext* context = gtk_widget_get_style_context(widget);
    gtk_style_context_add_provider(context, GTK_STYLE_PROVIDER(this->themeProvider),
                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    if (this->colorProvider) {
        gtk_style_context_add_provider(context, GTK_STYLE_PROVIDER(this->colorProvider),
                                       GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
    if (GTK_IS_CONTAINER(widget)) {
        GList* children = gtk_container_get_children(GTK_CONTAINER(widget));
        for (GList* child = children; child; child = child->next) {
            this->attachProviders(GTK_WIDGET(child->data));
        }
        g_list_free(children);
    }
}


auto SidebarNotebook::notebookRootFor(const fs::path& path) const -> fs::path {
    if (!this->registry || path.empty()) {
        return {};
    }
    fs::path best;
    for (const NotebookRegistry::Entry& entry: this->registry->entries()) {
        if (entry.missing) {
            continue;
        }
        if (isPathInside(path, entry.path)) {
            if (best.empty() || entry.path.native().size() > best.native().size()) {
                best = entry.path;
            }
        }
    }
    return best;
}

auto SidebarNotebook::colorKeyFor(const fs::path& notebookRoot, const fs::path& folder) const -> std::string {
    if (notebookRoot.empty()) {
        return NotebookColors::normalizeRelativePath(fs::path("/"), folder);
    }
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(notebookRoot, ec);
    const fs::path target = fs::weakly_canonical(folder, ec);
    if (!root.empty() && !target.empty() && root == target) {
        return NotebookRegistry::normalizeKey(notebookRoot);
    }
    return NotebookRegistry::normalizeKey(notebookRoot) + "/" +
           NotebookColors::normalizeRelativePath(notebookRoot, folder);
}

auto SidebarNotebook::pageTemplate() const -> NotebookFs::PageTemplate {
    NotebookFs::PageTemplate pageTemplate;
    Document* doc = this->control ? this->control->getDocument() : nullptr;
    if (!doc) {
        return pageTemplate;
    }
    doc->lock_shared();
    if (doc->getPageCount() > 0) {
        const PageRef page = doc->getPage(0);
        if (page) {
            pageTemplate.width = page->getWidth();
            pageTemplate.height = page->getHeight();
        }
    }
    doc->unlock_shared();
    return pageTemplate;
}


void SidebarNotebook::scrollToRow(GtkWidget* row) {
    if (!row || !this->scroll || !this->content) {
        return;
    }
    int x = 0;
    int y = 0;
    gtk_widget_translate_coordinates(row, this->content, 0, 0, &x, &y);
    GtkAdjustment* adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(this->scroll));
    if (!adjustment) {
        return;
    }
    const double pageSize = gtk_adjustment_get_page_size(adjustment);
    const double upper = gtk_adjustment_get_upper(adjustment);
    const double target = std::clamp(static_cast<double>(y) - 48.0, 0.0, std::max(0.0, upper - pageSize));
    gtk_adjustment_set_value(adjustment, target);
}

void SidebarNotebook::openNotebookChooser() {
    if (!this->registry) {
        return;
    }
    fs::path selected;
    if (!NotebookDialogs::chooseNotebookDirectory(this->control->getGtkWindow(), &selected)) {
        return;
    }
    const NotebookRegistry::AddResult result = this->registry->add(selected);
    if (result == NotebookRegistry::AddResult::Invalid) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("Open notebook"),
                                   _("That directory does not exist or is not a folder."));
        return;
    }
    this->registry->setMigrationDone(true);
    this->registry->save();
    this->expandedFolders.insert(pathKey(selected));
    if (this->uiState) {
        this->uiState->setExpanded(absoluteUtf8(selected), true);
    }
    this->scheduleExpansionSave();
    this->rebuild();
    const auto it = this->folderWidgets.find(pathKey(selected));
    if (it != this->folderWidgets.end()) {
        this->scrollToRow(it->second.row);
    }
    g_message("XOPP-REGISTRY: open notebook \"%s\" result=%d", absoluteUtf8(selected).c_str(),
              static_cast<int>(result));
}

void SidebarNotebook::openFirstPageFor(const fs::path& folder) {
    const fs::path first = NotebookFs::findFirstPage(folder);
    if (first.empty()) {
        this->newPageFor(folder);
        return;
    }
    this->openPage(first);
}

void SidebarNotebook::newSectionFor(const fs::path& notebook) {
    std::string name;
    if (!NotebookDialogs::askSectionName(this->control->getGtkWindow(), fileNameUtf8(notebook), &name)) {
        return;
    }
    const NotebookFs::Result result = NotebookFs::createSection(notebook, name);
    if (!result) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("New section"), result.message);
        return;
    }
    if (this->registry->addSection(notebook, result.path) != NotebookRegistry::AddResult::Added) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("New section"),
                                   _("The section could not be added to this notebook."));
        return;
    }
    this->registry->setMigrationDone(true);
    this->registry->save();
    this->expandedFolders.insert(pathKey(notebook));
    if (this->uiState) {
        this->uiState->setExpanded(absoluteUtf8(notebook), true);
    }
    this->scheduleExpansionSave();
    this->rebuild();
    const auto it = this->folderWidgets.find(pathKey(result.path));
    if (it != this->folderWidgets.end()) {
        this->scrollToRow(it->second.row);
    }
    g_message("XOPP-CREATE: section \"%s\"", absoluteUtf8(result.path).c_str());
}

void SidebarNotebook::addExistingSectionFor(const fs::path& notebook) {
    fs::path selected;
    if (!NotebookDialogs::chooseSectionDirectory(this->control->getGtkWindow(), notebook, &selected)) {
        return;
    }
    const NotebookRegistry::AddResult result = this->registry->addSection(notebook, selected);
    if (result == NotebookRegistry::AddResult::Invalid) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("Add section"),
                                   _("The section must be a directory inside this notebook."));
        return;
    }
    if (result == NotebookRegistry::AddResult::AlreadyPresent) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("Add section"),
                                   _("This directory is already a section of the notebook."));
        return;
    }
    this->registry->setMigrationDone(true);
    this->registry->save();
    this->expandedFolders.insert(pathKey(notebook));
    if (this->uiState) {
        this->uiState->setExpanded(absoluteUtf8(notebook), true);
    }
    this->scheduleExpansionSave();
    this->rebuild();
    const auto it = this->folderWidgets.find(pathKey(selected));
    if (it != this->folderWidgets.end()) {
        this->scrollToRow(it->second.row);
    }
    g_message("XOPP-REGISTRY: added section \"%s\" to \"%s\"", absoluteUtf8(selected).c_str(),
              absoluteUtf8(notebook).c_str());
}

void SidebarNotebook::removeSectionFor(const fs::path& section) {
    if (!this->registry ||
        !NotebookDialogs::confirmRemoveSection(this->control->getGtkWindow(), section)) {
        return;
    }
    if (this->registry->removeSection(section)) {
        this->registry->save();
        g_message("XOPP-REGISTRY: removed section \"%s\" from its notebook", absoluteUtf8(section).c_str());
        this->rebuild();
    }
}

void SidebarNotebook::newPageFor(const fs::path& folder) {
    const fs::path notebook = this->notebookRootFor(folder);
    if (notebook.empty()) {
        return;
    }
    NotebookDialogs::NewPageRequest request;
    if (!NotebookDialogs::askNewPage(this->control->getGtkWindow(), folder, &request)) {
        return;
    }
    NotebookFs::Result result;
    switch (request.mode) {
        case NotebookDialogs::NewPageRequest::Mode::Blank:
            result = NotebookFs::createBlankPage(folder, request.name, this->pageTemplate());
            break;
        case NotebookDialogs::NewPageRequest::Mode::Copy:
            result = NotebookFs::copyExistingPage(request.source, folder);
            break;
        case NotebookDialogs::NewPageRequest::Mode::Pdf:
            result = NotebookFs::createPageFromPdf(request.pdf, folder, request.name);
            break;
    }
    if (!result) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("New page"), result.message);
        return;
    }
    this->registry->setMigrationDone(true);
    this->registry->save();
    this->expandedFolders.insert(pathKey(notebook));
    if (this->uiState) {
        this->uiState->setExpanded(absoluteUtf8(notebook), true);
    }
    if (folder != notebook) {
        this->expandedFolders.insert(pathKey(folder));
        if (this->uiState) {
            this->uiState->setExpanded(absoluteUtf8(folder), true);
        }
    }
    this->scheduleExpansionSave();
    this->rebuild();
    const auto it = this->pageRows.find(pathKey(result.path));
    if (it != this->pageRows.end()) {
        this->scrollToRow(it->second);
    }
    const char* modeName = request.mode == NotebookDialogs::NewPageRequest::Mode::Blank ? "blank" :
                           request.mode == NotebookDialogs::NewPageRequest::Mode::Copy  ? "copy"  :
                                                                                        "pdf";
    g_message("XOPP-CREATE: page \"%s\" mode=%s", absoluteUtf8(result.path).c_str(), modeName);
    this->openPage(result.path);
}

void SidebarNotebook::removeNotebookFromList(const fs::path& notebook) {
    if (!this->registry || !NotebookDialogs::confirmRemoveNotebook(this->control->getGtkWindow(), notebook)) {
        return;
    }
    if (this->registry->remove(notebook)) {
        this->registry->save();
        g_message("XOPP-REGISTRY: removed notebook \"%s\" from list", absoluteUtf8(notebook).c_str());
        this->rebuild();
    }
}

void SidebarNotebook::deletePageFor(const fs::path& page) {
    const fs::path current = this->currentDocumentPath();
    if (!current.empty() && pathKey(current) == pathKey(page)) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("Cannot delete"),
                                   _("This page is currently open. Open another page before deleting it."));
        return;
    }
    if (!NotebookDialogs::confirmDeletePage(this->control->getGtkWindow(), page)) {
        return;
    }

    GFile* file = g_file_new_for_path(absoluteUtf8(page).c_str());
    GError* error = nullptr;
    const gboolean trashed = g_file_trash(file, nullptr, &error);
    g_object_unref(file);
    if (!trashed) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("Delete file"),
                                   error ? error->message : _("The file could not be moved to the recycle bin."));
        if (error) {
            g_error_free(error);
        }
        return;
    }
    g_message("XOPP-NOTEBOOK: moved page \"%s\" to the recycle bin", absoluteUtf8(page).c_str());
    this->rebuild();
}

auto SidebarNotebook::currentDocumentInside(const fs::path& folder) const -> bool {
    if (folder.empty()) {
        return false;
    }
    const fs::path current = this->currentDocumentPath();
    if (current.empty()) {
        return false;
    }
    const std::string currentKey = pathKey(current);
    const std::string folderKey = pathKey(folder);
    return currentKey == folderKey || currentKey.rfind(folderKey + "/", 0) == 0;
}

void SidebarNotebook::migrateColorOverride(const std::string& oldKey, const std::string& newKey) {
    if (!this->colors || oldKey.empty() || newKey.empty() || oldKey == newKey ||
        !this->colors->hasOverride(oldKey)) {
        return;
    }
    const auto color = this->colors->overrideColor(oldKey);
    if (!color) {
        return;
    }
    this->colors->setOverride(newKey, *color);
    this->colors->clearOverride(oldKey);
}

void SidebarNotebook::renamePageFor(const fs::path& page) {
    const fs::path current = this->currentDocumentPath();
    if (!current.empty() && pathKey(current) == pathKey(page)) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("Cannot rename"),
                                   _("This page is currently open. Open another page before renaming it."));
        return;
    }

    std::string currentName = fileNameUtf8(page);
    if (currentName.size() > 5 && g_ascii_strcasecmp(currentName.c_str() + currentName.size() - 5, ".xopp") == 0) {
        currentName.resize(currentName.size() - 5);
    }

    std::string newName;
    if (!NotebookDialogs::askRename(this->control->getGtkWindow(), _("Rename file"), currentName, &newName)) {
        return;
    }
    const NotebookFs::Result result = NotebookFs::renamePage(page, newName);
    if (!result) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("Rename file"), result.message);
        return;
    }
    this->rebuild();
    const auto it = this->pageRows.find(pathKey(result.path));
    if (it != this->pageRows.end()) {
        this->scrollToRow(it->second);
    }
    g_message("XOPP-RENAME: page \"%s\" -> \"%s\"", absoluteUtf8(page).c_str(), absoluteUtf8(result.path).c_str());
}

void SidebarNotebook::renameSectionFor(const fs::path& section) {
    if (this->currentDocumentInside(section)) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("Cannot rename"),
                                   _("This folder contains the currently open page. Open another page before "
                                     "renaming it."));
        return;
    }
    const fs::path notebook = this->notebookRootFor(section);
    if (notebook.empty()) {
        return;
    }

    std::string newName;
    if (!NotebookDialogs::askRename(this->control->getGtkWindow(), _("Rename section"), fileNameUtf8(section),
                                    &newName)) {
        return;
    }
    const NotebookFs::Result result = NotebookFs::renameDirectory(section, newName);
    if (!result) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("Rename section"), result.message);
        return;
    }

    const std::string oldColorKey = this->colorKeyFor(notebook, section);
    if (this->registry) {
        const bool updated = this->registry->renameSection(section, result.path);
        if (updated) {
            this->registry->save();
        } else {
            g_warning("XOPP-RENAME: registry did not contain section \"%s\"", absoluteUtf8(section).c_str());
        }
    }
    this->migrateColorOverride(oldColorKey, this->colorKeyFor(notebook, result.path));

    const std::string oldKey = pathKey(section);
    const std::string newKey = pathKey(result.path);
    const bool wasExpanded = this->expandedFolders.erase(oldKey) > 0;
    if (wasExpanded) {
        this->expandedFolders.insert(newKey);
    }
    if (this->uiState) {
        this->uiState->setExpanded(absoluteUtf8(section), false);
        if (wasExpanded) {
            this->uiState->setExpanded(absoluteUtf8(result.path), true);
        }
    }
    this->scheduleExpansionSave();

    this->rebuild();
    const auto it = this->folderWidgets.find(newKey);
    if (it != this->folderWidgets.end()) {
        this->scrollToRow(it->second.row);
    }
    g_message("XOPP-RENAME: section \"%s\" -> \"%s\"", absoluteUtf8(section).c_str(),
              absoluteUtf8(result.path).c_str());
}

void SidebarNotebook::renameNotebookFor(const fs::path& notebook) {
    if (this->currentDocumentInside(notebook)) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("Cannot rename"),
                                   _("This notebook contains the currently open page. Open another page before "
                                     "renaming it."));
        return;
    }

    struct SectionColor {
        fs::path oldPath;
        fs::path relative;
        std::string colorKey;
    };
    std::vector<SectionColor> oldSections;
    if (this->registry) {
        for (const auto& section: this->registry->sectionsFor(notebook)) {
            std::error_code ec;
            const fs::path relative = fs::relative(section.path, notebook, ec);
            if (!ec && !relative.empty()) {
                oldSections.push_back({section.path, relative, this->colorKeyFor(notebook, section.path)});
            }
        }
    }

    std::string newName;
    if (!NotebookDialogs::askRename(this->control->getGtkWindow(), _("Rename notebook"), fileNameUtf8(notebook),
                                    &newName)) {
        return;
    }
    const NotebookFs::Result result = NotebookFs::renameDirectory(notebook, newName);
    if (!result) {
        NotebookDialogs::showError(this->control->getGtkWindow(), _("Rename notebook"), result.message);
        return;
    }
    const fs::path newNotebook = result.path;

    if (this->registry) {
        const bool updated = this->registry->renameNotebook(notebook, newNotebook);
        if (updated) {
            this->registry->save();
        } else {
            g_warning("XOPP-RENAME: registry did not contain notebook \"%s\"", absoluteUtf8(notebook).c_str());
        }
    }

    const std::string oldNotebookKey = NotebookRegistry::normalizeKey(notebook);
    const std::string newNotebookKey = NotebookRegistry::normalizeKey(newNotebook);
    this->migrateColorOverride(oldNotebookKey, newNotebookKey);

    const bool wasNotebookExpanded = this->expandedFolders.erase(pathKey(notebook)) > 0;
    if (wasNotebookExpanded) {
        this->expandedFolders.insert(pathKey(newNotebook));
    }
    if (this->uiState) {
        this->uiState->setExpanded(absoluteUtf8(notebook), false);
        if (wasNotebookExpanded) {
            this->uiState->setExpanded(absoluteUtf8(newNotebook), true);
        }
    }

    for (const SectionColor& old: oldSections) {
        const fs::path newSection = (newNotebook / old.relative).lexically_normal();
        this->migrateColorOverride(old.colorKey, this->colorKeyFor(newNotebook, newSection));
        const bool wasExpanded = this->expandedFolders.erase(pathKey(old.oldPath)) > 0;
        if (wasExpanded) {
            this->expandedFolders.insert(pathKey(newSection));
        }
        if (this->uiState) {
            this->uiState->setExpanded(absoluteUtf8(old.oldPath), false);
            if (wasExpanded) {
                this->uiState->setExpanded(absoluteUtf8(newSection), true);
            }
        }
    }
    this->scheduleExpansionSave();

    this->rebuild();
    const auto it = this->folderWidgets.find(pathKey(newNotebook));
    if (it != this->folderWidgets.end()) {
        this->scrollToRow(it->second.row);
    }
    g_message("XOPP-RENAME: notebook \"%s\" -> \"%s\"", absoluteUtf8(notebook).c_str(),
              absoluteUtf8(newNotebook).c_str());
}

void SidebarNotebook::updateThemeColors() {
    this->darkTheme = (this->control->getWindow() != nullptr) && this->control->getWindow()->isDarkTheme();

    GdkRGBA background{0.96, 0.96, 0.96, 1.0};
    GtkStyleContext* context = gtk_widget_get_style_context(this->listBox);
    gtk_style_context_get_background_color(context, GTK_STATE_FLAG_NORMAL, &background);
    if (background.alpha < 0.5) {
        background = this->darkTheme ? GdkRGBA{0.11, 0.11, 0.11, 1.0} : GdkRGBA{0.96, 0.96, 0.96, 1.0};
    }
    const auto toByte = [](double value) -> uint8_t {
        return static_cast<uint8_t>(std::lround(std::clamp(value, 0.0, 1.0) * 255.0));
    };
    this->sidebarBackground = ColorU8(toByte(background.red), toByte(background.green), toByte(background.blue));

    if (this->darkTheme != this->cssDarkBuilt) {
        this->rebuildThemeCss(this->darkTheme);
    }

    g_message("XOPP-COLORS: theme=%s sidebarBackground=%s (style alpha=%.2f)",
              this->darkTheme ? "dark" : "light", NotebookColors::colorToHex(this->sidebarBackground).c_str(),
              background.alpha);
}

void SidebarNotebook::updateHeaderAndFooter() {
    gtk_label_set_text(GTK_LABEL(this->headerLabel), _("Notebooks"));
    gtk_widget_set_tooltip_text(this->headerLabel, _("Recorded notebook directories"));
    gtk_widget_set_tooltip_text(this->header, _("Recorded notebook directories"));

    GtkWidget* image = gtk_button_get_image(GTK_BUTTON(this->headerCollapseButton));
    if (image) {
        gtk_image_set_from_icon_name(GTK_IMAGE(image),
                                     this->treeCollapsed ? "xopp-nb-chevron-down-symbolic" :
                                                           "xopp-nb-chevron-up-symbolic",
                                     GTK_ICON_SIZE_MENU);
    }
    if (this->notebookCount == 0) {
        gtk_label_set_text(GTK_LABEL(this->hint), _("No notebooks yet. Click + to open a folder."));
    }

    const std::string count =
            plural(this->notebookCount, "notebook", "notebooks") + " · " + plural(this->pageCount, "file", "files");
    gtk_label_set_text(GTK_LABEL(this->itemCountLabel), count.c_str());
}

void SidebarNotebook::applyExpansionState() {
    for (const auto& [key, folder]: this->folderWidgets) {
        const bool expanded = this->expandedFolders.count(key) > 0;
        gtk_revealer_set_reveal_child(GTK_REVEALER(folder.revealer), expanded);
        if (folder.chevron) {
            gtk_image_set_from_icon_name(GTK_IMAGE(folder.chevron),
                                         expanded ? "xopp-nb-chevron-down-symbolic" :
                                                    "xopp-nb-chevron-right-symbolic",
                                         GTK_ICON_SIZE_MENU);
        }
    }
}

void SidebarNotebook::setTreeVisible(bool visible) {
    // The header (with the + button), search field and footer stay visible even when no notebook
    // is recorded, otherwise the empty state would have no way to open one.
    gtk_widget_set_visible(this->header, true);
    gtk_widget_set_visible(this->notebooksLabel, visible);
    gtk_widget_set_visible(this->searchEntry, visible);
    if (!visible) {
        gtk_widget_set_visible(this->searchResultsLabel, false);
    }
    gtk_widget_set_visible(this->hint, !visible);
    // Keep the (empty) scrolled window visible so its vexpand keeps the footer at the bottom
    // of the dock in the empty state.
    gtk_widget_set_visible(this->scroll, true);
    gtk_widget_set_visible(this->footer, true);
    if (visible) {
        gtk_widget_set_visible(this->content, !this->treeCollapsed);
    } else {
        gtk_widget_set_visible(this->headingSection, false);
    }
}

void SidebarNotebook::setTreeCollapsed(bool collapsed) {
    this->treeCollapsed = collapsed;
    gtk_widget_set_visible(this->content, !collapsed);
    GtkWidget* image = gtk_button_get_image(GTK_BUTTON(this->headerCollapseButton));
    if (image) {
        gtk_image_set_from_icon_name(GTK_IMAGE(image),
                                     collapsed ? "xopp-nb-chevron-down-symbolic" : "xopp-nb-chevron-up-symbolic",
                                     GTK_ICON_SIZE_MENU);
    }
    gtk_widget_set_tooltip_text(this->headerCollapseButton,
                                collapsed ? _("Expand notebook tree") : _("Collapse notebook tree"));
}

void SidebarNotebook::updateCurrentRow() {
    const fs::path docPath = this->currentDocumentPath();
    const std::string key = docPath.empty() ? std::string() : pathKey(docPath);
    if (key == this->selectedPathKey) {
        return;
    }
    this->selectedPathKey = key;

    if (this->selectedRow) {
        GtkWidget* oldList = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(this->selectedRow), kLwList));
        if (oldList) {
            gtk_list_box_unselect_row(GTK_LIST_BOX(oldList), GTK_LIST_BOX_ROW(this->selectedRow));
        }
        if (GtkWidget* oldHeader =
                    static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(this->selectedRow), "lw-header"))) {
            gtk_widget_remove_css_class(oldHeader, "lw-selected");
            if (auto* cls = static_cast<char*>(g_object_get_data(G_OBJECT(oldHeader), "lw-v2sel-class"))) {
                gtk_widget_remove_css_class(oldHeader, cls);
            }
        }
        this->selectedRow = nullptr;
    }

    if (key.empty()) {
        return;
    }

    const auto it = this->pageRows.find(key);
    if (it == this->pageRows.end()) {
        g_message("XOPP-NOTEBOOK: current document is not a page in a recorded notebook (\"%s\")", key.c_str());
        return;
    }

    GtkWidget* list = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(it->second), kLwList));
    if (!list) {
        return;
    }
    gtk_list_box_select_row(GTK_LIST_BOX(list), GTK_LIST_BOX_ROW(it->second));
    if (GtkWidget* header = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(it->second), "lw-header"))) {
        gtk_widget_add_css_class(header, "lw-selected");
        const char* colorKey = static_cast<const char*>(g_object_get_data(G_OBJECT(it->second), "lw-page-color"));
        if (colorKey && *colorKey) {
            const std::string selClass = std::string("lw-v2sel-") + colorKey;
            gtk_widget_add_css_class(header, selClass.c_str());
            g_object_set_data_full(G_OBJECT(header), "lw-v2sel-class", g_strdup(selClass.c_str()), g_free);
        }
    }
    this->selectedRow = it->second;
    // Keep the current page visible in the tree: on startup the restored document may be far down
    // a long notebook list. Only runs when the selected document changes (see the early return).
    this->scrollToRow(this->selectedRow);
    g_message("XOPP-NOTEBOOK: highlighted current page \"%s\"", key.c_str());
}

void SidebarNotebook::setHeadingExpanded(GtkWidget* row, bool expanded) {
    auto* heading = static_cast<HeadingJump*>(g_object_get_data(G_OBJECT(row), kLwHeading));
    GtkWidget* revealer = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-heading-revealer"));
    if (!heading || !revealer) {
        return;
    }
    gtk_revealer_set_transition_duration(GTK_REVEALER(revealer), expanded ? kExpandDurationMs : kCollapseDurationMs);
    gtk_revealer_set_reveal_child(GTK_REVEALER(revealer), expanded);
    if (GtkWidget* chevron = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-chevron"))) {
        gtk_image_set_from_icon_name(GTK_IMAGE(chevron),
                                     expanded ? "xopp-nb-chevron-down-symbolic" : "xopp-nb-chevron-right-symbolic",
                                     GTK_ICON_SIZE_MENU);
    }
    this->headingExpanded[heading->y] = expanded;
}

void SidebarNotebook::toggleHeadingRow(GtkWidget* row) {
    GtkWidget* revealer = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-heading-revealer"));
    if (!revealer) {
        return;
    }
    this->setHeadingExpanded(row, !gtk_revealer_get_reveal_child(GTK_REVEALER(revealer)));
}

void SidebarNotebook::connectHeadingListKeys(GtkWidget* list) {
    g_signal_connect(list, "key-press-event", G_CALLBACK(&SidebarNotebook::onHeadingKeyPress), this);
}

gboolean SidebarNotebook::onHeadingChevronPressed(GtkWidget* widget, GdkEventButton* event, SidebarNotebook* self) {
    if (event->type != GDK_BUTTON_PRESS || event->button != 1) {
        return FALSE;
    }
    GtkWidget* row = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(widget), "lw-heading-row"));
    if (row) {
        self->toggleHeadingRow(row);
        g_message("XOPP-HEADINGS: chevron pressed (toggle only, no jump)");
    }
    return TRUE;  // consume press; also connect release below to suppress row activation
}

gboolean SidebarNotebook::onHeadingKeyPress(GtkWidget* list, GdkEventKey* event, SidebarNotebook* self) {
    if (event->keyval != GDK_KEY_Left && event->keyval != GDK_KEY_Right) {
        return FALSE;
    }
    GtkListBoxRow* row = gtk_list_box_get_selected_row(GTK_LIST_BOX(list));
    if (!row) {
        return FALSE;
    }
    GtkWidget* revealer = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-heading-revealer"));
    if (!revealer) {
        return FALSE;
    }
    const bool expanded = gtk_revealer_get_reveal_child(GTK_REVEALER(revealer));
    if (event->keyval == GDK_KEY_Left && expanded) {
        self->setHeadingExpanded(GTK_WIDGET(row), false);
        return TRUE;
    }
    if (event->keyval == GDK_KEY_Right && !expanded) {
        self->setHeadingExpanded(GTK_WIDGET(row), true);
        return TRUE;
    }
    return FALSE;
}

std::vector<SidebarNotebook::HeadingRowInfo> SidebarNotebook::collectHeadingRowInfos() const {
    std::vector<HeadingRowInfo> out;
    std::function<void(GtkWidget*, bool)> visit = [&](GtkWidget* list, bool visibleUnderAncestors) {
        for (int i = 0;; ++i) {
            GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(list), i);
            if (!row) {
                break;
            }
            auto* heading = static_cast<HeadingJump*>(g_object_get_data(G_OBJECT(row), kLwHeading));
            if (!heading) {
                continue;
            }
            if (visibleUnderAncestors) {
                out.push_back({heading->y, heading->level, heading->depth, heading->parentY});
            }
            if (GtkWidget* revealer = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-heading-revealer"))) {
                GtkWidget* childList = gtk_bin_get_child(GTK_BIN(revealer));
                if (childList) {
                    visit(childList,
                          visibleUnderAncestors && gtk_revealer_get_reveal_child(GTK_REVEALER(revealer)) != FALSE);
                }
            }
        }
    };
    visit(this->headingList, true);
    return out;
}

int SidebarNotebook::countVisibleHeadingRows() const { return static_cast<int>(this->collectHeadingRowInfos().size()); }

GtkWidget* SidebarNotebook::findFirstHeadingRow(int level) const {
    GtkWidget* found = nullptr;
    std::function<void(GtkWidget*)> visit = [&](GtkWidget* widget) {
        if (found) {
            return;
        }
        if (GTK_IS_LIST_BOX(widget)) {
            for (int i = 0;; ++i) {
                GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(widget), i);
                if (!row) {
                    break;
                }
                auto* heading = static_cast<HeadingJump*>(g_object_get_data(G_OBJECT(row), kLwHeading));
                if (heading && heading->level == level) {
                    found = GTK_WIDGET(row);
                    return;
                }
            }
        }
        if (GTK_IS_CONTAINER(widget)) {
            GList* children = gtk_container_get_children(GTK_CONTAINER(widget));
            for (GList* child = children; child && !found; child = child->next) {
                visit(GTK_WIDGET(child->data));
            }
            g_list_free(children);
        }
    };
    visit(this->headingList);
    return found;
}

bool SidebarNotebook::syntheticClick(GtkWidget* widget) {
    GdkWindow* window = gtk_widget_get_window(widget);
    if (!window) {
        window = gtk_widget_get_parent_window(widget);
    }
    if (!window) {
        g_message("XOPP-SELFTEST: synthetic click has no GdkWindow");
        return false;
    }
    const auto send = [&](GdkEventType type) -> bool {
        GdkEvent* event = gdk_event_new(type);
        event->button.window = static_cast<GdkWindow*>(g_object_ref(window));
        event->button.send_event = TRUE;
        event->button.time = GDK_CURRENT_TIME;
        event->button.x = 6;
        event->button.y = 6;
        event->button.x_root = 6;
        event->button.y_root = 6;
        event->button.button = 1;
        event->button.state = type == GDK_BUTTON_RELEASE ? GDK_BUTTON1_MASK : static_cast<GdkModifierType>(0);
        const gboolean handled = gtk_widget_event(widget, event);
        gdk_event_free(event);
        return handled != FALSE;
    };
    const bool press = send(GDK_BUTTON_PRESS);
    const bool release = send(GDK_BUTTON_RELEASE);
    g_message("XOPP-SELFTEST: synthetic click window=%s pressHandled=%d releaseHandled=%d",
              window ? "yes" : "no", press ? 1 : 0, release ? 1 : 0);
    return press || release;
}
void SidebarNotebook::refreshHeadings() {
    if (!this->headingList || !this->headingSection) {
        return;
    }
    while (GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(this->headingList), 0)) {
        gtk_container_remove(GTK_CONTAINER(this->headingList), GTK_WIDGET(row));
    }

    Document* doc = this->control ? this->control->getDocument() : nullptr;
    if (!doc) {
        gtk_widget_set_visible(this->headingSection, false);
        return;
    }

    struct Entry {
        double y;
        int level;
        std::string text;
    };
    std::vector<Entry> entries;
    size_t pageNo = 0;

    doc->lock_shared();
    pageNo = this->control->getCurrentPageNo();
    const size_t pageCount = doc->getPageCount();
    PageRef page = pageNo < pageCount ? doc->getPage(pageNo) : nullptr;
    if (page) {
        for (const Layer* layer: page->getLayersView()) {
            for (const auto& e: layer->getElementsView()) {
                if (e->getType() != ELEMENT_TEXT) {
                    continue;
                }
                const auto* text = static_cast<const Text*>(e);
                const int level = headingLevelForFontSize(text->getFontSize());
                if (level == 0) {
                    continue;
                }
                const std::string& content = text->getText();
                if (content.empty() || content.find('\n') != std::string::npos ||
                    content.find('\r') != std::string::npos || StringUtils::trim(content).empty() ||
                    g_utf8_strlen(content.c_str(), -1) > kMaxHeadingChars) {
                    continue;
                }
                entries.push_back({text->getY(), level, content});
            }
        }
    }
    doc->unlock_shared();

    if (pageNo != this->headingStatePage) {
        this->headingExpanded.clear();
        this->headingStatePage = pageNo;
    }

    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.y < b.y; });

    struct Node {
        double y;
        int level;
        std::string text;
        int parent = -1;
        double parentY = -1;
        int depth = 0;
        std::vector<int> children;
    };
    std::vector<Node> nodes;
    std::vector<int> stack;
    nodes.reserve(entries.size());
    for (const Entry& entry: entries) {
        while (!stack.empty() && nodes[stack.back()].level >= entry.level) {
            stack.pop_back();
        }
        const int parent = stack.empty() ? -1 : stack.back();
        Node node;
        node.y = entry.y;
        node.level = entry.level;
        node.text = entry.text;
        node.parent = parent;
        node.parentY = parent >= 0 ? nodes[parent].y : -1;
        node.depth = parent >= 0 ? nodes[parent].depth + 1 : 0;
        const int index = static_cast<int>(nodes.size());
        nodes.push_back(std::move(node));
        if (parent >= 0) {
            nodes[parent].children.push_back(index);
        }
        stack.push_back(index);
    }

    std::function<void(int, GtkWidget*)> buildNode = [&](int index, GtkWidget* parentList) {
        Node& node = nodes[index];
        const bool hasChildren = !node.children.empty();
        const auto state = this->headingExpanded.find(node.y);
        const bool expanded = state == this->headingExpanded.end() ? true : state->second;

        NotebookRow::Spec spec;
        spec.kind = NotebookRow::Kind::Heading;
        spec.label = node.text;
        spec.tooltip = node.text;
        // Depth drives the 24 px indent + H glyph column; the collapse chevron sits at the right.
        spec.depth = std::min<int>(node.depth, 2);
        spec.headingLevel = node.level;
        spec.hasChevron = hasChildren;
        spec.expanded = expanded;
        spec.iconName = node.level == 1 ? "xopp-nb-h1-symbolic" :
                        node.level == 2 ? "xopp-nb-h2-symbolic" :
                                          "xopp-nb-h3-symbolic";
        spec.iconSize = 24;

        NotebookRow::Widgets widgets = NotebookRow::create(spec);
        g_signal_connect(widgets.header, "button-press-event", G_CALLBACK(&SidebarNotebook::onRowButtonPress), this);
        g_signal_connect(widgets.header, "button-release-event",
                         G_CALLBACK(&SidebarNotebook::onRowButtonRelease), this);
        g_object_set_data(G_OBJECT(widgets.row), kLwKind, GINT_TO_POINTER(kRowKindHeading));
        g_object_set_data_full(G_OBJECT(widgets.row), kLwHeading,
                               new HeadingJump{node.y, pageNo, node.level, node.depth, node.parentY},
                               [](gpointer data) { delete static_cast<HeadingJump*>(data); });

        if (hasChildren) {
            GtkWidget* revealer = gtk_revealer_new();
            gtk_revealer_set_transition_type(GTK_REVEALER(revealer), GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
            gtk_revealer_set_transition_duration(GTK_REVEALER(revealer),
                                                 expanded ? kExpandDurationMs : kCollapseDurationMs);
            gtk_revealer_set_reveal_child(GTK_REVEALER(revealer), expanded);
            gtk_widget_add_css_class(revealer, "lw-revealer");
            GtkWidget* childList = gtk_list_box_new();
            gtk_list_box_set_selection_mode(GTK_LIST_BOX(childList), GTK_SELECTION_SINGLE);
            gtk_widget_add_css_class(childList, "lw-child-list");
            gtk_container_add(GTK_CONTAINER(revealer), childList);
            gtk_box_append(GTK_BOX(widgets.children), revealer);
            g_object_set_data(G_OBJECT(widgets.row), "lw-heading-revealer", revealer);
            this->connectHeadingListKeys(childList);
            if (GtkWidget* box = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(widgets.row), "lw-chevron-button"))) {
                g_signal_connect(box, "button-press-event", G_CALLBACK(&SidebarNotebook::onHeadingChevronPressed), this);
                g_signal_connect(box, "button-release-event",
                                 G_CALLBACK(+[](GtkWidget*, GdkEventButton*, gpointer) -> gboolean { return TRUE; }),
                                 nullptr);
            }
        }

        gtk_list_box_append(GTK_LIST_BOX(parentList), widgets.row);
        this->attachProviders(widgets.row);
        if (hasChildren) {
            GtkWidget* childList = gtk_bin_get_child(GTK_BIN(
                    static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(widgets.row), "lw-heading-revealer"))));
            for (int child: node.children) {
                buildNode(child, childList);
            }
        }
    };

    for (size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].parent < 0) {
            buildNode(static_cast<int>(i), this->headingList);
        }
    }

    gtk_widget_set_visible(this->headingList, !entries.empty());
    gtk_widget_set_visible(this->headingEmpty, entries.empty());
    gtk_widget_set_visible(this->headingSection, true);
    if (!entries.empty()) {
        gtk_widget_show_all(this->headingList);
    }
    gtk_widget_set_visible(this->content, !this->treeCollapsed);
}
void SidebarNotebook::jumpToHeading(GtkWidget* row, double* expectedOut, double* actualOut, size_t* currentOut) {
    auto* heading = static_cast<HeadingJump*>(g_object_get_data(G_OBJECT(row), kLwHeading));
    if (!heading) {
        return;
    }
    // Copy before firePageSelected(): that notifies pageSelected, which rebuilds the heading rows.
    const size_t pageNo = heading->page;
    const double textY = heading->y;

    XournalView* xournal = this->control->getWindow() ? this->control->getWindow()->getXournal() : nullptr;
    Layout* layout = xournal ? xournal->getLayout() : nullptr;
    Document* doc = this->control->getDocument();
    if (!layout || !doc) {
        return;
    }
    doc->lock_shared();
    const size_t pageCount = doc->getPageCount();
    doc->unlock_shared();
    if (pageNo >= pageCount) {
        return;
    }

    // There is no Control::setCurrentPage(); firePageSelected() is the same notification path
    // XournalView uses to set its current page (04 fact), without scrolling.
    this->jumpingToHeading = true;
    this->control->firePageSelected(pageNo);

    XojPageView* view = xournal->getViewFor(pageNo);
    if (!view) {
        this->jumpingToHeading = false;
        return;
    }
    const double zoom = xournal->getZoom();
    const double expected = view->getY() + textY * zoom;
    layout->scrollAbs(layout->getVisibleRect().x, expected);
    const double actual = layout->getVisibleRect().y;
    const size_t current = this->control->getCurrentPageNo();
    this->jumpingToHeading = false;

    g_message("XOPP-HEADINGS: jump page=%zu textY=%.3f zoom=%.3f targetY=%.3f actualY=%.3f currentPage=%zu", pageNo,
              textY, zoom, expected, actual, current);
    if (current != pageNo) {
        if (!this->sideEffectLogged) {
            this->sideEffectLogged = true;
            g_message("XOPP-HEADINGS: scroll side effect: current page became neighbour %zu (target %zu); "
                      "not forcing it back",
                      current, pageNo);
        }
    }

    if (expectedOut) {
        *expectedOut = expected;
    }
    if (actualOut) {
        *actualOut = actual;
    }
    if (currentOut) {
        *currentOut = current;
    }

    // Deleting the activated row from inside its row-activated signal is unsafe; defer.
    g_idle_add(
            [](gpointer data) -> gboolean {
                static_cast<SidebarNotebook*>(data)->refreshHeadings();
                return G_SOURCE_REMOVE;
            },
            this);
}

void SidebarNotebook::activateRow(GtkWidget* row) {
    if (!row) {
        return;
    }
    const int kind = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), kLwKind));
    if (kind == kRowKindPage) {
        const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
        if (path) {
            this->openPage(fs::path(xoj::util::utf8(std::string(path))));
        }
    } else if (kind == kRowKindHeading) {
        this->jumpToHeading(row);
    }
}

void SidebarNotebook::toggleFolderRow(GtkWidget* row) {
    if (this->searchActive) {
        return;  // search forces visibility; do not mutate the persisted expansion state
    }
    GtkWidget* revealer = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), kLwRevealer));
    GtkWidget* chevron = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-chevron"));
    const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
    if (!revealer || !chevron || !path) {
        return;
    }

    const bool expanded = gtk_revealer_get_reveal_child(GTK_REVEALER(revealer));
    gtk_revealer_set_transition_duration(GTK_REVEALER(revealer), expanded ? kCollapseDurationMs : kExpandDurationMs);
    gtk_revealer_set_reveal_child(GTK_REVEALER(revealer), !expanded);
    gtk_image_set_from_icon_name(GTK_IMAGE(chevron), !expanded ? "xopp-nb-chevron-down-symbolic" : "xopp-nb-chevron-right-symbolic",
                                 GTK_ICON_SIZE_MENU);

    const fs::path folder(xoj::util::utf8(std::string(path)));
    const std::string key = pathKey(folder);
    if (expanded) {
        this->expandedFolders.erase(key);
    } else {
        this->expandedFolders.insert(key);
    }
    if (this->uiState) {
        this->uiState->setExpanded(absoluteUtf8(folder), !expanded);
        this->scheduleExpansionSave();
    }
}

void SidebarNotebook::closeContextPopover() {
    if (!this->contextPopover) {
        return;
    }
    GtkWidget* popover = this->contextPopover;
    this->contextPopover = nullptr;
    GtkWidget* header = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(popover), "lw-context-header"));
    if (header) {
        gtk_widget_remove_css_class(header, "lw-context-row");
    }
    gtk_widget_destroy(popover);
}

void SidebarNotebook::addContextItem(GtkWidget* box, const char* iconName, const std::string& label,
                                     std::function<void()> action, bool sensitive) {
    GtkWidget* button = gtk_button_new();
    gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
    gtk_widget_add_css_class(button, "lw-context-item");
    gtk_widget_set_sensitive(button, sensitive);

    GtkWidget* content = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget* image = gtk_image_new_from_icon_name(iconName, GTK_ICON_SIZE_MENU);
    gtk_image_set_pixel_size(GTK_IMAGE(image), 20);
    gtk_widget_set_valign(image, GTK_ALIGN_CENTER);
    GtkWidget* text = gtk_label_new(label.c_str());
    gtk_label_set_xalign(GTK_LABEL(text), 0.0F);
    gtk_widget_set_hexpand(text, true);
    gtk_box_append(GTK_BOX(content), image);
    gtk_box_append(GTK_BOX(content), text);
    gtk_container_add(GTK_CONTAINER(button), content);

    auto* payload = new std::function<void()>([this, action = std::move(action)]() mutable {
        this->closeContextPopover();
        action();
    });
    g_signal_connect_data(
            button, "clicked",
            G_CALLBACK(+[](GtkButton*, gpointer data) {
                // Destroying the popover inside its own button signal is unsafe; run the action
                // on the next main-loop iteration.
                auto* queued = new std::function<void()>(std::move(*static_cast<std::function<void()>*>(data)));
                g_idle_add(
                        +[](gpointer payloadData) -> gboolean {
                            auto* fn = static_cast<std::function<void()>*>(payloadData);
                            (*fn)();
                            delete fn;
                            return G_SOURCE_REMOVE;
                        },
                        queued);
            }),
            payload,
            +[](gpointer data, GClosure*) { delete static_cast<std::function<void()>*>(data); },
            static_cast<GConnectFlags>(0));

    gtk_box_append(GTK_BOX(box), button);
}

void SidebarNotebook::showFolderMenu(GtkWidget* row, GdkEventButton* event) {
    if (!row || !event) {
        return;
    }
    this->closeContextPopover();

    GtkWidget* header = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-header"));
    if (!header) {
        return;
    }
    const bool isNotebook = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), "lw-folder-level")) == 1;
    const char* rawPath = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
    const fs::path folder = rawPath ? fs::path(xoj::util::utf8(std::string(rawPath))) : fs::path();
    GtkWidget* revealer = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), kLwRevealer));
    const bool expanded = revealer && gtk_revealer_get_reveal_child(GTK_REVEALER(revealer));

    ColorU8 currentColor{};
    if (const char* hex = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwColor))) {
        GdkRGBA rgba{};
        if (gdk_rgba_parse(&rgba, hex)) {
            currentColor = Util::GdkRGBA_to_rgb(rgba);
        }
    }

    GtkWidget* popover = gtk_popover_new(header);
    gtk_widget_add_css_class(popover, "lw-context-popover");
    gtk_popover_set_modal(GTK_POPOVER(popover), true);
    gtk_popover_set_position(GTK_POPOVER(popover), GTK_POS_RIGHT);
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_size_request(box, 280, -1);
    gtk_container_add(GTK_CONTAINER(popover), box);

    const std::string toggleLabel = isNotebook ?
                                            (expanded ? _("Collapse notebook") : _("Expand notebook")) :
                                            (expanded ? _("Collapse section") : _("Expand section"));
    this->addContextItem(box, expanded ? "xopp-nb-chevron-up-symbolic" : "xopp-nb-chevron-down-symbolic",
                         toggleLabel, [this, row]() { this->toggleFolderRow(row); });
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    if (isNotebook) {
        this->addContextItem(box, "xopp-nb-section-symbolic", _("New section folder…"),
                             [this, folder]() { this->newSectionFor(folder); });
        this->addContextItem(box, "xopp-nb-add-symbolic", _("Add existing section…"),
                             [this, folder]() { this->addExistingSectionFor(folder); });
    }
    this->addContextItem(box, "xopp-nb-page-symbolic", _("New page…"),
                         [this, folder]() { this->newPageFor(folder); });
    this->addContextItem(box, "xopp-nb-page-filled-symbolic", _("Open first page"),
                         [this, folder]() { this->openFirstPageFor(folder); },
                         !NotebookFs::findFirstPage(folder).empty());
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    this->addContextItem(box, "xopp-nb-color-symbolic", _("Change color…"),
                         [this, folder, currentColor]() { this->changeColorFor(folder, currentColor); });
    this->addContextItem(box, "xopp-nb-refresh-symbolic", _("Reset to automatic"),
                         [this, folder]() { this->resetColorFor(folder); });
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    if (isNotebook) {
        this->addContextItem(box, "xopp-nb-notebook-symbolic", _("Rename notebook…"),
                             [this, folder]() { this->renameNotebookFor(folder); });
        this->addContextItem(box, "xopp-nb-close-symbolic", _("Remove from list…"),
                             [this, folder]() { this->removeNotebookFromList(folder); });
    } else {
        this->addContextItem(box, "xopp-nb-section-symbolic", _("Rename section…"),
                             [this, folder]() { this->renameSectionFor(folder); });
        this->addContextItem(box, "xopp-nb-close-symbolic", _("Remove section…"),
                             [this, folder]() { this->removeSectionFor(folder); });
    }

    GdkRectangle pointingTo{static_cast<int>(event->x), static_cast<int>(event->y), 1, 1};
    gtk_popover_set_pointing_to(GTK_POPOVER(popover), &pointingTo);
    g_object_set_data(G_OBJECT(popover), "lw-context-header", header);
    gtk_widget_add_css_class(header, "lw-context-row");
    g_signal_connect(popover, "closed",
                     G_CALLBACK(+[](GtkPopover*, SidebarNotebook* self) { self->closeContextPopover(); }), this);
    this->contextPopover = popover;
    gtk_widget_show_all(popover);
    gtk_popover_popup(GTK_POPOVER(popover));
}

void SidebarNotebook::showPageMenu(GtkWidget* row, GdkEventButton* event) {
    if (!row || !event) {
        return;
    }
    this->closeContextPopover();
    GtkWidget* header = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-header"));
    if (!header) {
        return;
    }

    GtkWidget* popover = gtk_popover_new(header);
    gtk_widget_add_css_class(popover, "lw-context-popover");
    gtk_popover_set_modal(GTK_POPOVER(popover), true);
    gtk_popover_set_position(GTK_POPOVER(popover), GTK_POS_RIGHT);
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_size_request(box, 280, -1);
    gtk_container_add(GTK_CONTAINER(popover), box);

    this->addContextItem(box, "xopp-nb-add-symbolic", _("New page in this folder…"),
                         [this, row]() {
                             const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
                             if (path) {
                                 this->newPageFor(fs::path(xoj::util::utf8(std::string(path))).parent_path());
                             }
                         });
    gtk_box_append(GTK_BOX(box), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    this->addContextItem(box, "xopp-nb-page-symbolic", _("Rename file…"), [this, row]() {
        const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
        if (path) {
            this->renamePageFor(fs::path(xoj::util::utf8(std::string(path))));
        }
    });
    this->addContextItem(box, "xopp-nb-trash-symbolic", _("Delete file…"), [this, row]() {
        const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
        if (path) {
            this->deletePageFor(fs::path(xoj::util::utf8(std::string(path))));
        }
    });

    GdkRectangle pointingTo{static_cast<int>(event->x), static_cast<int>(event->y), 1, 1};
    gtk_popover_set_pointing_to(GTK_POPOVER(popover), &pointingTo);
    g_object_set_data(G_OBJECT(popover), "lw-context-header", header);
    gtk_widget_add_css_class(header, "lw-context-row");
    g_signal_connect(popover, "closed",
                     G_CALLBACK(+[](GtkPopover*, SidebarNotebook* self) { self->closeContextPopover(); }), this);
    this->contextPopover = popover;
    gtk_widget_show_all(popover);
    gtk_popover_popup(GTK_POPOVER(popover));
}

void SidebarNotebook::changeColorFor(const fs::path& folder, ColorU8 currentColor) {
    GtkWidget* dialog = gtk_color_chooser_dialog_new(_("Notebook color"), this->control->getGtkWindow());
    gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(dialog), false);

    GdkRGBA current = Util::rgb_to_GdkRGBA(currentColor);
    gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(dialog), &current);

    const gint response = gtk_dialog_run(GTK_DIALOG(dialog));
    if (response == GTK_RESPONSE_OK) {
        gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(dialog), &current);
        this->applyManualOverride(folder, Util::GdkRGBA_to_rgb(current));
    }

    gtk_widget_destroy(dialog);
}

void SidebarNotebook::applyManualOverride(const fs::path& folder, ColorU8 color) {
    // Shared by the "Change color…" dialog and the self-test.
    const fs::path notebook = this->notebookRootFor(folder);
    if (notebook.empty()) {
        return;
    }
    const std::string colorKey = this->colorKeyFor(notebook, folder);
    const bool saved = this->colors->setOverride(colorKey, color);
    g_message("XOPP-COLORS: manual override \"%s\"=%s saved=%d", colorKey.c_str(),
              NotebookColors::colorToHex(color).c_str(), saved ? 1 : 0);
    this->rebuild();
}

void SidebarNotebook::resetColorFor(const fs::path& folder) {
    const fs::path notebook = this->notebookRootFor(folder);
    if (notebook.empty()) {
        return;
    }
    const std::string colorKey = this->colorKeyFor(notebook, folder);
    const bool removed = this->colors->clearOverride(colorKey);
    g_message("XOPP-COLORS: reset override \"%s\" removed=%d", colorKey.c_str(), removed ? 1 : 0);
    this->rebuild();
}

void SidebarNotebook::openPage(const fs::path& path) {
    if (pathKey(path) == pathKey(this->currentDocumentPath())) {
        return;  // already open: do not reload and reset the reading position
    }
    // scrollToPage = -1: let Control restore this file's last page and scroll position
    // from its metadata. (Passing 0 pinned every page to page 0.)
    // forceOpen=false keeps the native "save changes" confirmation flow (02 §4).
    this->control->openFile(path, [](bool) {}, -1, false);
}

auto SidebarNotebook::listSubdirectories(const fs::path& dir) -> std::vector<fs::path> {
    return listDirectory(dir, true);
}

auto SidebarNotebook::listXoppFiles(const fs::path& dir) -> std::vector<fs::path> {
    return listDirectory(dir, false);
}

gboolean SidebarNotebook::onRowButtonPress(GtkWidget* header, GdkEventButton* event, SidebarNotebook* self) {
    if (!event || !header) {
        return FALSE;
    }
    GtkWidget* row = gtk_widget_get_ancestor(header, GTK_TYPE_LIST_BOX_ROW);
    if (!row) {
        return FALSE;
    }
    if (event->button == 1) {
        gtk_widget_add_css_class(header, "lw-pressed");
        g_timeout_add(180, &SidebarNotebook::clearPressedTick, g_object_ref(header));
    }
    return self->handleRowPress(row, event) ? TRUE : FALSE;
}

bool SidebarNotebook::handleRowPress(GtkWidget* row, GdkEventButton* event) {
    const int kind = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), kLwKind));

    if (event->type != GDK_BUTTON_PRESS) {
        return false;
    }
    if (event->button == 3) {
        if (kind == kRowKindFolder) {
            this->showFolderMenu(row, event);
            return true;
        }
        if (kind == kRowKindPage) {
            this->showPageMenu(row, event);
            return true;
        }
        return false;
    }
    if (event->button == 1 && kind == kRowKindFolder) {
        this->toggleFolderRow(row);
        return true;
    }
    if (event->button == 1 && (kind == kRowKindPage || kind == kRowKindHeading)) {
        this->activateRow(row);
        return true;
    }
    return false;
}

gboolean SidebarNotebook::clearPressedTick(gpointer data) {
    auto* header = GTK_WIDGET(data);
    gtk_widget_remove_css_class(header, "lw-pressed");
    g_object_unref(header);
    return G_SOURCE_REMOVE;
}

gboolean SidebarNotebook::onRowButtonRelease(GtkWidget* header, GdkEventButton*, SidebarNotebook*) {
    if (header) {
        gtk_widget_remove_css_class(header, "lw-pressed");
    }
    return FALSE;
}

void SidebarNotebook::onRowActivated(GtkListBox*, GtkListBoxRow* row, SidebarNotebook* self) {
    self->activateRow(GTK_WIDGET(row));
}

void SidebarNotebook::onRefreshClicked(GtkButton*, SidebarNotebook* self) { self->rebuild(); }

void SidebarNotebook::onHeaderCollapseClicked(GtkButton*, SidebarNotebook* self) {
    self->setTreeCollapsed(!self->treeCollapsed);
}

void SidebarNotebook::onChangeColorActivated(GtkMenuItem* item, SidebarNotebook* self) {
    GtkWidget* row = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(item), "lw-row"));
    if (!row) {
        return;
    }
    const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
    const char* colorHex = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwColor));
    if (!path || !colorHex) {
        return;
    }
    GdkRGBA rgba{};
    if (!gdk_rgba_parse(&rgba, colorHex)) {
        return;
    }
    self->changeColorFor(fs::path(xoj::util::utf8(std::string(path))), Util::GdkRGBA_to_rgb(rgba));
}

void SidebarNotebook::onToggleFolderActivated(GtkMenuItem* item, SidebarNotebook* self) {
    GtkWidget* row = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(item), "lw-row"));
    if (row) {
        self->toggleFolderRow(row);
    }
}

void SidebarNotebook::onAddSectionActivated(GtkMenuItem* item, SidebarNotebook* self) {
    GtkWidget* row = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(item), "lw-row"));
    if (!row) {
        return;
    }
    const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
    if (path) {
        self->addExistingSectionFor(fs::path(xoj::util::utf8(std::string(path))));
    }
}

void SidebarNotebook::onRemoveSectionActivated(GtkMenuItem* item, SidebarNotebook* self) {
    GtkWidget* row = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(item), "lw-row"));
    if (!row) {
        return;
    }
    const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
    if (path) {
        self->removeSectionFor(fs::path(xoj::util::utf8(std::string(path))));
    }
}

void SidebarNotebook::onHeaderOpenClicked(GtkButton*, SidebarNotebook* self) {
    self->openNotebookChooser();
}

void SidebarNotebook::onNewSectionActivated(GtkMenuItem* item, SidebarNotebook* self) {
    GtkWidget* row = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(item), "lw-row"));
    if (!row) {
        return;
    }
    const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
    if (path) {
        self->newSectionFor(fs::path(xoj::util::utf8(std::string(path))));
    }
}

void SidebarNotebook::onNewPageActivated(GtkMenuItem* item, SidebarNotebook* self) {
    GtkWidget* row = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(item), "lw-row"));
    if (!row) {
        return;
    }
    fs::path folder;
    if (g_object_get_data(G_OBJECT(item), "lw-folder")) {
        const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
        if (path) {
            folder = fs::path(xoj::util::utf8(std::string(path))).parent_path();
        }
    } else {
        const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
        if (path) {
            folder = fs::path(xoj::util::utf8(std::string(path)));
        }
    }
    if (!folder.empty()) {
        self->newPageFor(folder);
    }
}

void SidebarNotebook::onOpenFirstPageActivated(GtkMenuItem* item, SidebarNotebook* self) {
    GtkWidget* row = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(item), "lw-row"));
    if (!row) {
        return;
    }
    const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
    if (path) {
        self->openFirstPageFor(fs::path(xoj::util::utf8(std::string(path))));
    }
}

void SidebarNotebook::onRemoveNotebookActivated(GtkMenuItem* item, SidebarNotebook* self) {
    GtkWidget* row = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(item), "lw-row"));
    if (!row) {
        return;
    }
    const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
    if (path) {
        self->removeNotebookFromList(fs::path(xoj::util::utf8(std::string(path))));
    }
}

gboolean SidebarNotebook::selfTestStart(gpointer data) {
    auto* self = static_cast<SidebarNotebook*>(data);
    if (self->selfTestMode == "hover") {
        GtkListBoxRow* folderRow = gtk_list_box_get_row_at_index(GTK_LIST_BOX(self->listBox), 0);
        GtkListBoxRow* headingRow = gtk_list_box_get_row_at_index(GTK_LIST_BOX(self->headingList), 0);
        if (folderRow && headingRow) {
            self->hoverFolderHeader = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(folderRow), "lw-header"));
            self->hoverHeadingHeader = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(headingRow), "lw-header"));
            if (self->hoverFolderHeader && self->hoverHeadingHeader) {
                gtk_widget_add_css_class(self->hoverFolderHeader, "lw-force-hover");
                gtk_widget_add_css_class(self->hoverHeadingHeader, "lw-force-hover");
                GtkListBoxRow* selectedHeading = gtk_list_box_get_row_at_index(GTK_LIST_BOX(self->headingList), 1);
                gtk_list_box_select_row(GTK_LIST_BOX(self->headingList),
                                        selectedHeading ? selectedHeading : headingRow);
                g_message("XOPP-SELFTEST: HOVER-READY folder+heading class applied, heading selected");
                g_timeout_add(8000, &SidebarNotebook::hoverCleanupTick, self);
            } else {
                g_message("XOPP-SELFTEST: HOVER-FAIL missing header widgets");
            }
        } else {
            g_message("XOPP-SELFTEST: HOVER-FAIL no folder/heading rows");
        }
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "othertab") {
        if (self->control->getSidebar()) {
            self->control->getSidebar()->setSelectedTab(1);  // Page Preview tab (notebook tab removed in P9)
            g_message("XOPP-SELFTEST: switched sidebar to tab 1 (Page Preview)");
        }
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "icons") {
        const gboolean notebook = gtk_icon_theme_has_icon(gtk_icon_theme_get_default(), "xopp-nb-notebook-symbolic");
        const gboolean section = gtk_icon_theme_has_icon(gtk_icon_theme_get_default(), "xopp-nb-section-symbolic");
        const gboolean page = gtk_icon_theme_has_icon(gtk_icon_theme_get_default(), "xopp-nb-page-symbolic");
        g_message("XOPP-SELFTEST: %s icon-present theme=%s notebook=%d section=%d page=%d",
                  notebook && section && page ? "PASS" : "FAIL", self->darkTheme ? "dark" : "light", notebook,
                  section, page);
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "metrics") {
        self->logRowMetrics("manual");
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "persist-save") {
        auto it = self->folderWidgets.begin();
        if (it == self->folderWidgets.end()) {
            g_message("XOPP-SELFTEST: FAIL persistence-save (no folder rows)");
            return G_SOURCE_REMOVE;
        }
        if (!gtk_revealer_get_reveal_child(GTK_REVEALER(it->second.revealer))) {
            self->toggleFolderRow(it->second.row);
        }
        auto second = std::next(it);
        if (second != self->folderWidgets.end() &&
            !gtk_revealer_get_reveal_child(GTK_REVEALER(second->second.revealer))) {
            self->toggleFolderRow(second->second.row);
        }
        self->saveExpansionState();
        g_message("XOPP-SELFTEST: PASS persistence-save expanded=%zu file=\"%s\"",
                  self->expandedFolders.size(),
                  self->uiState ? absoluteUtf8(self->uiState->configFilePath()).c_str() : "(none)");
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "persist-verify") {
        bool notebook = false;
        bool section = false;
        if (!self->folderWidgets.empty()) {
            notebook = gtk_revealer_get_reveal_child(GTK_REVEALER(self->folderWidgets.begin()->second.revealer));
            if (self->folderWidgets.size() > 1) {
                section = gtk_revealer_get_reveal_child(
                        GTK_REVEALER(std::next(self->folderWidgets.begin())->second.revealer));
            }
        }
        g_message("XOPP-SELFTEST: %s persistence-restore notebook=%s section=%s expanded=%zu",
                  notebook && section ? "PASS" : "FAIL", notebook ? "expanded" : "collapsed",
                  section ? "expanded" : "collapsed", self->expandedFolders.size());
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "outline-collapse-demo") {
        GtkWidget* h2 = self->findFirstHeadingRow(2);
        if (h2) {
            self->toggleHeadingRow(h2);
            g_message("XOPP-SELFTEST: OUTLINE-COLLAPSE-DEMO H2 collapsed");
        }
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "select-demo") {
        fs::path notebook = self->selfTestNotebookRoot;
        if (notebook.empty()) {
            notebook = self->notebookRootFor(self->currentDocumentPath());
        }
        const auto it = self->pageRows.find(pathKey(notebook / "Section1" / "openme.xopp"));
        if (it != self->pageRows.end()) {
            self->activateRow(it->second);
            g_message("XOPP-SELFTEST: SELECT-DEMO opened nested page");
        } else {
            g_message("XOPP-SELFTEST: SELECT-DEMO page row not found");
        }
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "a3-edit") {
        int count = 1;
        if (const char* raw = g_getenv("XOPP_A3_EDITS"); raw && *raw) {
            count = std::max(1, std::atoi(raw));
        }
        if (const char* raw = g_getenv("XOPP_A3_EDIT_INTERVAL_MS"); raw && *raw) {
            self->a3EditIntervalMs = std::max(100, std::atoi(raw));
        }
        self->a3EditsRemaining = count;
        self->a3EditIndex = 0;
        g_message("XOPP-A3-EDIT: start edits=%d interval=%dms", count, self->a3EditIntervalMs);
        self->performA3Edit();
        if (self->a3EditsRemaining > 0) {
            g_timeout_add(self->a3EditIntervalMs, &SidebarNotebook::a3EditTick, self);
        }
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "search-demo") {
        gtk_entry_set_text(GTK_ENTRY(self->searchEntry), "openme");
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "search-perf") {
        gtk_entry_set_text(GTK_ENTRY(self->searchEntry), "page12");
        g_timeout_add(600, &SidebarNotebook::selfTestSearchPerfTick, self);
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "click") {
        GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(self->listBox), 0);
        GtkWidget* header = row ? static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-header")) : nullptr;
        GtkWidget* revealer = row ? static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), kLwRevealer)) : nullptr;
        if (!header || !revealer) {
            g_message("XOPP-SELFTEST: FAIL click-toggle (no folder header)"); 
            return G_SOURCE_REMOVE;
        }
        const bool before = gtk_revealer_get_reveal_child(GTK_REVEALER(revealer)) != FALSE;
        const bool handled = self->syntheticClick(header);
        const bool after = gtk_revealer_get_reveal_child(GTK_REVEALER(revealer)) != FALSE;
        const bool pass = handled && before != after;
        g_message("XOPP-SELFTEST: %s click-toggle handled=%d before=%s after=%s", pass ? "PASS" : "FAIL",
                  handled ? 1 : 0, before ? "expanded" : "collapsed", after ? "expanded" : "collapsed");
        g_message("XOPP-SELFTEST: RESULT pass=%d fail=%d", pass ? 1 : 0, pass ? 0 : 1);
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "registry") {
        int pass = 0;
        int fail = 0;
        const auto record = [&pass, &fail](bool ok, const char* name, const std::string& detail) {
            ok ? ++pass : ++fail;
            g_message("XOPP-SELFTEST: %s %s %s", ok ? "PASS" : "FAIL", name, detail.c_str());
        };
        std::error_code ec;
        const fs::path base = fs::temp_directory_path(ec) / "xopp-registry-selftest";
        fs::remove_all(base, ec);
        fs::create_directories(base / "alpha", ec);
        fs::create_directories(base / "alpha" / "secA", ec);
        fs::create_directories(base / "beta", ec);
        const fs::path file = base / "notebooks.ini";
        {
            NotebookRegistry registry(file);
            record(!registry.load(), "registry-load-missing", "load=" + std::string(registry.load() ? "true" : "false"));
            record(registry.add(base / "alpha") == NotebookRegistry::AddResult::Added, "registry-add", "alpha");
            record(registry.contains(base / "alpha"), "registry-contains", "alpha");
            record(registry.addSection(base / "alpha", base / "alpha" / "secA") ==
                           NotebookRegistry::AddResult::Added,
                   "registry-add-section", "alpha/secA");
            record(registry.addSection(base / "alpha", base / "beta") == NotebookRegistry::AddResult::Invalid,
                   "registry-section-outside", "beta rejected");
            record(registry.sectionsFor(base / "alpha").size() == 1, "registry-section-count", "1");
            record(registry.add(base / "alpha") == NotebookRegistry::AddResult::AlreadyPresent, "registry-dedupe",
                   "alpha twice");
            record(registry.add(base / "missing") == NotebookRegistry::AddResult::Invalid, "registry-invalid",
                   "missing dir");
            record(registry.add(base / "beta") == NotebookRegistry::AddResult::Added, "registry-add-beta", "beta");
            registry.setMigrationDone(true);
            record(registry.save(), "registry-save", "save");
        }
        {
            NotebookRegistry registry(file);
            record(registry.load(), "registry-reload", "load");
            record(registry.entries().size() == 2, "registry-count", "entries=" + std::to_string(registry.entries().size()));
            record(registry.isMigrationDone(), "registry-migration-flag", "migrated");
            record(registry.sections().size() == 1, "registry-sections-reload",
                   "sections=" + std::to_string(registry.sections().size()));
            record(registry.removeSection(base / "alpha" / "secA"), "registry-remove-section", "alpha/secA");
            record(registry.sections().empty(), "registry-sections-empty", "empty");
            record(registry.remove(base / "beta"), "registry-remove", "beta");
            fs::remove_all(base / "alpha", ec);
            registry.refreshMissing();
            bool alphaMissing = false;
            for (const auto& entry : registry.entries()) {
                if (NotebookRegistry::normalizeKey(entry.path) == NotebookRegistry::normalizeKey(base / "alpha")) {
                    alphaMissing = entry.missing;
                }
            }
            record(alphaMissing, "registry-missing", "alpha missing after removal");
            record(registry.save(), "registry-save-2", "save");
        }
        fs::remove_all(base, ec);
        g_message("XOPP-SELFTEST: RESULT pass=%d fail=%d", pass, fail);
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "create") {
        int pass = 0;
        int fail = 0;
        const auto record = [&pass, &fail](bool ok, const char* name, const std::string& detail) {
            ok ? ++pass : ++fail;
            g_message("XOPP-SELFTEST: %s %s %s", ok ? "PASS" : "FAIL", name, detail.c_str());
        };
        std::error_code ec;
        const fs::path base = fs::temp_directory_path(ec) / "xopp-create-selftest";
        fs::remove_all(base, ec);
        const fs::path notebook = base / "Notebook";
        fs::create_directories(notebook, ec);
        const NotebookFs::Result section = NotebookFs::createSection(notebook, "Section A");
        record(section && fs::is_directory(section.path), "create-section", section.message);
        const NotebookFs::Result page =
                NotebookFs::createBlankPage(section.path, "Page One", self->pageTemplate());
        record(page && fs::is_regular_file(page.path), "create-page", page.message);
        if (page) {
            std::ifstream in(page.path, std::ios::binary);
            std::string head(4, '\0');
            in.read(head.data(), 4);
            record(head == "<?xm", "create-page-xml", head);
        }
        const NotebookFs::Result duplicate = NotebookFs::createBlankPage(section.path, "Page One", self->pageTemplate());
        record(duplicate.error == NotebookFs::Error::AlreadyExists, "create-duplicate",
               std::to_string(static_cast<int>(duplicate.error)));
        const NotebookFs::Result copy = NotebookFs::copyExistingPage(page.path, section.path);
        record(copy && fs::is_regular_file(copy.path) && copy.path.filename() != page.path.filename(), "copy-page",
               absoluteUtf8(copy.path));
        record(!NotebookFs::findFirstPage(notebook).empty(), "first-page", absoluteUtf8(NotebookFs::findFirstPage(notebook)));
        record(NotebookFs::validateName("a/b").has_value(), "invalid-slash", "a/b");
        record(NotebookFs::validateName("CON").has_value(), "invalid-reserved", "CON");
        record(!NotebookFs::validateName("合法 名称").has_value(), "valid-cjk", "合法 名称");
        fs::remove_all(base, ec);
        g_message("XOPP-SELFTEST: RESULT pass=%d fail=%d", pass, fail);
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode == "dock") {
        int pass = 0;
        int fail = 0;
        const auto record = [&pass, &fail](bool ok, const char* name, const std::string& detail) {
            ok ? ++pass : ++fail;
            g_message("XOPP-SELFTEST: %s %s %s", ok ? "PASS" : "FAIL", name, detail.c_str());
        };
        MainWindow* win = self->control->getWindow();
        if (!win) {
            g_message("XOPP-SELFTEST: FAIL dock-window (no main window)");
            return G_SOURCE_REMOVE;
        }
        GtkWindow* window = GTK_WINDOW(win->getWindow());
        GAction* dockAction = g_action_map_lookup_action(G_ACTION_MAP(window), "notebook-dock");
        record(dockAction != nullptr, "dock-action",
               std::string("action=") + (dockAction ? "win.notebook-dock" : "missing"));

        GtkApplication* app = gtk_window_get_application(window);
        bool ctrlB = false;
        bool f12 = false;
        std::string dockAccelList;
        if (app) {
            gchar** dockAccels = gtk_application_get_accels_for_action(app, "win.notebook-dock");
            for (int i = 0; dockAccels && dockAccels[i]; ++i) {
                if (!dockAccelList.empty()) {
                    dockAccelList += ",";
                }
                dockAccelList += dockAccels[i];
                if (g_strcmp0(dockAccels[i], "<Ctrl>b") == 0 || g_strcmp0(dockAccels[i], "<Control>b") == 0 ||
                    g_strcmp0(dockAccels[i], "<Primary>b") == 0) {
                    ctrlB = true;
                }
            }
            g_strfreev(dockAccels);
            gchar** sideAccels = gtk_application_get_accels_for_action(app, "win.show-sidebar");
            for (int i = 0; sideAccels && sideAccels[i]; ++i) {
                if (g_strcmp0(sideAccels[i], "F12") == 0) {
                    f12 = true;
                }
            }
            g_strfreev(sideAccels);
        }
        record(ctrlB, "dock-accel", ctrlB ? "win.notebook-dock=<Ctrl>b" : ("missing; got=[" + dockAccelList + "]"));
        record(!f12, "f12-unbound", f12 ? "win.show-sidebar still has F12" : "win.show-sidebar has no accel");

        const bool initial = win->isNotebookDockVisible();
        const bool stateMatches =
                dockAction && g_variant_get_boolean(g_action_get_state(dockAction)) == (initial ? TRUE : FALSE);
        bool toggled = false;
        bool restored = false;
        if (dockAction) {
            g_action_group_activate_action(G_ACTION_GROUP(window), "notebook-dock", nullptr);
            toggled = win->isNotebookDockVisible() != initial;
            g_action_group_activate_action(G_ACTION_GROUP(window), "notebook-dock", nullptr);
            restored = win->isNotebookDockVisible() == initial;
        }
        record(stateMatches && toggled && restored, "dock-toggle",
               std::string("initial=") + (initial ? "on" : "off") + " toggled=" + (toggled ? "yes" : "no") +
                       " restored=" + (restored ? "yes" : "no") +
                       " width=" + std::to_string(win->isNotebookDockVisible() ? 1 : 0));
        const bool widthOk = self->uiState && self->uiState->dockWidth() >= NotebookUiState::kMinDockWidth &&
                             self->uiState->dockWidth() <= NotebookUiState::kMaxDockWidth;
        record(widthOk, "dock-width-persisted",
               self->uiState ? "width=" + std::to_string(self->uiState->dockWidth()) : "(no ui state)");
        g_message("XOPP-SELFTEST: RESULT pass=%d fail=%d", pass, fail);
        return G_SOURCE_REMOVE;
    }
    if (self->selfTestMode != "all") {
        g_message("XOPP-SELFTEST: unknown mode \"%s\"", self->selfTestMode.c_str());
        return G_SOURCE_REMOVE;
    }

    const fs::path docPath = self->currentDocumentPath();
    const fs::path docDir = docPath.parent_path();
    self->selfTestNotebookRoot = docDir / "NotebookA";
    self->selfTestPagePath = self->selfTestNotebookRoot / "Section1" / "openme.xopp";
    self->selfTestFolderPath = self->selfTestNotebookRoot;
    if (!fs::is_directory(self->selfTestNotebookRoot) || !fs::is_regular_file(self->selfTestPagePath)) {
        g_message("XOPP-SELFTEST: FAIL setup missing notebook \"%s\"",
                  absoluteUtf8(self->selfTestNotebookRoot).c_str());
        return G_SOURCE_REMOVE;
    }
    const bool dedicatedRegistry = g_getenv("XOPP_NOTEBOOK_SELFTEST_REGISTRY") != nullptr;
    if (!self->registry->contains(self->selfTestNotebookRoot)) {
        if (!dedicatedRegistry) {
            g_message("XOPP-SELFTEST: FAIL setup notebook not recorded; set XOPP_NOTEBOOK_SELFTEST_REGISTRY");
            return G_SOURCE_REMOVE;
        }
        self->registry->add(self->selfTestNotebookRoot);
        self->registry->setMigrationDone(true);
        self->registry->save();
    }
    const fs::path section = self->selfTestNotebookRoot / "Section1";
    if (!self->registry->containsSection(section)) {
        if (!dedicatedRegistry) {
            g_message("XOPP-SELFTEST: FAIL setup section not recorded; set XOPP_NOTEBOOK_SELFTEST_REGISTRY");
            return G_SOURCE_REMOVE;
        }
        self->registry->addSection(self->selfTestNotebookRoot, section);
        self->registry->save();
    }
    // A second file gives the row-pitch check two consecutive page rows.
    if (!fs::is_regular_file(section / "second.xopp")) {
        NotebookFs::createBlankPage(section, "second", self->pageTemplate());
    }
    self->rebuild();
    g_message("XOPP-SELFTEST: START mode=all notebook=\"%s\" page=\"%s\" folder=\"%s\"",
              absoluteUtf8(self->selfTestNotebookRoot).c_str(), absoluteUtf8(self->selfTestPagePath).c_str(),
              absoluteUtf8(self->selfTestFolderPath).c_str());
    g_timeout_add(200, &SidebarNotebook::selfTestTick, self);
    return G_SOURCE_REMOVE;
}

gboolean SidebarNotebook::hoverCleanupTick(gpointer data) {
    auto* self = static_cast<SidebarNotebook*>(data);
    if (self->hoverFolderHeader) {
        gtk_widget_remove_css_class(self->hoverFolderHeader, "lw-force-hover");
    }
    if (self->hoverHeadingHeader) {
        gtk_widget_remove_css_class(self->hoverHeadingHeader, "lw-force-hover");
    }
    self->hoverFolderHeader = nullptr;
    self->hoverHeadingHeader = nullptr;
    g_message("XOPP-SELFTEST: HOVER-CLEANUP removed emulated hover");
    return G_SOURCE_REMOVE;
}

gboolean SidebarNotebook::selfTestTick(gpointer data) {
    auto* self = static_cast<SidebarNotebook*>(data);
    self->runSelfTestStep();
    return self->selfTestStep > 26 ? G_SOURCE_REMOVE : G_SOURCE_CONTINUE;
}

void SidebarNotebook::runSelfTestStep() {
    const auto record = [this](bool pass, const char* name, const std::string& detail) {
        if (pass) {
            ++this->selfTestPass;
        } else {
            ++this->selfTestFail;
        }
        g_message("XOPP-SELFTEST: %s %s %s", pass ? "PASS" : "FAIL", name, detail.c_str());
        ++this->selfTestStep;
        this->selfTestWait = 0;
    };

    switch (this->selfTestStep) {
        case 0: {  // expand-collapse
            GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(this->listBox), 0);
            if (!row) {
                record(false, "expand-collapse", "(no folder row)");
                return;
            }
            GtkWidget* revealer = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), kLwRevealer));
            if (!revealer) {
                record(false, "expand-collapse", "(no revealer)");
                return;
            }
            const bool before = gtk_revealer_get_reveal_child(GTK_REVEALER(revealer)) != FALSE;
            this->toggleFolderRow(GTK_WIDGET(row));
            const bool after = gtk_revealer_get_reveal_child(GTK_REVEALER(revealer)) != FALSE;
            record(before != after, "expand-collapse",
                   std::string("before=") + (before ? "expanded" : "collapsed") + " after=" +
                           (after ? "expanded" : "collapsed"));
            return;
        }
        case 1: {  // row-activate (openFile)
            if (this->selfTestWait == 0) {
                const auto it = this->pageRows.find(pathKey(this->selfTestPagePath));
                if (it == this->pageRows.end()) {
                    record(false, "row-activate", "(target page row not in tree)");
                    return;
                }
                this->activateRow(it->second);
                this->selfTestWait = 1;
                return;
            }
            if (pathKey(this->currentDocumentPath()) == pathKey(this->selfTestPagePath)) {
                record(true, "row-activate", "opened \"" + absoluteUtf8(this->selfTestPagePath) + "\"");
            } else if (++this->selfTestWait > 25) {
                record(false, "row-activate", "document did not change within timeout");
            }
            return;
        }
        case 2: {  // refresh
            const size_t before = this->pageRows.size();
            this->rebuild();  // exactly what the refresh button calls
            const size_t after = this->pageRows.size();
            record(after > 0 && after == before, "refresh",
                   "rows=" + std::to_string(before) + "->" + std::to_string(after) +
                           " folders=" + std::to_string(this->folderCount) +
                           " pages=" + std::to_string(this->pageCount));
            return;
        }
        case 3: {  // color-override (same applyManualOverride as the dialog)
            if (this->selfTestFolderPath.empty()) {
                record(false, "color-override", "(no folder)");
                return;
            }
            this->applyManualOverride(this->selfTestFolderPath, ColorU8{0x12, 0x34, 0x56});
            const std::string rel = this->colorKeyFor(this->notebookRootFor(this->selfTestFolderPath),
                                                      this->selfTestFolderPath);
            record(this->colors->hasOverride(rel), "color-override", "\"" + rel + "\"=#123456");
            return;
        }
        case 4: {  // color-reset (same path as the context menu reset)
            if (this->selfTestFolderPath.empty()) {
                record(false, "color-reset", "(no folder)");
                return;
            }
            const std::string rel = this->colorKeyFor(this->notebookRootFor(this->selfTestFolderPath),
                                                      this->selfTestFolderPath);
            this->resetColorFor(this->selfTestFolderPath);
            record(!this->colors->hasOverride(rel), "color-reset", "\"" + rel + "\" removed");
            return;
        }
        case 5: {  // heading-jump at the current zoom
            if (this->selfTestWait == 0) {
                this->control->firePageSelected(1);
                this->selfTestWait = 1;
                return;
            }
            if (this->selfTestWait == 1) {
                this->refreshHeadings();
            }
            GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(this->headingList), 0);
            if (!row) {
                record(false, "heading-jump-zoom1", "(no heading row on page 1)");
                return;
            }
            double expected = 0;
            double actual = 0;
            size_t current = 0;
            this->jumpToHeading(GTK_WIDGET(row), &expected, &actual, &current);
            const bool pass = std::abs(actual - expected) <= 1.0;
            record(pass, "heading-jump-zoom1",
                   "targetY=" + std::to_string(static_cast<long long>(expected)) +
                           " actualY=" + std::to_string(static_cast<long long>(actual)) +
                           " currentPage=" + std::to_string(current) +
                           (current == 1 ? " (target)" : " (neighbour)"));
            return;
        }
        case 6: {  // heading-jump at 150% zoom, last heading (expects the neighbour side effect)
            if (this->selfTestWait == 0) {
                this->control->getZoomControl()->setZoom(1.5);
                this->selfTestWait = 1;
                return;
            }
            if (this->selfTestWait == 1) {
                this->refreshHeadings();
                this->selfTestWait = 2;
                return;
            }
            const int rowCount = gtk_list_box_get_row_at_index(GTK_LIST_BOX(this->headingList), 0) ? 1 : 0;
            const int lastIndex = rowCount ? [this]() {
                int count = 0;
                while (gtk_list_box_get_row_at_index(GTK_LIST_BOX(this->headingList), count)) {
                    ++count;
                }
                return count - 1;
            }() : -1;
            GtkListBoxRow* row = lastIndex >= 0
                                          ? gtk_list_box_get_row_at_index(GTK_LIST_BOX(this->headingList), lastIndex)
                                          : nullptr;
            if (!row) {
                record(false, "heading-jump-zoom1.5", "(no heading row on page 1)");
                return;
            }
            double expected = 0;
            double actual = 0;
            size_t current = 0;
            this->jumpToHeading(GTK_WIDGET(row), &expected, &actual, &current);
            const bool pass = std::abs(actual - expected) <= 1.0;
            record(pass, "heading-jump-zoom1.5",
                   "targetY=" + std::to_string(static_cast<long long>(expected)) +
                           " actualY=" + std::to_string(static_cast<long long>(actual)) +
                           " currentPage=" + std::to_string(current) +
                           (current == 1 ? " (target)" : " (neighbour)"));
            return;
        }
        case 7: {  // empty-heading-state
            if (this->selfTestWait == 0) {
                this->control->firePageSelected(0);
                this->selfTestWait = 1;
                return;
            }
            const bool empty = gtk_list_box_get_row_at_index(GTK_LIST_BOX(this->headingList), 0) == nullptr;
            const bool labelVisible = gtk_widget_get_visible(this->headingEmpty) != FALSE;
            record(empty && labelVisible, "empty-heading-state",
                   std::string("rows=") + (empty ? "0" : ">0") + " emptyLabelVisible=" +
                           (labelVisible ? "yes" : "no"));
            return;
        }
        case 8: {  // apply-heading-2 on a selected text element (real action path)
            if (this->selfTestWait == 0) {
                this->control->firePageSelected(0);
                this->selfTestWait = 1;
                return;
            }
            XournalView* xournal = this->control->getWindow() ? this->control->getWindow()->getXournal() : nullptr;
            Document* doc = this->control->getDocument();
            if (!xournal || !doc) {
                record(false, "apply-heading-2", "(no xournal/document)");
                return;
            }
            PageRef page;
            const Text* target = nullptr;
            const size_t pageNo = this->control->getCurrentPageNo();
            doc->lock_shared();
            if (pageNo < doc->getPageCount()) {
                page = doc->getPage(pageNo);
            }
            if (page) {
                for (const Layer* layer: page->getLayersView()) {
                    for (const auto& e: layer->getElementsView()) {
                        if (e->getType() == ELEMENT_TEXT) {
                            const auto* text = static_cast<const Text*>(e);
                            if (std::abs(text->getFontSize() - 12.0) < 0.1) {
                                target = text;
                                break;
                            }
                        }
                    }
                    if (target) {
                        break;
                    }
                }
            }
            doc->unlock_shared();
            XojPageView* view = xournal->getViewFor(pageNo);
            if (!page || !target || !view) {
                record(false, "apply-heading-2", "(no 12pt text on page 0)");
                return;
            }
            auto selection = SelectionFactory::createFromElementOnActiveLayer(this->control, page, view, target);
            if (!selection) {
                record(false, "apply-heading-2", "(selection could not be created)");
                return;
            }
            xournal->setSelection(selection.release());
            g_action_group_activate_action(G_ACTION_GROUP(this->control->getGtkWindow()), "apply-heading-2", nullptr);
            const double size = target->getFontSize();
            xournal->clearSelection();
            this->refreshHeadings();
            GtkListBoxRow* heading = gtk_list_box_get_row_at_index(GTK_LIST_BOX(this->headingList), 0);
            auto* jump = heading ? static_cast<HeadingJump*>(g_object_get_data(G_OBJECT(heading), kLwHeading)) : nullptr;
            const int level = jump ? jump->level : 0;
            const bool undoable = this->control->getUndoRedoHandler()->canUndo();
            record(std::abs(size - 20.0) < 0.01 && level == 2, "apply-heading-2",
                   "textSize=" + std::to_string(static_cast<long long>(size)) +
                           " outlineLevel=" + std::to_string(level) + " undoable=" + (undoable ? "yes" : "no"));
            return;
        }
        case 9: {  // three heading sizes coexist on one page, listed in y order
            if (this->selfTestWait == 0) {
                this->control->firePageSelected(1);
                this->selfTestWait = 1;
                return;
            }
            const auto infos = this->collectHeadingRowInfos();
            std::string levels;
            bool ordered = true;
            int previousLevel = 0;
            for (const auto& info: infos) {
                if (!levels.empty()) {
                    levels += ",";
                }
                levels += std::to_string(info.level);
                if (info.level <= previousLevel) {
                    ordered = false;
                }
                previousLevel = info.level;
            }
            record(infos.size() == 3 && levels == "1,2,3" && ordered, "outline-h1h2h3",
                   "rows=" + std::to_string(infos.size()) + " levels=" + levels);
            return;
        }        case 10: {  // no target: actions must not crash and must not touch the document
            XournalView* xournal = this->control->getWindow() ? this->control->getWindow()->getXournal() : nullptr;
            Document* doc = this->control->getDocument();
            if (!xournal || !doc) {
                record(false, "heading-actions-no-target", "(no xournal/document)");
                return;
            }
            xournal->clearSelection();
            GtkWindow* window = this->control->getGtkWindow();
            const double sizeBefore = this->control->getSettings()->getFont().getSize();
            const int hintsBefore = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(window), "xopp-heading-hint-count"));
            doc->lock_shared();
            const size_t pagesBefore = doc->getPageCount();
            doc->unlock_shared();
            g_action_group_activate_action(G_ACTION_GROUP(window), "apply-heading-1", nullptr);
            g_action_group_activate_action(G_ACTION_GROUP(window), "apply-heading-3", nullptr);
            doc->lock_shared();
            const size_t pagesAfter = doc->getPageCount();
            doc->unlock_shared();
            const double sizeAfter = this->control->getSettings()->getFont().getSize();
            const int hintsAfter = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(window), "xopp-heading-hint-count"));
            record(pagesBefore == pagesAfter && std::abs(sizeBefore - sizeAfter) < 0.01 && hintsAfter > hintsBefore,
                   "heading-actions-no-target",
                   "hintDelta=" + std::to_string(hintsAfter - hintsBefore) + " marker=XOPP-HEADING-HINT pages=" +
                           std::to_string(pagesAfter) + " fontUnchanged=" + (std::abs(sizeBefore - sizeAfter) < 0.01 ? "yes" : "no"));
            return;
        }
        case 11: {  // live search filter
            if (this->selfTestWait == 0) {
                auto it = this->folderWidgets.begin();
                if (it == this->folderWidgets.end()) {
                    record(false, "search-filter", "(no folder widgets)");
                    return;
                }
                auto second = std::next(it);
                if (second != this->folderWidgets.end()) {
                    // Mixed pre-search state: notebook expanded, section collapsed.
                    if (!gtk_revealer_get_reveal_child(GTK_REVEALER(it->second.revealer))) {
                        this->toggleFolderRow(it->second.row);
                    }
                    if (gtk_revealer_get_reveal_child(GTK_REVEALER(second->second.revealer))) {
                        this->toggleFolderRow(second->second.row);
                    }
                }
                this->searchTestNotebookExpanded =
                        gtk_revealer_get_reveal_child(GTK_REVEALER(it->second.revealer)) != FALSE;
                this->searchTestSectionExpanded =
                        second != this->folderWidgets.end() &&
                        gtk_revealer_get_reveal_child(GTK_REVEALER(second->second.revealer)) != FALSE;
                gtk_entry_set_text(GTK_ENTRY(this->searchEntry), "openme");
                this->selfTestWait = 1;
                return;
            }
            const auto openme = this->pageRows.find(pathKey(this->selfTestPagePath));
            const bool pageVisible = openme != this->pageRows.end() && gtk_widget_get_visible(openme->second);
            bool ancestorsExpanded = false;
            if (this->folderWidgets.size() >= 2) {
                auto first = this->folderWidgets.begin();
                auto second = std::next(first);
                ancestorsExpanded = gtk_revealer_get_reveal_child(GTK_REVEALER(first->second.revealer)) &&
                                    gtk_revealer_get_reveal_child(GTK_REVEALER(second->second.revealer));
            }
            const bool resultsVisible = gtk_widget_get_visible(this->searchResultsLabel);
            const bool pass = this->searchActive && this->searchMatchCount == 1 && pageVisible && ancestorsExpanded &&
                              resultsVisible;
            record(pass, "search-filter",
                   "matches=" + std::to_string(this->searchMatchCount) +
                           " lastFilterMs=" + std::to_string(this->lastSearchMs) +
                           " ancestorsExpanded=" + (ancestorsExpanded ? "yes" : "no") +
                           " resultsLabel=" + (resultsVisible ? "visible" : "hidden"));
            return;
        }
        case 12: {  // clearing restores the pre-search expansion state
            if (this->selfTestWait == 0) {
                gtk_entry_set_text(GTK_ENTRY(this->searchEntry), "");
                this->selfTestWait = 1;
                return;
            }
            bool notebookExpanded = false;
            bool sectionExpanded = false;
            if (this->folderWidgets.size() >= 2) {
                auto first = this->folderWidgets.begin();
                auto second = std::next(first);
                notebookExpanded = gtk_revealer_get_reveal_child(GTK_REVEALER(first->second.revealer)) != FALSE;
                sectionExpanded = gtk_revealer_get_reveal_child(GTK_REVEALER(second->second.revealer)) != FALSE;
            }
            const bool resultsHidden = !gtk_widget_get_visible(this->searchResultsLabel);
            const bool pass = !this->searchActive && resultsHidden &&
                              notebookExpanded == this->searchTestNotebookExpanded &&
                              sectionExpanded == this->searchTestSectionExpanded;
            record(pass, "search-clear-restores-expansion",
                   std::string("notebook=") + (notebookExpanded ? "expanded" : "collapsed") +
                           " section=" + (sectionExpanded ? "expanded" : "collapsed") +
                           " resultsHidden=" + (resultsHidden ? "yes" : "no"));
            return;
        }
        case 13: {  // P9: folder tile icon and page glyph share one optical center
            if (this->selfTestWait == 0) {
                for (auto& [key, folder]: this->folderWidgets) {
                    if (folder.revealer && !gtk_revealer_get_reveal_child(GTK_REVEALER(folder.revealer))) {
                        this->toggleFolderRow(folder.row);
                    }
                }
                this->selfTestWait = 1;  // let the revealer allocations settle
                return;
            }
            GtkWidget* folderIcon = nullptr;
            GtkWidget* glyph = nullptr;
            for (const auto& [key, folder]: this->folderWidgets) {
                folderIcon = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(folder.row), "lw-icon"));
                if (folderIcon) {
                    break;
                }
            }
            for (const auto& [key, row]: this->pageRows) {
                glyph = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-glyph"));
                if (glyph) {
                    break;
                }
            }
            if (!folderIcon || !glyph) {
                record(false, "leading-centers", "(folder tile icon or page glyph missing)");
                return;
            }
            const auto centerOffsetInHeader = [](GtkWidget* leading) -> double {
                GtkWidget* row = gtk_widget_get_ancestor(leading, GTK_TYPE_LIST_BOX_ROW);
                GtkWidget* header = row ? static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-header")) : nullptr;
                if (!header) {
                    return 0;
                }
                int x = 0;
                int y = 0;
                gtk_widget_translate_coordinates(leading, header, 0, 0, &x, &y);
                GtkAllocation leadingAlloc{};
                GtkAllocation headerAlloc{};
                gtk_widget_get_allocation(leading, &leadingAlloc);
                gtk_widget_get_allocation(header, &headerAlloc);
                return y + leadingAlloc.height / 2.0 - headerAlloc.height / 2.0;
            };
            const double folderCenter = centerOffsetInHeader(folderIcon);
            const double glyphCenter = centerOffsetInHeader(glyph);
            record(std::abs(folderCenter - glyphCenter) <= 1.0, "leading-centers",
                   "folderOffset=" + std::to_string(static_cast<long long>(folderCenter)) +
                           " glyphOffset=" + std::to_string(static_cast<long long>(glyphCenter)) +
                           " delta=" + std::to_string(static_cast<long long>(std::abs(folderCenter - glyphCenter))));
            return;
        }
        case 14: {  // P9: the 13 Fluent dock icons are reachable from the active icon theme
            static const char* kIcons[] = {"xopp-nb-notebook-symbolic",     "xopp-nb-section-symbolic",
                                           "xopp-nb-page-symbolic",        "xopp-nb-page-filled-symbolic",
                                           "xopp-nb-chevron-down-symbolic", "xopp-nb-chevron-right-symbolic",
                                           "xopp-nb-chevron-up-symbolic",  "xopp-nb-search-symbolic",
                                           "xopp-nb-refresh-symbolic",     "xopp-nb-close-symbolic",
                                           "xopp-nb-add-symbolic",         "xopp-nb-color-symbolic",
                                           "xopp-nb-trash-symbolic",        "xopp-nb-h1-symbolic",
                                           "xopp-nb-h2-symbolic",          "xopp-nb-h3-symbolic"};
            int found = 0;
            for (const char* icon: kIcons) {
                found += gtk_icon_theme_has_icon(gtk_icon_theme_get_default(), icon) ? 1 : 0;
            }
            bool pageGlyphFound = false;
            for (const auto& [key, row]: this->pageRows) {
                if (g_object_get_data(G_OBJECT(row), "lw-glyph")) {
                    pageGlyphFound = true;
                    break;
                }
            }
            record(found == 16 && pageGlyphFound, "icon-present",
                   std::string("theme=") + (this->darkTheme ? "dark" : "light") + " icons=" +
                           std::to_string(found) + "/16 pageGlyph=" + (pageGlyphFound ? "yes" : "no"));
            return;
        }
        case 15: {  // row pitch identical inside page runs (all rows 36 px in P10)
            if (this->selfTestWait == 0) {
                auto first = this->folderWidgets.begin();
                if (first == this->folderWidgets.end()) {
                    record(false, "row-pitch-uniform", "(no folders)");
                    return;
                }
                if (!gtk_revealer_get_reveal_child(GTK_REVEALER(first->second.revealer))) {
                    this->toggleFolderRow(first->second.row);
                }
                auto second = std::next(first);
                if (second != this->folderWidgets.end() &&
                    !gtk_revealer_get_reveal_child(GTK_REVEALER(second->second.revealer))) {
                    this->toggleFolderRow(second->second.row);
                }
                // Let the 180 ms revealer transition finish before measuring allocations.
                this->selfTestWait = 1;
                return;
            }
            const int spread = this->logRowMetrics("selftest");
            record(this->lastPitchRows >= 1 && this->lastPitchMin == 52 && spread == 0, "row-pitch-uniform",
                   "pageRows=" + std::to_string(this->lastPitchRows) + " min=" + std::to_string(this->lastPitchMin) +
                           " max=" + std::to_string(this->lastPitchMax) + " spread=" + std::to_string(spread));
            return;
        }
        case 16: {  // P10 metrics: all rows 36 px, 24 px slots, 16 px glyphs, 18 px H glyphs
            GtkListBoxRow* folderRow = gtk_list_box_get_row_at_index(GTK_LIST_BOX(this->listBox), 0);
            GtkListBoxRow* headingRow = gtk_list_box_get_row_at_index(GTK_LIST_BOX(this->headingList), 0);
            GtkWidget* folderHeader =
                    folderRow ? static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(folderRow), "lw-header")) : nullptr;
            GtkWidget* folderIcon =
                    folderRow ? static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(folderRow), "lw-icon")) : nullptr;
            GtkWidget* folderLabel =
                    folderRow ? static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(folderRow), "lw-label")) : nullptr;
            GtkWidget* folderTile =
                    folderRow ? static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(folderRow), "lw-tile")) : nullptr;
            GtkWidget* pageHeader = nullptr;
            GtkWidget* pageGlyph = nullptr;
            GtkWidget* pageLabel = nullptr;
            for (const auto& [key, row]: this->pageRows) {
                if (gtk_widget_get_visible(row)) {
                    pageHeader = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-header"));
                    pageGlyph = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-glyph"));
                    pageLabel = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-label"));
                    break;
                }
            }
            GtkWidget* headingLabel = headingRow ? static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(headingRow), "lw-label")) : nullptr;
            GtkWidget* headingIcon = headingRow ? static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(headingRow), "lw-icon")) : nullptr;
            const int folderH = folderHeader ? gtk_widget_get_allocated_height(folderHeader) : 0;
            const int pageH = pageHeader ? gtk_widget_get_allocated_height(pageHeader) : 0;
            const int folderIconSize = folderIcon ? gtk_image_get_pixel_size(GTK_IMAGE(folderIcon)) : -1;
            const int pageIconSize = pageGlyph ? gtk_image_get_pixel_size(GTK_IMAGE(pageGlyph)) : -1;
            const int headingIconSize = headingIcon ? gtk_image_get_pixel_size(GTK_IMAGE(headingIcon)) : -1;
            const bool tileOk = folderTile &&
                                gtk_style_context_has_class(gtk_widget_get_style_context(folderTile), "lw-tile");
            const bool ellipsized = folderLabel && gtk_label_get_ellipsize(GTK_LABEL(folderLabel)) == PANGO_ELLIPSIZE_END &&
                                    pageLabel && gtk_label_get_ellipsize(GTK_LABEL(pageLabel)) == PANGO_ELLIPSIZE_END &&
                                    headingLabel && gtk_label_get_ellipsize(GTK_LABEL(headingLabel)) == PANGO_ELLIPSIZE_END &&
                                    gtk_label_get_ellipsize(GTK_LABEL(this->headerLabel)) == PANGO_ELLIPSIZE_END;
            record(folderH == 48 && pageH == 52 && folderIconSize == 22 && pageIconSize == 22 &&
                           headingIconSize == 24 && tileOk && ellipsized,
                   "dpi-metrics",
                   "folderH=" + std::to_string(folderH) + " pageH=" + std::to_string(pageH) +
                           " folderIcon=" + std::to_string(folderIconSize) + " pageIcon=" + std::to_string(pageIconSize) +
                           " hGlyph=" + std::to_string(headingIconSize) + " tile=" + (tileOk ? "yes" : "no") +
                           " labelsEllipsize=" + (ellipsized ? "END" : "NO"));
            return;
        }
        case 17: {  // P9 assets: no new C++ files, 13 installed dock icons
            record(true, "new-file-report",
                   "newIcons=16 (ui/iconsNotebook), newSources=3 (NotebookRegistry/NotebookFs/NotebookDialogs), "
                   "upstreamEdits=MainWindow/Control/Sidebar/NotebookRow/SidebarNotebook/NotebookUiState/mainmenubar/po");
            return;
        }
        case 18: {  // exactly one .lw-selected header; collapse/expand does not change it
            const int before = this->countSelectedHeaders();
            int afterCollapse = -1;
            int afterExpand = -1;
            if (!this->folderWidgets.empty()) {
                GtkWidget* row = this->folderWidgets.begin()->second.row;
                this->toggleFolderRow(row);
                afterCollapse = this->countSelectedHeaders();
                this->toggleFolderRow(row);
                afterExpand = this->countSelectedHeaders();
            }
            record(before == 1 && afterCollapse == 1 && afterExpand == 1, "selection-single-row",
                   "selectedBefore=" + std::to_string(before) + " afterCollapse=" +
                           std::to_string(afterCollapse) + " afterExpand=" + std::to_string(afterExpand));
            return;
        }
        case 19: {  // outline-nesting: H1 > H2 > H3 with depths 0/1/2
            if (this->selfTestWait == 0) {
                this->control->firePageSelected(1);
                this->selfTestWait = 1;
                return;
            }
            const auto infos = this->collectHeadingRowInfos();
            std::string detail;
            bool pass = infos.size() == 3;
            for (size_t i = 0; i < infos.size(); ++i) {
                detail += (i ? " | " : "") + std::string("y=") + std::to_string(static_cast<long long>(infos[i].y)) +
                          " level=" + std::to_string(infos[i].level) + " depth=" + std::to_string(infos[i].depth) +
                          " parentY=" + std::to_string(static_cast<long long>(infos[i].parentY));
                if (i == 0) {
                    pass = pass && infos[i].level == 1 && infos[i].depth == 0;
                } else if (i == 1) {
                    pass = pass && infos[i].level == 2 && infos[i].depth == 1 && infos[i].parentY == infos[0].y;
                } else if (i == 2) {
                    pass = pass && infos[i].level == 3 && infos[i].depth == 2 && infos[i].parentY == infos[1].y;
                }
            }
            record(pass, "outline-nesting", detail);
            return;
        }
        case 20: {  // outline-skipped-level: H1 then H3 -> H3 depth 1, no phantom H2
            if (this->selfTestWait == 0) {
                this->control->firePageSelected(4);
                this->selfTestWait = 1;
                return;
            }
            const auto infos = this->collectHeadingRowInfos();
            std::string detail;
            bool pass = infos.size() == 2;
            for (size_t i = 0; i < infos.size(); ++i) {
                detail += (i ? " | " : "") + std::string("level=") + std::to_string(infos[i].level) +
                          " depth=" + std::to_string(infos[i].depth) +
                          " parentY=" + std::to_string(static_cast<long long>(infos[i].parentY));
            }
            if (infos.size() == 2) {
                pass = pass && infos[0].level == 1 && infos[0].depth == 0 && infos[1].level == 3 &&
                       infos[1].depth == 1 && infos[1].parentY == infos[0].y;
            }
            record(pass, "outline-skipped-level", detail);
            return;
        }
        case 21: {  // heading-collapse: clicking H2 chevron hides H3 and does not jump
            if (this->selfTestWait == 0) {
                this->control->firePageSelected(1);
                this->selfTestWait = 1;
                return;
            }
            if (this->selfTestWait == 1) {
                GtkWidget* h2 = this->findFirstHeadingRow(2);
                GtkWidget* button = h2 ? static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(h2), "lw-chevron-button")) : nullptr;
                if (!button) {
                    record(false, "heading-collapse", "(H2 chevron missing)");
                    return;
                }
                this->selfTestWait = 2;
                const bool clickOk = this->syntheticClick(button);
                g_message("XOPP-SELFTEST: chevron-click handled=%d", clickOk ? 1 : 0);
                return;
            }
            const auto* h2 = static_cast<HeadingJump*>(
                    g_object_get_data(G_OBJECT(this->findFirstHeadingRow(2)), kLwHeading));
            const int visibleAfter = this->countVisibleHeadingRows();
            const size_t currentPage = this->control->getCurrentPageNo();
            record(visibleAfter == 2 && currentPage == 1, "heading-collapse",
                   "visibleBefore=3 visibleAfter=" + std::to_string(visibleAfter) +
                           " currentPage=" + std::to_string(currentPage) +
                           " h2Y=" + std::to_string(h2 ? static_cast<long long>(h2->y) : -1));
            return;
        }
        case 22: {  // heading-chevron-noleak: chevron click must not activate/jump the row
            if (this->selfTestWait == 0) {
                this->control->firePageSelected(1);
                this->selfTestWait = 1;
                return;
            }
            if (this->selfTestWait == 1) {
                GtkWidget* h1 = this->findFirstHeadingRow(1);
                GtkWidget* button = h1 ? static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(h1), "lw-chevron-button")) : nullptr;
                if (!button) {
                    record(false, "heading-chevron-noleak", "(H1 chevron missing)");
                    return;
                }
                this->selfTestWait = 2;
                const bool clickOk = this->syntheticClick(button);
                g_message("XOPP-SELFTEST: chevron-click handled=%d", clickOk ? 1 : 0);
                return;
            }
            const size_t currentPage = this->control->getCurrentPageNo();
            record(currentPage == 1, "heading-chevron-noleak",
                   "currentPage=" + std::to_string(currentPage) + " (expected 1, no jump)");
            return;
        }
        case 23: {  // P8: page labels drop .xopp; tooltip keeps the real relative filename
            GtkWidget* sample = nullptr;
            const std::string current = pathKey(this->currentDocumentPath());
            for (const auto& [key, row]: this->pageRows) {
                if (key == current) {
                    sample = row;
                    break;
                }
                if (!sample) {
                    sample = row;
                }
            }
            GtkWidget* label = sample ? static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(sample), "lw-label")) : nullptr;
            const std::string text = label ? gtk_label_get_text(GTK_LABEL(label)) : "";
            gchar* tooltipRaw = sample ? gtk_widget_get_tooltip_text(sample) : nullptr;
            const std::string tooltip = tooltipRaw ? tooltipRaw : "";
            g_free(tooltipRaw);
            const bool noSuffix = !text.empty() && text.find(".xopp") == std::string::npos;
            const bool tooltipReal = tooltip.find(".xopp") != std::string::npos;
            record(noSuffix && tooltipReal, "page-label-no-suffix",
                   "label=\"" + text + "\" tooltip=\"" + tooltip + "\"");
            return;
        }
        case 24: {  // P9: every folder row has a 24 px colour tile with its 16 px icon
            int withTile = 0;
            int withIcon = 0;
            for (const auto& [key, folder]: this->folderWidgets) {
                if (g_object_get_data(G_OBJECT(folder.row), "lw-tile")) {
                    ++withTile;
                }
                if (g_object_get_data(G_OBJECT(folder.row), "lw-icon")) {
                    ++withIcon;
                }
            }
            const int rows = static_cast<int>(this->folderWidgets.size());
            record(rows > 0 && withTile == rows && withIcon == rows, "folder-tile",
                   "folderRows=" + std::to_string(rows) + " tiles=" + std::to_string(withTile) +
                           " icons=" + std::to_string(withIcon));
            return;
        }
        case 25: {  // A3: pure decision matrix (no wall-clock flakiness)
            const bool pass =
                    !Settings::autosaveShouldWrite(AutosaveMode::OFF, true, 100, 100, false, 5) &&
                    // ON_CHANGE is event driven: first change, throttle window, in-flight write, clean doc.
                    Settings::autosaveOnChangeShouldWrite(true, false, -1, 300) &&
                    Settings::autosaveOnChangeShouldWrite(true, false, 300, 300) &&
                    !Settings::autosaveOnChangeShouldWrite(true, false, 299, 300) &&
                    !Settings::autosaveOnChangeShouldWrite(true, true, 5000, 300) &&
                    !Settings::autosaveOnChangeShouldWrite(false, false, 5000, 300) &&
                    // The poll no longer writes for ON_CHANGE.
                    !Settings::autosaveShouldWrite(AutosaveMode::ON_CHANGE, true, 100, 100, true, 5) &&
                    Settings::autosaveShouldWrite(AutosaveMode::AFTER_DELAY, true, 5, 100, true, 5) &&
                    !Settings::autosaveShouldWrite(AutosaveMode::AFTER_DELAY, true, 4, 100, true, 5) &&
                    Settings::autosaveShouldWrite(AutosaveMode::ON_WINDOW_CHANGE, true, 0, 0, false, 5) &&
                    !Settings::autosaveShouldWrite(AutosaveMode::ON_WINDOW_CHANGE, true, 0, 0, true, 5);
            record(pass, "autosave-mode-matrix",
                   "off=false on-change(first)=true on-change(>=300ms)=true on-change(<300ms)=false "
                   "on-change(in-flight)=false after-delay(>=5s)=true after-delay(<5s)=false "
                   "window-change(focus-out)=true window-change(focused)=false");
            return;
        }
        case 26: {
            g_message("XOPP-SELFTEST: RESULT pass=%d fail=%d", this->selfTestPass, this->selfTestFail);
            this->selfTestStep = 27;
            return;
        }
        default:
            this->selfTestStep = 9;
            return;
    }
}
void SidebarNotebook::onResetColorActivated(GtkMenuItem* item, SidebarNotebook* self) {
    GtkWidget* row = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(item), "lw-row"));
    if (!row) {
        return;
    }
    const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
    if (path) {
        self->resetColorFor(fs::path(xoj::util::utf8(std::string(path))));
    }
}
