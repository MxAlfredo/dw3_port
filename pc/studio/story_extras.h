// The story's extras: the optional fights that the community walkthrough lists apart from the story (stratswiki.com/digimon-world-3/extras/): optional bosses
// of both servers, the dungeon masters, the post-game leaders and Kurt of the European extra chapter, and the Legendary Gym. The table is hand-kept in
// story_extras.cpp, every entry anchored in the stage code (the stage, the event battle that starts the fight, the flags that gate it or mark it beaten),
// never in the guide. The titles are our own words; enemy names, places and items are looked up at run time in the user's own exported data.
#ifndef DW3_STUDIO_STORY_EXTRAS_H
#define DW3_STUDIO_STORY_EXTRAS_H

#include <string>
#include <vector>

enum class ExtraGroup { AsukaBosses, AmaterasuBosses, DungeonMasters, Leaders, Kurt, Gym };
// What the code asks for before the fight: nothing, the five epic weapons (EU special condition 0x96), or the four leaders beaten (EU special condition 0x54).
enum class ExtraGate { None, Epics, Leaders };

struct StoryExtra {
    ExtraGroup group;
    const char *title;      // TR_NOOP: our own words. A boss named by its enemy ("single") shows the export's name instead; this is the fallback
    bool single;            // the fight is one enemy whose name (from the export) is the entry's name
    int stage;              // the stage whose code starts the fight: wstag<stage>.c (always in the story table)
    int otherStage;         // the same fight in the other version of the stage (the Asuka or the Amaterasu twin, the extra chapter's copy); -1 when none
    int battle;             // k of EVENT_BATTLE(k) in that stage: the encounter in slot k of its fourth battle area; -1 when no battle is proven
    const char *startFlag;  // "GG:I": set when the fight is started ("" when the code keeps none)
    const char *beatenFlag; // "GG:I": set when the fight is over or the event has played ("" when none)
    const char *reward;     // "kind:id": the item the stage code gives afterwards ("" when none is proven)
    bool euOnly;            // only in the European version's extra chapter
    ExtraGate gate;
    bool proven;            // the stage, the battle and the flag are all read from the code; false: the reason is in `unconfirmed`
    const char *unconfirmed; // TR_NOOP: what is not proven ("" when everything is)
    const char *evidence;   // the code that proves it (a comment, never shown)
};

// Every extra, grouped (in the order of the walkthrough's pages).
const std::vector<StoryExtra> &storyExtras();
// "Asuka server bosses" ... in the Studio's language.
std::string storyExtraGroupTitle(ExtraGroup group);
// The group's tooltip: what the group is, in the Studio's language.
std::string storyExtraGroupNote(ExtraGroup group);
// The items the European special condition 0x96 asks for (the five epic weapons), as "kind:id" tokens.
const std::vector<std::string> &storyExtraEpicItems();

#endif
