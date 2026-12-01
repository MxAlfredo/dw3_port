#ifndef PC_BATTLE_SPEED_H
#define PC_BATTLE_SPEED_H

/*
 * Battle speed (feature battle-speed): the port runs the game's battle clock faster while
 * attacks and techniques play. This is the pure part: the setting and the scaled step.
 * The game side (the gate, and the clock it scales) is in gfx_engine.c's hostDrawFrame.
 */

enum { BATTLE_SPEED_NORMAL = 0, BATTLE_SPEED_X15, BATTLE_SPEED_X2, BATTLE_SPEED_X3, BATTLE_SPEED_MODES };

/* The factor of the fast-forward button (R2 by default, rebindable in Controls): while it is held inside the gate the
   clock runs this many times faster, whatever the mode is (Normal included) */
#define BATTLE_SPEED_HOLD_FACTOR 4

/* The clock step (8.8 fixed point, 0x100 = one vsync) for this frame: `baseStep` times the
   mode's factor (1, 1.5, 2, 3) when `gate` is nonzero, else `baseStep` unchanged. */
int battleSpeedStep(int mode, int gate, int baseStep);

/* battleSpeedStep with the fast-forward button: `held` nonzero inside the gate gives BATTLE_SPEED_HOLD_FACTOR times
   `baseStep`; otherwise it is battleSpeedStep */
int battleSpeedHeldStep(int mode, int gate, int held, int baseStep);

/* The mode a battle runs at: the technique preview's own (>= 0, from DW3_PREVIEW_SPEED) when it asked for one, else the player's setting */
int battleSpeedChoose(int setting, int preview);

/* The setting the Display row writes and the game side reads; a bad mode is Normal */
void battleSpeedSetMode(int mode);
int battleSpeedMode(void);

#endif
