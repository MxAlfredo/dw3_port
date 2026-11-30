// The headless proof of the first-open flow; see smoke_export.h.
#include "smoke_export.h"

#include <SDL.h>

#include <cstdio>
#include <cstdlib>
#include <set>

#include "first_open.h"

bool runExportTest(const StudioOptions &opt, StageBrowser &browser, const std::function<void()> &rescan, std::string &err) {
    FirstOpen f;
    if (!browser.originals.empty()) {
        err = "the data folder is not empty: run --studio-test-export on a scratch user folder";
        return false;
    }
    firstOpenCheck(f, opt);
    if (!f.needed || !f.openNow) {
        err = "the empty data folder was not detected as missing";
        return false;
    }
    std::printf("studio: export: first-open state detected (the data is missing)\n");
    const char *disc = std::getenv("DW3_TEST_DISC");
    if (disc != nullptr && disc[0] != '\0') f.disc = disc;
    std::printf("studio: export: disc %s\n", f.disc.c_str());
    if (!firstOpenStart(f, opt)) {
        err = "the export did not start: " + (f.discError.empty() ? f.startError : f.discError);
        return false;
    }
    std::set<std::string> steps;
    std::string last;
    while (f.running) {
        firstOpenPoll(f);
        if (!f.stepName.empty() && f.stepName != last) {
            last = f.stepName;
            steps.insert(last);
            std::printf("studio: export: step %d/%d %s\n", f.step, f.total, last.c_str());
            std::fflush(stdout);
        }
        SDL_Delay(20);
    }
    if (!f.ok) {
        err = "the export child ended with code " + std::to_string(f.exitCode);
        for (const std::string &l : f.tail) err += "\n  " + l;
        return false;
    }
    if (steps.size() < 2) {
        err = "fewer than 2 progress steps were parsed";
        return false;
    }
    std::printf("studio: export: child ended ok, %zu steps seen\n", steps.size());
    rescan();
    if (browser.originals.empty()) {
        err = "the originals list is empty after the export";
        return false;
    }
    if (firstOpenIsStale(opt)) {
        err = "the data still reads as missing or old after the export";
        return false;
    }
    std::printf("studio: export: %zu originals listed after the rescan\n", browser.originals.size());
    std::printf("studio: export script ok\n");
    return true;
}
