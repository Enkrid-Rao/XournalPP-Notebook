#include "NotebookRow.h"

#include "util/gtk4_helper.h"  // for gtk_box_append, gtk_list_box_row_set_child

namespace NotebookRow {
namespace {

void addCssClass(GtkWidget* widget, const std::string& cssClass) {
    if (!cssClass.empty()) {
        gtk_widget_add_css_class(widget, cssClass.c_str());
    }
}

auto kindClass(Kind kind) -> const char* {
    switch (kind) {
        case Kind::Notebook:
            return "lw-kind-notebook";
        case Kind::Section:
            return "lw-kind-section";
        case Kind::Page:
            return "lw-kind-page";
        case Kind::Heading:
            return "lw-kind-heading";
    }
    return "lw-kind-page";
}

auto labelClass(Kind kind, int headingLevel) -> const char* {
    switch (kind) {
        case Kind::Notebook:
        case Kind::Section:
            return "lw-label-folder";
        case Kind::Page:
            return "lw-label-page";
        case Kind::Heading:
            if (headingLevel == 1) {
                return "lw-label-h1";
            }
            if (headingLevel == 2) {
                return "lw-label-h2";
            }
            return "lw-label-h3";
    }
    return "lw-label-page";
}

auto rowHeight(Kind kind) -> int {
    switch (kind) {
        case Kind::Page:
            return 52;
        case Kind::Heading:
            return 40;
        default:
            return 48;
    }
}

auto isFolder(Kind kind) -> bool { return kind == Kind::Notebook || kind == Kind::Section; }

/// 34 px leading column: a colour tile (folders), a page glyph, or an H1/H2/H3 glyph.
auto createIconSlot(const Spec& spec) -> GtkWidget* {
    GtkWidget* slot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_size_request(slot, 34, 34);
    gtk_widget_set_valign(slot, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(slot, GTK_ALIGN_START);
    gtk_widget_set_hexpand(slot, false);
    if (spec.tileClass.empty()) {
        addCssClass(slot, "lw-slot");
    } else {
        addCssClass(slot, "lw-tile");
        addCssClass(slot, spec.tileClass);
    }

    if (!spec.iconName.empty()) {
        GtkWidget* image = gtk_image_new_from_icon_name(spec.iconName.c_str(), GTK_ICON_SIZE_MENU);
        gtk_image_set_pixel_size(GTK_IMAGE(image), spec.iconSize);
        gtk_widget_set_valign(image, GTK_ALIGN_CENTER);
        gtk_widget_set_halign(image, GTK_ALIGN_CENTER);
        // Centre the glyph in the 34 px column without relying on GtkBox alignment quirks.
        const int pad = (34 - spec.iconSize) / 2;
        gtk_widget_set_margin_start(image, pad);
        gtk_widget_set_margin_end(image, pad);
        addCssClass(image, "lw-row-icon");
        g_object_set_data(G_OBJECT(slot), "lw-icon", image);
        gtk_box_append(GTK_BOX(slot), image);
    }
    return slot;
}

auto createIndent(int depth) -> GtkWidget* {
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_valign(box, GTK_ALIGN_FILL);
    gtk_widget_set_hexpand(box, false);
    for (int level = 0; level < depth; ++level) {
        GtkWidget* before = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_set_size_request(before, 8, -1);
        gtk_box_append(GTK_BOX(box), before);

        GtkWidget* line = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        gtk_widget_set_size_request(line, 1, -1);
        gtk_widget_set_valign(line, GTK_ALIGN_FILL);
        gtk_widget_set_vexpand(line, true);
        addCssClass(line, "lw-guide");
        gtk_box_append(GTK_BOX(box), line);

        GtkWidget* after = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_set_size_request(after, 25, -1);
        gtk_box_append(GTK_BOX(box), after);
    }
    return box;
}

auto createChevron(bool folderChevron, bool expanded) -> GtkWidget* {
    const char* icon = nullptr;
    if (folderChevron) {
        icon = expanded ? "xopp-nb-chevron-down-symbolic" : "xopp-nb-chevron-right-symbolic";
    }
    GtkWidget* image = gtk_image_new_from_icon_name(icon, GTK_ICON_SIZE_MENU);
    gtk_image_set_pixel_size(GTK_IMAGE(image), 20);
    gtk_widget_set_valign(image, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(image, GTK_ALIGN_CENTER);
    addCssClass(image, "lw-chevron");
    return image;
}

}  // namespace

auto create(const Spec& spec) -> Widgets {
    Widgets widgets;
    widgets.row = gtk_list_box_row_new();
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(widgets.row),
                                     spec.kind == Kind::Page || spec.kind == Kind::Heading);
    gtk_list_box_row_set_selectable(GTK_LIST_BOX_ROW(widgets.row),
                                    spec.kind == Kind::Page || spec.kind == Kind::Heading);

    addCssClass(widgets.row, "lw-row");
    addCssClass(widgets.row, kindClass(spec.kind));

    GtkWidget* rowBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    // The header needs a real (input) window: GtkListBoxRow/GtkBox are windowless, so button
    // events for nested rows are delivered to the list box's window and cannot be mapped back
    // to the right row. A GtkEventBox gives every row a click target of its own.
    widgets.header = gtk_event_box_new();
    gtk_event_box_set_visible_window(GTK_EVENT_BOX(widgets.header), true);
    gtk_widget_set_valign(widgets.header, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(widgets.header, GTK_ALIGN_FILL);
    gtk_widget_set_hexpand(widgets.header, true);
    gtk_widget_set_size_request(widgets.header, -1, rowHeight(spec.kind));
    addCssClass(widgets.header, "lw-row-header");

    GtkWidget* headerBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_valign(headerBox, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(headerBox, GTK_ALIGN_FILL);
    gtk_widget_set_hexpand(headerBox, true);
    gtk_container_add(GTK_CONTAINER(widgets.header), headerBox);

    if (spec.depth > 0) {
        gtk_box_append(GTK_BOX(headerBox), createIndent(spec.depth));
    }

    widgets.tile = createIconSlot(spec);
    g_object_set_data(G_OBJECT(widgets.row), "lw-tile", widgets.tile);
    gtk_box_append(GTK_BOX(headerBox), widgets.tile);
    widgets.icon = static_cast<GtkWidget*>(g_object_get_data(G_OBJECT(widgets.tile), "lw-icon"));

    GtkWidget* gap = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_size_request(gap, 8, -1);
    gtk_box_append(GTK_BOX(headerBox), gap);

    GtkWidget* textBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_valign(textBox, GTK_ALIGN_CENTER);
    gtk_widget_set_hexpand(textBox, true);

    widgets.label = gtk_label_new(spec.label.c_str());
    gtk_label_set_xalign(GTK_LABEL(widgets.label), 0.0F);
    gtk_label_set_ellipsize(GTK_LABEL(widgets.label), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(widgets.label, true);
    gtk_widget_set_valign(widgets.label, GTK_ALIGN_CENTER);
    addCssClass(widgets.label, "lw-label");
    addCssClass(widgets.label, labelClass(spec.kind, spec.headingLevel));
    gtk_box_append(GTK_BOX(textBox), widgets.label);

    if (!spec.secondLine.empty()) {
        widgets.meta = gtk_label_new(spec.secondLine.c_str());
        gtk_label_set_xalign(GTK_LABEL(widgets.meta), 0.0F);
        gtk_label_set_ellipsize(GTK_LABEL(widgets.meta), PANGO_ELLIPSIZE_END);
        gtk_widget_set_hexpand(widgets.meta, true);
        gtk_widget_set_valign(widgets.meta, GTK_ALIGN_CENTER);
        addCssClass(widgets.meta, "lw-meta");
        g_object_set_data(G_OBJECT(widgets.row), "lw-meta", widgets.meta);
        gtk_box_append(GTK_BOX(textBox), widgets.meta);
    }
    gtk_box_append(GTK_BOX(headerBox), textBox);

    if (!spec.trailingText.empty()) {
        widgets.trailing = gtk_label_new(spec.trailingText.c_str());
        gtk_label_set_xalign(GTK_LABEL(widgets.trailing), 1.0F);
        gtk_widget_set_valign(widgets.trailing, GTK_ALIGN_CENTER);
        gtk_widget_set_margin_start(widgets.trailing, 8);
        addCssClass(widgets.trailing, "lw-count");
        gtk_box_append(GTK_BOX(headerBox), widgets.trailing);
    }

    if (isFolder(spec.kind)) {
        // Disclosure arrow lives at the trailing edge; the whole row remains the click target.
        GtkWidget* gap = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_set_size_request(gap, 8, -1);
        gtk_box_append(GTK_BOX(headerBox), gap);

        GtkWidget* chevronSlot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_set_size_request(chevronSlot, 20, 20);
        gtk_widget_set_valign(chevronSlot, GTK_ALIGN_CENTER);
        gtk_widget_set_margin_end(chevronSlot, 2);
        widgets.chevron = createChevron(true, spec.expanded);
        gtk_box_append(GTK_BOX(chevronSlot), widgets.chevron);
        g_object_set_data(G_OBJECT(widgets.row), "lw-chevron", widgets.chevron);
        gtk_box_append(GTK_BOX(headerBox), chevronSlot);
    }

    if (spec.kind == Kind::Heading && spec.hasChevron) {
        // GTK3 has no capture-phase event controller. Give the chevron its own 16 px
        // GdkWindow (GtkEventBox) and consume press/release there, so the row never sees
        // the click and cannot activate/jump. This also makes the click testable.
        GtkWidget* eventBox = gtk_event_box_new();
        gtk_event_box_set_visible_window(GTK_EVENT_BOX(eventBox), TRUE);
        gtk_widget_set_can_focus(eventBox, false);
        gtk_widget_set_size_request(eventBox, 16, 16);
        gtk_widget_set_valign(eventBox, GTK_ALIGN_CENTER);
        gtk_widget_set_margin_start(eventBox, 8);
        addCssClass(eventBox, "lw-heading-chevron");
        widgets.chevron = createChevron(true, spec.expanded);
        gtk_container_add(GTK_CONTAINER(eventBox), widgets.chevron);
        g_object_set_data(G_OBJECT(widgets.row), "lw-chevron", widgets.chevron);
        g_object_set_data(G_OBJECT(widgets.row), "lw-chevron-button", eventBox);
        g_object_set_data(G_OBJECT(eventBox), "lw-heading-row", widgets.row);
        widgets.chevronButton = eventBox;
        gtk_box_append(GTK_BOX(headerBox), eventBox);
    }

    g_object_set_data(G_OBJECT(widgets.row), "lw-header", widgets.header);
    g_object_set_data(G_OBJECT(widgets.row), "lw-label", widgets.label);
    if (widgets.icon) {
        g_object_set_data(G_OBJECT(widgets.row), "lw-icon", widgets.icon);
        if (spec.kind == Kind::Page) {
            g_object_set_data(G_OBJECT(widgets.row), "lw-glyph", widgets.icon);
        }
    }
    if (!spec.tooltip.empty()) {
        gtk_widget_set_tooltip_text(widgets.label, spec.tooltip.c_str());
        gtk_widget_set_tooltip_text(widgets.row, spec.tooltip.c_str());
    }

    gtk_box_append(GTK_BOX(rowBox), widgets.header);

    // Children are a sibling of the header card, never inside it: selection/hover paint
    // only .lw-row-header, so an expanded folder cannot tint its descendants.
    widgets.children = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    addCssClass(widgets.children, "lw-row-children");
    gtk_box_append(GTK_BOX(rowBox), widgets.children);

    if (isFolder(spec.kind)) {
        widgets.revealer = gtk_revealer_new();
        gtk_revealer_set_transition_type(GTK_REVEALER(widgets.revealer), GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
        gtk_revealer_set_transition_duration(GTK_REVEALER(widgets.revealer), 180);
        addCssClass(widgets.revealer, "lw-revealer");

        widgets.childList = gtk_list_box_new();
        gtk_list_box_set_selection_mode(GTK_LIST_BOX(widgets.childList), GTK_SELECTION_SINGLE);
        addCssClass(widgets.childList, "lw-child-list");
        gtk_container_add(GTK_CONTAINER(widgets.revealer), widgets.childList);
        gtk_box_append(GTK_BOX(widgets.children), widgets.revealer);
    }

    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(widgets.row), rowBox);
    return widgets;
}

}  // namespace NotebookRow
