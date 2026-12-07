#include "AutosaveJob.h"

#include <atomic>  // for error-reported-once
#include <cstring>  // for strcmp
#include <system_error>  // for error_code

#include <glib.h>  // for g_message, g_warning

#include "control/Control.h"              // for Control
#include "control/jobs/Job.h"             // for JOB_TYPE_AUTOSAVE, JobType
#include "control/jobs/XournalScheduler.h"  // for test hook
#include "control/xojfile/SaveHandler.h"  // for SaveHandler
#include "model/Document.h"               // for Document
#include "undo/UndoRedoHandler.h"         // for UndoRedoHandler
#include "util/PathUtil.h"                // for clearExtensions, getAutosav...
#include "util/XojMsgBox.h"               // for XojMsgBox
#include "util/i18n.h"                    // for FS, _F

#include "filesystem.h"  // for path

AutosaveJob::AutosaveJob(Control* control): control(control), lifetime(control->getAutosaveLifetime()) {}

AutosaveJob::~AutosaveJob() = default;

void AutosaveJob::afterRun() {
    // Runs on the UI thread and may be queued across a Control teardown: bail out if Control is gone.
    const auto life = this->lifetime.lock();
    if (!life || !life->alive) {
        return;
    }

    // Release the ON_CHANGE in-flight slot before reporting anything, so a failed write does not
    // block the next autosave.
    control->onAutosaveJobFinished();

    static std::atomic<bool> errorReported{false};
    if (this->error.empty() || errorReported.exchange(true)) {
        return;
    }
    const std::string msg = FS(_F("Error while autosaving: {1}") % this->error);
    g_warning("XOPP-AUTOSAVE: error (reported once): %s", this->error.c_str());
    XojMsgBox::showErrorToUser(control->getGtkWindow(), msg);
}

namespace {
auto sidecarPathFor(const fs::path& docPath) -> fs::path {
    if (docPath.empty()) {
        return Util::getAutosaveFilepath();
    }
    fs::path sidecar = docPath;
    sidecar.replace_filename(fs::path(".") += sidecar.filename());
    Util::clearExtensions(sidecar);
    sidecar += ".autosave.xopp";
    return sidecar;
}

void addAutosaveJob(Control* control) {
    auto* job = new AutosaveJob(control);
    control->getScheduler()->addJob(job, JOB_PRIORITY_NONE);
    job->unref();
}
}  // namespace

void xoppAutosaveSelftestSchedule(Control* control) {
    if (const char* mode = g_getenv("XOPP_AUTOSAVE_SELFTEST"); !mode || std::strcmp(mode, "run") != 0) {
        return;
    }
    g_timeout_add(1500,
                  [](gpointer data) -> gboolean {
                      auto* ctrl = static_cast<Control*>(data);
                      addAutosaveJob(ctrl);
                      g_message("XOPP-AUTOSAVE-SELFTEST: queued one AutosaveJob");
                      return G_SOURCE_REMOVE;
                  },
                  control);
}

void AutosaveJob::run() {
    Document* doc = control->getDocument();
    if (!doc) {
        this->error = "No document";
        callAfterRun();
        return;
    }

    doc->lock_shared();
    const fs::path docPath = doc->getFilepath();
    doc->unlock_shared();

    // An EditSelection removes its elements from the layer until it is cleared: a snapshot taken
    // now would silently drop them. Control reschedules the write when the selection goes away.
    if (!control->isAutosaveSnapshotSafe()) {
        g_message("XOPP-AUTOSAVE: skip (selection active) for \"%s\"", docPath.string().c_str());
        callAfterRun();
        return;
    }

    const bool inPlace = !docPath.empty();
    const fs::path sidecar = sidecarPathFor(docPath);

    // Shared writer: prepare/save temp, then replace the target. The document lock is held only
    // for the model snapshot, never while the gzip file is written.
    const auto writeTo = [&](const fs::path& target, bool backupOriginal) -> bool {
        std::lock_guard saveLock(control->getSaveMutex());
        SaveHandler handler;
        fs::path temp = target;
        temp += u8"~";

        doc->lock_shared();
        handler.prepareSave(doc, target);
        doc->unlock_shared();

        g_message("XOPP-AUTOSAVE: writing %s \"%s\"", backupOriginal ? "in-place" : "sidecar", target.string().c_str());
        handler.saveTo(temp);

        doc->lock();
        handler.updateDocumentInfo(doc);
        doc->unlock();

        this->error = handler.getErrorMessage();
        if (!this->error.empty()) {
            std::error_code ignore;
            fs::remove(temp, ignore);
            return false;
        }

        try {
            if (backupOriginal && fs::exists(target)) {
                fs::path backup = target;
                backup += ".bak";
                // Single atomic replace + backup; the old code copied the whole file first.
                if (!Util::safeReplaceFileWithBackup(temp, target, backup)) {
                    this->error = FS(_F("Could not replace autosave file \"{1}\"") % target.string());
                    std::error_code ignore;
                    fs::remove(temp, ignore);
                    return false;
                }
                g_message("XOPP-AUTOSAVE: atomic replace \"%s\" (previous kept as \"%s\")", target.string().c_str(),
                          backup.string().c_str());
            } else if (!Util::safeRenameFile(temp, target)) {
                this->error = FS(_F("Could not replace autosave file \"{1}\"") % target.string());
                std::error_code ignore;
                fs::remove(temp, ignore);
                return false;
            }
        } catch (const fs::filesystem_error& e) {
            this->error = FS(_F("Could not replace autosave file \"{1}\": {2}") % target.string() % e.what());
            std::error_code ignore;
            fs::remove(temp, ignore);
            return false;
        }
        this->error.clear();
        return true;
    };

    control->getUndoRedoHandler()->documentAutosaved();
    const gint64 autosaveStart = g_get_monotonic_time();
    control->notifyCheckpointStarting();

    std::string inPlaceError;
    if (inPlace) {
        if (writeTo(docPath, true)) {
            auto* undo = control->getUndoRedoHandler();
            undo->documentSaved();
            // The base file is now the new truth: the page journal for it can be truncated.
            control->notifyCheckpointCompleted();
            g_message("XOPP-AUTOSAVE: in-place success \"%s\" in %.1fms (modified flag cleared; undo canUndo=%d "
                      "canRedo=%d isChangedAutosave=%d)",
                      docPath.string().c_str(), (g_get_monotonic_time() - autosaveStart) / 1000.0,
                      undo->canUndo() ? 1 : 0, undo->canRedo() ? 1 : 0, undo->isChangedAutosave() ? 1 : 0);
            callAfterRun();
            return;
        }
        inPlaceError = this->error;
        g_warning("XOPP-AUTOSAVE: in-place failed for \"%s\": %s; falling back to sidecar", docPath.string().c_str(),
                  inPlaceError.c_str());
    }

    const bool sidecarOk = writeTo(sidecar, false);
    if (sidecarOk) {
        // Never hand the real document path to Control::setLastAutosaveFile(): the setter is
        // removed unconditionally by deleteLastAutosaveFile() on save/close.
        if (doc->getFilepath().empty() || sidecar != doc->getFilepath()) {
            control->setLastAutosaveFile(sidecar);
        }
        if (inPlace) {
            g_message("XOPP-AUTOSAVE: sidecar fallback success \"%s\"", sidecar.string().c_str());
        }
    }
    // Report an in-place failure once even when the sidecar fallback itself succeeded.
    if (!inPlaceError.empty()) {
        this->error = inPlaceError;
    }
    g_message("XOPP-AUTOSAVE: write finished in %.1fms", (g_get_monotonic_time() - autosaveStart) / 1000.0);
    // Always notify Control that the write finished, success included: the ON_CHANGE scheduler
    // uses this to release its in-flight slot and to catch changes made during the write.
    callAfterRun();
}
auto AutosaveJob::getType() -> JobType { return JOB_TYPE_AUTOSAVE; }
