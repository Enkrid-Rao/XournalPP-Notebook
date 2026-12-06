/*
 * Xournal++
 *
 * GTK dialogs used by the notebook dock (open notebook, new section, new page).
 *
 * @license GNU GPLv2 or later
 */

#include "NotebookDialogs.h"

#include <optional>      // for optional
#include <string>        // for string
#include <system_error>  // for error_code

#include <gtk/gtk.h>  // for GtkWindow, GtkDialog, GtkMessageDialog, GtkFileChooserNative

#include "NotebookFs.h"        // for trimmed, validateName, pageFileName
#include "filesystem.h"        // for fs
#include "util/StringUtils.h"  // for char_cast
#include "util/gtk4_helper.h"  // for gtk_box_append, gtk_widget_add_css_class
#include "util/i18n.h"         // for _
#include "util/utf8_view.h"    // for xoj::util::utf8

namespace NotebookDialogs {
namespace {

constexpr int kDialogMargin = 12;   ///< content area margin
constexpr int kDialogSpacing = 12;  ///< gap between dialog rows
constexpr int kFieldSpacing = 6;    ///< gap inside one labelled field
constexpr int kFieldIndent = 18;    ///< indent of the per-mode fields below a radio button
constexpr int kLabelMaxWidthChars = 60;
constexpr int kEntryWidthChars = 32;

/// Initial widths; the window manager may still resize the dialogs.
constexpr int kSectionDialogWidth = 400;
constexpr int kPageDialogWidth = 480;

auto pathToUtf8(const fs::path& path) -> std::string {
    return std::string(char_cast(path.u8string()));
}

auto fileNameUtf8(const fs::path& path) -> std::string {
    return std::string(char_cast(path.filename().u8string()));
}

/// GTK returns selection paths in the GLib file name encoding, which is UTF-8 on all platforms we target.
auto pathFromUtf8(const gchar* utf8) -> fs::path {
    return fs::path(xoj::util::utf8(std::string(utf8 ? utf8 : "")));
}

/// True for an existing regular file whose extension is ".xopp" (case-insensitive, as on disk).
auto isExistingXopp(const fs::path& path) -> bool {
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        return false;
    }
    const std::string extension = path.extension().string();
    return g_ascii_strcasecmp(extension.c_str(), ".xopp") == 0;
}

/// True for an existing regular file whose extension is ".pdf" (case-insensitive).
auto isExistingPdf(const fs::path& path) -> bool {
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        return false;
    }
    return g_ascii_strcasecmp(path.extension().string().c_str(), ".pdf") == 0;
}

/// Result of checking a user-entered section/page base name.
struct NameCheck {
    std::string trimmed;
    std::optional<std::string> error;  ///< localized reason; nullopt when the name is acceptable

    auto isValid() const -> bool { return !trimmed.empty() && !error.has_value(); }
};

auto checkName(const gchar* rawText) -> NameCheck {
    NameCheck check;
    check.trimmed = NotebookFs::trimmed(rawText ? rawText : "");
    if (!check.trimmed.empty()) {
        check.error = NotebookFs::validateName(check.trimmed);
    }
    return check;
}

auto newWrappedLabel(const std::string& text) -> GtkWidget* {
    GtkWidget* label = gtk_label_new(text.c_str());
    gtk_label_set_xalign(GTK_LABEL(label), 0.0F);
    gtk_label_set_line_wrap(GTK_LABEL(label), true);
    gtk_label_set_max_width_chars(GTK_LABEL(label), kLabelMaxWidthChars);
    gtk_widget_set_hexpand(label, true);
    return label;
}

/// Muted description line above the fields.
auto newDescriptionLabel(const std::string& text) -> GtkWidget* {
    GtkWidget* label = newWrappedLabel(text);
    gtk_widget_add_css_class(label, "dim-label");
    return label;
}

/// Inline error line; an empty message hides it.
auto newErrorLabel() -> GtkWidget* {
    GtkWidget* label = newWrappedLabel("");
    gtk_widget_set_visible(label, false);
    return label;
}

void setErrorText(GtkWidget* label, const std::string& message) {
    if (message.empty()) {
        gtk_label_set_text(GTK_LABEL(label), "");
        gtk_widget_set_visible(label, false);
        return;
    }
    // The message may come from the filesystem layer, so escape it and colour it via explicit markup:
    // the dialog is not styled by the notebook dock's CSS provider.
    gchar* escaped = g_markup_escape_text(message.c_str(), -1);
    const std::string markup = std::string("<span foreground=\"red\">") + escaped + "</span>";
    g_free(escaped);
    gtk_label_set_markup(GTK_LABEL(label), markup.c_str());
    gtk_widget_set_visible(label, true);
}

/// Small form dialog with Cancel/OK and the usual margins/spacing.
auto newFormDialog(const char* title, GtkWindow* parent) -> GtkWidget* {
    GtkWidget* dialog = gtk_dialog_new_with_buttons(
            title, parent, static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT),
            _("Cancel"), GTK_RESPONSE_CANCEL, _("OK"), GTK_RESPONSE_OK, nullptr);
    gtk_window_set_modal(GTK_WINDOW(dialog), true);
    gtk_window_set_resizable(GTK_WINDOW(dialog), true);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_OK);
    return dialog;
}

auto newContentArea(GtkWidget* dialog) -> GtkWidget* {
    GtkWidget* content = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
    gtk_box_set_spacing(GTK_BOX(content), kDialogSpacing);
    gtk_widget_set_margin_start(content, kDialogMargin);
    gtk_widget_set_margin_end(content, kDialogMargin);
    gtk_widget_set_margin_top(content, kDialogMargin);
    gtk_widget_set_margin_bottom(content, kDialogMargin);
    return content;
}

auto newNameEntry() -> GtkWidget* {
    GtkWidget* entry = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(entry), kEntryWidthChars);
    gtk_widget_set_hexpand(entry, true);
    return entry;
}

/********************************************************************************
 * New section
 ********************************************************************************/

struct SectionDialogState {
    GtkWidget* dialog = nullptr;
    GtkWidget* entry = nullptr;
    GtkWidget* error = nullptr;
    NameCheck name;
};

void updateSectionDialog(SectionDialogState* state) {
    state->name = checkName(gtk_entry_get_text(GTK_ENTRY(state->entry)));
    setErrorText(state->error, state->name.error.value_or(std::string()));
    gtk_dialog_set_response_sensitive(GTK_DIALOG(state->dialog), GTK_RESPONSE_OK, state->name.isValid());
}

void onSectionEntryChanged(GtkEditable*, gpointer data) {
    updateSectionDialog(static_cast<SectionDialogState*>(data));
}

/********************************************************************************
 * New page
 ********************************************************************************/

struct NewPageDialogState {
    GtkWidget* dialog = nullptr;
    GtkWidget* blankRadio = nullptr;
    GtkWidget* copyRadio = nullptr;
    GtkWidget* pdfRadio = nullptr;
    GtkWidget* nameBox = nullptr;
    GtkWidget* nameEntry = nullptr;
    GtkWidget* nameHint = nullptr;
    GtkWidget* copyBox = nullptr;
    GtkWidget* chooseButton = nullptr;
    GtkWidget* sourceLabel = nullptr;
    GtkWidget* pdfBox = nullptr;
    GtkWidget* choosePdfButton = nullptr;
    GtkWidget* pdfLabel = nullptr;
    GtkWidget* error = nullptr;
    fs::path folder;
    fs::path source;
    fs::path pdf;
    NameCheck name;
    bool copyValid = false;
    bool pdfValid = false;
};

auto isCopyMode(const NewPageDialogState* state) -> bool {
    return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(state->copyRadio)) != FALSE;
}

auto isPdfMode(const NewPageDialogState* state) -> bool {
    return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(state->pdfRadio)) != FALSE;
}

void updateNewPageDialog(NewPageDialogState* state) {
    state->name = checkName(gtk_entry_get_text(GTK_ENTRY(state->nameEntry)));
    state->copyValid = isExistingXopp(state->source);
    state->pdfValid = isExistingPdf(state->pdf);

    const bool copy = isCopyMode(state);
    const bool pdf = isPdfMode(state);

    // Blank and PDF modes both need a destination page name; copy mode derives it from the source.
    gtk_widget_set_visible(state->nameBox, !copy);
    gtk_widget_set_sensitive(state->nameEntry, !copy);
    gtk_widget_set_visible(state->copyBox, copy);
    gtk_widget_set_sensitive(state->chooseButton, copy);
    gtk_widget_set_visible(state->pdfBox, pdf);
    gtk_widget_set_sensitive(state->choosePdfButton, pdf);

    if (!copy && state->name.isValid()) {
        const std::string preview = NotebookFs::pageFileName(state->name.trimmed);
        gtk_label_set_text(GTK_LABEL(state->nameHint), preview.c_str());
        gtk_widget_set_visible(state->nameHint, true);
    } else {
        gtk_label_set_text(GTK_LABEL(state->nameHint), "");
        gtk_widget_set_visible(state->nameHint, false);
    }

    if (!state->source.empty()) {
        gtk_label_set_text(GTK_LABEL(state->sourceLabel), fileNameUtf8(state->source).c_str());
        gtk_widget_set_visible(state->sourceLabel, true);
    } else {
        gtk_label_set_text(GTK_LABEL(state->sourceLabel), "");
        gtk_widget_set_visible(state->sourceLabel, false);
    }

    if (!state->pdf.empty()) {
        gtk_label_set_text(GTK_LABEL(state->pdfLabel), fileNameUtf8(state->pdf).c_str());
        gtk_widget_set_visible(state->pdfLabel, true);
    } else {
        gtk_label_set_text(GTK_LABEL(state->pdfLabel), "");
        gtk_widget_set_visible(state->pdfLabel, false);
    }

    std::string errorText;
    if (copy) {
        if (!state->copyValid) {
            errorText = _("Choose an existing .xopp file");
        }
    } else if (pdf && !state->pdfValid) {
        errorText = _("Choose a PDF file");
    } else {
        errorText = state->name.error.value_or(std::string());
    }
    setErrorText(state->error, errorText);

    bool ok = false;
    if (copy) {
        ok = state->copyValid;
    } else if (pdf) {
        ok = state->name.isValid() && state->pdfValid;
    } else {
        ok = state->name.isValid();
    }
    gtk_dialog_set_response_sensitive(GTK_DIALOG(state->dialog), GTK_RESPONSE_OK, ok);
}

void onNewPageNameChanged(GtkEditable*, gpointer data) {
    updateNewPageDialog(static_cast<NewPageDialogState*>(data));
}

void onNewPageModeToggled(GtkToggleButton*, gpointer data) {
    updateNewPageDialog(static_cast<NewPageDialogState*>(data));
}

void onChooseSourceClicked(GtkButton*, gpointer data) {
    auto* state = static_cast<NewPageDialogState*>(data);

    GtkFileChooserNative* native =
            gtk_file_chooser_native_new(_("Open"), GTK_WINDOW(state->dialog), GTK_FILE_CHOOSER_ACTION_OPEN,
                                        _("Choose"), _("Cancel"));
    gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(native), true);

    GtkFileFilter* filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, _("Supported files"));
    gtk_file_filter_add_pattern(filter, "*.xopp");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(native), filter);
    gtk_file_chooser_set_filter(GTK_FILE_CHOOSER(native), filter);
    g_object_unref(filter);

    if (!state->folder.empty()) {
        const std::string folderUtf8 = pathToUtf8(state->folder);
        GFile* currentFolder = g_file_new_for_path(folderUtf8.c_str());
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(native), currentFolder, nullptr);
        g_object_unref(currentFolder);
    }

    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(native)) == GTK_RESPONSE_ACCEPT) {
        gchar* filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(native));
        if (filename) {
            state->source = pathFromUtf8(filename);
            g_free(filename);
        }
    }
    g_object_unref(native);

    updateNewPageDialog(state);
}

void onChoosePdfClicked(GtkButton*, gpointer data) {
    auto* state = static_cast<NewPageDialogState*>(data);

    GtkFileChooserNative* native =
            gtk_file_chooser_native_new(_("Choose a PDF"), GTK_WINDOW(state->dialog), GTK_FILE_CHOOSER_ACTION_OPEN,
                                        _("Choose"), _("Cancel"));
    gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(native), true);

    GtkFileFilter* filter = gtk_file_filter_new();
    gtk_file_filter_set_name(filter, _("PDF files"));
    gtk_file_filter_add_pattern(filter, "*.pdf");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(native), filter);
    gtk_file_chooser_set_filter(GTK_FILE_CHOOSER(native), filter);
    g_object_unref(filter);

    const fs::path start = !state->pdf.empty() ? state->pdf.parent_path() : state->folder;
    if (!start.empty()) {
        const std::string folderUtf8 = pathToUtf8(start);
        GFile* currentFolder = g_file_new_for_path(folderUtf8.c_str());
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(native), currentFolder, nullptr);
        g_object_unref(currentFolder);
    }

    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(native)) == GTK_RESPONSE_ACCEPT) {
        gchar* filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(native));
        if (filename) {
            state->pdf = pathFromUtf8(filename);
            g_free(filename);

            // Prefill the destination name from the PDF stem; the user can still edit it.
            if (gtk_entry_get_text(GTK_ENTRY(state->nameEntry))[0] == '\0') {
                const std::string stem = pathToUtf8(state->pdf.stem());
                gtk_entry_set_text(GTK_ENTRY(state->nameEntry), stem.c_str());
            }
        }
    }
    g_object_unref(native);

    updateNewPageDialog(state);
}

struct RenameDialogState {
    GtkWidget* dialog = nullptr;
    GtkWidget* entry = nullptr;
    GtkWidget* error = nullptr;
    NameCheck name;
};

void updateRenameDialog(RenameDialogState* state) {
    state->name = checkName(gtk_entry_get_text(GTK_ENTRY(state->entry)));
    setErrorText(state->error, state->name.error.value_or(std::string()));
    gtk_dialog_set_response_sensitive(GTK_DIALOG(state->dialog), GTK_RESPONSE_OK, state->name.isValid());
}

void onRenameEntryChanged(GtkEditable*, gpointer data) {
    updateRenameDialog(static_cast<RenameDialogState*>(data));
}

}  // namespace

auto chooseNotebookDirectory(GtkWindow* parent, fs::path* out) -> bool {
    if (!out) {
        return false;
    }

    GtkFileChooserNative* native = gtk_file_chooser_native_new(
            _("Open notebook"), parent, GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, _("Open"), _("Cancel"));
    gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(native), true);

    bool accepted = false;
    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(native)) == GTK_RESPONSE_ACCEPT) {
        gchar* filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(native));
        if (filename) {
            const fs::path chosen = pathFromUtf8(filename);
            g_free(filename);

            std::error_code ec;
            if (fs::is_directory(chosen, ec)) {
                fs::path absolute = fs::absolute(chosen, ec);
                if (ec || absolute.empty()) {
                    absolute = chosen;
                }
                *out = absolute.lexically_normal();
                accepted = true;
            }
        }
    }

    g_object_unref(native);
    return accepted;
}

auto chooseSectionDirectory(GtkWindow* parent, const fs::path& notebook, fs::path* out) -> bool {
    if (!out) {
        return false;
    }

    GtkFileChooserNative* native = gtk_file_chooser_native_new(
            _("Add section"), parent, GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, _("Add"), _("Cancel"));
    gtk_native_dialog_set_modal(GTK_NATIVE_DIALOG(native), true);
    if (!notebook.empty()) {
        GFile* currentFolder = g_file_new_for_path(pathToUtf8(notebook).c_str());
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(native), currentFolder, nullptr);
        g_object_unref(currentFolder);
    }

    bool accepted = false;
    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(native)) == GTK_RESPONSE_ACCEPT) {
        gchar* filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(native));
        if (filename) {
            const fs::path chosen = pathFromUtf8(filename);
            g_free(filename);
            std::error_code ec;
            if (fs::is_directory(chosen, ec)) {
                fs::path absolute = fs::absolute(chosen, ec);
                if (ec || absolute.empty()) {
                    absolute = chosen;
                }
                *out = absolute.lexically_normal();
                accepted = true;
            }
        }
    }

    g_object_unref(native);
    return accepted;
}

auto askSectionName(GtkWindow* parent, const std::string& notebookName, std::string* out) -> bool {
    if (!out) {
        return false;
    }

    GtkWidget* dialog = newFormDialog(_("New section"), parent);
    gtk_window_set_default_size(GTK_WINDOW(dialog), kSectionDialogWidth, -1);
    GtkWidget* content = newContentArea(dialog);

    gchar* descriptionText = g_strdup_printf(_("Create a section in \"%s\""), notebookName.c_str());
    GtkWidget* description = newDescriptionLabel(descriptionText ? descriptionText : "");
    g_free(descriptionText);

    GtkWidget* nameLabel = gtk_label_new(_("Name"));
    gtk_label_set_xalign(GTK_LABEL(nameLabel), 0.0F);
    GtkWidget* entry = newNameEntry();
    GtkWidget* error = newErrorLabel();

    gtk_box_append(GTK_BOX(content), description);
    gtk_box_append(GTK_BOX(content), nameLabel);
    gtk_box_append(GTK_BOX(content), entry);
    gtk_box_append(GTK_BOX(content), error);

    SectionDialogState state;
    state.dialog = dialog;
    state.entry = entry;
    state.error = error;

    g_signal_connect(entry, "changed", G_CALLBACK(onSectionEntryChanged), &state);
    gtk_entry_set_activates_default(GTK_ENTRY(entry), true);

    gtk_widget_show_all(dialog);
    updateSectionDialog(&state);  // gtk_widget_show_all() also shows the inline error label
    gtk_widget_grab_focus(entry);

    const gint response = gtk_dialog_run(GTK_DIALOG(dialog));
    const bool accepted = response == GTK_RESPONSE_OK && state.name.isValid();
    if (accepted) {
        *out = state.name.trimmed;
    }

    gtk_widget_destroy(dialog);
    return accepted;
}

auto askNewPage(GtkWindow* parent, const fs::path& folder, NewPageRequest* out) -> bool {
    if (!out) {
        return false;
    }

    GtkWidget* dialog = newFormDialog(_("New page"), parent);
    gtk_window_set_default_size(GTK_WINDOW(dialog), kPageDialogWidth, -1);
    GtkWidget* content = newContentArea(dialog);

    GtkWidget* blankRadio = gtk_radio_button_new_with_label(nullptr, _("Blank .xopp"));
    gtk_widget_set_halign(blankRadio, GTK_ALIGN_START);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(blankRadio), true);
    GtkWidget* copyRadio = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(blankRadio),
                                                                        _("Copy an existing .xopp"));
    gtk_widget_set_halign(copyRadio, GTK_ALIGN_START);
    GtkWidget* pdfRadio = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(copyRadio),
                                                                       _("From a PDF"));
    gtk_widget_set_halign(pdfRadio, GTK_ALIGN_START);

    // Shared name field for blank and PDF modes.
    GtkWidget* nameBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, kFieldSpacing);
    gtk_widget_set_margin_start(nameBox, kFieldIndent);
    GtkWidget* nameLabel = gtk_label_new(_("Name"));
    gtk_label_set_xalign(GTK_LABEL(nameLabel), 0.0F);
    GtkWidget* nameEntry = newNameEntry();
    gtk_entry_set_placeholder_text(GTK_ENTRY(nameEntry), _("New page"));
    GtkWidget* nameHint = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(nameHint), 0.0F);
    gtk_label_set_ellipsize(GTK_LABEL(nameHint), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_set_hexpand(nameHint, true);
    gtk_widget_add_css_class(nameHint, "dim-label");
    gtk_widget_set_visible(nameHint, false);
    gtk_box_append(GTK_BOX(nameBox), nameLabel);
    gtk_box_append(GTK_BOX(nameBox), nameEntry);
    gtk_box_append(GTK_BOX(nameBox), nameHint);

    // Copy mode: source picker.
    GtkWidget* copyBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, kFieldSpacing);
    gtk_widget_set_margin_start(copyBox, kFieldIndent);
    GtkWidget* chooseButton = gtk_button_new_with_label(_("Choose file…"));
    gtk_widget_set_halign(chooseButton, GTK_ALIGN_START);
    GtkWidget* sourceLabel = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(sourceLabel), 0.0F);
    gtk_label_set_ellipsize(GTK_LABEL(sourceLabel), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_set_hexpand(sourceLabel, true);
    gtk_widget_set_visible(sourceLabel, false);
    gtk_box_append(GTK_BOX(copyBox), chooseButton);
    gtk_box_append(GTK_BOX(copyBox), sourceLabel);

    // PDF mode: PDF picker and a note that the PDF is referenced, not copied.
    GtkWidget* pdfBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, kFieldSpacing);
    gtk_widget_set_margin_start(pdfBox, kFieldIndent);
    GtkWidget* choosePdfButton = gtk_button_new_with_label(_("Choose PDF…"));
    gtk_widget_set_halign(choosePdfButton, GTK_ALIGN_START);
    GtkWidget* pdfLabel = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(pdfLabel), 0.0F);
    gtk_label_set_ellipsize(GTK_LABEL(pdfLabel), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_set_hexpand(pdfLabel, true);
    gtk_widget_set_visible(pdfLabel, false);
    GtkWidget* pdfHint = newDescriptionLabel(_("The new .xopp references the selected PDF as its background."));
    gtk_box_append(GTK_BOX(pdfBox), choosePdfButton);
    gtk_box_append(GTK_BOX(pdfBox), pdfLabel);
    gtk_box_append(GTK_BOX(pdfBox), pdfHint);

    GtkWidget* error = newErrorLabel();

    gtk_box_append(GTK_BOX(content), blankRadio);
    gtk_box_append(GTK_BOX(content), copyRadio);
    gtk_box_append(GTK_BOX(content), pdfRadio);
    gtk_box_append(GTK_BOX(content), nameBox);
    gtk_box_append(GTK_BOX(content), copyBox);
    gtk_box_append(GTK_BOX(content), pdfBox);
    gtk_box_append(GTK_BOX(content), error);

    NewPageDialogState state;
    state.dialog = dialog;
    state.blankRadio = blankRadio;
    state.copyRadio = copyRadio;
    state.pdfRadio = pdfRadio;
    state.nameBox = nameBox;
    state.nameEntry = nameEntry;
    state.nameHint = nameHint;
    state.copyBox = copyBox;
    state.chooseButton = chooseButton;
    state.sourceLabel = sourceLabel;
    state.pdfBox = pdfBox;
    state.choosePdfButton = choosePdfButton;
    state.pdfLabel = pdfLabel;
    state.error = error;
    state.folder = folder;

    g_signal_connect(nameEntry, "changed", G_CALLBACK(onNewPageNameChanged), &state);
    g_signal_connect(blankRadio, "toggled", G_CALLBACK(onNewPageModeToggled), &state);
    g_signal_connect(copyRadio, "toggled", G_CALLBACK(onNewPageModeToggled), &state);
    g_signal_connect(pdfRadio, "toggled", G_CALLBACK(onNewPageModeToggled), &state);
    g_signal_connect(chooseButton, "clicked", G_CALLBACK(onChooseSourceClicked), &state);
    g_signal_connect(choosePdfButton, "clicked", G_CALLBACK(onChoosePdfClicked), &state);
    gtk_entry_set_activates_default(GTK_ENTRY(nameEntry), true);

    gtk_widget_show_all(dialog);
    updateNewPageDialog(&state);
    gtk_widget_grab_focus(nameEntry);

    const gint response = gtk_dialog_run(GTK_DIALOG(dialog));
    bool accepted = false;
    if (response == GTK_RESPONSE_OK) {
        if (isCopyMode(&state) && state.copyValid) {
            out->mode = NewPageRequest::Mode::Copy;
            out->source = state.source;
            out->name.clear();
            out->pdf.clear();
            accepted = true;
        } else if (isPdfMode(&state) && state.pdfValid && state.name.isValid()) {
            out->mode = NewPageRequest::Mode::Pdf;
            out->pdf = state.pdf;
            out->name = state.name.trimmed;
            out->source.clear();
            accepted = true;
        } else if (!isCopyMode(&state) && !isPdfMode(&state) && state.name.isValid()) {
            out->mode = NewPageRequest::Mode::Blank;
            out->name = state.name.trimmed;
            out->source.clear();
            out->pdf.clear();
            accepted = true;
        }
    }

    gtk_widget_destroy(dialog);
    return accepted;
}

auto confirmRemoveNotebook(GtkWindow* parent, const fs::path& path) -> bool {
    GtkWidget* dialog = gtk_message_dialog_new(
            parent, static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT),
            GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "%s", _("Remove this notebook from the sidebar?"));
    gtk_window_set_modal(GTK_WINDOW(dialog), true);

    const std::string secondary =
            pathToUtf8(path) + "\n\n" + _("The directory and its files are not deleted.");
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s", secondary.c_str());

    gtk_dialog_add_button(GTK_DIALOG(dialog), _("Cancel"), GTK_RESPONSE_CANCEL);
    gtk_dialog_add_button(GTK_DIALOG(dialog), _("Remove"), GTK_RESPONSE_OK);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL);

    const gint response = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    return response == GTK_RESPONSE_OK;
}

auto confirmRemoveSection(GtkWindow* parent, const fs::path& path) -> bool {
    GtkWidget* dialog = gtk_message_dialog_new(
            parent, static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT),
            GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "%s", _("Remove this section from the notebook?"));
    gtk_window_set_modal(GTK_WINDOW(dialog), true);

    const std::string secondary =
            pathToUtf8(path) + "\n\n" + _("The directory and its files are not deleted.");
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s", secondary.c_str());

    gtk_dialog_add_button(GTK_DIALOG(dialog), _("Cancel"), GTK_RESPONSE_CANCEL);
    gtk_dialog_add_button(GTK_DIALOG(dialog), _("Remove"), GTK_RESPONSE_OK);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL);

    const gint response = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    return response == GTK_RESPONSE_OK;
}

auto askRename(GtkWindow* parent, const std::string& title, const std::string& currentName,
               std::string* out) -> bool {
    if (!out) {
        return false;
    }

    GtkWidget* dialog = newFormDialog(title.c_str(), parent);
    gtk_window_set_default_size(GTK_WINDOW(dialog), kSectionDialogWidth, -1);
    GtkWidget* content = newContentArea(dialog);
    GtkWidget* description = newDescriptionLabel(_("The name on disk will change."));
    GtkWidget* nameLabel = gtk_label_new(_("Name"));
    gtk_label_set_xalign(GTK_LABEL(nameLabel), 0.0F);
    GtkWidget* entry = newNameEntry();
    gtk_entry_set_text(GTK_ENTRY(entry), currentName.c_str());
    GtkWidget* error = newErrorLabel();

    gtk_box_append(GTK_BOX(content), description);
    gtk_box_append(GTK_BOX(content), nameLabel);
    gtk_box_append(GTK_BOX(content), entry);
    gtk_box_append(GTK_BOX(content), error);

    RenameDialogState state;
    state.dialog = dialog;
    state.entry = entry;
    state.error = error;

    g_signal_connect(entry, "changed", G_CALLBACK(onRenameEntryChanged), &state);
    gtk_entry_set_activates_default(GTK_ENTRY(entry), true);
    gtk_widget_show_all(dialog);
    updateRenameDialog(&state);
    gtk_widget_grab_focus(entry);
    gtk_editable_select_region(GTK_EDITABLE(entry), 0, -1);

    const gint response = gtk_dialog_run(GTK_DIALOG(dialog));
    bool accepted = false;
    if (response == GTK_RESPONSE_OK && state.name.isValid()) {
        *out = state.name.trimmed;
        accepted = true;
    }
    gtk_widget_destroy(dialog);
    return accepted;
}

auto confirmDeletePage(GtkWindow* parent, const fs::path& path) -> bool {
    GtkWidget* dialog = gtk_message_dialog_new(
            parent, static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT),
            GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE, "%s", _("Delete this file?"));
    gtk_window_set_modal(GTK_WINDOW(dialog), true);

    const std::string secondary = pathToUtf8(path) + "\n\n" + _("The file will be moved to the recycle bin.");
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s", secondary.c_str());

    gtk_dialog_add_button(GTK_DIALOG(dialog), _("Cancel"), GTK_RESPONSE_CANCEL);
    gtk_dialog_add_button(GTK_DIALOG(dialog), _("Delete"), GTK_RESPONSE_OK);
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_CANCEL);

    const gint response = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
    return response == GTK_RESPONSE_OK;
}

void showError(GtkWindow* parent, const std::string& title, const std::string& message) {
    if (message.empty()) {
        g_warning("XOPP-NOTEBOOK: %s", title.c_str());
    } else {
        g_warning("XOPP-NOTEBOOK: %s: %s", title.c_str(), message.c_str());
    }

    GtkWidget* dialog = gtk_message_dialog_new(
            parent, static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT),
            GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", title.c_str());
    gtk_window_set_modal(GTK_WINDOW(dialog), true);
    if (!message.empty()) {
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(dialog), "%s", message.c_str());
    }
    gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_CLOSE);

    gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);
}

}  // namespace NotebookDialogs
