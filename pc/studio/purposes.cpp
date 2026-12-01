// What a folder is for; see purposes.h. Evidence per entry (docs/formats.md 4.8 and 4.10, include/menus and the loaders it names):
//   stdglb  DGLB/STDGLBCS+TM = FILE_LAB_SPRITES, digimon_lab.h              sttrng  TRAINING/STTRNG = STGTRAIN_FILE_SPRITES, include/menus/gym.h:20
//   stmcrd  MCARD/STMCRD = FILE_GMCARD_*, memory_card.h                     stnmet  NAMEENT/STNMET = FILE_PLNMET_*, player_name.h (the player's name)
//   stdgnm  NAMEENT/STDGNMCS = the partner's name entry (formats.md:799)   cmfont  COUNTRY/CMFONT = FILE_MENU_SPRITES and FILE_FONT, file.h:182-183
//   stshop  SCREEN/STSHOPTM/00_00 is the item shop's window frame (formats.md 4.8)
//   BATL / BOSS / CBTL: the kind of music by the bank's folder name (usage.cpp musicName); TTLBGM: the title music (docs/modding/README.md:2021)
#include "purposes.h"

#include <cstring>

#include "i18n.h"

const char *menuScreenPurpose(const char *screen) {
    static const struct {
        const char *screen, *purpose;
    } known[] = {{"cmfont", TR_NOOP("Menu sprites and font (every menu)")},
                 {"stdglb", TR_NOOP("Digimon lab screen")},
                 {"sttrng", TR_NOOP("Gym training screen")},
                 {"stmcrd", TR_NOOP("Memory card screen")},
                 {"stnmet", TR_NOOP("Player name entry screen")},
                 {"stdgnm", TR_NOOP("Partner name entry screen")},
                 {"stshop", TR_NOOP("Item shop window frame")}};
    for (const auto &k : known)
        if (screen != nullptr && std::strcmp(screen, k.screen) == 0) return tr(k.purpose);
    return nullptr;
}

const char *audioBankPurpose(const char *bank) {
    if (bank == nullptr) return nullptr;
    if (std::strncmp(bank, "BATL", 4) == 0) return tr("Battle music");
    if (std::strncmp(bank, "BOSS", 4) == 0) return tr("Boss music");
    if (std::strncmp(bank, "CBTL", 4) == 0) return tr("Card battle music");
    if (std::strcmp(bank, "TTLBGM") == 0) return tr("Title music");
    return nullptr;
}
