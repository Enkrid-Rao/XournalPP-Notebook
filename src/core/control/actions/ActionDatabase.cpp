#include "ActionDatabase.h"

#include <type_traits>
#include <utility>

#include <gobject/gsignal.h>

#include "control/Control.h"
#include "gui/MainWindow.h"
#include "gui/XournalView.h"       // for XournalView::getSelection()
#include "util/i18n.h"             // for _() (non-modal hint)
#include "model/Font.h"       // for XojFont (heading actions)
#include "util/GVariantTemplate.h"
#include "util/safe_casts.h"  // for to_underlying Todo(cpp20) remove

#include "ActionProperties.h"

#ifdef DEBUG_ACTION_DB
#define START_ROW "   * " << std::left << std::setw(30) << std::boolalpha << Action_toString(a)
#endif

extern void xoppAutosaveSelftestSchedule(Control*);  // A1 test hook, defined in AutosaveJob.cpp

namespace {

struct HeadingActionDef {
    const char* name;
    double size;
    const char* accelerator;
};

/**
 * P6.3: a heading action with no target used to change only the invisible default tool font.
 * There is no public status-bar API in Control and no existing infobar; use a short-lived,
 * non-modal GtkPopover attached to the main window instead of a modal message box.
 */
void showHeadingHint(Control* ctrl) {
    GtkWindow* win = ctrl->getGtkWindow();
    if (!win) {
        return;
    }
    GtkWidget* anchor = gtk_bin_get_child(GTK_BIN(win));
    if (!anchor) {
        anchor = GTK_WIDGET(win);
    }
    GtkWidget* popover = gtk_popover_new(anchor);
    gtk_widget_set_name(popover, "xopp-heading-hint");
    GtkWidget* label = gtk_label_new(_("Select text or open a text editor before applying a heading"));
    gtk_label_set_line_wrap(GTK_LABEL(label), true);
    gtk_widget_set_margin_top(label, 8);
    gtk_widget_set_margin_bottom(label, 8);
    gtk_widget_set_margin_start(label, 10);
    gtk_widget_set_margin_end(label, 10);
    gtk_container_add(GTK_CONTAINER(popover), label);
    gtk_widget_show_all(popover);

    const int previous = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(win), "xopp-heading-hint-count"));
    g_object_set_data(G_OBJECT(win), "xopp-heading-hint-count", GINT_TO_POINTER(previous + 1));
    g_message("XOPP-HEADING-HINT: shown target=none count=%d", previous + 1);

    g_timeout_add(2500,
                  [](gpointer data) -> gboolean {
                      GtkWidget* popup = static_cast<GtkWidget*>(data);
                      gtk_widget_destroy(popup);
                      g_object_unref(popup);
                      return G_SOURCE_REMOVE;
                  },
                  g_object_ref(popover));
}

/**
 * P4 heading actions. Control::fontChanged() is the same path as the font dialog: it applies the
 * font to the active EditSelection (one undo step) and to an open TextEditor, and also updates the
 * default tool font. Font weight/colour cannot be expressed by XojFont, so this is size-only.
 */
void activateHeadingAction(GSimpleAction* action, GVariant*, gpointer data) {
    auto* ctrl = static_cast<Control*>(data);
    const char* name = g_action_get_name(G_ACTION(action));
    const double size = name[std::string(name).size() - 1] == '1' ? 26.0
                        : name[std::string(name).size() - 1] == '2' ? 20.0
                                                                   : 15.0;

    EditSelection* selection = ctrl->getWindow() ? ctrl->getWindow()->getXournal()->getSelection() : nullptr;
    TextEditor* editor = ctrl->getTextEditor();
    const char* target = selection ? "selection" : editor ? "editor" : "none";
    g_message("XOPP-HEADING-ACTION: %s target=%s", name, target);
    if (!selection && !editor) {
        showHeadingHint(ctrl);
        return;
    }

    XojFont font = ctrl->getSettings()->getFont();
    font.setSize(size);
    ctrl->fontChanged(font);
    g_message("XOPP-HEADING-ACTION: %s size=%.0f via fontChanged", name, size);
}

void addHeadingActions(Control* ctrl, GtkApplicationWindow* win) {
    static constexpr HeadingActionDef defs[] = {
#ifdef __APPLE__
            {"apply-heading-1", 26.0, "<Meta><Alt>1"},
            {"apply-heading-2", 20.0, "<Meta><Alt>2"},
            {"apply-heading-3", 15.0, "<Meta><Alt>3"},
#else
            {"apply-heading-1", 26.0, "<Ctrl><Alt>1"},
            {"apply-heading-2", 20.0, "<Ctrl><Alt>2"},
            {"apply-heading-3", 15.0, "<Ctrl><Alt>3"},
#endif
    };
    for (const auto& def: defs) {
        GSimpleAction* action = g_simple_action_new(def.name, nullptr);
        g_signal_connect(G_OBJECT(action), "activate", G_CALLBACK(activateHeadingAction), ctrl);
        g_action_map_add_action(G_ACTION_MAP(win), G_ACTION(action));
        g_object_unref(action);
        std::string fullName = std::string("win.") + def.name;
        const char* accels[] = {def.accelerator, nullptr};
        if (GtkApplication* app = gtk_window_get_application(GTK_WINDOW(win)); app) {
            gtk_application_set_accels_for_action(app, fullName.c_str(), accels);
        }
    }
}

void activatePasteMarkdown(GSimpleAction*, GVariant*, gpointer data) {
    static_cast<Control*>(data)->pasteMarkdownBlock();
}

void addMarkdownPasteAction(Control* ctrl, GtkApplicationWindow* win) {
    GSimpleAction* action = g_simple_action_new("paste-markdown", nullptr);
    g_signal_connect(G_OBJECT(action), "activate", G_CALLBACK(activatePasteMarkdown), ctrl);
    g_action_map_add_action(G_ACTION_MAP(win), G_ACTION(action));
    g_object_unref(action);

    if (GtkApplication* app = gtk_window_get_application(GTK_WINDOW(win)); app) {
        const char* accels[] = {"<Ctrl><Shift>m", nullptr};
        gtk_application_set_accels_for_action(app, "win.paste-markdown", accels);
    }
}

}  // namespace
template <Action a, class U = void>
struct InitiallyEnabled {
    static inline void setup(ActionDatabase* db, Control*) { db->enableAction(a, true); }
};
template <Action a>
struct InitiallyEnabled<a, std::void_t<decltype(&ActionProperties<a>::initiallyEnabled)>> {
    static inline void setup(ActionDatabase* db, Control* ctrl) {
        db->enableAction(a, ActionProperties<a>::initiallyEnabled(ctrl));
    }
};


class ActionDatabase::Populator {
    /// Choose the right action namespace
    template <Action a, class U = void>
    struct ActionNamespace {
        static constexpr auto ACTION_NAMESPACE = "win.";
        static void addToActionMap(ActionDatabase* db) {
            g_action_map_add_action(G_ACTION_MAP(db->win), G_ACTION(db->gActions[a].get()));
        }
    };
    template <Action a>
    struct ActionNamespace<
            a, std::enable_if_t<std::is_same_v<typename ActionProperties<a>::app_namespace, std::true_type>, void>> {
        static constexpr auto ACTION_NAMESPACE = "app.";
        static void addToActionMap(ActionDatabase* db) {
            g_action_map_add_action(G_ACTION_MAP(gtk_window_get_application(GTK_WINDOW(db->win))),
                                    G_ACTION(db->gActions[a].get()));
        }
    };

    /**
     * Accelerators<a>::setup(ctrl); will setup the accelerators listed in ActionProperties<a>::accelerators (if any)
     */
    template <Action a, class U = void>
    struct Accelerators {
        static inline void setup(Control*) {}
    };
    template <Action a>
    struct Accelerators<a, std::void_t<decltype(&ActionProperties<a>::accelerators)>> {
        static_assert(std::is_array_v<decltype(ActionProperties<a>::accelerators)>);
        static_assert(
                std::is_same_v<std::remove_extent_t<decltype(ActionProperties<a>::accelerators)>, const char* const>);
        static_assert(
                ActionProperties<a>::accelerators[std::extent_v<decltype(ActionProperties<a>::accelerators)> - 1] ==
                        nullptr,
                "ActionProperties<a>::accelerators must be null terminated");

        static inline void setup(Control* ctrl) {
            // Todo(cpp20) constexpr this concatenation
            std::string fullActionName = ActionNamespace<a>::ACTION_NAMESPACE;
            fullActionName += Action_toString(a);
            gtk_application_set_accels_for_action(GTK_APPLICATION(gtk_window_get_application(ctrl->getGtkWindow())),
                                                  fullActionName.c_str(), ActionProperties<a>::accelerators);
        }
    };

    template <Action a>
    static inline void finishSetup(ActionDatabase* db, const char* signal) {
        db->signalIds[a] = g_signal_connect(G_OBJECT(db->gActions[a].get()), signal,
                                            G_CALLBACK(ActionProperties<a>::callback), db->control);
        ActionNamespace<a>::addToActionMap(db);
        // g_action_map_add_action(G_ACTION_MAP(db->win), G_ACTION(db->gActions[a].get()));
        Accelerators<a>::setup(db->control);
        InitiallyEnabled<a>::setup(db, db->control);
    }

    // Actions without state or parameter
    template <Action a, std::enable_if_t<!has_param<a>() && !has_state<a>(), bool> = true>
    static void assign(ActionDatabase* db) {

        ACTIONDB_PRINT_DEBUG(START_ROW << " |               |            |");

        db->gActions[a].reset(g_simple_action_new(Action_toString(a), nullptr), xoj::util::adopt);

        finishSetup<a>(db, "activate");
    }

    // Actions with parameter but no state
    template <Action a, std::enable_if_t<has_param<a>() && !has_state<a>(), bool> = true>
    static void assign(ActionDatabase* db) {

        ACTIONDB_PRINT_DEBUG(START_ROW << " |               | type = \""
                                       << (const char*)gVariantType<typename ActionProperties<a>::parameter_type>()
                                       << "\" |");

        db->gActions[a].reset(
                g_simple_action_new(Action_toString(a), gVariantType<typename ActionProperties<a>::parameter_type>()),
                xoj::util::adopt);

        finishSetup<a>(db, "activate");
    }

    // Actions with a state but no parameter
    template <Action a, std::enable_if_t<!has_param<a>() && has_state<a>(), bool> = true>
    static void assign(ActionDatabase* db) {

        ACTIONDB_PRINT_DEBUG(START_ROW << " | \""
                                       << (const char*)gVariantType<typename ActionProperties<a>::state_type>()
                                       << "\" = " << std::setw(7) << ActionProperties<a>::initialState(db->control)
                                       << " |            |");

        db->gActions[a].reset(g_simple_action_new_stateful(Action_toString(a), nullptr,
                                                           makeGVariant<typename ActionProperties<a>::state_type>(
                                                                   ActionProperties<a>::initialState(db->control))),
                              xoj::util::adopt);

        finishSetup<a>(db, "change-state");
    }

    // Actions with both state and parameter (with matching type)
    template <Action a, std::enable_if_t<has_param<a>() && has_state<a>(), bool> = true>
    static void assign(ActionDatabase* db) {
        static_assert(
                std::is_same_v<typename ActionProperties<a>::state_type, typename ActionProperties<a>::parameter_type>);

        ACTIONDB_PRINT_DEBUG(
                START_ROW << " | \"" << (const char*)gVariantType<typename ActionProperties<a>::state_type>()
                          << "\" = " << std::setw(7) << ActionProperties<a>::initialState(db->control) << " | type = \""
                          << (const char*)gVariantType<typename ActionProperties<a>::state_type>() << "\" |");

        db->gActions[a].reset(g_simple_action_new_stateful(Action_toString(a),
                                                           gVariantType<typename ActionProperties<a>::state_type>(),
                                                           makeGVariant<typename ActionProperties<a>::state_type>(
                                                                   ActionProperties<a>::initialState(db->control))),
                              xoj::util::adopt);

        finishSetup<a>(db, "change-state");
    }

    template <size_t... As>
    static void populateImpl(std::index_sequence<As...>, ActionDatabase* db) {
        ((assign<static_cast<Action>(As)>(db)), ...);
    }


public:
    static void populate(ActionDatabase* db);
};

void ActionDatabase::Populator::populate(ActionDatabase* db) {
    ACTIONDB_PRINT_DEBUG("Populating ActionDatabase:");
    ACTIONDB_PRINT_DEBUG("        ACTION NAME:                |  STATE INIT   | PARAM TYPE |");

    populateImpl(std::make_index_sequence<xoj::to_underlying(Action::ENUMERATOR_COUNT)>(), db);
}

ActionDatabase::ActionDatabase(Control* control):
        control(control), win(GTK_APPLICATION_WINDOW(control->getWindow()->getWindow())) {
    Populator::populate(this);
    addHeadingActions(control, this->win);
    addMarkdownPasteAction(control, this->win);
    xoppAutosaveSelftestSchedule(control);
}

ActionDatabase::~ActionDatabase() {
    // Do not touch this->win here: during normal shutdown the GtkApplicationWindow is
    // already destroyed, and g_action_map_remove_action() on the dead pointer crashes.
    // The custom heading actions are owned by the window and die with it.
    auto sig = signalIds.begin();
    for (auto& a: gActions) {
        /**
         * The GAction's might still be referenced elsewhere (e.g. by the GtkApplicationWindow), so we need to
         * disconnect the signals in case a callback is called and the Control instance has been destroyed
         */
        g_signal_handler_disconnect(a.get(), *sig++);
    }
}


void ActionDatabase::enableAction(Action action, bool enable) {
    xoj_assert(gActions[action]);
    g_simple_action_set_enabled(gActions[action].get(), enable);
    ACTIONDB_PRINT_DEBUG((enable ? "Enabling Action \"" : "Disabling Action\"") << Action_toString(action) << "\"");
}

auto ActionDatabase::getAction(Action a) const -> ActionRef { return gActions[a]; }

bool ActionDatabase::isActionEnabled(Action a) const {
    xoj_assert(gActions[a]);
    return g_action_get_enabled(G_ACTION(gActions[a].get()));
}

void ActionDatabase::disableAll() {
    for (auto&& a: gActions) {
        g_simple_action_set_enabled(a.get(), false);
    }
}

template <size_t... As>
static void resetEnableStatusImpl(std::index_sequence<As...>, ActionDatabase* db, Control* ctrl) {
    ((InitiallyEnabled<static_cast<Action>(As)>::setup(db, ctrl)), ...);
}

void ActionDatabase::resetEnableStatus() {
    resetEnableStatusImpl(std::make_index_sequence<xoj::to_underlying(Action::ENUMERATOR_COUNT)>(), this, control);
}
