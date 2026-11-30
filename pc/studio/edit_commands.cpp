// The commands that change a stage; see edit_commands.h.
#include "edit_commands.h"
#include "i18n.h"

#include <algorithm>
#include <map>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static void removeMemberOf(ExtJson &r, const char *key);
static void setMemberOf(ExtJson &r, const char *key, const ExtJson &value);

namespace {

char *dupString(const char *s) {
    size_t n = std::strlen(s) + 1;
    char *p = static_cast<char *>(std::malloc(n));
    if (p != nullptr) std::memcpy(p, s, n);
    return p;
}

void cloneJson(ExtJson &dst, const ExtJson &src) {
    dst = ExtJson();
    dst.t = src.t;
    dst.num = src.num;
    if (src.str != nullptr) dst.str = dupString(src.str);
    if (src.n <= 0) return;
    dst.v = static_cast<ExtJson *>(std::calloc(static_cast<size_t>(src.n), sizeof(ExtJson)));
    if (src.keys != nullptr) dst.keys = static_cast<char **>(std::calloc(static_cast<size_t>(src.n), sizeof(char *)));
    if (dst.v == nullptr || (src.keys != nullptr && dst.keys == nullptr)) return; // out of memory: n stays 0 and the copy is empty
    dst.n = src.n;
    for (int i = 0; i < src.n; i++) {
        if (src.keys != nullptr && src.keys[i] != nullptr) dst.keys[i] = dupString(src.keys[i]);
        cloneJson(dst.v[i], src.v[i]);
    }
}

void freeItem(CoreItem &it) {
    std::free(it.id);
    extJsonFree(&it.rest);
    it = CoreItem();
}

void cloneItem(CoreItem &dst, const CoreItem &src) {
    dst = src;
    dst.id = src.id != nullptr ? dupString(src.id) : nullptr;
    cloneJson(dst.rest, src.rest);
    if (dst.rest.t != 2) dst.rest.t = 2;
}

// ---- items ---------------------------------------------------------------------------------------------------

class MoveItemCommand : public EditCommand {
public:
    MoveItemCommand(ItemRef item, int oldX, int oldY, int newX, int newY, std::string label)
        : item(item), oldX(oldX), oldY(oldY), newX(newX), newY(newY), text(std::move(label)) {}
    void apply(StageView &v) override { place(v, newX, newY); }
    void revert(StageView &v) override { place(v, oldX, oldY); }
    const char *label() const override { return text.c_str(); }

private:
    void place(StageView &v, int x, int y) {
        CoreItem *it = itemOfMutable(v, item);
        if (it == nullptr) return;
        it->x = x;
        it->y = y;
    }
    ItemRef item;
    int oldX, oldY, newX, newY;
    std::string text;
};

class ReplaceItemCommand : public EditCommand {
public:
    ReplaceItemCommand(ItemRef item, const CoreItem &before, const CoreItem &after, std::string label)
        : item(item), before(before), after(after), text(std::move(label)) {}
    void apply(StageView &v) override { put(v, after); }
    void revert(StageView &v) override { put(v, before); }
    const char *label() const override { return text.c_str(); }

private:
    void put(StageView &v, const ItemBox &box) {
        CoreItem *it = itemOfMutable(v, item);
        if (it == nullptr) return;
        freeItem(*it);
        cloneItem(*it, box.item);
        if (item.kind == ItemKind::Battle) stageBattlesChanged(v); // its "area" may have changed
    }
    ItemRef item;
    ItemBox before, after;
    std::string text;
};

// Insert and remove are one command run in two directions.
class ListEditCommand : public EditCommand {
public:
    ListEditCommand(ItemRef at, const CoreItem &item, bool insert, std::string label) : at(at), box(item), inserts(insert), text(std::move(label)) {}
    void apply(StageView &v) override { inserts ? insert(v) : remove(v); }
    void revert(StageView &v) override { inserts ? remove(v) : insert(v); }
    const char *label() const override { return text.c_str(); }

private:
    void insert(StageView &v) {
        if (at.kind == ItemKind::HiddenSpot && !v.stage.hasSpots) { // the first spot makes the stage's "hiddenSpots" section
            coreStageSpotsEnsure(&v.stage);
            madeSection = true;
        }
        CoreItemList *l = listOfMutable(v, at.kind);
        CoreItem *nv = static_cast<CoreItem *>(std::realloc(l->v, sizeof(CoreItem) * static_cast<size_t>(l->n + 1)));
        if (nv == nullptr) return;
        l->v = nv;
        std::memmove(&l->v[at.index + 1], &l->v[at.index], sizeof(CoreItem) * static_cast<size_t>(l->n - at.index));
        cloneItem(l->v[at.index], box.item);
        l->n++;
        v.selected = at;
        if (at.kind == ItemKind::Battle) stageBattlesChanged(v);
    }
    void remove(StageView &v) {
        CoreItemList *l = listOfMutable(v, at.kind);
        if (at.index >= l->n) return;
        freeItem(l->v[at.index]);
        std::memmove(&l->v[at.index], &l->v[at.index + 1], sizeof(CoreItem) * static_cast<size_t>(l->n - at.index - 1));
        l->n--;
        v.selected = ItemRef();
        if (at.kind == ItemKind::Battle) stageBattlesChanged(v);
        if (at.kind == ItemKind::HiddenSpot && madeSection && l->n == 0 && v.stage.spotsRest.n == 0) v.stage.hasSpots = 0; // undo of the spot that made the section
    }
    ItemRef at;
    ItemBox box;
    bool madeSection = false;
    bool inserts;
    std::string text;
};

// ---- planes --------------------------------------------------------------------------------------------------

class PaintCommand : public EditCommand {
public:
    PaintCommand(LayerId layer, int x, int y, int w, int h, std::vector<uint8_t> before, std::vector<uint8_t> after, std::string label)
        : layer(layer), x(x), y(y), w(w), h(h), before(std::move(before)), after(std::move(after)), text(std::move(label)) {}
    void apply(StageView &v) override { write(v, after); }
    void revert(StageView &v) override { write(v, before); }
    const char *label() const override { return text.c_str(); }

private:
    void write(StageView &v, const std::vector<uint8_t> &pixels) {
        PngImage *img = planeMutable(v, layer);
        if (img == nullptr) return;
        for (int yy = 0; yy < h; yy++)
            std::memcpy(&img->px[static_cast<size_t>(y + yy) * img->w + x], &pixels[static_cast<size_t>(yy) * w], static_cast<size_t>(w));
        stagePlaneChanged(v, layer, x, y, w, h, true);
    }
    LayerId layer;
    int x, y, w, h;
    std::vector<uint8_t> before, after;
    std::string text;
};

// Creates (and, undone, takes out) the stage's floor1.png: all 0, the size and palette of the floor.
class AddFloor1Command : public EditCommand {
public:
    explicit AddFloor1Command(std::string label) : text(std::move(label)) {}
    void apply(StageView &v) override {
        const PngImage &fl = v.stage.floor;
        if (fl.px == nullptr || v.stage.floor1.px != nullptr) return;
        PngImage n = fl;
        n.rgbPx = nullptr;
        n.px = static_cast<uint8_t *>(std::calloc(static_cast<size_t>(fl.w) * fl.h, 1));
        if (n.px == nullptr) return;
        v.stage.floor1 = n;
        stageFloor1Changed(v);
    }
    void revert(StageView &v) override {
        if (v.stage.floor1.px == nullptr) return;
        pngImageFree(&v.stage.floor1);
        v.stage.floor1 = PngImage();
        stageFloor1Changed(v);
    }
    const char *label() const override { return text.c_str(); }

private:
    std::string text;
};

// The number a battle names in areas.png ("area": 2); 0 when it has none.
int battleAreaOf(const CoreItem &b) {
    const ExtJson *a = extJsonGet(&b.rest, "area");
    return a != nullptr && a->t == 0 ? static_cast<int>(a->num) : 0;
}

// What deleting a slot does to a cell of the triggers plane (docs/stages.md section 13: direction << 5 | slot, 0 none):
// the deleted slot's cells become 0 and the cells of later slots name the slot before.
uint8_t triggerAfterDelete(uint8_t cell, int slot) {
    if (cell == 0) return 0;
    int s = cell & 0x1F;
    if (s == slot) return 0;
    return s > slot ? static_cast<uint8_t>((cell & 0xE0) | (s - 1)) : cell;
}

// The same for a cell of the areas plane when the area `number` goes away: later numbers move down.
uint8_t areaAfterDelete(uint8_t cell, int number) {
    if (cell == number) return 0;
    return cell > number ? static_cast<uint8_t>(cell - 1) : cell;
}

// Removing a slot or a battle is ONE command that also keeps the plane that names it right (triggers.png for a slot,
// areas.png and the other battles' "area" for a battle), so a delete and its undo never leave a dangling number.
class DeleteItemCommand : public EditCommand {
public:
    DeleteItemCommand(const StageView &v, ItemRef at, const CoreItem &item, std::string label)
        : list(at, item, false, std::move(label)), at_(at) {
        if (at.kind == ItemKind::Slot) {
            plane = LAYER_TRIGGERS;
            const PngImage *img = planeOf(v, plane);
            if (img == nullptr) return;
            before.assign(img->px, img->px + static_cast<size_t>(img->w) * img->h);
            for (uint8_t c : before) after.push_back(triggerAfterDelete(c, at.index));
        } else if (at.kind == ItemKind::Battle) {
            number = battleAreaOf(item);
            for (int i = 0; i < v.stage.battles.n; i++) areasBefore.push_back(battleAreaOf(v.stage.battles.v[i]));
            for (int i = 0; i < v.stage.battles.n; i++) {
                if (i == at.index) continue;
                int a = areasBefore[i];
                areasAfter.push_back(number > 0 && a > number ? a - 1 : a);
            }
            if (number <= 0) return;
            plane = LAYER_AREAS;
            const PngImage *img = planeOf(v, plane);
            if (img == nullptr) return;
            before.assign(img->px, img->px + static_cast<size_t>(img->w) * img->h);
            for (uint8_t c : before) after.push_back(areaAfterDelete(c, number));
        }
    }
    void apply(StageView &v) override {
        list.apply(v);
        writePlane(v, after);
        if (at_.kind == ItemKind::Battle) setAreas(v, areasAfter);
    }
    void revert(StageView &v) override {
        list.revert(v);
        writePlane(v, before);
        if (at_.kind == ItemKind::Battle) setAreas(v, areasBefore);
    }
    const char *label() const override { return list.label(); }

private:
    void writePlane(StageView &v, const std::vector<uint8_t> &pixels) {
        PngImage *img = before.empty() ? nullptr : planeMutable(v, plane);
        if (img == nullptr) return;
        std::memcpy(img->px, pixels.data(), pixels.size());
        stagePlaneChanged(v, plane, 0, 0, img->w, img->h, true);
    }
    void setAreas(StageView &v, const std::vector<int> &areas) {
        CoreItemList *l = listOfMutable(v, ItemKind::Battle);
        for (int i = 0; i < l->n && i < static_cast<int>(areas.size()); i++)
            if (areas[i] > 0) itemSetRestNumber(l->v[i], "area", areas[i]);
        stageBattlesChanged(v);
    }
    ListEditCommand list;
    ItemRef at_;
    LayerId plane = LAYER_COUNT;
    int number = 0;
    std::vector<uint8_t> before, after;
    std::vector<int> areasBefore, areasAfter; // the "area" of each battle (0: none), before the delete and after it (without the deleted one)
};

// Several commands that are one user action: applied in order, taken back in reverse.
class CompoundCommand : public EditCommand {
public:
    CompoundCommand(std::vector<std::unique_ptr<EditCommand>> parts, std::string label) : parts(std::move(parts)), text(std::move(label)) {}
    void apply(StageView &v) override {
        for (auto &p : parts) p->apply(v);
    }
    void revert(StageView &v) override {
        for (size_t i = parts.size(); i-- > 0;) parts[i]->revert(v);
    }
    const char *label() const override { return text.c_str(); }

private:
    std::vector<std::unique_ptr<EditCommand>> parts;
    std::string text;
};

// ---- the stage's own note ("about") ------------------------------------------------------------------------------

// A mod stage keeps it in the stage's other members; a patch in its own file (patchRaw), which savePatchFile writes back.
ExtJson &aboutHolder(StageView &v) { return v.patch ? v.patchRaw : v.stage.other; }

class StageAboutCommand : public EditCommand {
public:
    StageAboutCommand(std::string before, std::string after) : before(std::move(before)), after(std::move(after)) {}
    void apply(StageView &v) override { put(v, after); }
    void revert(StageView &v) override { put(v, before); }
    const char *label() const override { return tr("edit the stage note"); }

private:
    static void put(StageView &v, const std::string &text) {
        ExtJson &o = aboutHolder(v);
        if (o.t != 2) o.t = 2;
        if (text.empty()) {
            removeMemberOf(o, "about");
            return;
        }
        ExtJson j = ExtJson();
        j.t = 1;
        j.str = dupString(text.c_str());
        setMemberOf(o, "about", j);
    }
    std::string before, after;
};

// ---- the background parts of the stage (ADR-021) -------------------------------------------------------------------

// The text of the list as JSON, "" when the stage has none.
std::string partsText(const ExtJson *l) {
    if (l == nullptr) return "";
    char *text = nullptr;
    size_t len = 0;
    std::string out;
    if (extJsonWrite(l, &text, &len) == 0) out.assign(text, len);
    std::free(text);
    return out;
}

// Puts the whole "backgroundParts" list (or takes it out when the text is empty), then redraws the picture.
class BackgroundPartsCommand : public EditCommand {
public:
    BackgroundPartsCommand(std::string before, std::string after, std::string label) : before(std::move(before)), after(std::move(after)), text(std::move(label)) {}
    void apply(StageView &v) override { put(v, after); }
    void revert(StageView &v) override { put(v, before); }
    const char *label() const override { return text.c_str(); }

private:
    static void put(StageView &v, const std::string &json) {
        if (json.empty()) {
            removeMemberOf(v.stage.other, "backgroundParts");
        } else {
            const std::string wrapped = "{\"v\": " + json + "}";
            ExtJson root = ExtJson();
            if (extJsonParse(reinterpret_cast<const uint8_t *>(wrapped.data()), wrapped.size(), &root) == 0 && root.n == 1) {
                setMemberOf(v.stage.other, "backgroundParts", root.v[0]);
                root.v[0] = ExtJson(); // the value moved into the stage
            }
            extJsonFree(&root);
        }
        stageBackgroundChanged(v); // also looks the stage's materials up again
    }
    std::string before, after;
    std::string text;
};

// Sets one member of the stage file that no list owns (or takes it out when the text is empty); the Studio's own records ("pieces") use it.
class StageMemberCommand : public EditCommand {
public:
    StageMemberCommand(std::string key, std::string before, std::string after, std::string label)
        : key(std::move(key)), before(std::move(before)), after(std::move(after)), text(std::move(label)) {}
    void apply(StageView &v) override { put(v, after); }
    void revert(StageView &v) override { put(v, before); }
    const char *label() const override { return text.c_str(); }

private:
    void put(StageView &v, const std::string &json) const {
        if (json.empty()) {
            removeMemberOf(v.stage.other, key.c_str());
            return;
        }
        const std::string wrapped = "{\"v\": " + json + "}";
        ExtJson root = ExtJson();
        if (extJsonParse(reinterpret_cast<const uint8_t *>(wrapped.data()), wrapped.size(), &root) == 0 && root.n == 1) {
            setMemberOf(v.stage.other, key.c_str(), root.v[0]);
            root.v[0] = ExtJson(); // the value moved into the stage
        }
        extJsonFree(&root);
    }
    std::string key, before, after, text;
};

} // namespace

ItemBox::ItemBox() {
    item = CoreItem();
    item.rest.t = 2;
}
ItemBox::ItemBox(const CoreItem &from) { cloneItem(item, from); }
ItemBox::ItemBox(const ItemBox &o) { cloneItem(item, o.item); }
ItemBox &ItemBox::operator=(const ItemBox &o) {
    if (this != &o) {
        freeItem(item);
        cloneItem(item, o.item);
    }
    return *this;
}
ItemBox::~ItemBox() { freeItem(item); }

static void removeMemberOf(ExtJson &r, const char *key) {
    for (int i = 0; i < r.n; i++) {
        if (r.keys[i] == nullptr || std::strcmp(r.keys[i], key) != 0) continue;
        std::free(r.keys[i]);
        extJsonFree(&r.v[i]);
        std::memmove(&r.keys[i], &r.keys[i + 1], sizeof(char *) * static_cast<size_t>(r.n - i - 1));
        std::memmove(&r.v[i], &r.v[i + 1], sizeof(ExtJson) * static_cast<size_t>(r.n - i - 1));
        r.n--;
        return;
    }
}

void itemRemoveRest(CoreItem &it, const char *key) { removeMemberOf(it.rest, key); }

static void setMemberOf(ExtJson &r, const char *key, const ExtJson &value) {
    for (int i = 0; i < r.n; i++) { // a member that is there keeps its place
        if (r.keys[i] == nullptr || std::strcmp(r.keys[i], key) != 0) continue;
        extJsonFree(&r.v[i]);
        r.v[i] = value;
        return;
    }
    char **nk = static_cast<char **>(std::realloc(r.keys, sizeof(char *) * static_cast<size_t>(r.n + 1)));
    if (nk == nullptr) return;
    r.keys = nk;
    ExtJson *nv = static_cast<ExtJson *>(std::realloc(r.v, sizeof(ExtJson) * static_cast<size_t>(r.n + 1)));
    if (nv == nullptr) return;
    r.v = nv;
    r.keys[r.n] = dupString(key);
    r.v[r.n] = value;
    r.n++;
}

static void setRest(CoreItem &it, const char *key, const ExtJson &value) { setMemberOf(it.rest, key, value); }

void itemSetRestNumber(CoreItem &it, const char *key, double value) {
    ExtJson j = ExtJson();
    j.t = 0;
    j.num = value;
    setRest(it, key, j);
}

void itemSetRestString(CoreItem &it, const char *key, const char *value) {
    ExtJson j = ExtJson();
    j.t = 1;
    j.str = dupString(value);
    setRest(it, key, j);
}

std::unique_ptr<EditCommand> makeMoveItemCommand(const StageView &v, ItemRef item, int x, int y) {
    const CoreItem *it = itemOf(v, item);
    if (it == nullptr || itemLocked(v, item) || !it->hasX || !it->hasY) return nullptr;
    return std::unique_ptr<EditCommand>(new MoveItemCommand(item, it->x, it->y, x, y, trf("move %s", itemTitle(v, item).c_str())));
}

std::unique_ptr<EditCommand> makeEditItemCommand(const StageView &v, ItemRef item, const std::string &label,
                                                 const std::function<void(CoreItem &)> &change) {
    const CoreItem *it = itemOf(v, item);
    if (it == nullptr || itemLocked(v, item)) return nullptr;
    ItemBox after(*it);
    change(after.item);
    return std::unique_ptr<EditCommand>(new ReplaceItemCommand(item, *it, after.item, label));
}

std::unique_ptr<EditCommand> makeInsertItemCommand(const StageView &v, ItemKind kind, const CoreItem &item, const std::string &label) {
    if (v.readOnly || !kindAddable(v, kind)) return nullptr;
    ItemRef at{kind, itemCount(v, kind)};
    return std::unique_ptr<EditCommand>(new ListEditCommand(at, item, true, label));
}

std::unique_ptr<EditCommand> makeRevertItemCommand(const StageView &v, ItemRef item) {
    const CoreItem *it = itemOf(v, item);
    if (it == nullptr || !itemEditedByPatch(v, item)) return nullptr;
    const std::vector<std::string> &base = v.patchBase[static_cast<int>(item.kind)];
    CoreItem original;
    if (item.index >= static_cast<int>(base.size()) || !patchItemFromText(base[static_cast<size_t>(item.index)], &original)) return nullptr;
    ItemBox after(original);
    coreItemFree(&original);
    return std::unique_ptr<EditCommand>(new ReplaceItemCommand(item, *it, after.item, trf("revert %s to the original", itemTitle(v, item).c_str())));
}

std::unique_ptr<EditCommand> makeDeleteItemCommand(const StageView &v, ItemRef item) {
    const CoreItem *it = itemOf(v, item);
    if (it == nullptr || !itemDeletable(v, item)) return nullptr;
    return std::unique_ptr<EditCommand>(new DeleteItemCommand(v, item, *it, trf("delete %s", itemTitle(v, item).c_str())));
}

std::unique_ptr<EditCommand> makePaintRectCommand(const StageView &v, LayerId layer, int x, int y, int w, int h, int value) {
    const PngImage *img = planeOf(v, layer);
    if (img == nullptr || v.readOnly || v.patch) return nullptr; // a patch has no planes of its own: the floor is the original's
    int x1 = std::min(x + w, img->w), y1 = std::min(y + h, img->h);
    x = std::max(x, 0);
    y = std::max(y, 0);
    if (x1 <= x || y1 <= y) return nullptr;
    w = x1 - x;
    h = y1 - y;
    std::vector<uint8_t> before(static_cast<size_t>(w) * h), after(before.size(), static_cast<uint8_t>(value));
    for (int yy = 0; yy < h; yy++)
        std::memcpy(&before[static_cast<size_t>(yy) * w], &img->px[static_cast<size_t>(y + yy) * img->w + x], static_cast<size_t>(w));
    if (before == after) return nullptr;
    return makePaintBufferCommand(layer, x, y, w, h, std::move(before), std::move(after), trf("paint %s", layerName(layer)));
}

std::unique_ptr<EditCommand> makeAddFloor1Command(const StageView &v, const std::string &label) {
    if (v.readOnly || v.patch || v.stage.floor.px == nullptr || v.stage.floor1.px != nullptr) return nullptr;
    return std::unique_ptr<EditCommand>(new AddFloor1Command(label));
}

std::unique_ptr<EditCommand> makePaintBufferCommand(LayerId layer, int x, int y, int w, int h, std::vector<uint8_t> before,
                                                    std::vector<uint8_t> after, const std::string &label) {
    return std::unique_ptr<EditCommand>(new PaintCommand(layer, x, y, w, h, std::move(before), std::move(after), label));
}

std::unique_ptr<EditCommand> makeMoveAreaCommand(const StageView &v, ItemRef slot, int x, int y) {
    const CoreItem *it = itemOf(v, slot);
    if (it == nullptr || !it->hasArea) return nullptr;
    return makeEditItemCommand(v, slot, trf("move %s", itemTitle(v, slot).c_str()), [x, y](CoreItem &c) {
        c.area.x = x;
        c.area.y = y;
    });
}

std::unique_ptr<EditCommand> makeSetTargetCommand(const StageView &v, ItemRef slot, const std::string &text) {
    return makeEditItemCommand(v, slot, trf("set target of %s", itemTitle(v, slot).c_str()), [&text](CoreItem &c) {
        if (text.empty()) {
            itemRemoveRest(c, "stage");
        } else if (text.find_first_not_of("0123456789") == std::string::npos && text.size() < 9) {
            itemSetRestNumber(c, "stage", std::atof(text.c_str()));
        } else {
            itemSetRestString(c, "stage", text.c_str());
        }
    });
}

static void setId(ItemBox &box, const std::string &id) {
    std::free(box.item.id);
    box.item.id = dupString(id.c_str());
}

// What an actor of a stage-v2 needs (parseAdd in shim/stage_mods.c): a character (or a sprite), x and y. The image is
// left out so the game gives it a VRAM slot of its own. Character 69 is the one the example's ranger uses.
static const int kDefaultCharacter = 69;

std::unique_ptr<EditCommand> makePlaceItemCommand(const StageView &v, ItemKind kind, int x, int y) {
    if (v.mapW > 0 && kind == ItemKind::HiddenSpot) { // a kick tree: x and y only (the game reads nothing else), y from 1
        ItemBox spot;
        spot.item.hasX = spot.item.hasY = 1;
        spot.item.x = std::min(std::max(x, 0), v.mapW - 1);
        spot.item.y = std::min(std::max(y, 1), v.mapH - 1);
        return makeInsertItemCommand(v, kind, spot.item, trf("place kick tree %d", v.stage.hiddenSpots.n + 1));
    }
    if (v.mapW <= 0 || (kind != ItemKind::Spawn && kind != ItemKind::Actor)) return nullptr;
    bool spawn = kind == ItemKind::Spawn;
    ItemBox box;
    std::string id = uniqueItemId(v, spawn ? "spawn" : "actor", kind);
    setId(box, id);
    box.item.hasX = box.item.hasY = box.item.hasDir = 1;
    box.item.x = std::min(std::max(x, 0), v.mapW - 1);
    box.item.y = std::min(std::max(y, 0), v.mapH - 1);
    box.item.dir = 0; // facing down, towards the camera
    if (!spawn) itemSetRestNumber(box.item, "character", kDefaultCharacter);
    return makeInsertItemCommand(v, kind, box.item, trf("place %s %s", kindLabel(kind), id.c_str()));
}

// A slot over the rectangle with the given id: x, y and dir of 0 (where it leads in the target stage), then whatever `setup` sets (its type, destination,
// requirement). One undo step, selected afterwards.
std::unique_ptr<EditCommand> makeDrawSlotCommand(const StageView &v, const std::string &id, const std::string &label, int x, int y, int w, int h,
                                                 const std::function<void(CoreItem &)> &setup) {
    if (w < 1 || h < 1) return nullptr;
    ItemBox box;
    setId(box, id);
    box.item.hasX = box.item.hasY = box.item.hasDir = box.item.hasArea = 1;
    box.item.x = box.item.y = box.item.dir = 0;
    box.item.area.x = x;
    box.item.area.y = y;
    box.item.area.w = w;
    box.item.area.h = h;
    if (setup) setup(box.item);
    return makeInsertItemCommand(v, ItemKind::Slot, box.item, label);
}

// x, y and dir of 0 are where the exit leads in the target stage; the Inspector sets them with the target.
std::unique_ptr<EditCommand> makeDrawExitCommand(const StageView &v, int x, int y, int w, int h) {
    std::string id = uniqueItemId(v, "exit", ItemKind::Slot);
    return makeDrawSlotCommand(v, id, trf("draw exit %s", id.c_str()), x, y, w, h, nullptr);
}

// ---- duplicating, battles ------------------------------------------------------------------------------------

const int kDuplicateOffset = 16; // pixels: where the copy of an item stands from the original

std::unique_ptr<EditCommand> makeDuplicateItemCommand(const StageView &v, ItemRef item) {
    const CoreItem *it = itemOf(v, item);
    if (it == nullptr || v.readOnly || !kindAddable(v, item.kind)) return nullptr; // the copy of a locked item is a new, added one
    if (v.patch && item.kind == ItemKind::Object && itemIsOriginal(v, item)) return nullptr; // an original object stays as it is: a new one is picked in Assets > Objects
    ItemBox box(*it);
    CoreItem &c = box.item;
    const char *prefix = item.kind == ItemKind::Slot ? "exit" : item.kind == ItemKind::Battle ? "area" : item.kind == ItemKind::Object ? "obj" : kindName(item.kind);
    if (item.kind != ItemKind::HiddenSpot) setId(box, uniqueItemId(v, prefix, item.kind)); // a hidden spot has no id
    if (item.kind == ItemKind::Slot) { // x and y are where the exit leads: only its area on this map moves
        if (c.hasArea) {
            c.area.x = std::max(0, std::min(c.area.x + kDuplicateOffset, v.mapW - c.area.w));
            c.area.y = std::max(0, std::min(c.area.y + kDuplicateOffset, v.mapH - c.area.h));
        }
    } else if (item.kind == ItemKind::Battle) { // a battle's place is its area number: the copy takes the next one
        itemSetRestNumber(c, "area", v.stage.battles.n + 1);
    } else if (c.hasX && c.hasY) {
        c.x = std::max(0, std::min(c.x + kDuplicateOffset, std::max(v.mapW - 1, 0)));
        c.y = std::max(item.kind == ItemKind::HiddenSpot ? 1 : 0, std::min(c.y + kDuplicateOffset, std::max(v.mapH - 1, 0)));
    }
    return makeInsertItemCommand(v, item.kind, c, trf("duplicate %s", itemTitle(v, item).c_str()));
}

static void setRestJson(CoreItem &it, const char *key, const std::string &json) {
    std::string wrapped = "{\"v\": " + json + "}";
    ExtJson root = ExtJson();
    if (extJsonParse(reinterpret_cast<const uint8_t *>(wrapped.data()), wrapped.size(), &root) != 0) return;
    if (root.n == 1) {
        setRest(it, key, root.v[0]);
        root.v[0] = ExtJson(); // the value moved into the item
    }
    extJsonFree(&root);
}

void itemSetRestJson(CoreItem &it, const char *key, const std::string &json) { setRestJson(it, key, json); }

std::unique_ptr<EditCommand> makeCompoundCommand(std::vector<std::unique_ptr<EditCommand>> parts, const std::string &label) {
    return std::unique_ptr<EditCommand>(new CompoundCommand(std::move(parts), label));
}

std::vector<BattleSlot> battleSlots(const CoreItem &it) {
    std::vector<BattleSlot> out;
    const ExtJson *sl = extJsonGet(&it.rest, "slots");
    if (sl == nullptr || sl->t != 4) return out;
    for (int i = 0; i < sl->n; i++) {
        const ExtJson &o = sl->v[i];
        BattleSlot b;
        const ExtJson *e = extJsonGet(&o, "encounter"), *st = extJsonGet(&o, "stage"), *mu = extJsonGet(&o, "music");
        if (e != nullptr && e->t == 1 && e->str != nullptr) b.encounter = e->str;
        else if (e != nullptr && e->t == 0) b.encounter = std::to_string(static_cast<long>(e->num));
        if (st != nullptr && st->t == 0) b.stage = static_cast<long>(st->num);
        if (mu != nullptr && mu->t == 0) b.music = static_cast<long>(mu->num);
        out.push_back(b);
    }
    return out;
}

void battleSetSlots(CoreItem &it, const std::vector<BattleSlot> &slots) {
    ExtJsonBuf b = {};
    extJsonBufPut(&b, "[");
    for (size_t i = 0; i < slots.size(); i++) {
        const BattleSlot &s = slots[i];
        if (i > 0) extJsonBufPut(&b, ", ");
        extJsonBufPut(&b, "{\"encounter\": ");
        if (!s.encounter.empty() && s.encounter.find_first_not_of("0123456789") == std::string::npos && s.encounter.size() < 9) extJsonBufPut(&b, s.encounter.c_str());
        else extJsonPutString(&b, s.encounter.c_str());
        extJsonBufPut(&b, ", \"stage\": ");
        extJsonPutNumber(&b, s.stage);
        extJsonBufPut(&b, ", \"music\": ");
        extJsonPutNumber(&b, s.music);
        extJsonBufPut(&b, "}");
    }
    extJsonBufPut(&b, "]");
    if (b.data != nullptr && !b.failed) setRestJson(it, "slots", b.data);
    extJsonBufFree(&b);
}

// The entry of "battles" that goes with a new area: the next number, a rate, and the first battle of the first entry the
// stage has (copied, so the encounter is one the game knows) or, in a stage with none, field encounter 1 of the game.
static void fillNewBattle(const StageView &v, const std::string &id, int area, ItemBox &keep) {
    setId(keep, id);
    itemSetRestNumber(keep.item, "area", area);
    itemSetRestNumber(keep.item, "rate", 3);
    std::vector<BattleSlot> slots;
    if (v.stage.battles.n > 0) slots = battleSlots(v.stage.battles.v[0]);
    if (slots.size() > 1) slots.resize(1); // one battle is enough: the Inspector adds more
    if (slots.empty()) slots.push_back(BattleSlot{"1", 1});
    battleSetSlots(keep.item, slots);
}

std::unique_ptr<EditCommand> makePaintAreaCommand(const StageView &v, std::unique_ptr<EditCommand> paint, int value) {
    if (paint == nullptr || v.patch || value != v.stage.battles.n + 1) return paint;
    ItemBox box;
    std::string id = uniqueItemId(v, "area", ItemKind::Battle);
    fillNewBattle(v, id, value, box);
    std::vector<std::unique_ptr<EditCommand>> parts;
    parts.push_back(std::move(paint));
    parts.push_back(makeInsertItemCommand(v, ItemKind::Battle, box.item, trf("new battle %s", id.c_str())));
    return std::unique_ptr<EditCommand>(new CompoundCommand(std::move(parts), trf("paint battle zones (new zone %d)", value)));
}

std::unique_ptr<EditCommand> makeAddBattleZoneCommand(const StageView &v) {
    if (v.readOnly || !kindAddable(v, ItemKind::Battle)) return nullptr;
    int last = 0;
    for (int i = 0; i < v.stage.battles.n; i++) last = std::max(last, battleAreaNumber(v.stage.battles.v[i]));
    ItemBox box;
    const std::string id = uniqueItemId(v, "area", ItemKind::Battle);
    fillNewBattle(v, id, last + 1, box);
    return makeInsertItemCommand(v, ItemKind::Battle, box.item, trf("new battle %s", id.c_str()));
}

// ---- the prize table of the hidden spots -------------------------------------------------------------------------

static const char *const kPrizeTable[2] = {"common", "rare"};

static bool wholeText(const std::string &s) { return !s.empty() && s.find_first_not_of("0123456789") == std::string::npos && s.size() < 9; }

static bool prizeRowFrom(const ExtJson &o, PrizeRow &row) {
    static const char *const known[] = {"encounter", "stage", "music", "item", "nothing", "weight"};
    if (o.t != 2) return false;
    for (int i = 0; i < o.n; i++) {
        bool ok = false;
        for (const char *k : known) ok |= std::strcmp(o.keys[i], k) == 0;
        if (!ok) return false; // a member the Studio would lose on a rewrite
    }
    const ExtJson *w = extJsonGet(&o, "weight"), *enc = extJsonGet(&o, "encounter"), *it = extJsonGet(&o, "item"), *no = extJsonGet(&o, "nothing");
    if (w != nullptr) {
        if (w->t != 0) return false;
        row.hasWeight = true;
        row.weight = static_cast<int>(w->num);
    }
    auto text = [](const ExtJson *j, std::string &out) {
        if (j->t == 1 && j->str != nullptr) out = j->str;
        else if (j->t == 0) out = std::to_string(static_cast<long>(j->num));
        else return false;
        return true;
    };
    if (enc != nullptr && it == nullptr && no == nullptr) {
        const ExtJson *st = extJsonGet(&o, "stage"), *mu = extJsonGet(&o, "music");
        row.kind = PrizeRow::Encounter;
        if (!text(enc, row.encounter) || st == nullptr || mu == nullptr || st->t != 0 || mu->t != 0) return false;
        row.stage = static_cast<int>(st->num);
        row.music = static_cast<int>(mu->num);
        return true;
    }
    if (it != nullptr && enc == nullptr && no == nullptr && extJsonGet(&o, "stage") == nullptr && extJsonGet(&o, "music") == nullptr) {
        row.kind = PrizeRow::Item;
        return text(it, row.item);
    }
    if (no != nullptr && enc == nullptr && it == nullptr && extJsonGet(&o, "stage") == nullptr && extJsonGet(&o, "music") == nullptr) {
        row.kind = PrizeRow::Nothing;
        return true;
    }
    return false;
}

bool spotPrizes(const StageView &v, int table, std::vector<PrizeRow> &rows) {
    rows.clear();
    const ExtJson *prize = extJsonGet(&v.stage.spotsRest, "prize");
    const ExtJson *t = prize != nullptr && prize->t == 2 ? extJsonGet(prize, kPrizeTable[table]) : nullptr;
    if (prize != nullptr && prize->t != 2) return false;
    if (t == nullptr) return true;
    if (t->t == 2) { // one result written without a list
        PrizeRow row;
        if (!prizeRowFrom(*t, row)) return false;
        rows.push_back(row);
        return true;
    }
    if (t->t != 4) return false;
    for (int i = 0; i < t->n; i++) {
        PrizeRow row;
        if (!prizeRowFrom(t->v[i], row)) return false;
        rows.push_back(row);
    }
    return true;
}

static std::string prizeTableText(const std::vector<PrizeRow> &rows) {
    ExtJsonBuf b = {};
    extJsonBufPut(&b, "[");
    for (size_t i = 0; i < rows.size(); i++) {
        const PrizeRow &r = rows[i];
        if (i > 0) extJsonBufPut(&b, ", ");
        extJsonBufPut(&b, "{");
        if (r.kind == PrizeRow::Encounter) {
            extJsonBufPut(&b, "\"encounter\": ");
            if (wholeText(r.encounter)) extJsonBufPut(&b, r.encounter.c_str());
            else extJsonPutString(&b, r.encounter.c_str());
            extJsonBufPut(&b, ", \"stage\": ");
            extJsonPutNumber(&b, r.stage);
            extJsonBufPut(&b, ", \"music\": ");
            extJsonPutNumber(&b, r.music);
        } else if (r.kind == PrizeRow::Item) {
            extJsonBufPut(&b, "\"item\": ");
            if (wholeText(r.item)) extJsonBufPut(&b, r.item.c_str());
            else extJsonPutString(&b, r.item.c_str());
        } else {
            extJsonBufPut(&b, "\"nothing\": true");
        }
        if (r.hasWeight || r.weight != 1) {
            extJsonBufPut(&b, ", \"weight\": ");
            extJsonPutNumber(&b, r.weight);
        }
        extJsonBufPut(&b, "}");
    }
    extJsonBufPut(&b, "]");
    std::string out = b.data != nullptr && !b.failed ? b.data : "[]";
    extJsonBufFree(&b);
    return out;
}

namespace {

// Puts the text of the stage's whole "prize" member (empty: no member) and gives the section back its absence when undone.
class SpotPrizeCommand : public EditCommand {
public:
    SpotPrizeCommand(std::string before, std::string after, bool hadSection, std::string label)
        : before(std::move(before)), after(std::move(after)), hadSection(hadSection), text(std::move(label)) {}
    void apply(StageView &v) override {
        if (!v.stage.hasSpots) coreStageSpotsEnsure(&v.stage);
        put(v, after);
    }
    void revert(StageView &v) override {
        put(v, before);
        if (!hadSection && v.stage.hiddenSpots.n == 0 && v.stage.spotsRest.n == 0) v.stage.hasSpots = 0;
    }
    const char *label() const override { return text.c_str(); }

private:
    static void put(StageView &v, const std::string &json) {
        ExtJson &o = v.stage.spotsRest;
        if (o.t != 2) o.t = 2;
        if (json.empty()) {
            removeMemberOf(o, "prize");
            return;
        }
        std::string wrapped = "{\"v\": " + json + "}";
        ExtJson root = ExtJson();
        if (extJsonParse(reinterpret_cast<const uint8_t *>(wrapped.data()), wrapped.size(), &root) != 0) return;
        if (root.n == 1) {
            setMemberOf(o, "prize", root.v[0]);
            root.v[0] = ExtJson();
        }
        extJsonFree(&root);
    }
    std::string before, after;
    bool hadSection;
    std::string text;
};

std::string prizeObjectText(const ExtJson *prize) {
    if (prize == nullptr) return std::string();
    ExtJsonBuf b = {};
    extJsonPutValue(&b, prize, 0);
    std::string s = b.data != nullptr ? b.data : "";
    extJsonBufFree(&b);
    return s;
}

// Sets or takes out one in-memory file of the stage (the mask PNGs of the parts), then redraws the picture: a part that names the file is composed from its new bytes.
class StageFileCommand : public EditCommand {
public:
    StageFileCommand(std::string name, std::vector<uint8_t> before, std::vector<uint8_t> after, std::string label)
        : name(std::move(name)), before(std::move(before)), after(std::move(after)), text(std::move(label)) {}
    void apply(StageView &v) override { put(v, after); }
    void revert(StageView &v) override { put(v, before); }
    const char *label() const override { return text.c_str(); }

private:
    void put(StageView &v, const std::vector<uint8_t> &bytes) const {
        coreStageFileSet(&v.stage, name.c_str(), bytes.data(), bytes.size());
        stageBackgroundChanged(v);
    }
    std::string name;
    std::vector<uint8_t> before, after;
    std::string text;
};

} // namespace

std::unique_ptr<EditCommand> makeSetStageFileCommand(const StageView &v, const std::string &name, const std::vector<uint8_t> &bytes, const std::string &label) {
    if (v.readOnly || v.patch) return nullptr;
    const CoreStageFile *old = coreStageFileGet(&v.stage, name.c_str());
    std::vector<uint8_t> before;
    if (old != nullptr) before.assign(old->data, old->data + old->len);
    if (before == bytes) return nullptr;
    return std::unique_ptr<EditCommand>(new StageFileCommand(name, std::move(before), bytes, label));
}

std::unique_ptr<EditCommand> makeSetSpotPrizesCommand(const StageView &v, int table, const std::vector<PrizeRow> &rows) {
    if (v.readOnly || table < 0 || table > 1) return nullptr;
    const ExtJson *prize = extJsonGet(&v.stage.spotsRest, "prize");
    const std::string before = prizeObjectText(prize);
    // the new prize object: the old one with this table replaced (its place kept), the other table as it was
    ExtJson copy = ExtJson();
    copy.t = 2;
    if (prize != nullptr && prize->t == 2) cloneJson(copy, *prize);
    if (rows.empty() && table == 1) removeMemberOf(copy, kPrizeTable[table]);
    else {
        const std::string list = prizeTableText(rows);
        std::string wrapped = "{\"v\": " + list + "}";
        ExtJson root = ExtJson();
        if (extJsonParse(reinterpret_cast<const uint8_t *>(wrapped.data()), wrapped.size(), &root) == 0 && root.n == 1) {
            setMemberOf(copy, kPrizeTable[table], root.v[0]);
            root.v[0] = ExtJson();
        }
        extJsonFree(&root);
    }
    const std::string after = prize == nullptr && copy.n == 0 ? std::string() : prizeObjectText(&copy);
    extJsonFree(&copy);
    if (after == before) return nullptr;
    return std::unique_ptr<EditCommand>(new SpotPrizeCommand(before, after, v.stage.hasSpots != 0, table == 0 ? tr("edit the common prizes of the kick trees") : tr("edit the rare prizes of the kick trees")));
}

std::string stageAbout(const StageView &v) {
    const ExtJson *a = extJsonGet(v.patch ? &v.patchRaw : &v.stage.other, "about");
    return a != nullptr && a->t == 1 && a->str != nullptr ? a->str : "";
}

std::unique_ptr<EditCommand> makeSetStageAboutCommand(const StageView &v, const std::string &text) {
    if (v.readOnly || text == stageAbout(v)) return nullptr;
    return std::unique_ptr<EditCommand>(new StageAboutCommand(stageAbout(v), text));
}

std::string itemAbout(const CoreItem &item) {
    const ExtJson *a = extJsonGet(&item.rest, "about");
    return a != nullptr && a->t == 1 && a->str != nullptr ? a->str : "";
}

// ---- background parts --------------------------------------------------------------------------------------------

std::unique_ptr<EditCommand> makeAddBackgroundPartCommand(const StageView &v, int stage, int fx, int fy, int fw, int fh, int tx, int ty) {
    if (v.readOnly || v.patch || fw < 1 || fh < 1) return nullptr;
    const ExtJson *old = extJsonGet(&v.stage.other, "backgroundParts");
    if (old != nullptr && old->t != 4) return nullptr;
    char buf[160];
    std::snprintf(buf, sizeof buf, "{\"stage\": %d, \"from\": [%d, %d, %d, %d], \"to\": [%d, %d]}", stage, fx, fy, fw, fh, tx, ty);
    ExtJson list = ExtJson();
    list.t = 4;
    if (old != nullptr) cloneJson(list, *old);
    ExtJson part = ExtJson();
    const std::string wrapped = std::string("{\"v\": ") + buf + "}";
    ExtJson root = ExtJson();
    if (extJsonParse(reinterpret_cast<const uint8_t *>(wrapped.data()), wrapped.size(), &root) != 0 || root.n != 1) {
        extJsonFree(&root);
        extJsonFree(&list);
        return nullptr;
    }
    part = root.v[0];
    root.v[0] = ExtJson();
    extJsonFree(&root);
    ExtJson *nv = static_cast<ExtJson *>(std::realloc(list.v, sizeof(ExtJson) * static_cast<size_t>(list.n + 1)));
    if (nv == nullptr) {
        extJsonFree(&part);
        extJsonFree(&list);
        return nullptr;
    }
    list.v = nv;
    list.v[list.n++] = part;
    std::unique_ptr<EditCommand> c(new BackgroundPartsCommand(partsText(old), partsText(&list), trf("add background part %d", list.n)));
    extJsonFree(&list);
    return c;
}

std::unique_ptr<EditCommand> makeRemoveBackgroundPartCommand(const StageView &v, int index) {
    const ExtJson *old = extJsonGet(&v.stage.other, "backgroundParts");
    if (v.readOnly || v.patch || old == nullptr || old->t != 4 || index < 0 || index >= old->n) return nullptr;
    ExtJson list = ExtJson();
    cloneJson(list, *old);
    extJsonFree(&list.v[index]);
    std::memmove(&list.v[index], &list.v[index + 1], sizeof(ExtJson) * static_cast<size_t>(list.n - index - 1));
    list.n--;
    // an empty list is not kept: the stage has no parts
    std::unique_ptr<EditCommand> c(new BackgroundPartsCommand(partsText(old), list.n == 0 ? std::string() : partsText(&list), trf("remove background part %d", index + 1)));
    extJsonFree(&list);
    return c;
}

namespace {
std::string bgSpecText(const BgPartSpec &a) {
    char buf[200];
    std::string text;
    if (a.material.empty()) {
        std::snprintf(buf, sizeof buf, "{\"stage\": %d, \"from\": [%d, %d, %d, %d], \"to\": [%d, %d]", a.stage, a.fx, a.fy, a.fw, a.fh, a.tx, a.ty);
        text = buf;
    } else { // a material ref is "<mod>:<name>" of letters, digits, - and _: nothing to escape
        std::snprintf(buf, sizeof buf, "\", \"from\": [%d, %d, %d, %d], \"to\": [%d, %d]", a.fx, a.fy, a.fw, a.fh, a.tx, a.ty);
        text = "{\"material\": \"" + a.material + buf;
    }
    if (a.rx > 1 || a.ry > 1) {
        std::snprintf(buf, sizeof buf, ", \"repeat\": [%d, %d]", std::max(a.rx, 1), std::max(a.ry, 1));
        text += buf;
    }
    if (!a.mask.empty()) text += ", \"mask\": \"" + a.mask + "\""; // a file name of a-z, 0-9, - _ and .png: nothing to escape
    return text + "}";
}

// The list text `text` (an array) as a command from `before`, after the same parse check every parts command makes. Null when nothing changes or the text is not a list.
std::unique_ptr<EditCommand> bgPartsFromText(const std::string &before, std::string after, bool empty, const std::string &label) {
    if (empty) after.clear(); // an empty list is not kept
    if (after == before) return nullptr;
    if (!after.empty()) { // the text must parse as a list before it goes into the stage
        const std::string wrapped = "{\"v\": " + after + "}";
        ExtJson root = ExtJson();
        const bool ok = extJsonParse(reinterpret_cast<const uint8_t *>(wrapped.data()), wrapped.size(), &root) == 0 && root.n == 1 && root.v[0].t == 4;
        extJsonFree(&root);
        if (!ok) return nullptr;
    }
    return std::unique_ptr<EditCommand>(new BackgroundPartsCommand(before, after, label));
}
} // namespace

std::unique_ptr<EditCommand> makeBackgroundPartsCommand(const StageView &v, const std::vector<int> &drop, const std::vector<BgPartSpec> &added, const std::string &label) {
    if (v.readOnly || v.patch) return nullptr;
    const ExtJson *old = extJsonGet(&v.stage.other, "backgroundParts");
    if (old != nullptr && old->t != 4) return nullptr;
    const int oldN = old != nullptr ? old->n : 0;
    for (size_t i = 0; i < drop.size(); i++)
        if (drop[i] < 0 || drop[i] >= oldN || (i > 0 && drop[i] <= drop[i - 1])) return nullptr;
    if (drop.empty() && added.empty()) return nullptr;
    std::string text = "[";
    bool first = true;
    for (int i = 0; i < oldN; i++) { // the entries that stay keep their own text (members the Studio does not know are not lost)
        if (std::find(drop.begin(), drop.end(), i) != drop.end()) continue;
        text += (first ? "" : ", ") + partsText(&old->v[i]);
        first = false;
    }
    for (const BgPartSpec &a : added) {
        text += (first ? "" : ", ") + bgSpecText(a);
        first = false;
    }
    text += "]";
    return bgPartsFromText(partsText(old), text, first, label);
}

std::unique_ptr<EditCommand> makeBackgroundPartsSpliceCommand(const StageView &v, const std::map<int, std::vector<BgPartSpec>> &replace, const std::string &label) {
    if (v.readOnly || v.patch || replace.empty()) return nullptr;
    const ExtJson *old = extJsonGet(&v.stage.other, "backgroundParts");
    if (old == nullptr || old->t != 4) return nullptr;
    for (const auto &r : replace)
        if (r.first < 0 || r.first >= old->n) return nullptr;
    std::string text = "[";
    bool first = true;
    for (int i = 0; i < old->n; i++) {
        const auto r = replace.find(i);
        if (r == replace.end()) {
            text += (first ? "" : ", ") + partsText(&old->v[i]);
            first = false;
            continue;
        }
        for (const BgPartSpec &a : r->second) { // in the place of the entry: the drawing order stays
            text += (first ? "" : ", ") + bgSpecText(a);
            first = false;
        }
    }
    text += "]";
    return bgPartsFromText(partsText(old), text, first, label);
}

std::unique_ptr<EditCommand> makeSetStageMemberCommand(const StageView &v, const char *key, const std::string &json, const std::string &label) {
    if (v.readOnly || v.patch) return nullptr;
    return std::unique_ptr<EditCommand>(new StageMemberCommand(key, partsText(extJsonGet(&v.stage.other, key)), json, label));
}
