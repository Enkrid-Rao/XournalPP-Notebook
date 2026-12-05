#include "SidebarNotebook.h"

#include <algorithm>     // for sort, clamp
#include <cmath>         // for lround
#include <system_error>  // for error_code
#include <utility>       // for move
#include <vector>        // for vector

#include "control/Control.h"             // for Control
#include "control/settings/Settings.h"   // for Settings
#include "gui/MainWindow.h"              // for MainWindow::isDarkTheme
#include "model/Document.h"              // for Document
#include "util/PathUtil.h"               // for getBuiltInPaletteDirectoryPath
#include "util/StringUtils.h"            // for char_cast
#include "util/gtk4_helper.h"            // for gtk_box_append, ...
#include "util/i18n.h"                   // for _
#include "util/utf8_view.h"              // for xoj::util::utf8

namespace {

constexpr int kMaxEntriesPerDirectory = 500;
constexpr int kIndentPerLevel = 14;
constexpr int kPageIndentRoot = 28;         // page directly in the root or in a notebook (P2.5 depth fix)
constexpr int kPageIndentSection = 42;      // page inside a section
constexpr int kNotebookDotDiameter = 10;
constexpr int kSectionDotDiameter = 8;
constexpr guint kExpandDurationMs = 180;
constexpr guint kCollapseDurationMs = 140;

constexpr const char* kLwPath = "lw-path";
constexpr const char* kLwKind = "lw-kind";
constexpr const char* kLwList = "lw-list";
constexpr const char* kLwRevealer = "lw-revealer";
constexpr const char* kLwChevron = "lw-chevron";
constexpr const char* kLwRelKey = "lw-relkey";
constexpr const char* kLwColor = "lw-color";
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

}  // namespace

SidebarNotebook::SidebarNotebook(Control* control):
        AbstractSidebarPage(control), iconNameHelper(control->getSettings()) {
    this->root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    this->hint = gtk_label_new(_("Open a document to browse its notebook tree"));
    gtk_widget_add_css_class(this->hint, "dim-label");
    gtk_widget_set_margin_top(this->hint, 12);
    gtk_widget_set_margin_bottom(this->hint, 12);
    gtk_widget_set_margin_start(this->hint, 12);
    gtk_widget_set_margin_end(this->hint, 12);
    gtk_label_set_line_wrap(GTK_LABEL(this->hint), true);
    gtk_label_set_xalign(GTK_LABEL(this->hint), 0.0F);
    gtk_widget_set_valign(this->hint, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(this->root), this->hint);

    this->scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(this->scroll), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(this->scroll, true);

    this->listBox = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(this->listBox), GTK_SELECTION_SINGLE);
    g_signal_connect(this->listBox, "row-activated", G_CALLBACK(&SidebarNotebook::onRowActivated), this);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(this->scroll), this->listBox);
    gtk_box_append(GTK_BOX(this->root), this->scroll);

    this->bottomBar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    GtkWidget* refreshButton = gtk_button_new_from_icon_name("view-refresh", GTK_ICON_SIZE_BUTTON);
    gtk_button_set_relief(GTK_BUTTON(refreshButton), GTK_RELIEF_NONE);
    gtk_widget_add_css_class(refreshButton, "flat");
    gtk_widget_set_halign(refreshButton, GTK_ALIGN_START);
    gtk_widget_set_margin_start(refreshButton, 4);
    gtk_widget_set_margin_end(refreshButton, 4);
    gtk_widget_set_margin_top(refreshButton, 2);
    gtk_widget_set_margin_bottom(refreshButton, 2);
    gtk_widget_set_tooltip_text(refreshButton, _("Refresh notebook tree"));
    g_signal_connect(refreshButton, "clicked", G_CALLBACK(&SidebarNotebook::onRefreshClicked), this);
    gtk_box_append(GTK_BOX(this->bottomBar), refreshButton);
    gtk_box_append(GTK_BOX(this->root), this->bottomBar);

    gtk_widget_show_all(this->root);

    this->colors = std::make_unique<NotebookColors>(control->getSettings()->getSettingsFile().parent_path() /
                                                            "notebook-colors.ini",
                                                    Util::getBuiltInPaletteDirectoryPath() / "xournalpp.gpl");

    registerListener(control);
    this->rebuild();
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
    g_message("XOPP-COLORS: theme=%s sidebarBackground=%s (style alpha=%.2f)",
              this->darkTheme ? "dark" : "light", NotebookColors::colorToHex(this->sidebarBackground).c_str(),
              background.alpha);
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
    for (size_t i = 0; i < notebooks.size(); ++i) {
        const fs::path& notebook = notebooks[i];
        FolderRow notebookRow = this->createFolderRow(notebook, 0, notebookColors[i], notebookKeys[i]);
        gtk_list_box_append(GTK_LIST_BOX(this->listBox), notebookRow.row);
        if (firstNotebook.empty()) {
            firstNotebook = notebook;
        }

        // P2.5: a .xopp directly in the notebook root is a page row at depth-2 indentation.
        for (const fs::path& page: listXoppFiles(notebook)) {
            GtkWidget* pageRow = this->createPageRow(page, kPageIndentRoot);
            g_object_set_data(G_OBJECT(pageRow), kLwList, notebookRow.childList);
            gtk_list_box_append(GTK_LIST_BOX(notebookRow.childList), pageRow);
            this->pageRows[pathKey(page)] = pageRow;
        }

        const std::vector<fs::path> sections = listSubdirectories(notebook);
        std::vector<std::string> sectionKeys;
        sectionKeys.reserve(sections.size());
        for (const fs::path& section: sections) {
            sectionKeys.push_back(this->folderRelativeKey(section));
        }
        const std::vector<ColorU8> sectionColors = this->colors->resolveSiblingGroup(sectionKeys);

        for (size_t j = 0; j < sections.size(); ++j) {
            const fs::path& section = sections[j];
            FolderRow sectionRow = this->createFolderRow(section, 1, sectionColors[j], sectionKeys[j]);
            gtk_list_box_append(GTK_LIST_BOX(notebookRow.childList), sectionRow.row);
            if (firstSection.empty()) {
                firstSection = section;
            }
            for (const fs::path& page: listXoppFiles(section)) {
                GtkWidget* pageRow = this->createPageRow(page, kPageIndentSection);
                g_object_set_data(G_OBJECT(pageRow), kLwList, sectionRow.childList);
                gtk_list_box_append(GTK_LIST_BOX(sectionRow.childList), pageRow);
                this->pageRows[pathKey(page)] = pageRow;
            }
        }
    }

    // P2.5 depth fix: root-level .xopp files were invisible in P2. They now render in the
    // outer list as page rows (depth-2 indentation), so the startup document is visible and
    // can be highlighted.
    for (const fs::path& page: rootPages) {
        GtkWidget* pageRow = this->createPageRow(page, kPageIndentRoot);
        g_object_set_data(G_OBJECT(pageRow), kLwList, this->listBox);
        gtk_list_box_append(GTK_LIST_BOX(this->listBox), pageRow);
        this->pageRows[pathKey(page)] = pageRow;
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
}

auto SidebarNotebook::createFolderRow(const fs::path& dir, int level, ColorU8 color,
                                      const std::string& relativeKey) -> FolderRow {
    FolderRow out;

    out.row = gtk_list_box_row_new();
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(out.row), false);

    GtkWidget* rowBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    GtkWidget* button = gtk_button_new();
    gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
    gtk_widget_add_css_class(button, "flat");
    gtk_widget_set_halign(button, GTK_ALIGN_FILL);

    GtkWidget* header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_margin_start(header, 8 + level * kIndentPerLevel);
    gtk_widget_set_margin_end(header, 8);
    gtk_widget_set_margin_top(header, 2);
    gtk_widget_set_margin_bottom(header, 2);

    out.chevron = gtk_image_new_from_icon_name("pan-end-symbolic", GTK_ICON_SIZE_MENU);
    const int dotDiameter = level == 0 ? kNotebookDotDiameter : kSectionDotDiameter;
    GtkWidget* dot = this->createColorDot(color, dotDiameter);
    GtkWidget* label = gtk_label_new(fileNameUtf8(dir).c_str());
    gtk_label_set_xalign(GTK_LABEL(label), 0.0F);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(label, true);

    gtk_box_append(GTK_BOX(header), out.chevron);
    gtk_box_append(GTK_BOX(header), dot);
    gtk_box_append(GTK_BOX(header), label);
    gtk_container_add(GTK_CONTAINER(button), header);
    g_signal_connect(button, "clicked", G_CALLBACK(&SidebarNotebook::onFolderClicked), this);
    g_signal_connect(button, "button-press-event", G_CALLBACK(&SidebarNotebook::onFolderButtonPress), this);

    out.revealer = gtk_revealer_new();
    gtk_revealer_set_transition_type(GTK_REVEALER(out.revealer), GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
    gtk_revealer_set_transition_duration(GTK_REVEALER(out.revealer), kExpandDurationMs);

    out.childList = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(out.childList), GTK_SELECTION_SINGLE);
    g_signal_connect(out.childList, "row-activated", G_CALLBACK(&SidebarNotebook::onRowActivated), this);
    gtk_container_add(GTK_CONTAINER(out.revealer), out.childList);

    gtk_box_append(GTK_BOX(rowBox), button);
    gtk_box_append(GTK_BOX(rowBox), out.revealer);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(out.row), rowBox);

    const bool isOverride = this->colors->hasOverride(relativeKey);
    const ColorU8 rendered = NotebookColors::adjustForTheme(color, this->sidebarBackground, this->darkTheme);
    g_message("XOPP-COLORS: folder \"%s\" stored=%s override=%d rendered=%s contrast=%.2f", relativeKey.c_str(),
              NotebookColors::colorToHex(color).c_str(), isOverride ? 1 : 0,
              NotebookColors::colorToHex(rendered).c_str(),
              NotebookColors::contrastRatio(rendered, this->sidebarBackground));

    g_object_set_data_full(G_OBJECT(out.row), kLwPath, g_strdup(absoluteUtf8(dir).c_str()), g_free);
    g_object_set_data(G_OBJECT(out.row), kLwKind, GINT_TO_POINTER(kRowKindFolder));
    g_object_set_data_full(G_OBJECT(out.row), kLwRelKey, g_strdup(relativeKey.c_str()), g_free);
    g_object_set_data_full(G_OBJECT(out.row), kLwColor, g_strdup(NotebookColors::colorToHex(color).c_str()), g_free);
    g_object_set_data(G_OBJECT(out.row), kLwRevealer, out.revealer);
    g_object_set_data(G_OBJECT(out.row), kLwChevron, out.chevron);

    this->folderWidgets[pathKey(dir)] = out;
    return out;
}

auto SidebarNotebook::createPageRow(const fs::path& file, int indent) -> GtkWidget* {
    GtkWidget* row = gtk_list_box_row_new();

    GtkWidget* rowBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_margin_start(rowBox, 8 + indent);
    gtk_widget_set_margin_end(rowBox, 8);
    gtk_widget_set_margin_top(rowBox, 3);
    gtk_widget_set_margin_bottom(rowBox, 3);

    GtkWidget* label = gtk_label_new(fileNameUtf8(file).c_str());
    gtk_label_set_xalign(GTK_LABEL(label), 0.0F);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(label, true);
    gtk_box_append(GTK_BOX(rowBox), label);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), rowBox);
    gtk_widget_set_tooltip_text(row, absoluteUtf8(file).c_str());

    g_object_set_data_full(G_OBJECT(row), kLwPath, g_strdup(absoluteUtf8(file).c_str()), g_free);
    g_object_set_data(G_OBJECT(row), kLwKind, GINT_TO_POINTER(kRowKindPage));
    return row;
}

auto SidebarNotebook::createColorDot(ColorU8 color, int diameter) -> GtkWidget* {
    const ColorU8 rendered = NotebookColors::adjustForTheme(color, this->sidebarBackground, this->darkTheme);
    const std::string cssColor = NotebookColors::colorToCss(rendered);
    const std::string cssClass = "lw-dot-" + cssColor.substr(1) + "-" + std::to_string(diameter);

    GtkWidget* dot = gtk_image_new();
    gtk_widget_set_size_request(dot, diameter, diameter);
    gtk_widget_set_valign(dot, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(dot, GTK_ALIGN_CENTER);
    this->ensureDotCssClass(cssClass, rendered, diameter, dot);
    return dot;
}

void SidebarNotebook::ensureDotCssClass(const std::string& cssClass, ColorU8 renderedColor, int diameter,
                                        GtkWidget* dot) {
    if (this->dotCssClasses.count(cssClass) == 0) {
        const std::string css = "." + cssClass + " { background-color: " + NotebookColors::colorToCss(renderedColor) +
                                "; border-radius: 50%; min-width: " + std::to_string(diameter) +
                                "px; min-height: " + std::to_string(diameter) + "px; }";
        GtkCssProvider* provider = gtk_css_provider_new();
        GError* error = nullptr;
        gtk_css_provider_load_from_data(provider, css.c_str(), -1, &error);
        if (error) {
            g_warning("XOPP-COLORS: cannot load dot CSS \"%s\": %s", css.c_str(), error->message);
            g_error_free(error);
        } else {
            GdkScreen* screen = gdk_screen_get_default();
            if (screen) {
                gtk_style_context_add_provider_for_screen(screen, GTK_STYLE_PROVIDER(provider),
                                                          GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
            } else {
                gtk_style_context_add_provider(gtk_widget_get_style_context(dot), GTK_STYLE_PROVIDER(provider),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
            }
        }
        g_object_unref(provider);
        this->dotCssClasses.insert(cssClass);
    }
    gtk_widget_add_css_class(dot, cssClass.c_str());
}

auto SidebarNotebook::folderRelativeKey(const fs::path& folder) const -> std::string {
    return NotebookColors::normalizeRelativePath(this->workspaceRoot, folder);
}

void SidebarNotebook::applyExpansionState() {
    for (const auto& [key, folder]: this->folderWidgets) {
        const bool expanded = this->expandedFolders.count(key) > 0;
        gtk_revealer_set_reveal_child(GTK_REVEALER(folder.revealer), expanded);
        gtk_image_set_from_icon_name(GTK_IMAGE(folder.chevron),
                                     expanded ? "pan-down-symbolic" : "pan-end-symbolic", GTK_ICON_SIZE_MENU);
    }
}

void SidebarNotebook::setTreeVisible(bool visible) {
    gtk_widget_set_visible(this->hint, !visible);
    gtk_widget_set_visible(this->scroll, visible);
    gtk_widget_set_visible(this->bottomBar, visible);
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

gboolean SidebarNotebook::onFolderButtonPress(GtkWidget* widget, GdkEventButton* event, SidebarNotebook* self) {
    if (event->type != GDK_BUTTON_PRESS || event->button != 3) {
        return FALSE;
    }
    GtkWidget* row = gtk_widget_get_ancestor(widget, GTK_TYPE_LIST_BOX_ROW);
    if (!row) {
        return FALSE;
    }
    self->showFolderMenu(row, event);
    return TRUE;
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

void SidebarNotebook::onFolderClicked(GtkButton* button, SidebarNotebook* self) {
    GtkWidget* row = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_LIST_BOX_ROW);
    if (!row) {
        return;
    }

    GtkWidget* revealer = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), kLwRevealer));
    GtkWidget* chevron = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(row), kLwChevron));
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
        self->expandedFolders.erase(key);
    } else {
        self->expandedFolders.insert(key);
    }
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
