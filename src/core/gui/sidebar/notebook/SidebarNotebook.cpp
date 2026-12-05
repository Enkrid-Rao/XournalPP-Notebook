#include "SidebarNotebook.h"

#include <algorithm>     // for sort, replace
#include <cmath>         // for lround
#include <system_error>  // for error_code
#include <utility>       // for move
#include <vector>        // for vector

#include "control/Control.h"                        // for Control
#include "control/settings/Settings.h"              // for Settings
#include "gui/MainWindow.h"                         // for MainWindow::isDarkTheme
#include "gui/sidebar/Sidebar.h"                     // for Sidebar::setSelectedTab
#include "gui/sidebar/notebook/NotebookRow.h"       // for NotebookRow
#include "model/Document.h"                         // for Document
#include "util/PathUtil.h"                          // for getBuiltInPaletteDirectoryPath
#include "util/StringUtils.h"                       // for char_cast
#include "util/gtk4_helper.h"                       // for gtk_box_append, ...
#include "util/i18n.h"                              // for _
#include "util/utf8_view.h"                         // for xoj::util::utf8

namespace {

constexpr int kMaxEntriesPerDirectory = 500;
constexpr guint kExpandDurationMs = 180;
constexpr guint kCollapseDurationMs = 140;

constexpr const char* kLwPath = "lw-path";
constexpr const char* kLwKind = "lw-kind";
constexpr const char* kLwList = "lw-list";
constexpr const char* kLwRevealer = "lw-revealer";
constexpr const char* kLwColor = "lw-color";
constexpr const char* kLwCurrentDotClass = "lw-current-dot-class";
constexpr int kRowKindFolder = 1;
constexpr int kRowKindPage = 2;

auto fileNameUtf8(const fs::path& path) -> std::string {
    return std::string(char_cast(path.filename().u8string()));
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
    return std::to_string(count) + " " + (count == 1 ? singular : pluralWord);
}

/// The whole notebook UI is styled by one provider attached to our root widget's
/// style context. It is never added to the screen, so other sidebar tabs are untouched.
auto buildThemeCss(bool dark) -> std::string {
    const char* fg = dark ? "#E6EDF3" : "#1F2328";
    const char* fgH2 = dark ? "rgba(230,237,243,0.82)" : "rgba(31,35,40,0.82)";
    const char* fgH3 = dark ? "rgba(230,237,243,0.62)" : "rgba(31,35,40,0.62)";
    const char* dim = dark ? "rgba(230,237,243,0.61)" : "rgba(31,35,40,0.61)";
    const char* accent = dark ? "#58A6FF" : "#1F6FEB";
    const char* hover = dark ? "rgba(255,255,255,0.06)" : "rgba(0,0,0,0.05)";
    const char* selected = dark ? "rgba(88,166,255,0.18)" : "rgba(31,111,235,0.14)";
    const char* line = dark ? "rgba(255,255,255,0.10)" : "rgba(0,0,0,0.08)";

    std::string css;
    css += ".lw-notebook { background-color: transparent; }\n";
    css += ".lw-notebook .lw-header { min-height: 30px; padding: 0 8px; border-bottom: 1px solid " + std::string(line) +
           "; }\n";
    css += ".lw-notebook .lw-header .lw-title { font-size: 13px; font-weight: 600; color: " + std::string(fg) + "; }\n";
    css += ".lw-notebook .lw-header button, .lw-notebook .lw-footer button { min-width: 24px; min-height: 24px; "
           "padding: 0; margin: 0; border-width: 0; background-color: transparent; }\n";
    css += ".lw-notebook .lw-header button:hover, .lw-notebook .lw-footer button:hover { background-color: " +
           std::string(hover) + "; border-radius: 7px; }\n";
    css += ".lw-notebook .lw-hint { font-size: 12px; color: " + std::string(dim) + "; padding: 12px; }\n";
    css += ".lw-notebook scrolledwindow { border-width: 0; }\n";
    css += ".lw-notebook list { background-color: transparent; }\n";
    css += ".lw-notebook .lw-tree { margin: 6px; }\n";
    css += ".lw-notebook .lw-footer { min-height: 32px; padding: 0 8px; }\n";
    css += ".lw-notebook .lw-meta { font-size: 11px; color: " + std::string(dim) + "; opacity: 0.6; }\n";
    css += ".lw-notebook .lw-row { background-color: transparent; margin-bottom: 2px; }\n";
    css += ".lw-notebook .lw-row-header { min-height: 30px; border-left: 3px solid transparent; border-radius: 7px; "
           "padding: 0 8px 0 5px; transition: background-color 120ms ease-out; }\n";
    css += ".lw-notebook .lw-row-header:hover { background-color: " + std::string(hover) + "; }\n";
    css += ".lw-notebook row:selected .lw-row-header { background-color: " + std::string(selected) +
           "; border-left-color: " + std::string(accent) +
           "; transition: background-color 160ms ease-out; }\n";
    css += ".lw-notebook .lw-indent-0 { padding-left: 5px; }\n";
    css += ".lw-notebook .lw-indent-14 { padding-left: 19px; }\n";
    css += ".lw-notebook .lw-indent-28 { padding-left: 33px; }\n";
    css += ".lw-notebook .lw-indent-42 { padding-left: 47px; }\n";
    css += ".lw-notebook .lw-indent-56 { padding-left: 61px; }\n";
    css += ".lw-notebook .lw-label { font-size: 13px; color: " + std::string(fg) + "; }\n";
    css += ".lw-notebook .lw-label-folder { font-weight: 600; }\n";
    css += ".lw-notebook .lw-label-page { font-weight: 500; }\n";
    css += ".lw-notebook .lw-label-h1 { font-weight: 700; }\n";
    css += ".lw-notebook .lw-label-h2 { font-weight: 600; color: " + std::string(fgH2) + "; }\n";
    css += ".lw-notebook .lw-label-h3 { font-weight: 500; color: " + std::string(fgH3) + "; }\n";
    css += ".lw-notebook .lw-chevron { color: " + std::string(dim) + "; }\n";
    css += ".lw-notebook .lw-page-glyph { color: " + std::string(dim) + "; }\n";
    css += ".lw-notebook .lw-dot { border-radius: 50%; }\n";
    css += ".lw-notebook .lw-child-list { margin-top: 2px; }\n";
    css += ".lw-notebook .lw-heading-section { margin: 0 6px 6px 6px; border-top: 1px solid " + std::string(line) +
           "; padding-top: 4px; }\n";
    css += ".lw-notebook .lw-section-header { min-height: 24px; padding: 0 8px; font-size: 11px; font-weight: 600; "
           "color: " +
           std::string(dim) + "; opacity: 0.6; }\n";
    css += ".lw-notebook .lw-empty-heading { font-size: 11px; color: " + std::string(dim) +
           "; padding: 4px 8px 8px 8px; }\n";
    css += ".lw-notebook list:focus row:selected .lw-row-header { outline: 2px solid " + std::string(accent) +
           "; outline-offset: -2px; }\n";
    return css;
}

}  // namespace

SidebarNotebook::SidebarNotebook(Control* control):
        AbstractSidebarPage(control), iconNameHelper(control->getSettings()) {
    this->colors = std::make_unique<NotebookColors>(control->getSettings()->getSettingsFile().parent_path() /
                                                            "notebook-colors.ini",
                                                    Util::getBuiltInPaletteDirectoryPath() / "xournalpp.gpl");
    this->initUi();
    registerListener(control);
    this->rebuild();

    if (const char* mode = g_getenv("XOPP_NOTEBOOK_SELFTEST"); mode && *mode) {
        this->selfTestMode = mode;
        g_timeout_add(1500, &SidebarNotebook::selfTestTick, this);
    }
}

SidebarNotebook::~SidebarNotebook() {
    if (this->themeProvider) {
        if (this->root) {
            gtk_style_context_remove_provider(gtk_widget_get_style_context(this->root),
                                              GTK_STYLE_PROVIDER(this->themeProvider));
        }
        g_object_unref(this->themeProvider);
        this->themeProvider = nullptr;
    }
    for (auto& [cssClass, provider]: this->dotProviders) {
        g_object_unref(provider);
    }
    this->dotProviders.clear();
}

void SidebarNotebook::initUi() {
    this->root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(this->root, "lw-notebook");

    this->themeProvider = gtk_css_provider_new();
    gtk_style_context_add_provider(gtk_widget_get_style_context(this->root), GTK_STYLE_PROVIDER(this->themeProvider),
                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    this->rebuildThemeCss(false);

    // Header: notebook dot + root folder basename + optional collapse chevron.
    this->header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(this->header, "lw-header");

    this->headerDot = gtk_image_new();
    gtk_widget_set_size_request(this->headerDot, 10, 10);
    gtk_widget_set_valign(this->headerDot, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(this->headerDot, GTK_ALIGN_CENTER);

    this->headerLabel = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(this->headerLabel), 0.0F);
    gtk_label_set_ellipsize(GTK_LABEL(this->headerLabel), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(this->headerLabel, true);
    gtk_widget_set_valign(this->headerLabel, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(this->headerLabel, "lw-title");

    this->headerCollapseButton = gtk_button_new();
    gtk_button_set_relief(GTK_BUTTON(this->headerCollapseButton), GTK_RELIEF_NONE);
    gtk_widget_set_valign(this->headerCollapseButton, GTK_ALIGN_CENTER);
    GtkWidget* collapseImage = gtk_image_new_from_icon_name("pan-down-symbolic", GTK_ICON_SIZE_MENU);
    gtk_image_set_pixel_size(GTK_IMAGE(collapseImage), 12);
    gtk_container_add(GTK_CONTAINER(this->headerCollapseButton), collapseImage);
    gtk_widget_set_tooltip_text(this->headerCollapseButton, _("Collapse notebook tree"));
    g_signal_connect(this->headerCollapseButton, "clicked", G_CALLBACK(&SidebarNotebook::onHeaderCollapseClicked),
                     this);

    gtk_box_append(GTK_BOX(this->header), this->headerDot);
    gtk_box_append(GTK_BOX(this->header), this->headerLabel);
    gtk_box_append(GTK_BOX(this->header), this->headerCollapseButton);
    gtk_box_append(GTK_BOX(this->root), this->header);

    this->hint = gtk_label_new(_("Open a document to browse its notebook tree"));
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

    this->listBox = gtk_list_box_new();
    gtk_widget_add_css_class(this->listBox, "lw-tree");
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(this->listBox), GTK_SELECTION_SINGLE);
    g_signal_connect(this->listBox, "row-activated", G_CALLBACK(&SidebarNotebook::onRowActivated), this);
    gtk_box_append(GTK_BOX(this->content), this->listBox);

    // P3 heading outline container (kept empty/hidden until then).
    this->headingSection = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(this->headingSection, "lw-heading-section");
    GtkWidget* headingTitle = gtk_label_new(_("This page"));
    gtk_widget_add_css_class(headingTitle, "lw-section-header");
    gtk_label_set_xalign(GTK_LABEL(headingTitle), 0.0F);
    this->headingList = gtk_list_box_new();
    gtk_widget_add_css_class(this->headingList, "lw-heading-list");
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(this->headingList), GTK_SELECTION_SINGLE);
    g_signal_connect(this->headingList, "row-activated", G_CALLBACK(&SidebarNotebook::onRowActivated), this);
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
    GtkWidget* refreshImage = gtk_image_new_from_icon_name("view-refresh", GTK_ICON_SIZE_BUTTON);
    gtk_image_set_pixel_size(GTK_IMAGE(refreshImage), 16);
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

    gtk_widget_show_all(this->root);
    this->attachThemeProvider(this->root);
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

void SidebarNotebook::enableSidebar() { this->rebuild(); }

void SidebarNotebook::disableSidebar() {}

void SidebarNotebook::layout() {}

// TODO(P5): dedicated xopp-sidebar-notebook.svg, for now reuse the page-preview icon (06 R4 / 02 §3)
auto SidebarNotebook::getIconName() -> std::string { return this->iconNameHelper.iconName("sidebar-page-preview"); }

auto SidebarNotebook::getName() -> std::string { return _("Notebook"); }

auto SidebarNotebook::hasData() -> bool { return true; }

auto SidebarNotebook::getWidget() -> GtkWidget* { return this->root; }

void SidebarNotebook::documentChanged(DocumentChangeType type) {
    if (type == DOCUMENT_CHANGE_COMPLETE || type == DOCUMENT_CHANGE_CLEARED) {
        this->rebuild();
    }
}

void SidebarNotebook::pageSelected(size_t) { this->updateCurrentRow(); }

void SidebarNotebook::pageChanged(size_t) {}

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

void SidebarNotebook::rebuild() {
    if (this->rebuilding) {
        return;
    }
    this->rebuilding = true;

    this->clearTree();

    const fs::path docPath = this->currentDocumentPath();
    if (docPath.empty()) {
        this->folderCount = 0;
        this->pageCount = 0;
        this->setTreeVisible(false);
        this->rebuilding = false;
        return;
    }

    std::error_code ec;
    fs::path docDir = fs::absolute(docPath, ec).parent_path();
    if (ec) {
        docDir = docPath.parent_path();
    }
    if (docDir.empty()) {
        docDir = docPath;
    }

    // Keep the tree root stable while navigating inside it: Control::openFile() on a page
    // row makes that page's directory current, but resetting the root then would empty the tree.
    if (this->workspaceRoot.empty() || !isPathInside(docDir, this->workspaceRoot)) {
        if (!this->workspaceRoot.empty()) {
            this->expandedFolders.clear();
            this->initialExpansionApplied = false;
        }
        this->workspaceRoot = docDir;
    }

    this->updateThemeColors();
    this->buildTree();
    this->updateHeaderAndFooter();
    this->setTreeVisible(true);
    this->updateCurrentRow();

    this->rebuilding = false;
}

void SidebarNotebook::clearTree() {
    this->pageRows.clear();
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
    const std::vector<fs::path> rootPages = listXoppFiles(this->workspaceRoot);
    const std::vector<fs::path> notebooks = listSubdirectories(this->workspaceRoot);

    std::vector<std::string> notebookKeys;
    notebookKeys.reserve(notebooks.size());
    for (const fs::path& notebook: notebooks) {
        notebookKeys.push_back(this->folderRelativeKey(notebook));
    }
    const std::vector<ColorU8> notebookColors = this->colors->resolveSiblingGroup(notebookKeys);

    fs::path firstNotebook;
    fs::path firstSection;
    this->folderCount = static_cast<int>(notebooks.size());
    this->pageCount = 0;

    for (size_t i = 0; i < notebooks.size(); ++i) {
        const fs::path& notebook = notebooks[i];
        FolderRow notebookRow = this->createFolderRow(notebook, 0, notebookColors[i], notebookKeys[i]);
        gtk_list_box_append(GTK_LIST_BOX(this->listBox), notebookRow.row);
        if (firstNotebook.empty()) {
            firstNotebook = notebook;
        }

        // A .xopp directly in the notebook root sits under the notebook row (depth-2 indent).
        for (const fs::path& page: listXoppFiles(notebook)) {
            GtkWidget* pageRow = this->createPageRow(page, 28);
            g_object_set_data(G_OBJECT(pageRow), kLwList, notebookRow.childList);
            gtk_list_box_append(GTK_LIST_BOX(notebookRow.childList), pageRow);
            this->pageRows[pathKey(page)] = pageRow;
            ++this->pageCount;
        }

        const std::vector<fs::path> sections = listSubdirectories(notebook);
        std::vector<std::string> sectionKeys;
        sectionKeys.reserve(sections.size());
        for (const fs::path& section: sections) {
            sectionKeys.push_back(this->folderRelativeKey(section));
        }
        const std::vector<ColorU8> sectionColors = this->colors->resolveSiblingGroup(sectionKeys);
        this->folderCount += static_cast<int>(sections.size());

        for (size_t j = 0; j < sections.size(); ++j) {
            const fs::path& section = sections[j];
            FolderRow sectionRow = this->createFolderRow(section, 1, sectionColors[j], sectionKeys[j]);
            gtk_list_box_append(GTK_LIST_BOX(notebookRow.childList), sectionRow.row);
            if (firstSection.empty()) {
                firstSection = section;
            }
            for (const fs::path& page: listXoppFiles(section)) {
                GtkWidget* pageRow = this->createPageRow(page, 28);
                g_object_set_data(G_OBJECT(pageRow), kLwList, sectionRow.childList);
                gtk_list_box_append(GTK_LIST_BOX(sectionRow.childList), pageRow);
                this->pageRows[pathKey(page)] = pageRow;
                ++this->pageCount;
            }
        }
    }

    // Root-level .xopp: outer list, depth-2 indentation, so the startup document is visible.
    for (const fs::path& page: rootPages) {
        GtkWidget* pageRow = this->createPageRow(page, 28);
        g_object_set_data(G_OBJECT(pageRow), kLwList, this->listBox);
        gtk_list_box_append(GTK_LIST_BOX(this->listBox), pageRow);
        this->pageRows[pathKey(page)] = pageRow;
        ++this->pageCount;
    }

    if (!this->initialExpansionApplied) {
        if (!firstNotebook.empty()) {
            this->expandedFolders.insert(pathKey(firstNotebook));
        }
        if (!firstSection.empty()) {
            this->expandedFolders.insert(pathKey(firstSection));
        }
        this->initialExpansionApplied = true;
    }

    this->applyExpansionState();
    gtk_widget_show_all(this->listBox);
    this->attachThemeProvider(this->listBox);
}

auto SidebarNotebook::createFolderRow(const fs::path& dir, int level, ColorU8 color,
                                      const std::string& relativeKey) -> FolderRow {
    NotebookRow::Spec spec;
    spec.kind = level == 0 ? NotebookRow::Kind::Notebook : NotebookRow::Kind::Section;
    spec.label = fileNameUtf8(dir);
    spec.tooltip = absoluteUtf8(dir);
    spec.indent = level * 14;
    spec.hasChevron = true;
    const int dotDiameter = level == 0 ? 10 : 8;
    spec.dotDiameter = dotDiameter;
    spec.dotClass = this->registerDotClass(color, dotDiameter);
    spec.expanded = this->expandedFolders.count(pathKey(dir)) > 0;

    NotebookRow::Widgets widgets = NotebookRow::create(spec);
    FolderRow out;
    out.row = widgets.row;
    out.childList = widgets.childList;
    out.revealer = widgets.revealer;
    out.chevron = widgets.chevron;
    this->applyDotProvider(widgets.dot, spec.dotClass);

    const bool isOverride = this->colors->hasOverride(relativeKey);
    const ColorU8 rendered = NotebookColors::adjustForTheme(color, this->sidebarBackground, this->darkTheme);
    g_message("XOPP-COLORS: folder \"%s\" stored=%s override=%d rendered=%s contrast=%.2f", relativeKey.c_str(),
              NotebookColors::colorToHex(color).c_str(), isOverride ? 1 : 0,
              NotebookColors::colorToHex(rendered).c_str(),
              NotebookColors::contrastRatio(rendered, this->sidebarBackground));

    g_object_set_data_full(G_OBJECT(out.row), kLwPath, g_strdup(absoluteUtf8(dir).c_str()), g_free);
    g_object_set_data(G_OBJECT(out.row), kLwKind, GINT_TO_POINTER(kRowKindFolder));
    g_object_set_data_full(G_OBJECT(out.row), kLwColor, g_strdup(NotebookColors::colorToHex(color).c_str()), g_free);
    g_object_set_data(G_OBJECT(out.row), kLwRevealer, out.revealer);
    g_signal_connect(out.row, "button-press-event", G_CALLBACK(&SidebarNotebook::onRowButtonPress), this);

    this->folderWidgets[pathKey(dir)] = out;
    return out;
}

auto SidebarNotebook::createPageRow(const fs::path& file, int indent) -> GtkWidget* {
    NotebookRow::Spec spec;
    spec.kind = NotebookRow::Kind::Page;
    spec.label = fileNameUtf8(file);
    spec.tooltip = absoluteUtf8(file);
    spec.indent = indent;
    spec.pageGlyph = "text-x-generic-symbolic";

    NotebookRow::Widgets widgets = NotebookRow::create(spec);
    g_object_set_data_full(G_OBJECT(widgets.row), kLwPath, g_strdup(absoluteUtf8(file).c_str()), g_free);
    g_object_set_data(G_OBJECT(widgets.row), kLwKind, GINT_TO_POINTER(kRowKindPage));
    return widgets.row;
}

auto SidebarNotebook::registerDotClass(ColorU8 color, int diameter) -> std::string {
    const ColorU8 rendered = NotebookColors::adjustForTheme(color, this->sidebarBackground, this->darkTheme);
    const std::string cssColor = NotebookColors::colorToCss(rendered);
    const std::string cssClass = "lw-dot-" + cssColor.substr(1) + "-" + std::to_string(diameter);

    if (this->dotCssClasses.count(cssClass) == 0) {
        const std::string css = ".lw-notebook ." + cssClass + " { background-color: " + cssColor +
                                "; border-radius: 50%; min-width: " + std::to_string(diameter) +
                                "px; min-height: " + std::to_string(diameter) + "px; }\n";
        GtkCssProvider* provider = gtk_css_provider_new();
        GError* error = nullptr;
        gtk_css_provider_load_from_data(provider, css.c_str(), -1, &error);
        if (error) {
            g_warning("XOPP-COLORS: cannot load dot CSS: %s", error->message);
            g_error_free(error);
        }
        this->dotProviders[cssClass] = provider;
        this->dotCssClasses.insert(cssClass);
    }
    return cssClass;
}

auto SidebarNotebook::createColorDot(ColorU8 color, int diameter) -> GtkWidget* {
    GtkWidget* dot = gtk_image_new();
    gtk_widget_set_size_request(dot, diameter, diameter);
    gtk_widget_set_valign(dot, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(dot, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(dot, "lw-dot");
    gtk_widget_add_css_class(dot, this->registerDotClass(color, diameter).c_str());
    return dot;
}

void SidebarNotebook::applyDotProvider(GtkWidget* dot, const std::string& cssClass) {
    if (!dot) {
        return;
    }
    const auto it = this->dotProviders.find(cssClass);
    if (it != this->dotProviders.end()) {
        gtk_style_context_add_provider(gtk_widget_get_style_context(dot), GTK_STYLE_PROVIDER(it->second),
                                       GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
}

void SidebarNotebook::applyDotClass(GtkWidget* dot, ColorU8 color, int diameter) {
    if (!dot) {
        return;
    }
    auto* previous = static_cast<char*>(g_object_get_data(G_OBJECT(dot), kLwCurrentDotClass));
    if (previous) {
        gtk_widget_remove_css_class(dot, previous);
    }
    const std::string cssClass = this->registerDotClass(color, diameter);
    gtk_widget_add_css_class(dot, cssClass.c_str());
    this->applyDotProvider(dot, cssClass);
    g_object_set_data_full(G_OBJECT(dot), kLwCurrentDotClass, g_strdup(cssClass.c_str()), g_free);
}

void SidebarNotebook::attachThemeProvider(GtkWidget* widget) {
    if (!widget) {
        return;
    }
    gtk_style_context_add_provider(gtk_widget_get_style_context(widget), GTK_STYLE_PROVIDER(this->themeProvider),
                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    if (GTK_IS_CONTAINER(widget)) {
        GList* children = gtk_container_get_children(GTK_CONTAINER(widget));
        for (GList* child = children; child; child = child->next) {
            this->attachThemeProvider(GTK_WIDGET(child->data));
        }
        g_list_free(children);
    }
}

auto SidebarNotebook::folderRelativeKey(const fs::path& folder) const -> std::string {
    return NotebookColors::normalizeRelativePath(this->workspaceRoot, folder);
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
    const std::string rootName = this->workspaceRoot.filename().empty() ? absoluteUtf8(this->workspaceRoot)
                                                                       : fileNameUtf8(this->workspaceRoot);
    gtk_label_set_text(GTK_LABEL(this->headerLabel), rootName.c_str());
    gtk_widget_set_tooltip_text(this->headerLabel, absoluteUtf8(this->workspaceRoot).c_str());
    gtk_widget_set_tooltip_text(this->header, absoluteUtf8(this->workspaceRoot).c_str());

    std::vector<ColorU8> rootColor = this->colors->resolveSiblingGroup({std::string(".")});
    if (!rootColor.empty()) {
        this->applyDotClass(this->headerDot, rootColor.front(), 10);
    }

    GtkWidget* image = gtk_button_get_image(GTK_BUTTON(this->headerCollapseButton));
    if (image) {
        gtk_image_set_from_icon_name(GTK_IMAGE(image), this->treeCollapsed ? "pan-end-symbolic" : "pan-down-symbolic",
                                     GTK_ICON_SIZE_MENU);
    }

    const std::string count = plural(this->folderCount, "folder", "folders") + " · " +
                              plural(this->pageCount, "page", "pages");
    gtk_label_set_text(GTK_LABEL(this->itemCountLabel), count.c_str());
}

void SidebarNotebook::applyExpansionState() {
    for (const auto& [key, folder]: this->folderWidgets) {
        const bool expanded = this->expandedFolders.count(key) > 0;
        gtk_revealer_set_reveal_child(GTK_REVEALER(folder.revealer), expanded);
        if (folder.chevron) {
            gtk_image_set_from_icon_name(GTK_IMAGE(folder.chevron),
                                         expanded ? "pan-down-symbolic" : "pan-end-symbolic", GTK_ICON_SIZE_MENU);
        }
    }
}

void SidebarNotebook::setTreeVisible(bool visible) {
    gtk_widget_set_visible(this->header, visible);
    gtk_widget_set_visible(this->hint, !visible);
    gtk_widget_set_visible(this->scroll, visible);
    gtk_widget_set_visible(this->footer, visible);
    if (visible) {
        gtk_widget_set_visible(this->content, !this->treeCollapsed);
    }
    gtk_widget_set_visible(this->headingSection, false);  // P3 owns it
}

void SidebarNotebook::setTreeCollapsed(bool collapsed) {
    this->treeCollapsed = collapsed;
    gtk_widget_set_visible(this->content, !collapsed);
    GtkWidget* image = gtk_button_get_image(GTK_BUTTON(this->headerCollapseButton));
    if (image) {
        gtk_image_set_from_icon_name(GTK_IMAGE(image), collapsed ? "pan-end-symbolic" : "pan-down-symbolic",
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
        this->selectedRow = nullptr;
    }

    if (key.empty()) {
        return;
    }

    const auto it = this->pageRows.find(key);
    if (it == this->pageRows.end()) {
        g_message("XOPP-NOTEBOOK: current document is not a page row under root (\"%s\")", key.c_str());
        return;
    }

    GtkWidget* list = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(it->second), kLwList));
    if (!list) {
        return;
    }
    gtk_list_box_select_row(GTK_LIST_BOX(list), GTK_LIST_BOX_ROW(it->second));
    this->selectedRow = it->second;
    g_message("XOPP-NOTEBOOK: highlighted current page \"%s\"", key.c_str());
}

void SidebarNotebook::toggleFolderRow(GtkWidget* row) {
    GtkWidget* revealer = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), kLwRevealer));
    GtkWidget* chevron = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), "lw-chevron"));
    const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
    if (!revealer || !chevron || !path) {
        return;
    }

    const bool expanded = gtk_revealer_get_reveal_child(GTK_REVEALER(revealer));
    gtk_revealer_set_transition_duration(GTK_REVEALER(revealer), expanded ? kCollapseDurationMs : kExpandDurationMs);
    gtk_revealer_set_reveal_child(GTK_REVEALER(revealer), !expanded);
    gtk_image_set_from_icon_name(GTK_IMAGE(chevron), !expanded ? "pan-down-symbolic" : "pan-end-symbolic",
                                 GTK_ICON_SIZE_MENU);

    const std::string key = pathKey(fs::path(xoj::util::utf8(std::string(path))));
    if (expanded) {
        this->expandedFolders.erase(key);
    } else {
        this->expandedFolders.insert(key);
    }
}

void SidebarNotebook::showFolderMenu(GtkWidget* row, GdkEventButton* event) {
    GtkWidget* menu = gtk_menu_new();
    GtkWidget* changeItem = gtk_menu_item_new_with_label(_("Change color…"));
    GtkWidget* resetItem = gtk_menu_item_new_with_label(_("Reset to automatic"));

    g_object_set_data(G_OBJECT(changeItem), "lw-row", row);
    g_object_set_data(G_OBJECT(resetItem), "lw-row", row);

    g_signal_connect(changeItem, "activate", G_CALLBACK(&SidebarNotebook::onChangeColorActivated), this);
    g_signal_connect(resetItem, "activate", G_CALLBACK(&SidebarNotebook::onResetColorActivated), this);

    gtk_menu_shell_append(GTK_MENU_SHELL(menu), changeItem);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), resetItem);
    g_signal_connect(menu, "deactivate",
                     G_CALLBACK(+[](GtkMenu* popup, gpointer) { gtk_widget_destroy(GTK_WIDGET(popup)); }), nullptr);
    gtk_widget_show_all(menu);
    gtk_menu_popup_at_pointer(GTK_MENU(menu), reinterpret_cast<GdkEvent*>(event));
}

void SidebarNotebook::changeColorFor(const fs::path& folder, ColorU8 currentColor) {
    GtkWidget* dialog = gtk_color_chooser_dialog_new(_("Notebook color"), this->control->getGtkWindow());
    gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(dialog), false);

    GdkRGBA current = Util::rgb_to_GdkRGBA(currentColor);
    gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(dialog), &current);

    const gint response = gtk_dialog_run(GTK_DIALOG(dialog));
    if (response == GTK_RESPONSE_OK) {
        gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(dialog), &current);
        const std::string relativeKey = this->folderRelativeKey(folder);
        const bool saved = this->colors->setOverride(relativeKey, Util::GdkRGBA_to_rgb(current));
        g_message("XOPP-COLORS: manual override \"%s\" saved=%d", relativeKey.c_str(), saved ? 1 : 0);
        this->rebuild();
    }

    gtk_widget_destroy(dialog);
}

void SidebarNotebook::resetColorFor(const fs::path& folder) {
    const std::string relativeKey = this->folderRelativeKey(folder);
    const bool removed = this->colors->clearOverride(relativeKey);
    g_message("XOPP-COLORS: reset override \"%s\" removed=%d", relativeKey.c_str(), removed ? 1 : 0);
    this->rebuild();
}

void SidebarNotebook::openPage(const fs::path& path) {
    // forceOpen=false keeps the native "save changes" confirmation flow (02 §4).
    this->control->openFile(path, [](bool) {}, 0, false);
}

auto SidebarNotebook::listSubdirectories(const fs::path& dir) -> std::vector<fs::path> {
    return listDirectory(dir, true);
}

auto SidebarNotebook::listXoppFiles(const fs::path& dir) -> std::vector<fs::path> {
    return listDirectory(dir, false);
}

gboolean SidebarNotebook::onRowButtonPress(GtkWidget* row, GdkEventButton* event, SidebarNotebook* self) {
    if (event->type != GDK_BUTTON_PRESS) {
        return FALSE;
    }
    const int kind = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), kLwKind));
    if (kind != kRowKindFolder) {
        return FALSE;  // no context menu on page rows
    }
    if (event->button == 3) {
        self->showFolderMenu(row, event);
        return TRUE;
    }
    if (event->button == 1) {
        self->toggleFolderRow(row);
        return TRUE;
    }
    return FALSE;
}

void SidebarNotebook::onRowActivated(GtkListBox*, GtkListBoxRow* row, SidebarNotebook* self) {
    const int kind = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(row), kLwKind));
    if (kind != kRowKindPage) {
        return;
    }
    const char* path = static_cast<const char*>(g_object_get_data(G_OBJECT(row), kLwPath));
    if (path) {
        self->openPage(fs::path(xoj::util::utf8(std::string(path))));
    }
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

gboolean SidebarNotebook::selfTestTick(gpointer data) {
    auto* self = static_cast<SidebarNotebook*>(data);
    self->runSelfTest();
    return G_SOURCE_REMOVE;
}

void SidebarNotebook::runSelfTest() {
    // P2.7 scaffold: tab switching for the "other sidebar tabs are unchanged" screenshot.
    // P3 extends this with PASS/FAIL interaction cases.
    if (this->selfTestMode == "othertab") {
        if (this->control->getSidebar()) {
            this->control->getSidebar()->setSelectedTab(2);  // Page Preview tab
            g_message("XOPP-SELFTEST: switched sidebar to tab 2 (Page Preview)");
        }
        return;
    }
    g_message("XOPP-SELFTEST: unknown mode \"%s\"", this->selfTestMode.c_str());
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
