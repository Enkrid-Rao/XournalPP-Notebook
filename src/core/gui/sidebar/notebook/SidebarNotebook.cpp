#include "SidebarNotebook.h"

#include "control/Control.h"             // for Control
#include "control/settings/Settings.h"   // for Settings
#include "util/gtk4_helper.h"            // for gtk_box_append, gtk_widget_add_css_class
#include "util/i18n.h"                   // for _

SidebarNotebook::SidebarNotebook(Control* control):
        AbstractSidebarPage(control), iconNameHelper(control->getSettings()) {
    this->root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);

    // P1 placeholder: replaced by the GtkListBox tree in P2 (02-sidebar-change-plan §3/§4)
    GtkWidget* placeholder = gtk_label_new(_("Notebook sidebar placeholder"));
    gtk_widget_add_css_class(placeholder, "dim-label");
    gtk_widget_set_margin_top(placeholder, 12);
    gtk_widget_set_margin_bottom(placeholder, 12);
    gtk_widget_set_margin_start(placeholder, 12);
    gtk_widget_set_margin_end(placeholder, 12);
    gtk_label_set_line_wrap(GTK_LABEL(placeholder), true);
    gtk_widget_set_valign(placeholder, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(this->root), placeholder);

    gtk_widget_show_all(this->root);
}

void SidebarNotebook::enableSidebar() {}

void SidebarNotebook::disableSidebar() {}

void SidebarNotebook::layout() {}

// TODO(P5): dedicated xopp-sidebar-notebook.svg, for now reuse the page-preview icon (06 R4 / 02 §3)
auto SidebarNotebook::getIconName() -> std::string { return this->iconNameHelper.iconName("sidebar-page-preview"); }

auto SidebarNotebook::getName() -> std::string { return _("Notebook"); }

auto SidebarNotebook::hasData() -> bool { return true; }

auto SidebarNotebook::getWidget() -> GtkWidget* { return this->root; }
