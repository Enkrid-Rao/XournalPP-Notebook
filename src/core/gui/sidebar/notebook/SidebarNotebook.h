/*
 * Xournal++
 *
 * OneNote-style notebook sidebar page (notebook > section > page > heading)
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <string>  // for string

#include <gtk/gtk.h>  // for GtkWidget

#include "gui/IconNameHelper.h"               // for IconNameHelper
#include "gui/sidebar/AbstractSidebarPage.h"  // for AbstractSidebarPage

class Control;

/**
 * Sidebar tab that will hold the notebook -> section -> page -> heading tree.
 *
 * P1 is an empty skeleton: it only registers the tab. The tree is added in P2,
 * the heading list in P3 and the automatic colors in P2.5.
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

private:
    GtkWidget* root = nullptr;
    IconNameHelper iconNameHelper;
};
