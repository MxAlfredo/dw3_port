#ifndef PC_FIRST_RUN_UI_H
#define PC_FIRST_RUN_UI_H

/* The first-run screen on the window (model: first_run.h). frUiOpen is called right after PsyX_Initialise and before the first exporter runs:
   it hooks the exporters' file ticks and step starts; from then on a start that has been busy for FR_SHOW_AFTER_MS draws the screen from the
   thread that exports (one PsyCross frame every FR_REDRAW_MS, which also polls the window's events). frUiClose removes the hooks; the game
   draws its own frames after it. DW3_FIRSTRUN_LANG=en|es picks the language (else the system's); DW3_FIRSTRUN_SHOT=<prefix> saves
   <prefix>_<n>.png of every 60th drawn frame (the first one included), for the headless proofs. */
void frUiOpen(void);
void frUiClose(void);
/* frames drawn so far (0 when the screen never appeared) */
int frUiFrames(void);

#endif
