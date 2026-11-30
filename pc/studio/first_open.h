// The first-open panel: the Studio reads the game's exported data (originals list, sprites, tables), so when it is missing or older than the exporters
// this panel asks for the disc and runs `boot <disc> --export-all` as a child process, with a progress bar. It is also reachable from
// File > Export the game's data... at any time.
//
// The export runs in the game's own executable (the same one the Studio is a window of); this module only starts it, reads its stdout
// ("export: <n>/<total> <name>" per step, see shim/exp_types.h) and shows the result. Nothing here blocks the window.
#ifndef DW3_STUDIO_FIRST_OPEN_H
#define DW3_STUDIO_FIRST_OPEN_H

#include <deque>
#include <string>

#include "process_launch.h"
#include "studio.h"

struct FirstOpen {
    bool needed = false;   // the data is missing or older than the exporters (set by firstOpenCheck)
    bool openNow = false;  // the panel must be opened this frame
    bool shown = false;    // the panel is open
    std::string disc;      // the text field: the disc image path
    std::string discError; // why the disc cannot be used (empty for none)
    ChildProcess child;
    bool running = false;  // the export child runs
    bool finished = false; // an export ended since the panel opened (ok says how)
    bool ok = false;
    bool rescanDue = false; // an export succeeded: the caller reads the data again
    int exitCode = 0;
    int step = 0, total = 0;
    std::string stepName;  // "Videos"
    std::string subStatus; // the exporter's own counts, "Videos 3/14"
    std::string startError;
    std::string partial;   // the line being read
    std::deque<std::string> tail; // the last lines the child wrote (its log tail), for a failure
};

// Is the exported modding data missing or older than the exporters? Uses the host's hook (the manifests' exporter versions) and, without one, only checks that
// the stage data exists. `dataDir` is the user's data folder.
bool firstOpenIsStale(const StudioOptions &opt);

// Reads the state at start: sets `needed`, fills `disc` with the disc the game remembers, and opens the panel when the data is stale.
void firstOpenCheck(FirstOpen &f, const StudioOptions &opt);
// File > Export the game's data...: opens the panel (it fills the disc field again).
void firstOpenRequest(FirstOpen &f, const StudioOptions &opt);

// Checks the disc, remembers it the way the game does (only the [disc] key of settings.ini) and starts `boot <disc> --export-all`. False with the reason
// in f.startError (also f.discError for a bad disc).
bool firstOpenStart(FirstOpen &f, const StudioOptions &opt);
// Reads what the child wrote (never blocks). True on the frame it ended; then f.ok, f.exitCode and, on success, f.rescanDue are set.
bool firstOpenPoll(FirstOpen &f);
// Stops a running export.
void firstOpenCancel(FirstOpen &f);

// Draws the panel (a modal) when it is open. True on the frame an export ended well: the caller reads the data again (rescan, catalogueReload...).
bool drawFirstOpen(FirstOpen &f, const StudioOptions &opt);

#endif
