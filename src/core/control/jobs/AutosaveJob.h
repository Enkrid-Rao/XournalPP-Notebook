/*
 * Xournal++
 *
 * Autosave job
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <memory>  // for weak_ptr
#include <string>  // for string

#include "Job.h"  // for Job, JobType

class Control;
struct AutosaveLifetime;

class AutosaveJob: public Job {
public:
    AutosaveJob(Control* control);

protected:
    ~AutosaveJob() override;

public:
    void run() override;
    void afterRun() override;

    JobType getType() override;

private:
    Control* control = nullptr;
    /// Keeps afterRun() from touching Control if the main window was destroyed meanwhile.
    std::weak_ptr<AutosaveLifetime> lifetime;
    std::string error;
};
