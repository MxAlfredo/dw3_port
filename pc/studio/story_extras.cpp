// The story's extras; see story_extras.h.
//
// How the table was made: for each boss the walkthrough lists, the stage was found in the decompilation (the stage's own header comment names its server
// twin: "On the Amaterasu server; its Asuka server twin is WSTAGnnn"), then the code that starts the fight: the end function of the event that applies
// EVENT_BATTLE(k) and sets a flag, and the item the next event gives. The slot k of the stage's fourth battle area (which the export holds) is the encounter;
// the Studio reads its enemies at run time. The flags are written GG:I in hex, like the stage table (story_steps.inc).
//   Pharaohmon      s375 endEvent1260: flag 40:53 + EVENT_BATTLE(0); endEvent1261: item 3:141 (Old Wand), flag 40:54. updateStage starts event 0x4ED while 40:53 set, 40:54 not.
//   Zanbamon        s537 (from story point 0x1A) endEvent1455: 40:CB + EVENT_BATTLE(0); endEvent1456: item 3:102, flag 40:CC. s535 (before 0x1A): 40:55/40:56, same item.
//   BK bosses       the Amaterasu twins: s406 1285/1286 (40:7A/7B), s376 1283/1284 (40:78/79, EVENT_BATTLE(1)), s538 1287/1288 (40:7C/7D), s606 1289/1290 (40:7E/7F),
//                   s616 1291/1292 (40:80/81), s326 1281/1282 (40:76/77); each ends by giving an item (see the table).
//   Dungeon masters s736 1293/1294 (40:82/83), s741 1295/1296 (40:84/85), s746 1297/1298 (40:86/87): the Amaterasu twins of s735/s740/s745.
//   Leaders         the extra chapter's copies (header: "in its extra chapter (FIELD_PROGRESS_EXTRA)"): a talk whose conditions are SPECIAL(0x96) and the beaten flag, whose
//                   actions set the flag and EVENT_BATTLE(k): s956 actor 5 (10:D), s949 actor 3 (10:E, battle 0) and actor 4 (10:F, battle 1), s954 actor 3 (10:10).
//                   SPECIAL(0x96) is entry {0x96, 0x01, 0x00} of the EU table (events.c): checkItemSet(1, 0), items 0x69, 0x77, 0x83, 0x90, 0x9C.
//   Kurt            s927 endEvent1608: flag 10:C + EVENT_BATTLE(0). The front desk (s926) and the arena's guide (s939) ask SPECIAL(0x54) = checkFlagCount(1, 0): the four
//                   leader flags 10:D..10:10 (events.c). 10:C is the flag the arena's event object (0x648 / 0x64A) is chosen by.
//   Legendary Gym   s720 (Asuka) and s721 (Amaterasu), "Legendary Gym, North Sector" in the headers. The trainer's talk applies EVENT_BATTLE(0) and flag E:16 (s720); s721's
//                   two trainers set E:34 (EVENT_BATTLE(0)) and E:35 (EVENT_BATTLE(1)). How the gym is opened is not read from the code: the entry says so.
#include "story_extras.h"

#include "i18n.h"

namespace {

const std::vector<StoryExtra> kExtras = {
    {ExtraGroup::AsukaBosses, TR_NOOP("Pharaohmon"), true, 375, -1, 0, "40:53", "40:54", "3:141", false, ExtraGate::None, true, "",
     "s375 endEvent1260 (40:53, EVENT_BATTLE(0)), endEvent1261 (item 3:141, 40:54)"},
    {ExtraGroup::AsukaBosses, TR_NOOP("Zanbamon"), true, 537, 535, 0, "40:CB", "40:CC", "3:102", false, ExtraGate::None, true, "",
     "s537 endEvent1455 (40:CB, EVENT_BATTLE(0)), endEvent1456 (item 3:102, 40:CC); s535 is the same fight before story point 0x1A (40:55, 40:56)"},

    {ExtraGroup::AmaterasuBosses, TR_NOOP("BK Imperialdramon"), true, 406, -1, 0, "40:7A", "40:7B", "5:245", false, ExtraGate::None, true, "",
     "s406 endEvent1285 (40:7A, EVENT_BATTLE(0)), endEvent1286 (item 5:245, 40:7B); Asuka twin s405"},
    {ExtraGroup::AmaterasuBosses, TR_NOOP("BK MegaGargomon"), true, 376, -1, 1, "40:78", "40:79", "5:242", false, ExtraGate::None, true, "",
     "s376 endEvent1283 (40:78, EVENT_BATTLE(1)), endEvent1284 (item 5:242, 40:79); Asuka twin s375"},
    {ExtraGroup::AmaterasuBosses, TR_NOOP("BK Seraphimon"), true, 538, -1, 0, "40:7C", "40:7D", "5:256", false, ExtraGate::None, true, "",
     "s538 endEvent1287 (40:7C, EVENT_BATTLE(0)), endEvent1288 (item 5:256, 40:7D); Asuka twin s537"},
    {ExtraGroup::AmaterasuBosses, TR_NOOP("BK WarGrowlmon"), true, 606, -1, 0, "40:7E", "40:7F", "5:270", false, ExtraGate::None, true, "",
     "s606 endEvent1289 (40:7E, EVENT_BATTLE(0)), endEvent1290 (item 5:270, 40:7F); Asuka twin s605"},
    {ExtraGroup::AmaterasuBosses, TR_NOOP("BK KingNumemon"), true, 616, -1, 0, "40:80", "40:81", "7:322", false, ExtraGate::None, true, "",
     "s616 endEvent1291 (40:80, EVENT_BATTLE(0)), endEvent1292 (item 7:322, 40:81); Asuka twin s615"},
    {ExtraGroup::AmaterasuBosses, TR_NOOP("BK WarGreymon"), true, 326, -1, 0, "40:76", "40:77", "0:42", false, ExtraGate::None, true, "",
     "s326 endEvent1281 (40:76, EVENT_BATTLE(0)), endEvent1282 (item 0:42, 40:77); Asuka twin s325"},

    {ExtraGroup::DungeonMasters, TR_NOOP("Ice Master"), false, 736, -1, 0, "40:82", "40:83", "1:48", false, ExtraGate::None, true, "",
     "s736 endEvent1293 (40:82, EVENT_BATTLE(0)), endEvent1294 (item 1:48, 40:83); Asuka twin s735"},
    {ExtraGroup::DungeonMasters, TR_NOOP("Fire Master"), false, 741, -1, 0, "40:84", "40:85", "1:51", false, ExtraGate::None, true, "",
     "s741 endEvent1295 (40:84, EVENT_BATTLE(0)), endEvent1296 (item 1:51, 40:85); Asuka twin s740"},
    {ExtraGroup::DungeonMasters, TR_NOOP("Dark Master"), false, 746, -1, 0, "40:86", "40:87", "7:321", false, ExtraGate::None, true, "",
     "s746 endEvent1297 (40:86, EVENT_BATTLE(0)), endEvent1298 (item 7:321, 40:87); Asuka twin s745"},

    {ExtraGroup::Leaders, TR_NOOP("Qing Long leader"), false, 956, -1, 0, "", "10:D", "", true, ExtraGate::Epics, true, "",
     "s956 actor 5 talk 1: SPECIAL(0x96) and 10:D unset, sets 10:D + EVENT_BATTLE(0); the extra chapter's copy of s421"},
    {ExtraGroup::Leaders, TR_NOOP("Zhu Que leader"), false, 949, -1, 0, "", "10:E", "", true, ExtraGate::Epics, true, "",
     "s949 actor 3 talk 1: SPECIAL(0x96) and 10:E unset, EVENT_BATTLE(0) + 10:E; the extra chapter's copy of s376"},
    {ExtraGroup::Leaders, TR_NOOP("Bai Hu leader"), false, 949, -1, 1, "", "10:F", "", true, ExtraGate::Epics, true, "",
     "s949 actor 4 talk 1: SPECIAL(0x96) and 10:F unset, 10:F + EVENT_BATTLE(1)"},
    {ExtraGroup::Leaders, TR_NOOP("Xuan Wu leader"), false, 954, -1, 0, "", "10:10", "", true, ExtraGate::Epics, true, "",
     "s954 actor 3 talk 1: SPECIAL(0x96) and 10:10 unset, 10:10 + EVENT_BATTLE(0); the extra chapter's copy of s406"},

    {ExtraGroup::Kurt, TR_NOOP("Kurt"), false, 927, -1, 0, "", "10:C", "", true, ExtraGate::Leaders, true, "",
     "s927 endEvent1608 (10:C, EVENT_BATTLE(0)); s926 and s939 gate on SPECIAL(0x54) = flags 10:D..10:10 all set"},

    {ExtraGroup::Gym, TR_NOOP("Legendary Gym"), false, 720, 721, 0, "", "E:16", "", false, ExtraGate::None, true,
     TR_NOOP("how the gym is opened is not read from the code; the trainer's fight starts from the stage's own talk"),
     "s720 actor 6 talk 4 (EVENT_BATTLE(0), E:16); s721 actors 1 and 4 (E:34 battle 0, E:35 battle 1); the headers name the place"},
};

const std::vector<std::string> kEpics = {"0:105", "0:119", "0:131", "0:144", "0:156"}; // items 0x69, 0x77, 0x83, 0x90, 0x9C

} // namespace

const std::vector<StoryExtra> &storyExtras() { return kExtras; }

const std::vector<std::string> &storyExtraEpicItems() { return kEpics; }

std::string storyExtraGroupTitle(ExtraGroup group) {
    switch (group) {
    case ExtraGroup::AsukaBosses: return tr("Asuka server bosses");
    case ExtraGroup::AmaterasuBosses: return tr("Amaterasu server bosses");
    case ExtraGroup::DungeonMasters: return tr("Dungeon masters");
    case ExtraGroup::Leaders: return tr("Post-game leaders (EU only)");
    case ExtraGroup::Kurt: return tr("Kurt (EU only)");
    case ExtraGroup::Gym: return tr("Legendary Gym");
    }
    return std::string();
}

std::string storyExtraGroupNote(ExtraGroup group) {
    switch (group) {
    case ExtraGroup::AsukaBosses: return tr("Optional fights on the Asuka server: a stage with an event that starts a battle, an item afterwards.");
    case ExtraGroup::AmaterasuBosses: return tr("The same kind of fight on the Amaterasu server (the enemies are the \"BK\" versions).");
    case ExtraGroup::DungeonMasters: return tr("The master at the end of each Kulon dungeon on the Amaterasu server; the Asuka server's dungeons hold the story's bosses instead.");
    case ExtraGroup::Leaders: return tr("The four leaders of the European extra chapter: each talk needs the five epic weapons in the bag.");
    case ExtraGroup::Kurt: return tr("A fight in the Amaterasu arena of the European extra chapter, after the four leaders.");
    case ExtraGroup::Gym: return tr("The gym of the North Sector, on both servers.");
    }
    return std::string();
}
