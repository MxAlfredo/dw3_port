// What a technique's script fields (scriptSound) point at, by name; see tech_script_names.cpp.
#ifndef DW3_STUDIO_TECH_SCRIPT_NAMES_H
#define DW3_STUDIO_TECH_SCRIPT_NAMES_H

#include <string>

// The sound test's name of entry `index` of the battle sound table ("COMEX103"), "" when the sound test does not list its sound.
std::string techSoundFileName(int index);

#endif
