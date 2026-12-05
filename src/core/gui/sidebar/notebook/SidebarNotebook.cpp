#include "SidebarNotebook.h"

#include <algorithm>     // for sort
#include <system_error>  // for error_code
#include <utility>       // for move
#include <vector>        // for vector

#include "control/Control.h"             // for Control
#include "control/settings/Settings.h"   // for Settings
#include "model/Document.h"              // for Document
#include "util/StringUtils.h"            // for char_cast
#include "util/gtk4_helper.h"            // for gtk_box_append, ...
#include "util/i18n.h"                   // for _
#include "util/utf8_view.h"              // for xoj::util::utf8

namespace {

constexpr int kMaxEntriesPerDirectory = 500;
constexpr int kIndentPerLevel = 14;
constexpr int kPageIndent = 28;
constexpr guint kExpandDurationMs = 180;
constexpr guint kCollapseDurationMs = 140;

constexpr const char* kLwPath = "lw-path";
constexpr const char* kLwKind = "lw-kind";
constexpr const char* kLwList = "lw-list";
constexpr const char* kLwRevealer = "lw-revealer";
constexpr const char* kLwChevron = "lw-chevron";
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

void SidebarNotebook::buildTree() {
    const std::vector<fs::path> notebooks = listSubdirectories(this->workspaceRoot);
    fs::path firstNotebook;
    fs::path firstSection;

    for (const fs::path& notebook: notebooks) {
        FolderRow notebookRow = this->createFolderRow(notebook, 0);
        gtk_list_box_append(GTK_LIST_BOX(this->listBox), notebookRow.row);
        if (firstNotebook.empty()) {
            firstNotebook = notebook;
        }

        for (const fs::path& section: listSubdirectories(notebook)) {
            FolderRow sectionRow = this->createFolderRow(section, 1);
            gtk_list_box_append(GTK_LIST_BOX(notebookRow.childList), sectionRow.row);
            if (firstSection.empty()) {
                firstSection = section;
            }

            for (const fs::path& page: listXoppFiles(section)) {
                GtkWidget* pageRow = this->createPageRow(page);
                g_object_set_data(G_OBJECT(pageRow), kLwList, sectionRow.childList);
                gtk_list_box_append(GTK_LIST_BOX(sectionRow.childList), pageRow);
                this->pageRows[pathKey(page)] = pageRow;
            }
        }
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

auto SidebarNotebook::createFolderRow(const fs::path& dir, int level) -> FolderRow {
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
    GtkWidget* label = gtk_label_new(fileNameUtf8(dir).c_str());
    gtk_label_set_xalign(GTK_LABEL(label), 0.0F);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(label, true);

    gtk_box_append(GTK_BOX(header), out.chevron);
    gtk_box_append(GTK_BOX(header), label);
    gtk_container_add(GTK_CONTAINER(button), header);
    g_signal_connect(button, "clicked", G_CALLBACK(&SidebarNotebook::onFolderClicked), this);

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

    g_object_set_data_full(G_OBJECT(out.row), kLwPath, g_strdup(absoluteUtf8(dir).c_str()), g_free);
    g_object_set_data(G_OBJECT(out.row), kLwKind, GINT_TO_POINTER(kRowKindFolder));
    g_object_set_data(G_OBJECT(out.row), kLwRevealer, out.revealer);
    g_object_set_data(G_OBJECT(out.row), kLwChevron, out.chevron);

    this->folderWidgets[pathKey(dir)] = out;
    return out;
}

auto SidebarNotebook::createPageRow(const fs::path& file) -> GtkWidget* {
    GtkWidget* row = gtk_list_box_row_new();

    GtkWidget* rowBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_margin_start(rowBox, 8 + kPageIndent);
    gtk_widget_set_margin_end(rowBox, 8);
    gtk_widget_set_margin_top(rowBox, 3);
    gtk_widget_set_margin_bottom(rowBox, 3);

    GtkWidget* label = gtk_label_new(fileNameUtf8(file).c_str());
    gtk_label_set_xalign(GTK_LABEL(label), 0.0F);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(label, true);
    gtk_box_append(GTK_BOX(rowBox), label);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), rowBox);

    g_object_set_data_full(G_OBJECT(row), kLwPath, g_strdup(absoluteUtf8(file).c_str()), g_free);
    g_object_set_data(G_OBJECT(row), kLwKind, GINT_TO_POINTER(kRowKindPage));
    return row;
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
