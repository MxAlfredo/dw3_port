// The story's parts; see story_parts.h.
//
// How the table was made: each row of story_steps.inc (a place where the stage code sets GAME.progress) was matched to the part of the walkthrough
// whose events it ends. The anchors, by step value (the stage is the decompilation's stage number; "proven" = the code itself names the thing, "likely" =
// the order of the events and the part's own text agree but no code names it):
//   1  0..4    proven   step 0/1 are the opening in Kusanagi City (s780, s785), step 2/3 the arrival in Asuka (s225, s212), step 4 the first battle (s200 event 52,
//                       EVENT_BATTLE(1) of event 50) whose fight is the tutorial one against the Tamer.
//   2  5       proven   step 5 (s420, endEvent71): the battle of event 70 plus items 0:9 and 0:40 = the Seiryu Badge and the Silver ID. The MasterTyrannomon fight
//                       has no step of its own (it only sets flags), so it shares the part's range.
//   3  6..7    likely   step 6 (s410 slot of East Station), step 7 (s440 arriving in the South Sector): the gondola trip.
//   4  8..10   likely   step 8 (s480 EVENT_BATTLE(0): the Zanbamon fight you cannot win), step 9 (s380 talk, Divermon's Lake), step 10 (s475 gives item 0:13,
//                       the Smelly Herb that drives Zanbamon away).
//   5  11      proven   step 11 (s520 endEvent261): battle plus item 0:10 = the Suzaku Badge.
//   6  12..14  likely   step 12/14 (s212 scenes in the Main Lobby), step 13 (s237 talk in the Underground Path): the Admin Center and the Agumon suits;
//                       step 14 ends with the chase after Lucky Mouse.
//   7  15      proven   step 15 (s460 endEvent370): item 0:16 = the Digi-Egg of Sincerity (places.cpp names it the same way).
//   8  16      likely   step 16 (s685 arriving in Byakko City's Underground Cave after the fall).
//   9  17      proven   step 17 (s655 endEvent431): battle plus item 0:11 = the Byakko Badge.
//  10  18..20  likely   steps 18, 19, 20 (s605, s615, s620): three battles in a row in the Dum Dum Factory, the last one the Attacker in the Secret Room.
//  11  21..22  likely   step 21 (s620 scene, the Staff Pass search), step 22 (s325 talk with Datamon: "you do have a Staff Pass").
//  12  23..24  likely   step 23 (s305 the secret door of the Master Room), step 24 (s210 scene after the Game Master).
//  13  25..27  likely   step 25 (s685 Underground Cave talk), 26 (s520 Suzaku Hall talk), 27 (s545 Bulbmon in the Bug Maze).
//  14  28..30  proven   step 28 gives item 0:22 (the Blue ID Pass), 29 item 0:23 (the Red ID Pass), 30 item 0:17 (the Digi-Egg of Knowledge).
//  15  31      proven   step 31 (s755 endEvent781): battle plus item 0:12 = the Genbu Badge.
//  16-19       no step  no code sets GAME.progress between step 31 and step 32: the Kulon dungeons (Ice, Fire, Dark) run on flags only, so the game keeps
//                       progress 31 for all four parts (they sit between steps 31 and 32).
//  20  32..33  likely   step 32 (s750 talk with the clerk of the Emergency Chamber), step 33 (s750 scene after the Juggernaut launches).
//  21  34..36  proven   step 34 (two rows: s305 scene and talk with Lisa), step 35 gives item 0:24 (White ID Pass), step 36 item 0:25 (Black ID Pass).
//  22  37..38  likely   step 37 (s206 scene on the Amaterasu Bridge), step 38 (s226 scene in Amaterasu's Login Room): the raid. Step 38 is the hard one: it
//                       could also open part 23.
//  23  39..40  likely   step 39 (s310 arriving at Asuka's A.o.A Headquarters), step 40 (s311 the scene where the villain tells his plan).
//  24  41..42  likely   step 41 (s810 slot of the Gunslinger's first floor); 42 is not set by any code, it only fills the gap.
//  25  43..44  proven   step 43 (s820 endEvent1080): battles against the three forms of the final boss; 44 is not set by any code.
//  EU extra    proven   step 45 (s780): FIELD_PROGRESS_EXTRA (include/field/field_map.h), whose stages are WSTAG920..WSTAG974.
#include "story_parts.h"

#include "i18n.h"

namespace {

const std::vector<StoryPart> kParts = {
    {1, TR_NOOP("Getting started in Asuka"), 0, 4, "steps 0-4: the opening (s780, s785), the arrival in Asuka (s225, s212), the Tamer's battle (s200 event 50)"},
    {2, TR_NOOP("MasterTyrannomon and the Seiryu Badge"), 5, 5, "step 5: s420 endEvent71, items 0:9 (Seiryu Badge) and 0:40 (Silver ID) after the battle of event 70"},
    {3, TR_NOOP("To the South Sector"), 6, 7, "steps 6-7: s410 East Station, s440 arrival in the South Sector"},
    {4, TR_NOOP("Sepikmon's Mask"), 8, 10, "steps 8-10: s480 the lost fight, s380 talk at Divermon's Lake, s475 item 0:13 (Smelly Herb)"},
    {5, TR_NOOP("The Suzaku Badge"), 11, 11, "step 11: s520 endEvent261, battle plus item 0:10 (Suzaku Badge)"},
    {6, TR_NOOP("Asuka Admin Center and the Agumon suits"), 12, 14, "steps 12-14: s212 and s237 scenes and talk, ending with the chase after Lucky Mouse"},
    {7, TR_NOOP("DigiEgg of Sincerity and Submarimon"), 15, 15, "step 15: s460 endEvent370, item 0:16 (DigiEgg of Sincerity)"},
    {8, TR_NOOP("The fake Byakko leader"), 16, 16, "step 16: s685 Underground Cave after the fall"},
    {9, TR_NOOP("Mirage Tower and the real Byakko leader"), 17, 17, "step 17: s655 endEvent431, battle plus item 0:11 (Byakko Badge)"},
    {10, TR_NOOP("Dum Dum Factory"), 18, 20, "steps 18-20: s605, s615, s620 three battles ending in the Secret Room"},
    {11, TR_NOOP("Asuka Sewers and the Staff Pass"), 21, 22, "steps 21-22: s620 scene, s325 talk with Datamon who opens the gates"},
    {12, TR_NOOP("The Game Master"), 23, 24, "steps 23-24: s305 the secret door of the Master Room, s210 scene afterwards"},
    {13, TR_NOOP("Accessing the Amaterasu Server"), 25, 27, "steps 25-27: s685 talk, s520 talk, s545 Bulbmon in the Bug Maze"},
    {14, TR_NOOP("The DigiEgg of Knowledge"), 28, 30, "steps 28-30: items 0:22 (Blue ID Pass), 0:23 (Red ID Pass), 0:17 (DigiEgg of Knowledge)"},
    {15, TR_NOOP("North Sector and the Genbu Badge"), 31, 31, "step 31: s755 endEvent781, battle plus item 0:12 (Genbu Badge)"},
    {16, TR_NOOP("Kulon Mine and Kulon Pit"), -1, -1, "no step: progress stays 31 until step 32 (flags only)"},
    {17, TR_NOOP("Ice Dungeon"), -1, -1, "no step: progress stays 31 until step 32 (flags only)"},
    {18, TR_NOOP("Fire Dungeon"), -1, -1, "no step: progress stays 31 until step 32 (flags only)"},
    {19, TR_NOOP("Dark Dungeon"), -1, -1, "no step: progress stays 31 until step 32 (flags only)"},
    {20, TR_NOOP("Magasta Undersea Base"), 32, 33, "steps 32-33: s750 clerk talk and the scene after the launch"},
    {21, TR_NOOP("The remaining ID Passes"), 34, 36, "steps 34-36: s305 Lisa, items 0:24 (White ID Pass) and 0:25 (Black ID Pass)"},
    {22, TR_NOOP("Amaterasu Admin Center"), 37, 38, "steps 37-38: s206 bridge scene, s226 Login Room scene"},
    {23, TR_NOOP("Preparing for the final battle"), 39, 40, "steps 39-40: s310 A.o.A Headquarters, s311 the scene of the plan"},
    {24, TR_NOOP("Spy Satellite Gunslinger"), 41, 42, "step 41: s810 first floor slot (42 is no step)"},
    {25, TR_NOOP("Defeating Galacticmon"), 43, 44, "step 43: s820 endEvent1080, the battles of the final boss (44 is no step)"},
    {kStoryExtraPart, TR_NOOP("EU extra chapter"), 45, 0x1FF, "step 45: FIELD_PROGRESS_EXTRA (field_map.h), stages WSTAG920..WSTAG974"},
};

} // namespace

const std::vector<StoryPart> &storyParts() { return kParts; }

const StoryPart *storyPartOfProgress(int progress) {
    if (progress < 0) return nullptr;
    for (const StoryPart &p : kParts)
        if (p.first >= 0 && progress >= p.first && progress <= p.last) return &p;
    return nullptr;
}

std::string storyPartLabel(const StoryPart &part) {
    if (part.number == kStoryExtraPart) return tr(part.title);
    return trf("Part %d", part.number) + " \xC2\xB7 " + tr(part.title);
}

std::string storyPartLabelOfProgress(int progress) {
    const StoryPart *p = storyPartOfProgress(progress);
    return p != nullptr ? storyPartLabel(*p) : std::string();
}

int storyPartHeldProgress(const StoryPart &part) {
    if (part.first >= 0) return -1;
    int held = -1;
    for (const StoryPart &p : kParts) {
        if (p.number >= part.number) break;
        if (p.first >= 0) held = p.last;
    }
    return held;
}
