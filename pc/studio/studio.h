/* DW3 Mod Studio (ADR-017): the desktop modding editor. It is a window of its own inside the same executable
 * (`boot --studio`) and reads the same data layer as the game, so whatever the Studio accepts is what the game loads.
 *
 * The UI is C++ (Dear ImGui) and lives only in pc/studio/; the rest of the port calls it through this C header. */
#ifndef DW3_STUDIO_H
#define DW3_STUDIO_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct StudioOptions {
    const char *modsDir; /* the user's mods folder; its mods are already scanned (modsInit) */
    int smoke;           /* 1: exit once the run's work is on screen (headless test, ends on state) */
    const char *openStage; /* "<mod>:<stage>": open that new stage at start; NULL for none */
    const char *shotPath;  /* save the window as a PNG here when the smoke run ends; NULL for none */
    const char *testMoveId; /* "--studio-test-move <id> <dx> <dy>": headless proof of the edit path on the opened stage; NULL for none */
    int testMoveDx, testMoveDy;
    int testEdit;        /* "--studio-test-edit": headless proof of the editing tools on the opened stage */
    int testEdit2;       /* "--studio-test-edit2": headless proof of deleting, battles, targets and duplicating (run it on a scratch copy of the mod) */
    int testPlaces;      /* "--studio-test-places": headless proof of the place flow (dig hole, Submarimon port, fishing spot) */
    int testArt;         /* "--studio-test-art": headless proof of art by reference (ADR-021): the parts and the sheets of the opened mod stage read, compose, draw and round-trip */
    int testItemGroups;  /* "--studio-test-item-groups": headless proof of the items grouped by the game's kind and type (W14a); run it on a scratch user folder with a copy of the mods */
    int testFloorParts;  /* "--studio-test-floor-parts": headless proof of floor by reference (W32): the opened mod stage's composed floor blocks an original's fence, the ends reach each other, a save writes only the mod's own floor; run it on a scratch copy of the mod with the exported data and DW3_USER_DIR a scratch folder */
    int testPieceCapture; /* "--studio-test-piece-capture": headless proof of select pixels -> new piece (lasso, wand, brush, capture of floor/slots/objects/actors, save, place, undo, new cut-out); run it on a scratch copy of training-field with DW3_USER_DIR a scratch folder */
    int testPlayPieces;  /* "--studio-test-play-pieces": headless proof that the GAME starts on a stage with a placed starter piece and a placed piece of your own with a cut-out (W15g); run it on a scratch copy of training-field:lower with the exported data, DW3_USER_DIR a scratch folder and DW3_SETTINGS with the [disc] path */
    int testPieceStretch; /* "--studio-test-piece-stretch": headless proof of the resizable movement pieces (W15d): a ladder and a flight of stairs with a stretch, placed, stretched to 3 segments and back, one undo each, save and reopen, a prop that refuses; run it on a scratch copy of training-field with DW3_USER_DIR a scratch folder */
    int testPieces;      /* "--studio-test-pieces": headless proof of the piece library (place the s405 drop piece, undo, redo, save, reopen, objects of stage 330, Save as piece); run it on a scratch copy of training-field with DW3_USER_DIR a scratch folder */
    int testPatchTools;  /* "--studio-test-patch-tools": headless proof of the patch tools (W20, S8): Create patch of s330 in a scratch mod, one of everything a patch adds, a battle zone changed and one added, saved, reloaded, --validate-mod (see smoke_patch_tools.h); needs the exported data and a fresh DW3_USER_DIR */
    int testModes;       /* "--studio-test-modes": headless proof of the editing modes and the original / patch states (each mode's tools, a shortcut switching mode, the selection kept, Create patch, the Inspector's groups); run it on a scratch copy of training-field:lower and betamon-pack with the exported data */
    int testConnections; /* "--studio-test-connections": headless proof of the connections between stages (the arrival picked as one undoable edit, the way back added to a mod stage, the Ways in index of the originals and the mods); run it on a scratch DW3_USER_DIR with training-field:lower open and the exported data */
    int testMenus;        /* "--studio-test-menus": headless proof of the menu and Problems fixes (W31b) (loader lines in words, objects named by their piece, rows naming items, the Help menu, the menu actions, Duplicate / Delete, the Inspector's Turn the mod on / off); run it on a scratch copy of training-field:lower */
    int testSceneTree;   /* "--studio-test-scene-tree": headless proof of the Scene tree (the rows by kind with their counts, selecting, centring, Delete, a placed piece, the layer eye, the search and the status bar's floor name); run it on a scratch copy of training-field:lower with the exported data */
    int testAssetLibrary; /* "--studio-test-asset-library": headless proof of the asset library recognised from the originals (W10b): browse-all of the exported stages, footprints, a placement from another stage with its collision, Remove byte for byte */
    int testAssets;      /* "--studio-test-assets": headless proof of the Assets browser (categories per mode, search, a drop of a piece, an object and a character as one undoable edit, an original that refuses, a patch that only takes characters, a click choosing the tool); run it on a scratch copy of training-field:lower with the exported data */
    int testUndo;        /* "--studio-test-undo-anything": headless proof that a modder can undo what they put on a stage (select and remove a piece, the texture eraser, the session copy and its restore, Test asking before saving); run it on a scratch copy of training-field with the exported data */
    int testTexture;     /* "--studio-test-texture-brush": headless proof of the texture brush (paint a stroke of an original stage's texture and its floor, undo, redo, save, reopen, validate); run it on a scratch copy of training-field with the exported data (DW3_USER_DIR a scratch folder) */
    const char *shotTexture; /* "--studio-shot-texture <stage>[:x,y][:map]": the screenshot is taken with the Texture brush chosen on that texture, the palette open (":map": closed, with a block painted); NULL for none */
    const char *shotPieces; /* "--studio-shot-pieces <piece id>": the screenshot is taken with the Pieces tool chosen, that piece placed in the middle of the stage and the palette open; NULL for none */
    int testHidden;      /* "--studio-test-hidden": headless proof of hidden spots (a scratch copy of training-field:lower or a patch) */
    const char *copyOriginal; /* "--studio-copy-original <sNNN> <mod>:<name>": headless proof of Copy as new stage: copies the original stage, opens the copy, moves an object and saves; NULL for none */
    const char *copyTarget;   /* the "<mod>:<name>" of that copy (the mod is made when it does not exist) */
    const char *fileDialogExpect; /* "--studio-test-file-dialog <path>": headless proof that the file picker runs on its own thread (the loop keeps running and the answer arrives); run it with a fake zenity in PATH that prints <path>; NULL for none */
    const char *testMaterials; /* "--studio-test-materials <mod>:<name>": headless proof of Materials (W16c): makes a blank stage like --studio-new-blank, imports a generated tile as a material, paints it with the texture brush, undoes, erases, saves, reopens and validates; NULL for none */
    const char *testPiecesAll; /* "--studio-test-pieces-all <mod>:<name>": headless proof of all 96 starter pieces on one blank stage: what the Studio says about the limits, --validate-mod and the game started on it (L118; see smoke_pieces_all.h) */
    const char *testDefaults; /* "--studio-test-defaults <mod>:<name>": headless proof of the Studio's defaults (W18): one of everything the New and + actions make on a blank stage, saved, reloaded, --validate-mod and the game started on it (see smoke_defaults.h) */
    const char *newBlank;     /* "--studio-new-blank <mod>:<name>": headless proof of New stage > Blank: makes the blank stage (the mod too when it does not exist), opens it, moves its start, saves, reloads and validates; NULL for none */
    int testPickers;     /* "--studio-test-pickers": headless proof of the character and encounter pickers on the opened stage (run it on a scratch copy of a mod) */
    const char *shotPicker; /* "--studio-shot-picker character|encounter": the screenshot is taken with that picker open on the first actor or battle; NULL for none */
    int testEmotes;      /* "--studio-test-emotes": headless proof that an original stage's balloon and icon rows show their preset names (open original:s210) */
    int testBehaviour;   /* "--studio-test-behaviour": headless proof of the behaviour editor (an actor's appears-when, talks, texts, flags) on the opened stage (run it on a scratch copy of a mod) */
    const char *shotBehaviour; /* "--studio-shot-behaviour <actorId>": the screenshot is taken with that actor selected (the Inspector shows its behaviour; the dialog stays closed); NULL for none */
    const char *shotDialog;    /* "--studio-shot-dialog <actorId> <talk>": the screenshot is taken with that actor's behaviour dialog open on that talk (1 and up; 0 is "Appears when"); NULL for none */
    int shotDialogTalk;
    const char *startWorkspace; /* "--studio-workspace field|battle|characters|data|media|test": starts in that workspace (the screenshots; the ini keeps the last one otherwise); NULL for the ini's */
    int testWorkspaces;         /* "--studio-test-workspaces": headless proof of the workspaces (each one's panel set, its own layout kept across switches, a 3D model opening Battle, the workspace kept in studio.ini) */
    const char *startMode;     /* "--studio-mode terrain|objects|events|story|test": starts in that Field tool group ("test": the Test workspace) (the screenshots; the ini keeps the last one otherwise); NULL for the ini's */
    const char *shotSelect;    /* "--studio-shot-select <id>": the screenshot is taken with the item of that id selected (any kind); NULL for none */
    const char *shotDnaPlay;   /* "--studio-shot-dna-play <n>": the DNA animation of the game's n-th own pair in its tab (with --studio-shot; W37f) */
    int shotFilter;            /* "--studio-shot-filter <all|own|original|changed>": the browser's filter for the screenshot (-1: as it is) */
    int shotTechSection, shotTechCaster; /* "--studio-shot-tech-section <n>[:<caster>]": with --studio-shot-record on a technique: that section of its document (0 Stats .. 4 Used by) and the n-th Digimon that plays it */
    const char *shotDna;       /* "--studio-shot-dna <mod>:<partner key>:<record>": the screenshot shows the partner document's DNA tab on that record with its framing in edit mode and the reference pictures made (the game runs in the background until they are there) */
    const char *shotMod;       /* "--studio-shot-mod <mod>": the screenshot is taken with that mod picked in the Mods panel (the Inspector shows its description); NULL for none */
    int shotHover;             /* "--studio-shot-hover <x> <y>": the screenshot is taken with the map tooltip of the point (x, y) of the map (in map pixels) shown, as if the cursor were there */
    int shotHoverX, shotHoverY;
    int shotPalette;     /* "--studio-shot-palette floor|areas": 1 or 2: the brush chosen and its palette open */
    int shotPlace;       /* "--studio-shot-place": the screenshot is taken with the Place tool chosen and its kind combo open */
    int windowW, windowH; /* "--studio-window <W>x<H>": the window's size in pixels (default 1440x900), e.g. to look at a narrow layout */
    int testPatch;       /* "--studio-test-patch": headless proof of the patch editor on the opened patch (--studio-open <mod>:sNNN; run it on a scratch copy of the mod) */
    int testProfile;     /* "--studio-test-profile": headless proof of the test profile (suggestion, level-sum presets, save and reload, the Test command line) on the opened stage and on two others it opens itself; run it on a scratch user folder with copies of training-field and betamon-pack */
    const char *shotModal; /* "--studio-shot-modal fights|prizes": the screenshot shows that dialog of the Inspector open (select a battle or kick tree with --studio-shot-select) */
    int shotFlags;       /* "--studio-shot-flags": like --studio-shot-profile, and the profile editor's "+ game flag" picker is open (1); "--studio-shot-progress": its story progress select is open (2) */
    int shotStory;       /* "--studio-shot-story": the screenshot is taken with the Story guide in front, the chapter of story step 15 open */
    int shotProfile;     /* "--studio-shot-profile": the screenshot is taken with the Inspector's Test profile section showing (nothing selected) */
    int testManage;      /* "--studio-test-manage": headless proof of the Mods panel's actions (new mod, enable/disable, rename, duplicate, delete to the trash) on a scratch user folder */
    int testBrowser;     /* "--studio-test-browser": headless proof of the content browser (every kind of content listed, search, filters, New...); run it on a scratch user folder with copies of the mods */
    int testTables;      /* "--studio-test-tables": headless proof of the table editor (open a table of training-field, set / add / multiply, compare with the shim's own merge, save, reload, ranges, revert); run it on a scratch user folder with a copy of the mods */
    int testDigimon;     /* "--studio-test-digimon": headless proof of the Digimon and enemy form (new Digimon from a base, ranges, technique/item/donor references, the game's loader on the saved file, a change of an original, where it appears, the names in the table editor); run it on a scratch user folder with a copy of the mods; give the disc as boot's first argument to run the loader's enemy and model checks */
    int testDna;         /* "--studio-test-dna": headless proof of the Pair / DNA panel's model (pairs both ways, the game's own read only, records added / refused / edited / removed with the loaders' words, the browser, blastForms, the play command); run it on a scratch user folder with a copy of the mods; give the disc as boot's first argument */
    int testPartners;    /* "--studio-test-partners": headless proof of the partner form (original partners read-only, the evolution tree, numbers refused with the loader's ranges, Save and the game's loaders, equipment, a team, the New partner pack and New enemy wizards with their live checklists); run it on a scratch user folder with a copy of the mods; give the disc as boot's first argument to run the enemy loader checks */
    int testPreviews;    /* "--studio-test-previews": headless proof of the 2D/3D previews (a Digimon's model, a partner's portrait/icon/field frame with the base's fallback, an encounter's enemies, one live view at a time freed when its form closes); run it on a scratch user folder with a copy of the mods; give the disc as boot's first argument */
    int testNewDigimon;  /* "--studio-test-new-digimon": headless proof of the New Digimon template (an enemy with a borrowed model and its fill, techniques checked per model, a place in an encounter, an own model, a partner pack with the base's art and evolution levels, the checklist's fix buttons); run it on a scratch user folder with a copy of the mods; give the disc as boot's first argument */
    const char *shotEffect; /* "--studio-shot-effect <id>[:<tick>]": the Effects panel on that sprite effect (paused at the tick, halfway by default); with --studio-shot */
    int testBattleStages; /* "--studio-test-battle-stages": headless proof of the battle stages (W37g) */
    int testTechniquePlay; /* "--studio-test-technique-play": headless proof of "Play technique" and of what a technique asks of a fighter (W37c, W37d); same scratch folder as --studio-test-scripts */
    int testEffects;     /* "--studio-test-effects": headless proof of the 2D effects a mod brings (W37f): made from authored pictures, used by a script, validated and played in the game */
    int testScriptEdit;  /* "--studio-test-script-edit": headless proof of authoring a technique script for a mod Digimon (W37e); same scratch folder as --studio-test-scripts */
    int testScripts;     /* "--studio-test-scripts": headless proof of the technique scripts (the 18 scripts of every original fighter of the disc decode, a mod Digimon reads its effects donor's); run it on a scratch user folder with a copy of the mods; give the disc as boot's first argument */
    int testModels;      /* "--studio-test-models": headless proof of the 3D model editor (the model.json form, Save keeping the members it does not edit, the baker's lines, New model, the 3D view's triangles, the importer check); run it on a scratch user folder with a copy of pc/test_fixtures/studio_models/model-fixture */
    const char *shotModel; /* "--studio-shot-model <mod>:<key>[:<slot>]": the screenshot is taken with the 3D model window open on that model (and that motion slot, paused halfway) */
    int testArtImport;   /* "--studio-test-art-import": headless proof of the W5 art import (every kind checked against its loader's rule, reduced, written and read back; the sprite and training editors saved and parsed by the game's own parsers); run it on a scratch user folder with copies of the mods */
    const char *shotArt; /* "--studio-shot-art <mod>:import:<kind>[:<png>[:<key>[:<sub>]]] | <mod>:sprite:<name> | <mod>:training:<partner>/<training>": the screenshot is taken with the Art window open on that */
    const char *shotWizard; /* "--studio-shot-wizard <mod>:partner|enemy:<key>[:<team>]": the screenshot is taken with that wizard open on its checklist */
    int testCards;       /* "--studio-test-cards": headless proof of the card form (new card from a base, load-back through the shim's loader, an effect out of range refused, a generated picture reduced to the 32x32 card face and loaded, the base picker with names); run it on a scratch user folder with a copy of the mods */
    int testTexts;       /* "--studio-test-texts": headless proof of W6 texts (the game's lines, the mod's overlay-v1 file written and read back with the game's reader and encoder, the box check per kind, the control-code chips); run it on a scratch user folder with a copy of the mods */
    int testAudio;       /* "--studio-test-audio": headless proof of W6 sounds and movies (a WAV and an AVI of the test's own checked by the loaders' code, written into a mod, refused with the loaders' words); same scratch folder */
    const char *shotMedia; /* "--studio-shot-media <mod>:texts:<lang>:<FILE>:<entry> | <mod>:audio:<BANK>[:<file>] | <mod>:movies[:<NAME>]": the screenshot is taken with the Texts and sounds window open on that */
    int testRecords;     /* "--studio-test-records": headless proof of the item and technique forms (new item from a base, edit and round-trip through the shim's loader, a description that overflows the box, the base picker with names, a technique the game gives no name); run it on a scratch user folder with a copy of the mods */
    const char *shotNew; /* "--studio-shot-new <mod>:<item|tech|card|wizard-partner>": the screenshot is taken with that mod's "Start from..." dialog open */
    int shotPartnerTab;        /* "--studio-shot-partner-tab <0..7>": with --studio-shot-record <mod>:partner:..., the partner window opens on that tab (0 Summary, 1 Forms and evolution, 2 Pair / DNA, 3 Digimon Lab, 4 Techniques, 5 Compatible equipment, 6 Pictures and model, 7 Texts) */
    int shotDirty; /* "--studio-shot-dirty": with --studio-shot-record, the record gets a change and its tab is closed, so the screenshot shows the "Unsaved changes" question */
    const char *shotRecord; /* "--studio-shot-record <mod or ->:<item|tech>:<key>": the screenshot is taken with that record open in its form */
    const char *shotTable; /* "--studio-shot-table <mod or ->:<table>[:<row key>]": the screenshot is taken with that table open in the table editor */
    const char *shotBrowser; /* "--studio-shot-browser <mod or ->:<type number>:<key>" (types in the order of ContentType, 0 = stages): the screenshot is taken with that entry picked in the Mods panel (its mod and kind open) and summarised in the Inspector */
    int testZip;         /* "--studio-test-zip": headless proof of exporting a mod as .zip and installing one (entries, byte-equal reinstall, replace, refused archives) on a scratch user folder with a copy of training-field */
    const char *deleteUi; /* "--studio-test-delete-ui <mod>[:<stage>]": deletes that mod or stage through the Mods panel's own path (the confirmed dialog) while the window draws, then draws a few more frames and exits; run it on a scratch user folder */
    const char *shotBar; /* "--studio-shot-bar <File|Edit|View|Content|Test|Help>": the screenshot (--studio-open) is taken with that menu of the menu bar open; NULL for none */
    const char *shotMenu; /* "--studio-shot-menu <mod>[:<stage>]": the screenshot (--studio-shot without --studio-open) is taken with that mod's or stage's context menu open; NULL for none */
    const char *shotRow; /* "--studio-shot-row <verb 0..7>:<source>:<key>" (W38c): the screenshot is taken after that row's verb ran (Delete, Rename, Duplicate and Show usages open their dialogs); the source is empty for an original */
    int shotPlus;        /* "--studio-shot-plus": the screenshot is taken with the "+" menu of the browser open */
    int shotVerb;        /* "--studio-shot-verb <0..7>": with --studio-shot-menu, the tooltip of that menu item (the reason a disabled one gives) is shown as if the pointer were on it; -1 none */
    const char *disc;    /* "boot <disc> --studio ...": the disc the command line named, NULL for none (Test then looks for the one the game remembers) */
    int testExport;      /* "--studio-test-export": headless proof of the first-open flow: empty data is detected, the export child runs (disc: DW3_TEST_DISC or the remembered one), progress is parsed, the Studio rescans */
    int shotFirstOpen;   /* "--studio-shot-first-open": the screenshot is taken with the first-open panel open */
    int shotMechanics;   /* "--studio-shot-mechanics": the screenshot is taken with the Mechanics guide in front, every section open */
    int testMainCharacter; /* "--studio-test-main-character": headless proof of the Main character section (the three parts, the balloon styles, the where-used scan, the player's sprites); run it on a scratch user folder with a copy of the mods */
    int testMechanics;   /* "--studio-test-mechanics": headless proof of the Mechanics guide (element pairs, family bonus, evolutions, gyms) and the Digimon form summary; run it on a scratch user folder with a copy of the mods */
    int testStory;       /* "--studio-test-story": headless proof of the story guide: the step table from the stage code, and the chapters and plain names of the game flags (needs the game's data exported) */
    int checkStrings;    /* "--studio-check-strings": headless check of the Spanish table (no window); exits 0 when it is sound */
    int testLaunch;      /* "--studio-test-launch": headless proof of the Test button: builds its command line, prints it, runs it (the game exits by frame count) and exits with the game's exit code */
    /* Hooks the host (pc/boot.c) sets after studioTakeArgs; NULL when it has none. */
    void (*rescanMods)(void);                                   /* reads the mods folder again (a mod was made) */
    int (*characterOk)(int character);                          /* 1 when the game has a field sprite for the character (Copy as new stage leaves out the actors it cannot show) */
    int (*characterSprite)(int character, char *name, size_t cap); /* the folder name under data/sprites of the character's field sprite (p011mino); 0 when unknown. Optional: without it the game's characters show no picture */
    int (*digimonBase)(const char *disc); /* World Editor W3: opens the disc for its files and gives the Digimon loader its battle table and fighters (1), or 0 without a disc; `disc` is the command line's disc or NULL (the one the game remembers) */
    int (*placeLookup)(int stage, int *area, int *place);       /* the entries of a stage's area-name banner in the game's STAREA and STNAME text, 0 when it has none */
    int (*dataCurrent)(const char *dataDir);                    /* 1 when the exported modding data in dataDir is complete and as new as the exporters (their manifest versions); NULL: only its presence is checked */
} StudioOptions;

/* "--studio-lang en|es" picks the interface language (otherwise studio.ini, then the environment's). Takes "--studio", "--studio-smoke" (implies --studio), "--studio-open <mod>:<stage>", "--studio-shot <file.png>" and
 * "--studio-test-move <id> <dx> <dy>", "--studio-test-edit", "--studio-test-edit2" and "--studio-copy-original <sNNN> <mod>:<name>" and "--studio-test-launch" out of argv and fills *opt (the strings point into argv). 1 when the Studio was asked for. */
int studioTakeArgs(int *argc, char **argv, StudioOptions *opt);

/* Opens the Studio window and runs it until it is closed. Returns the process exit code. */
int studioRun(const StudioOptions *opt);

/* The disc the command line named ("boot <disc> --studio"), NULL for none: what a button that starts the game gives dpToolDisc (the Model panel's "Play in the game") */
const char *studioDiscArg(void);

#ifdef __cplusplus
}
#endif

#endif
