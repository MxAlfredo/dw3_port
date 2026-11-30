// The headless proof of the test profile (--studio-test-profile): on the opened patch betamon-pack:s330 (a scratch copy of the mod and a scratch user folder: it
// writes tests/ files) and on training-field:lower and original:s330, which it opens itself. Prints one line per step and "studio: profile script ok".
#ifndef DW3_STUDIO_SMOKE_PROFILE_H
#define DW3_STUDIO_SMOKE_PROFILE_H

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "stage_view.h"

// `command` builds the Test button's command line for a view (false with a reason when it cannot). False with a reason in err when a step fails.
bool runProfileTest(std::unique_ptr<StageView> &pv,
                    const std::function<bool(const StageView &, std::vector<std::string> &, std::string &)> &command, std::string &err);

#endif
