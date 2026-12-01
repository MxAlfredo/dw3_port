// The headless proof of the menu and Problems fixes (W31b); see smoke_menus.h.
#include "smoke_menus.h"

#include <cstdio>
#include <cstring>

#include "behaviour.h"
#include "behaviour_ui.h"
#include "help_menu.h"
#include "i18n.h"
#include "pieces.h"
#include "problems_panel.h"

namespace {

bool fail(std::string &err, const std::string &why) {
    err = why;
    return false;
}

ModsReport reportWith(int status, int byUser, const char *reason) {
    ModsReport r;
    std::memset(&r, 0, sizeof r);
    std::snprintf(r.name, sizeof r.name, "betamon-pack");
    r.status = status;
    r.byUser = byUser;
    std::snprintf(r.reason, sizeof r.reason, "%s", reason);
    return r;
}

bool hasLoaderJargon(const std::string &s) { return s.find("settings.ini") != std::string::npos || s.find("[mods]") != std::string::npos || s.find("mod.json:") != std::string::npos; }

} // namespace

bool runMenusTest(std::string &err) {
    const StudioLang before = i18nLanguage();
    i18nSetLanguage(StudioLang::Spanish);

    // 2. the loader's lines in the modder's language
    const struct { ModsReport r; const char *wantPart; } lines[] = {
        {reportWith(MODS_REP_DISABLED, 1, "turned off in the [mods] disabled line of settings.ini"), "desactivado"},
        {reportWith(MODS_REP_DISABLED, 0, "requires training-field>=2, not installed or not active"), "Necesita training-field>=2"},
        {reportWith(MODS_REP_DISABLED, 0, "requires other, which is disabled"), "Necesita other"},
        {reportWith(MODS_REP_DISABLED, 0, "requires other>=2, found 1.0.0"), "1.0.0"},
        {reportWith(MODS_REP_DISABLED, 0, "needs port >=9.0, this is 2.1.0"), ">=9.0"},
        {reportWith(MODS_REP_NOT_LISTED, 0, "not in the [mods] order of settings.ini"), "orden de carga"},
        {reportWith(MODS_REP_MISSING, 0, "listed in the [mods] order but not installed"), "no está instalado"},
        {reportWith(MODS_REP_REJECTED, 0, "no readable mod.json"), "mod.json"},
    };
    for (const auto &l : lines) {
        const std::string text = modReportText(l.r);
        if (text.empty() || text == l.r.reason || text.find(l.wantPart) == std::string::npos || (std::strstr(l.r.reason, "[mods]") != nullptr && hasLoaderJargon(text)))
            return fail(err, std::string("the loader line \"") + l.r.reason + "\" reads as \"" + text + "\" in Spanish");
    }
    if (!modReportText(reportWith(MODS_REP_ACTIVE, 0, "")).empty()) return fail(err, "an active mod has a problem line");
    i18nSetLanguage(StudioLang::English);
    if (modReportText(reportWith(MODS_REP_DISABLED, 1, "turned off in the [mods] disabled line of settings.ini")) != "The mod is turned off.") return fail(err, "the English line is not the English text");
    i18nSetLanguage(StudioLang::Spanish);
    std::printf("studio: menus: %zu loader lines localised (no settings.ini / [mods] in the Spanish text)\n", sizeof lines / sizeof lines[0]);

    // 8. a stage object that is a catalogue piece reads as that piece
    const PieceDef *tower = pieceFind("launch-tower");
    if (tower == nullptr || tower->objects.empty()) return fail(err, "the starter catalogue has no launch-tower piece with an object");
    const PieceObject &po = tower->objects[0];
    if (pieceNameForObject(po.sheet, po.frame) != pieceName(*tower)) return fail(err, "the object of the launch tower is not named by its piece: \"" + pieceNameForObject(po.sheet, po.frame) + "\"");
    if (!pieceNameForObject(po.sheet, 987654).empty() || !pieceNameForObject(1, -1).empty()) return fail(err, "an unknown sheet and frame got a piece name");
    std::printf("studio: menus: object sheet %d frame %d is named \"%s\"\n", po.sheet, po.frame, pieceNameForObject(po.sheet, po.frame).c_str());

    // 9. a behaviour row names the item, never the key
    {
        Row row;
        Arg kind, item, value;
        kind.s = "item";
        item.s = "dw3:item/5";
        value.num = true;
        value.n = 1;
        row.a = {kind, item, value};
        std::string title;
        for (const RefEntry &e : itemEntries())
            if (e.key == "dw3:item/5") title = e.title;
        const std::string text = talkRulesText({row}, true);
        if (!title.empty() && (text.find("dw3:item/5") != std::string::npos || text.find(title) == std::string::npos)) return fail(err, "the row reads \"" + text + "\", not with the item's name \"" + title + "\"");
        // a number written for an item is named too, and a text that names nothing stays as written
        Row bare = row;
        bare.a[1].s.clear();
        bare.a[1].num = true;
        bare.a[1].n = 5;
        if (!title.empty() && talkRulesText({bare}, true).find(title) == std::string::npos) return fail(err, "an item written as a number is not named");
        Row mine = row;
        mine.a[1].s = "no-such-mod:thing";
        if (talkRulesText({mine}, true).find("no-such-mod:thing") == std::string::npos) return fail(err, "an unknown key was dropped from the row");
        std::printf("studio: menus: row \"%s\" (item 5 is \"%s\"%s)\n", text.c_str(), title.c_str(), title.empty() ? ", no exported data: not checked" : "");
    }

    // 10. the Help menu's content
    const std::vector<ShortcutRow> keys = helpShortcutRows();
    bool save = false, test = false, tools = false;
    for (const ShortcutRow &k : keys) {
        save = save || k.keys == "Ctrl+S";
        test = test || k.keys == "F5";
        tools = tools || k.keys == "V";
    }
    if (!save || !test || !tools || keys.size() < 15) return fail(err, "the shortcuts window lacks Ctrl+S, F5 or the tool letters");
    const std::string es = helpGuideFile(StudioLang::Spanish, ""), en = helpGuideFile(StudioLang::English, "");
    if (es.empty() || en.empty() || es.find("README.md") == std::string::npos || en.find("README.en.md") == std::string::npos) return fail(err, "the modding guide is not found (run from the repository root)");
    if (helpVersionLine().find("2.") == std::string::npos) return fail(err, "the About line has no version: " + helpVersionLine());
    std::printf("studio: menus: %zu shortcut rows; guide %s / %s; %s\n", keys.size(), es.c_str(), en.c_str(), helpVersionLine().c_str());

    i18nSetLanguage(before);
    return true;
}
