// The materials library; see material_library.h.
#include "material_library.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

#include "i18n.h"

extern "C" {
#include "../core/stage.h"
#include "../shim/mods.h"
#include "../shim/port_paths.h"
}

namespace fs = std::filesystem;

const char *const kMaterialLibrary = "studio-materials";

namespace {

int gRevision = 1;

std::vector<uint8_t> readBytes(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

bool writeBytes(const fs::path &p, const std::vector<uint8_t> &bytes) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    f.close();
    return static_cast<bool>(f);
}

// The folder of the materials of `owner` (the library's name or a mod's), "" when unknown.
fs::path materialsFolder(const std::string &owner) {
    const std::string dir = artModDir(owner);
    return dir.empty() ? fs::path() : fs::path(dir) / "materials";
}

bool findMaterial(const std::vector<ArtMaterial> &list, const std::string &name, ArtMaterial &out) {
    for (const ArtMaterial &m : list)
        if (m.name == name) {
            out = m;
            return true;
        }
    return false;
}

// The same picture and the same floor: a copy of a library material in a mod.
bool sameMaterial(const std::string &ownerA, const ArtMaterial &a, const std::string &ownerB, const ArtMaterial &b) {
    if (a.floor != b.floor) return false;
    const fs::path fa = materialsFolder(ownerA) / (a.name + ".png"), fb = materialsFolder(ownerB) / (b.name + ".png");
    return !fa.empty() && !fb.empty() && readBytes(fa) == readBytes(fb);
}

std::string sanitize(const std::string &stem) {
    std::string id;
    for (const unsigned char c : stem) {
        if (std::isalnum(c) != 0) id += static_cast<char>(std::tolower(c));
        else if (!id.empty() && id.back() != '-') id += '-';
    }
    while (!id.empty() && id.back() == '-') id.pop_back();
    if (id.size() > 40) id.resize(40);
    return id.empty() ? "material" : id;
}

std::string uniqueAmong(const std::string &base, const std::vector<ArtMaterial> &taken) {
    std::string out = base;
    for (int n = 2;; n++) {
        ArtMaterial dummy;
        if (!findMaterial(taken, out, dummy)) return out;
        out = base + "-" + std::to_string(n);
    }
}

// The text of a stage's file names `ref` between quotes.
bool stageNames(const fs::path &stageJson, const std::string &ref) {
    const std::vector<uint8_t> b = readBytes(stageJson);
    const std::string text(b.begin(), b.end());
    return text.find("\"" + ref + "\"") != std::string::npos;
}

void usesInMod(const std::string &mod, const std::string &modDir, const std::vector<std::string> &refs, std::vector<std::string> &out) {
    std::error_code ec;
    for (const auto &e : fs::directory_iterator(fs::path(modDir) / "stages", ec)) {
        if (!e.is_directory(ec)) continue;
        for (const std::string &ref : refs)
            if (stageNames(e.path() / "stage.json", ref)) {
                out.push_back(mod + ":" + e.path().filename().string());
                break;
            }
    }
}

} // namespace

std::string materialLibraryDir() {
    const char *base = portPathsBase();
    return base != nullptr && base[0] != '\0' ? std::string(base) + "/" + kMaterialLibrary : std::string();
}

bool materialRefIsLibrary(const std::string &ref) { return ref.compare(0, std::string(kMaterialLibrary).size() + 1, std::string(kMaterialLibrary) + ":") == 0; }

const std::vector<std::string> &materialCategories() {
    static const std::vector<std::string> c = {"grass", "dirt", "stone", "wood", "water", "other"};
    return c;
}

const char *materialCategoryLabel(const std::string &id) {
    if (id == "grass") return TR_NOOP("Grass");
    if (id == "dirt") return TR_NOOP("Dirt");
    if (id == "stone") return TR_NOOP("Stone");
    if (id == "wood") return TR_NOOP("Wood");
    if (id == "water") return TR_NOOP("Water");
    return TR_NOOP("Other");
}

std::string materialCategoryOf(const ArtMaterial &m) {
    const std::vector<std::string> &all = materialCategories();
    return std::find(all.begin(), all.end(), m.category) != all.end() ? m.category : "other";
}

int materialsRevision() { return gRevision; }
void materialsChanged() { gRevision++; }

const std::vector<MaterialEntry> &materialEntries(const std::string &mod) {
    static std::map<std::string, std::pair<int, std::vector<MaterialEntry>>> cache;
    std::pair<int, std::vector<MaterialEntry>> &c = cache[mod];
    if (c.first == gRevision) return c.second;
    c.first = gRevision;
    c.second.clear();
    const std::vector<ArtMaterial> own = mod.empty() || mod == kMaterialLibrary ? std::vector<ArtMaterial>() : artMaterialsOf(mod);
    for (const ArtMaterial &m : artMaterialsOf(kMaterialLibrary)) {
        MaterialEntry e;
        e.m = m;
        e.library = true;
        ArtMaterial copy;
        e.inMod = findMaterial(own, m.name, copy) && sameMaterial(kMaterialLibrary, m, mod, copy);
        c.second.push_back(e);
    }
    for (const ArtMaterial &m : own) {
        bool isCopy = false;
        for (const MaterialEntry &e : c.second) isCopy = isCopy || (e.library && e.inMod && e.m.name == m.name);
        if (isCopy) continue; // the library's entry already says "in this mod"
        MaterialEntry e;
        e.m = m;
        e.inMod = true;
        c.second.push_back(e);
    }
    return c.second;
}

std::string materialJson(int floor, const std::string &category, const std::string &about) {
    auto quoted = [](const std::string &t) {
        std::string s = "\"";
        for (const char c : t) {
            if (c == '"' || c == '\\') s += '\\';
            s += static_cast<unsigned char>(c) < 32 ? ' ' : c;
        }
        return s + "\"";
    };
    std::string json = "{\"floor\": " + std::to_string(floor);
    if (!category.empty()) json += ", \"category\": " + quoted(category);
    if (!about.empty()) json += ", \"about\": " + quoted(about);
    return json + "}\n";
}

std::string materialSuggestName(const std::string &file) {
    return uniqueAmong(sanitize(fs::path(file).stem().string()), artMaterialsOf(kMaterialLibrary));
}

bool materialNameFree(const std::string &mod, const std::string &name) {
    ArtMaterial dummy;
    return !findMaterial(artMaterialsOf(mod), name, dummy);
}

bool materialPlaceInMod(const std::string &mod, const std::string &libRef, std::string &outRef, std::string &why) {
    const std::string modDir = artModDir(mod);
    if (modDir.empty()) {
        why = tr("The mod of this stage is not in the mods folder.");
        return false;
    }
    const std::string name = libRef.substr(libRef.find(':') + 1);
    ArtMaterial lib;
    if (!findMaterial(artMaterialsOf(kMaterialLibrary), name, lib) || lib.size == 0) {
        why = trf("The material \"%s\" is not in your library any more.", name.c_str());
        return false;
    }
    const std::vector<ArtMaterial> own = artMaterialsOf(mod);
    const fs::path from = materialsFolder(kMaterialLibrary), to = fs::path(modDir) / "materials";
    const std::string folder = fs::path(modDir).filename().string();
    for (int n = 1;; n++) {
        const std::string cand = n == 1 ? name : name + "-" + std::to_string(n);
        ArtMaterial there;
        if (findMaterial(own, cand, there)) {
            if (!sameMaterial(kMaterialLibrary, lib, mod, there)) continue; // another picture with that name: the next name
        } else if (fs::exists(to / (cand + ".png"))) {
            continue; // a PNG the game's reader does not take as a material still holds the name
        } else {
            if (!writeBytes(to / (cand + ".png"), readBytes(from / (name + ".png"))) || !writeBytes(to / (cand + ".json"), readBytes(from / (name + ".json")))) {
                why = trf("could not write %s", (to / (cand + ".png")).string().c_str());
                return false;
            }
            materialsChanged();
        }
        outRef = folder + ":" + cand;
        return true;
    }
}

bool materialSetMeta(const std::string &owner, const std::string &name, int floor, const std::string &category, std::string &why) {
    ArtMaterial m;
    const fs::path dir = materialsFolder(owner);
    if (dir.empty() || !findMaterial(artMaterialsOf(owner), name, m)) {
        why = trf("The material \"%s\" is not there any more.", name.c_str());
        return false;
    }
    if (!coreMaterialFloorOk(floor)) {
        why = trf("The floor value %d is not one the floor uses: 0 closed, 1 flat, 2 to 7 or 16 to 23 ramps.", floor);
        return false;
    }
    const std::string json = materialJson(floor, category, m.about);
    if (!writeBytes(dir / (name + ".json"), std::vector<uint8_t>(json.begin(), json.end()))) {
        why = trf("could not write %s", (dir / (name + ".json")).string().c_str());
        return false;
    }
    materialsChanged();
    return true;
}

bool materialDelete(const std::string &owner, const std::string &name, std::string &why) {
    const fs::path dir = materialsFolder(owner);
    ArtMaterial m;
    if (dir.empty() || !findMaterial(artMaterialsOf(owner), name, m)) {
        why = trf("The material \"%s\" is not there any more.", name.c_str());
        return false;
    }
    std::error_code ec;
    fs::remove(dir / (name + ".png"), ec);
    fs::remove(dir / (name + ".json"), ec);
    materialsChanged();
    return true;
}

bool materialRenameLibrary(const std::string &name, const std::string &newName, std::string &why) {
    const fs::path dir = materialsFolder(kMaterialLibrary);
    ArtMaterial m;
    if (dir.empty() || !findMaterial(artMaterialsOf(kMaterialLibrary), name, m)) {
        why = trf("The material \"%s\" is not there any more.", name.c_str());
        return false;
    }
    if (newName == name) return true;
    const std::string ref = std::string(kMaterialLibrary) + ":" + newName;
    if (newName.empty() || !coreMaterialRefOk(ref.c_str())) {
        why = tr("A material's name has letters, digits, - and _ only.");
        return false;
    }
    if (!materialNameFree(kMaterialLibrary, newName)) {
        why = trf("There is already a material called \"%s\" in your library.", newName.c_str());
        return false;
    }
    std::error_code ec;
    fs::rename(dir / (name + ".png"), dir / (newName + ".png"), ec);
    if (!ec) fs::rename(dir / (name + ".json"), dir / (newName + ".json"), ec);
    if (ec) {
        why = trf("could not write %s", (dir / (newName + ".png")).string().c_str());
        return false;
    }
    materialsChanged();
    return true;
}

std::vector<std::string> materialUses(const std::string &owner, const std::string &name) {
    std::vector<std::string> out;
    ArtMaterial m;
    if (owner != kMaterialLibrary) {
        const std::string dir = artModDir(owner);
        if (!dir.empty()) usesInMod(owner, dir, {fs::path(dir).filename().string() + ":" + name}, out);
        return out;
    }
    if (!findMaterial(artMaterialsOf(kMaterialLibrary), name, m)) return out;
    for (int i = 0; i < modsReportCount(); i++) {
        const ModsReport *r = modsReportAt(i);
        if (r == nullptr || r->dir[0] == '\0') continue;
        std::vector<std::string> refs;
        for (const ArtMaterial &c : artMaterialsOf(r->name))
            if (sameMaterial(kMaterialLibrary, m, r->name, c)) refs.push_back(c.ref);
        if (!refs.empty()) usesInMod(r->name, r->dir, refs, out);
    }
    return out;
}
