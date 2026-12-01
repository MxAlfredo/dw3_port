// W37f: the script's timeline. The rows of a script drawn on lanes against a ruler in ticks and seconds (a tick is 1/60 s): body, sprite effects, effect models, camera, sound and
// hits. A row is selected with a click (its fields are in the Inspector), dragged along the lane to run at another tick, and a new row is added by double-clicking a lane or from the
// palette at the playhead. The widget only reports what the user asked for; the editor applies it to the document (tech_edit.h ScriptDoc::moveToTick / insertAtTick), so the checks and
// undo are the list's. The playhead is the technique player's clock: a click on the ruler seeks it.
#ifndef DW3_STUDIO_TECH_TIMELINE_H
#define DW3_STUDIO_TECH_TIMELINE_H

#include "tech_edit.h"
#include "tech_script.h"

enum TimelineLane { LANE_BODY, LANE_EFFECTS, LANE_MODELS, LANE_CAMERA, LANE_SOUND, LANE_HITS, LANE_COUNT };

// The lane a command shows on, -1 for the commands that are not drawn on one (waits, the closing command, the loads and stage commands).
int timelineLaneOf(const ScriptCmdDef *d);
// The command a double click on a lane adds.
const char *timelineLaneDefault(int lane);

struct TimelineIn {
    const ScriptDoc *doc = nullptr;
    const TechScript *decoded = nullptr; // the rows decoded: one command per row, the tick each runs on
    int selected = -1;                   // the selected row
    double playTick = -1;                // the player's clock, -1 when the player is not on this script
};

struct TimelineOut {
    int select = -1;                   // a click on this row
    int moveRow = -1, moveTick = 0;    // a drag released (or an arrow key): the row, and the tick it was dropped on
    int addLane = -1, addTick = 0;     // a double click on this lane at this tick
    int seek = -1;                     // a click on the ruler: the tick
    bool clear = false;                // a click on nothing
};

// Draws the timeline in `height` pixels (the lanes' labels beside a canvas that scrolls sideways; Ctrl + wheel zooms). Call it every frame inside the editor.
TimelineOut drawScriptTimeline(const TimelineIn &in, float height);

#endif
