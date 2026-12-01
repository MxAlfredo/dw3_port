// What a folder of the game's art or audio is for, only where the decomp or the format notes prove it (W27, S21, S18): the Studio shows these as the row's name and keeps the
// raw folder name beside it. A folder nobody proved a use for has no entry; the browser then shows its raw name and says the use is not proven.
#ifndef DW3_STUDIO_PURPOSES_H
#define DW3_STUDIO_PURPOSES_H

// The screen of data/menus/<screen> in the UI language ("Digimon lab screen"), or null when no source proves what the screen is.
const char *menuScreenPurpose(const char *screen);
// The kind of music of the sound bank folder data/audio/<BANK> ("Battle music"), or null when the use of the bank is not proven.
const char *audioBankPurpose(const char *bank);

#endif
