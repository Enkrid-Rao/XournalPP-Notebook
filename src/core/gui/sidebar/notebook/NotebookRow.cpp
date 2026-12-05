#include "NotebookRow.h"

#include "util/gtk4_helper.h"  // for gtk_box_append, gtk_list_box_row_set_child

namespace NotebookRow {
namespace {

auto addCssClass(GtkWidget* widget, const std::string& cssClass) -> void {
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

auto isFolder(Kind kind) -> bool { return kind == Kind::Notebook || kind == Kind::Section; }

}  // namespace

auto create(const Spec& spec) -> Widgets {
    Widgets widgets;
    widgets.row = gtk_list_box_row_new();
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(widgets.row), spec.kind == Kind::Page || spec.kind == Kind::Heading);
    gtk_list_box_row_set_selectable(GTK_LIST_BOX_ROW(widgets.row), spec.kind == Kind::Page || spec.kind == Kind::Heading);

    addCssClass(widgets.row, "lw-row");
    addCssClass(widgets.row, kindClass(spec.kind));

    GtkWidget* rowBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    widgets.header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_set_valign(widgets.header, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(widgets.header, GTK_ALIGN_FILL);
    addCssClass(widgets.header, "lw-row-header");
    addCssClass(widgets.header, "lw-indent-" + std::to_string(spec.indent));
    if (spec.kind == Kind::Heading && spec.headingLevel > 0) {
        addCssClass(widgets.header, "lw-h" + std::to_string(spec.headingLevel));
    }

    if (spec.hasChevron) {
        if (spec.kind == Kind::Heading) {
            // GTK3 has no capture-phase event controller. Give the chevron its own 12 px
            // GdkWindow (GtkEventBox) and consume press/release there, so the row never sees
            // the click and cannot activate/jump. This also makes the click testable.
            GtkWidget* eventBox = gtk_event_box_new();
            gtk_event_box_set_visible_window(GTK_EVENT_BOX(eventBox), TRUE);
            gtk_widget_set_can_focus(eventBox, false);
            gtk_widget_set_size_request(eventBox, 12, 12);
            gtk_widget_set_valign(eventBox, GTK_ALIGN_CENTER);
            addCssClass(eventBox, "lw-heading-chevron");
            widgets.chevron = gtk_image_new_from_icon_name(spec.expanded ? "pan-down-symbolic" : "pan-end-symbolic",
                                                           GTK_ICON_SIZE_MENU);
            gtk_image_set_pixel_size(GTK_IMAGE(widgets.chevron), 12);
            gtk_widget_set_valign(widgets.chevron, GTK_ALIGN_CENTER);
            addCssClass(widgets.chevron, "lw-chevron");
            gtk_container_add(GTK_CONTAINER(eventBox), widgets.chevron);
            g_object_set_data(G_OBJECT(widgets.row), "lw-chevron", widgets.chevron);
            g_object_set_data(G_OBJECT(widgets.row), "lw-chevron-button", eventBox);
            g_object_set_data(G_OBJECT(eventBox), "lw-heading-row", widgets.row);
            widgets.chevronButton = eventBox;  // appended after the label (right side) below
        } else {
            widgets.chevron = gtk_image_new_from_icon_name(spec.expanded ? "pan-down-symbolic" : "pan-end-symbolic",
                                                           GTK_ICON_SIZE_MENU);
            gtk_image_set_pixel_size(GTK_IMAGE(widgets.chevron), 12);
            gtk_widget_set_valign(widgets.chevron, GTK_ALIGN_CENTER);
            addCssClass(widgets.chevron, "lw-chevron");
            g_object_set_data(G_OBJECT(widgets.row), "lw-chevron", widgets.chevron);
            gtk_box_append(GTK_BOX(widgets.header), widgets.chevron);
        }
    }

    if (!spec.dotClass.empty() && spec.dotDiameter > 0) {
        widgets.dot = gtk_image_new();
        gtk_widget_set_size_request(widgets.dot, spec.dotDiameter, spec.dotDiameter);
        gtk_widget_set_valign(widgets.dot, GTK_ALIGN_CENTER);
        gtk_widget_set_halign(widgets.dot, GTK_ALIGN_CENTER);
        addCssClass(widgets.dot, "lw-dot");
        addCssClass(widgets.dot, spec.dotClass);
        g_object_set_data(G_OBJECT(widgets.row), "lw-dot", widgets.dot);
        gtk_box_append(GTK_BOX(widgets.header), widgets.dot);
    }

    if (!spec.leadingIcon.empty()) {
        widgets.icon = gtk_image_new_from_icon_name(spec.leadingIcon.c_str(), GTK_ICON_SIZE_MENU);
        gtk_image_set_pixel_size(GTK_IMAGE(widgets.icon), 16);
        gtk_widget_set_valign(widgets.icon, GTK_ALIGN_CENTER);
        addCssClass(widgets.icon, "lw-row-icon");
        g_object_set_data(G_OBJECT(widgets.row), "lw-icon", widgets.icon);
        gtk_box_append(GTK_BOX(widgets.header), widgets.icon);
    }

    if (!spec.pageGlyph.empty()) {
        widgets.glyph = gtk_image_new_from_icon_name(spec.pageGlyph.c_str(), GTK_ICON_SIZE_MENU);
        gtk_image_set_pixel_size(GTK_IMAGE(widgets.glyph), 18);
        gtk_widget_set_valign(widgets.glyph, GTK_ALIGN_CENTER);
        addCssClass(widgets.glyph, "lw-page-glyph");
        g_object_set_data(G_OBJECT(widgets.row), "lw-glyph", widgets.glyph);
        gtk_box_append(GTK_BOX(widgets.header), widgets.glyph);
    }

    if (spec.kind == Kind::Heading && spec.headingLevel > 0) {
        // 12 px level badge + 2 px margin + the normal 6 px box gap = exactly the 20 px
        // offset of the page glyph (14 px) + 6 px gap, so heading text lands on the page
        // text column at every level.
        GtkWidget* badge = gtk_label_new(std::to_string(spec.headingLevel).c_str());
        gtk_widget_set_valign(badge, GTK_ALIGN_CENTER);
        gtk_widget_set_halign(badge, GTK_ALIGN_CENTER);
        addCssClass(badge, "lw-heading-badge");
        gtk_box_append(GTK_BOX(widgets.header), badge);
    }
    g_object_set_data(G_OBJECT(widgets.row), "lw-header", widgets.header);
    g_object_set_data(G_OBJECT(widgets.row), "lw-label", widgets.label = gtk_label_new(spec.label.c_str()));
    gtk_label_set_xalign(GTK_LABEL(widgets.label), 0.0F);
    gtk_label_set_ellipsize(GTK_LABEL(widgets.label), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(widgets.label, true);
    gtk_widget_set_valign(widgets.label, GTK_ALIGN_CENTER);
    addCssClass(widgets.label, "lw-label");
    addCssClass(widgets.label, labelClass(spec.kind, spec.headingLevel));
    if (!spec.tooltip.empty()) {
        gtk_widget_set_tooltip_text(widgets.label, spec.tooltip.c_str());
        gtk_widget_set_tooltip_text(widgets.row, spec.tooltip.c_str());
    }
    gtk_box_append(GTK_BOX(widgets.header), widgets.label);

    if (!spec.meta.empty()) {
        widgets.meta = gtk_label_new(spec.meta.c_str());
        gtk_label_set_xalign(GTK_LABEL(widgets.meta), 1.0F);
        gtk_widget_set_valign(widgets.meta, GTK_ALIGN_CENTER);
        gtk_widget_set_hexpand(widgets.meta, false);
        addCssClass(widgets.meta, "lw-meta");
        gtk_box_append(GTK_BOX(widgets.header), widgets.meta);
    }

    if (widgets.chevronButton) {
        // Heading collapse affordance sits at the right edge, keeping the 16px badge at the
        // token indent (12/38/56) instead of shifting it by an 18px leading chevron slot.
        gtk_box_append(GTK_BOX(widgets.header), widgets.chevronButton);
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
