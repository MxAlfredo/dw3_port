// The headless proof of the patch editor; see smoke_patch.h.
#include "smoke_patch.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#include "behaviour.h"
#include "catalogue.h"
#include "i18n.h"
#include "edit_commands.h"
#include "mod_texts.h"
#include "pickers.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

std::string fileOf(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool parseText(const std::string &text, ExtJson &out) {
    return extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &out) == 0;
}

// The same JSON value, whatever the layout and the member order of objects.
bool sameJson(const ExtJson &a, const ExtJson &b) {
    if (a.t != b.t) return false;
    switch (a.t) {
    case 0: return a.num == b.num;
    case 1: return std::strcmp(a.str != nullptr ? a.str : "", b.str != nullptr ? b.str : "") == 0;
    case 2:
        if (a.n != b.n) return false;
        for (int i = 0; i < a.n; i++) {
            const ExtJson *o = extJsonGet(&b, a.keys[i]);
            if (o == nullptr || !sameJson(a.v[i], *o)) return false;
        }
        return true;
    case 4:
        if (a.n != b.n) return false;
        for (int i = 0; i < a.n; i++)
            if (!sameJson(a.v[i], b.v[i])) return false;
        return true;
    default: return a.num == b.num && std::strcmp(a.str != nullptr ? a.str : "", b.str != nullptr ? b.str : "") == 0;
    }
}

// Is every member of the file `a` in `b` and the other way round, but for "actors"."add" and "actors"."patch" (which the test changed) and a new "objects" section?
bool sameButAdd(const ExtJson &a, const ExtJson &b, std::string &why) {
    for (int i = 0; i < a.n; i++) {
        const ExtJson *o = extJsonGet(&b, a.keys[i]);
        if (o == nullptr) {
            why = std::string("the member \"") + a.keys[i] + "\" is gone";
            return false;
        }
        if (std::strcmp(a.keys[i], "actors") == 0) {
            for (int j = 0; j < a.v[i].n; j++) {
                if (std::strcmp(a.v[i].keys[j], "add") == 0 || std::strcmp(a.v[i].keys[j], "patch") == 0) continue;
                const ExtJson *p = extJsonGet(o, a.v[i].keys[j]);
                if (p == nullptr || !sameJson(a.v[i].v[j], *p)) {
                    why = std::string("\"actors\".\"") + a.v[i].keys[j] + "\" changed";
                    return false;
                }
            }
        } else if (!sameJson(a.v[i], *o)) {
            why = std::string("the member \"") + a.keys[i] + "\" changed";
            return false;
        }
    }
    for (int i = 0; i < b.n; i++) {
        if (extJsonGet(&a, b.keys[i]) == nullptr && std::strcmp(b.keys[i], "objects") != 0) {
            why = std::string("the new member \"") + b.keys[i] + "\"";
            return false;
        }
    }
    return true;
}

// The number an original item has in the stage's list: the end of its id ("actor-12").
int idNumber(const char *id) {
    const char *dash = id != nullptr ? std::strrchr(id, '-') : nullptr;
    return dash != nullptr ? std::atoi(dash + 1) : -1;
}

int actorNumber(const ExtJson &item, const char *key) {
    const ExtJson *j = extJsonGet(&item, key);
    return j != nullptr && j->t == 0 ? static_cast<int>(j->num) : -9999;
}

} // namespace

bool runPatchTest(std::unique_ptr<StageView> &pv, std::string &err) {
    StageView &v = *pv;
    if (!v.patch) return fail(err, "--studio-test-patch needs a patch: --studio-open <mod>:sNNN");
    const std::string file = v.dir + "/" + CORE_STAGE_FILE;
    const std::string before = fileOf(file);
    ExtJson original = {};
    if (!parseText(before, original)) return fail(err, "the patch file is not JSON");
    const ExtJson *oldAdd = extJsonGet(extJsonGet(&original, "actors"), "add");
    if (oldAdd == nullptr || oldAdd->t != 4 || oldAdd->n < 2) {
        extJsonFree(&original);
        return fail(err, "the patch needs at least two actors.add to test with");
    }
    const int added0 = oldAdd->n;

    // 1. The original's actors come first, the added ones follow in the file's order.
    const int firstAdded = v.patchOriginal[static_cast<int>(ItemKind::Actor)];
    if (v.stage.actors.n != firstAdded + added0) return fail(err, "the view has " + std::to_string(v.stage.actors.n) + " actors, not " + std::to_string(firstAdded) + " + " + std::to_string(added0));
    for (int i = 0; i < added0; i++) {
        const ExtJson *k = extJsonGet(&oldAdd->v[i], "key");
        const CoreItem &it = v.stage.actors.v[firstAdded + i];
        if (k == nullptr || it.id == nullptr || std::strcmp(k->str, it.id) != 0) return fail(err, "added actor " + std::to_string(i) + " does not carry the key of the file");
    }
    if (firstAdded > 0 && (itemLocked(v, ItemRef{ItemKind::Actor, firstAdded}) || itemLocked(v, ItemRef{ItemKind::Actor, 0}) || !itemIsOriginal(v, ItemRef{ItemKind::Actor, 0}) || itemIsOriginal(v, ItemRef{ItemKind::Actor, firstAdded})))
        return fail(err, "an original actor is locked or an added one is not editable");
    if (v.patchOriginal[static_cast<int>(ItemKind::Event)] > 0 && !itemLocked(v, ItemRef{ItemKind::Event, 0})) return fail(err, "an original event is not locked");
    std::printf("studio: patch: %d original actors, then %d added (%s, %s%s); %d original slots, %d events\n", firstAdded, added0, v.stage.actors.v[firstAdded].id,
                v.stage.actors.v[firstAdded + 1].id, added0 > 2 ? ", ..." : "", v.patchOriginal[static_cast<int>(ItemKind::Slot)], v.patchOriginal[static_cast<int>(ItemKind::Event)]);
    { // a bare "sprite" name is a sprite of the patch's own mod (the game's rule): river-digimon has a picture
        const CoreItem *river = nullptr;
        for (int i = firstAdded; i < v.stage.actors.n; i++)
            if (v.stage.actors.v[i].id != nullptr && std::strcmp(v.stage.actors.v[i].id, "river-digimon") == 0) river = &v.stage.actors.v[i];
        const ExtJson *sp = river != nullptr ? extJsonGet(&river->rest, "sprite") : nullptr;
        if (sp == nullptr || sp->t != 1 || sp->str == nullptr || std::strchr(sp->str, ':') != nullptr) return fail(err, "the test data changed: river-digimon no longer names a bare sprite");
        const CharacterEntry *look = findCharacter(catalogue(), -1, sp->str, v.mod);
        if (look == nullptr || look->thumbPng.empty()) return fail(err, std::string("the bare sprite \"") + sp->str + "\" of river-digimon has no picture");
        std::printf("studio: patch: bare sprite %s found as %s\n", sp->str, look->sprite.c_str());
    }
    { // a mod's special conditions in words (pc/shim/game_tables.c: partner op 5 reaches arg * 15 + 30)
        std::string lo = modSpecialMeaning("betamon-pack:levels-min"), hi = modSpecialMeaning("betamon-pack:levels-max");
        if (i18nLanguage() == StudioLang::English && (lo != "the party's levels add up to 45 or more" || hi != "the party's levels add up to 75 or more"))
            return fail(err, "the level-sum rows read \"" + lo + "\" and \"" + hi + "\"");
        if (lo.empty() || modSpecialMeaning("betamon-pack:betamon-locked").empty()) return fail(err, "a special row of the mod has no meaning");
        std::printf("studio: patch: levels-min = %s; levels-max = %s\n", lo.c_str(), hi.c_str());
    }

    // 2. What a patch cannot do to an original item is refused: delete it, edit an event, paint the floor, place a spawn.
    if (firstAdded > 0) {
        ItemRef orig{ItemKind::Actor, 0};
        const CoreItem *o = itemOf(v, orig);
        if (makeDeleteItemCommand(v, orig) != nullptr) return fail(err, "deleting an original actor was not refused");
        if (makePaintRectCommand(v, LAYER_FLOOR, 0, 0, 8, 8, 1) != nullptr) return fail(err, "painting the floor of a patch was not refused");
        if (makePlaceItemCommand(v, ItemKind::Spawn, 8, 8) != nullptr) return fail(err, "placing a spawn in a patch was not refused");
        if (v.patchOriginal[static_cast<int>(ItemKind::Event)] > 0) {
            ItemRef ev{ItemKind::Event, 0};
            const CoreItem *e = itemOf(v, ev);
            if (makeMoveItemCommand(v, ev, e->x + 8, e->y) != nullptr || makeEditItemCommand(v, ev, "x", [](CoreItem &) {}) != nullptr) return fail(err, "editing an original event was not refused");
        }
        if (makeDuplicateItemCommand(v, ItemRef{ItemKind::Object, 0}) != nullptr && v.patchOriginal[static_cast<int>(ItemKind::Object)] > 0) return fail(err, "duplicating an original object was not refused");
        if (v.history.dirty()) return fail(err, "a refused command made the patch dirty");
        std::printf("studio: patch: deleting original actor %s, editing an original event, painting the floor and placing a spawn are refused\n", o->id);
    }

    // 2b. The original's actors and objects can be edited: they are saved as "patch" entries (T5g).
    const int kObj = static_cast<int>(ItemKind::Object);
    const int objects0 = v.patchOriginal[kObj];
    if (firstAdded < 1 || objects0 < 2) return fail(err, "the stage needs an original actor and two original objects to test with");
    ItemRef actor0{ItemKind::Actor, 0}, obj0{ItemKind::Object, 0}, obj1{ItemKind::Object, 1};
    for (ItemRef r : {actor0, obj0, obj1})
        if (itemEditedByPatch(v, r)) return fail(err, "an original item is marked as edited before any change");
    const int ax = itemOf(v, actor0)->x, ay = itemOf(v, actor0)->y, adir = itemOf(v, actor0)->dir;
    const int ox = itemOf(v, obj0)->x, oy = itemOf(v, obj0)->y;
    const int o1x = itemOf(v, obj1)->x, o1y = itemOf(v, obj1)->y;
    const std::string actor0Id = itemOf(v, actor0)->id, obj0Id = itemOf(v, obj0)->id;
    const int newDir = (adir + 3) % 8;
    std::unique_ptr<EditCommand> c0 = makeMoveItemCommand(v, actor0, ax + 8, ay);
    if (c0 == nullptr) return fail(err, "moving an original actor was refused");
    v.history.run(v, std::move(c0));
    c0 = makeEditItemCommand(v, actor0, "dir", [newDir](CoreItem &c) { c.dir = newDir; });
    if (c0 == nullptr) return fail(err, "changing the direction of an original actor was refused");
    v.history.run(v, std::move(c0));
    c0 = makeMoveItemCommand(v, obj0, ox + 16, oy);
    if (c0 == nullptr) return fail(err, "moving an original object was refused");
    v.history.run(v, std::move(c0));
    c0 = makeMoveItemCommand(v, obj1, o1x, o1y + 24); // a change that is taken back
    if (c0 == nullptr) return fail(err, "moving a second original object was refused");
    v.history.run(v, std::move(c0));
    if (!itemEditedByPatch(v, actor0) || !itemEditedByPatch(v, obj0) || !itemEditedByPatch(v, obj1)) return fail(err, "an edited original item is not marked as edited");
    c0 = makeRevertItemCommand(v, obj1);
    if (c0 == nullptr) return fail(err, "reverting an edited object was refused");
    v.history.run(v, std::move(c0));
    if (itemEditedByPatch(v, obj1) || itemOf(v, obj1)->x != o1x || itemOf(v, obj1)->y != o1y) return fail(err, "the revert did not put the object back");
    v.history.undo(v); // one undo step brings the move back
    if (!itemEditedByPatch(v, obj1) || itemOf(v, obj1)->y != o1y + 24) return fail(err, "one undo did not bring the reverted move back");
    v.history.redo(v);
    if (itemEditedByPatch(v, obj1)) return fail(err, "redo of the revert left the object edited");
    if (makeRevertItemCommand(v, obj1) != nullptr) return fail(err, "reverting an item that is not edited was not refused");
    std::printf("studio: patch: original %s moved +8,+0 and turned %d -> %d; %s moved +16,+0; a second object moved and reverted (one undo step)\n", actor0Id.c_str(), adir, newDir, obj0Id.c_str());

    // 3. Move an added actor by (+8, +0), through the command the drag uses.
    ItemRef fisher{ItemKind::Actor, firstAdded};
    const CoreItem *f = itemOf(v, fisher);
    const int x0 = f->x, y0 = f->y;
    std::string fisherId = f->id;
    std::unique_ptr<EditCommand> cmd = makeMoveItemCommand(v, fisher, x0 + 8, y0);
    if (cmd == nullptr) return fail(err, "moving an added actor was refused");
    v.history.run(v, std::move(cmd));
    if (itemOf(v, fisher)->x != x0 + 8 || itemOf(v, fisher)->y != y0) return fail(err, "the added actor did not move by +8,+0");
    std::printf("studio: patch: moved %s from %d,%d to %d,%d\n", fisherId.c_str(), x0, y0, x0 + 8, y0);

    // 4. Its character, with the picker's command.
    const Catalogue &cat = catalogue();
    const ExtJson *own = extJsonGet(&itemOf(v, fisher)->rest, "character");
    int oldCharacter = own != nullptr && own->t == 0 ? static_cast<int>(own->num) : -1;
    const CharacterEntry *look = nullptr;
    for (size_t i = 0; look == nullptr && i < cat.characters.size(); i++)
        if (cat.characters[i].id >= 0 && cat.characters[i].id != oldCharacter) look = &cat.characters[i];
    if (look == nullptr) return fail(err, "the catalogue has no character to pick");
    cmd = makeSetCharacterCommand(v, fisher, *look);
    if (cmd == nullptr) return fail(err, "the character command was refused");
    v.history.run(v, std::move(cmd));
    const int newCharacter = look->id;
    std::printf("studio: patch: %s's character %d -> %d\n", fisherId.c_str(), oldCharacter, newCharacter);

    // 5. A new actor with the place tool's command, undone once and redone once.
    cmd = makePlaceItemCommand(v, ItemKind::Actor, x0 + 32, y0);
    if (cmd == nullptr) return fail(err, "placing an actor in a patch was refused");
    v.history.run(v, std::move(cmd));
    ItemRef placed{ItemKind::Actor, v.stage.actors.n - 1};
    std::string placedId = itemOf(v, placed)->id;
    if (v.stage.actors.n != firstAdded + added0 + 1 || itemLocked(v, placed)) return fail(err, "the placed actor is not an added, editable one");
    v.history.undo(v);
    if (v.stage.actors.n != firstAdded + added0) return fail(err, "undo did not remove the placed actor");
    v.history.redo(v);
    if (v.stage.actors.n != firstAdded + added0 + 1 || std::strcmp(itemOf(v, placed)->id, placedId.c_str()) != 0) return fail(err, "redo did not bring the placed actor back");
    if (itemOf(v, fisher)->x != x0 + 8) return fail(err, "undo and redo of the placed actor disturbed the moved one");
    std::printf("studio: patch: placed %s at %d,%d; undo removed it, redo brought it back\n", placedId.c_str(), x0 + 32, y0);
    if (v.errors != 0) return fail(err, "the patch has " + std::to_string(v.errors) + " problems before saving");

    // 6. Duplicate of an original actor makes a new added one.
    if (firstAdded > 0) {
        cmd = makeDuplicateItemCommand(v, ItemRef{ItemKind::Actor, 0});
        if (cmd == nullptr) return fail(err, "duplicating an original actor was refused");
        v.history.run(v, std::move(cmd));
        ItemRef dup{ItemKind::Actor, v.stage.actors.n - 1};
        if (itemLocked(v, dup)) return fail(err, "the copy of an original actor is locked");
        v.history.undo(v);
        std::printf("studio: patch: duplicating original actor %s gives an added one (undone again)\n", itemOf(v, ItemRef{ItemKind::Actor, 0})->id);
    }

    // 7. Save, open the file again, compare.
    if (!saveStageAndTexts(v, err)) {
        extJsonFree(&original);
        return false;
    }
    v.history.markClean();
    ExtJson saved = {};
    if (!parseText(fileOf(file), saved)) {
        extJsonFree(&original);
        return fail(err, "the saved file is not JSON");
    }
    std::string why;
    bool rest = sameButAdd(original, saved, why);
    const ExtJson *add = extJsonGet(extJsonGet(&saved, "actors"), "add");
    bool shape = add != nullptr && add->t == 4 && add->n == added0 + 1;
    for (int i = 0; shape && i < add->n; i++) shape = extJsonGet(&add->v[i], "key") != nullptr && extJsonGet(&add->v[i], "id") == nullptr;
    bool movedOk = shape && actorNumber(add->v[0], "x") == x0 + 8 && actorNumber(add->v[0], "y") == y0;
    bool charOk = shape && actorNumber(add->v[0], "character") == newCharacter && extJsonGet(&add->v[0], "sprite") == nullptr;
    bool newOk = shape && extJsonGet(&add->v[add->n - 1], "key") != nullptr && std::strcmp(extJsonGet(&add->v[add->n - 1], "key")->str, placedId.c_str()) == 0;
    bool keyFirst = shape && add->v[0].n > 0 && std::strcmp(add->v[0].keys[0], "key") == 0;
    bool restOfItem = shape; // the fisher's talks and conditions are kept as they were
    for (const char *k : {"conditions", "talks"}) {
        const ExtJson *a = extJsonGet(&oldAdd->v[0], k), *b = shape ? extJsonGet(&add->v[0], k) : nullptr;
        if (a != nullptr && (b == nullptr || !sameJson(*a, *b))) restOfItem = false;
    }
    // The original's changes are "patch" entries with only what differs: actor 0's x and dir, object 0's x; nothing for the reverted object.
    const ExtJson *ap = extJsonGet(extJsonGet(&saved, "actors"), "patch");
    const ExtJson *op = extJsonGet(extJsonGet(&saved, "objects"), "patch");
    bool actorEntry = ap != nullptr && ap->t == 4 && ap->n == 1 && ap->v[0].n == 3 && actorNumber(ap->v[0], "index") == idNumber(actor0Id.c_str()) && actorNumber(ap->v[0], "x") == ax + 8 &&
                      actorNumber(ap->v[0], "dir") == newDir && extJsonGet(&ap->v[0], "y") == nullptr;
    bool objectEntry = op != nullptr && op->t == 4 && op->n == 1 && op->v[0].n == 2 && actorNumber(op->v[0], "index") == idNumber(obj0Id.c_str()) && actorNumber(op->v[0], "x") == ox + 16 &&
                       extJsonGet(&op->v[0], "y") == nullptr;
    extJsonFree(&original);
    extJsonFree(&saved);
    if (!actorEntry) return fail(err, "actors.patch of the saved file is not one entry {index, x, dir}");
    if (!objectEntry) return fail(err, "objects.patch of the saved file is not one entry {index, x}");
    if (!rest) return fail(err, "the saved file differs outside actors.add: " + why);
    if (!shape) return fail(err, "actors.add of the saved file does not hold " + std::to_string(added0 + 1) + " items with a \"key\"");
    if (!movedOk) return fail(err, "the saved file does not hold the moved x");
    if (!charOk) return fail(err, "the saved file does not hold the new character");
    if (!newOk) return fail(err, "the saved file does not end with the placed actor");
    if (!keyFirst) return fail(err, "the saved item lost its member order (\"key\" is not first)");
    if (!restOfItem) return fail(err, "the saved item lost its conditions or talks");
    std::printf("studio: patch: saved: actors.add has %d entries with \"key\", actors.patch {index %d, x, dir}, objects.patch {index %d, x}; the rest of the file is as it was\n", added0 + 1,
                idNumber(actor0Id.c_str()), idNumber(obj0Id.c_str()));

    // 8. Reopen.
    std::unique_ptr<StageView> nv = openPatchStageView(v.mod, v.name, v.dir, err);
    if (nv == nullptr) return false;
    pv = std::move(nv);
    StageView &r = *pv;
    int ra = r.patchOriginal[static_cast<int>(ItemKind::Actor)];
    if (r.stage.actors.n != ra + added0 + 1) return fail(err, "the reopened patch has " + std::to_string(r.stage.actors.n) + " actors");
    const CoreItem *rf = itemOf(r, ItemRef{ItemKind::Actor, ra});
    const ExtJson *rc = rf != nullptr ? extJsonGet(&rf->rest, "character") : nullptr;
    if (rf == nullptr || rf->x != x0 + 8 || rc == nullptr || static_cast<int>(rc->num) != newCharacter) return fail(err, "the reopened actor lost the move or the character");
    if (r.errors != 0) return fail(err, "the reopened patch has " + std::to_string(r.errors) + " problems");
    std::printf("studio: patch: reopened: %s at %d,%d, character %d; %d problems\n", rf->id, rf->x, rf->y, newCharacter, r.errors);
    const CoreItem *ra0 = itemOf(r, actor0), *ro0 = itemOf(r, obj0);
    if (ra0 == nullptr || ro0 == nullptr || ra0->x != ax + 8 || ra0->y != ay || ra0->dir != newDir || ro0->x != ox + 16 || ro0->y != oy) return fail(err, "the reopened view does not show the moved original actor and object");
    int edited[3] = {};
    const ItemKind byIndex[3] = {ItemKind::Actor, ItemKind::Slot, ItemKind::Object};
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < r.patchOriginal[static_cast<int>(byIndex[k])]; i++) edited[k] += itemEditedByPatch(r, ItemRef{byIndex[k], i}) ? 1 : 0;
    if (edited[0] != 1 || edited[1] != 0 || edited[2] != 1 || itemEditedByPatch(r, obj1)) return fail(err, "the reopened view marks " + std::to_string(edited[0]) + " actors, " + std::to_string(edited[1]) + " slots and " + std::to_string(edited[2]) + " objects as edited, not 1, 0 and 1");
    std::printf("studio: patch: reopened: the original actor and object show their moved places; the other original items are as the game has them\n");

    // 9. A "prependTalks" the file has in an entry stays through a save, also when the actor is reverted.
    {
        std::string text = fileOf(file);
        const size_t at = text.find("\"index\": " + std::to_string(idNumber(actor0Id.c_str())) + ",");
        if (at == std::string::npos) return fail(err, "the saved actor entry was not found in the file");
        text.insert(at, "\"prependTalks\": [{\"entry\": 3}], ");
        std::ofstream out(file, std::ios::binary | std::ios::trunc);
        out << text;
        out.close();
        nv = openPatchStageView(r.mod, r.name, r.dir, err);
        if (nv == nullptr) return false;
        pv = std::move(nv);
        StageView &q = *pv;
        std::unique_ptr<EditCommand> rv = makeRevertItemCommand(q, actor0);
        if (rv == nullptr) return fail(err, "the reopened actor is not edited");
        q.history.run(q, std::move(rv));
        if (!saveStageAndTexts(q, err)) return false;
        ExtJson again = {};
        if (!parseText(fileOf(file), again)) return fail(err, "the saved file is not JSON");
        const ExtJson *p2 = extJsonGet(extJsonGet(&again, "actors"), "patch");
        const ExtJson *pt = p2 != nullptr && p2->t == 4 && p2->n == 1 ? extJsonGet(&p2->v[0], "prependTalks") : nullptr;
        const bool kept = pt != nullptr && pt->t == 4 && pt->n == 1 && p2->v[0].n == 2; // index and prependTalks only: x and dir went with the revert
        extJsonFree(&again);
        if (!kept) return fail(err, "the revert did not leave actors.patch with only {index, prependTalks}");
        std::printf("studio: patch: reverted the actor: its entry keeps only the file's prependTalks\n");
    }
    std::printf("studio: patch script ok\n");
    return true;
}
