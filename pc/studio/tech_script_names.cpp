// The names of what a technique's script points at: the battle sound table (FIGHTSTG_battleSounds, src/battle/battle_mode/battle_sound.c) by index, named with
// the sound test's own names for each sound id (src/debug/sound_test/sound_test.c); an index whose id the sound test does not list has no name.
#include "tech_script_names.h"

namespace {
const char *const kBattleSoundNames[] = {
    "", "SYSTEM07", "DIGIMENT", "JINGLE01", "JINGLE02", "JINGLE03",
    "JINGLE04", "RECOVERY", "SYSTEM04", "SYSTEM03", "SHT_STEP", "MID_STEP",
    "LRG_STEP", "WNG_STEP", "SHT_DOWN", "MID_DOWN", "LRG_DOWN", "MTL_DOWN",
    "SWITCH01", "SWITCH02", "COMAT102", "COMAT103", "COMAT104", "COMAT106",
    "COMAT108", "COMCD102", "COMCD103", "COMCD104", "COMCD105", "COMCD106",
    "COMCD108", "COMCD109", "COMCD110", "COMCD111", "COMCD112", "COMCD114",
    "COMCD115", "COMCD200", "COMCD201", "COMCD202", "COMCD203", "COMCD204",
    "COMCD205", "COMCD206", "COMCD207", "COMCD209", "COMCD210", "COMCD211",
    "COMCD212", "COMCD214", "COMCD215", "COMCD300", "COMCD304", "COMCD307",
    "COMCD308", "COMEX101", "COMEX102", "COMEX103", "COMEX104", "COMEX105",
    "COMEX108", "COMEX111", "COMEX112", "COMEX113", "COMEX114", "COMEX200",
    "JOGRESSE", "SYSTEM00", "SYSTEM01", "SYSTEM02", "SYSTEM10", "SYSTEM05",
    "SYSTEM06", "SYSTEM08", "PLAYER00", "PLAYER01", "PLAYER02", "PLAYER03",
    "PLAYER04", "PLAYER05", "PLAYER06", "PLAYER07", "PLAYER08", "PLAYER09",
    "PLAYER10", "TRESUREB", "CARD_000", "CARD_001", "CARD_002", "EX_AT_LP",
    "", "",
};
} // namespace

std::string techSoundFileName(int index) {
    if (index < 0 || index >= static_cast<int>(sizeof kBattleSoundNames / sizeof *kBattleSoundNames)) return "";
    return kBattleSoundNames[index];
}
