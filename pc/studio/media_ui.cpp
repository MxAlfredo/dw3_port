// The Texts and sounds window; see media_ui.h.
#include "media_ui.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <set>

#include "audio_model.h"
#include "game_texts.h"
#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "records_model.h"
#include "stage_browser.h"
#include "talk_text.h"
#include "theme.h"
#include "ui_widgets.h"
#include "file_dialog.h"

namespace fs = std::filesystem;

namespace {

std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool hasWords(const std::string &hay, const char *query) {
    const std::string h = lower(hay);
    std::string q = lower(query), w;
    size_t i = 0;
    while (i < q.size()) {
        while (i < q.size() && q[i] == ' ') i++;
        w.clear();
        while (i < q.size() && q[i] != ' ') w += q[i++];
        if (!w.empty() && h.find(w) == std::string::npos) return false;
    }
    return true;
}

struct TextState {
    GameTexts doc;
    int lang = 0, file = -1, sel = -1, bufFor = -2;
    int pendingLang = -1, pendingFile = -2;      // a switch waiting for the answer about unsaved lines
    char fileSearch[48] = "", search[96] = "", buf[8192] = "";
    bool onlyChanged = false, dirty = true;
    std::vector<int> visible;
    std::set<int> modHas;                        // files the mod has in this language
    std::string message, openedMod;
    bool messageOk = true;
    std::vector<std::string> problems;
};

struct AudioState {
    std::string bank, itemFile;
    char bankSearch[48] = "", search[96] = "";
    bool onlyMine = false;
    std::vector<SoundItem> items;
    int sel = -1;
    std::string pickPath;
    SoundCheck pick;
    bool havePick = false;
    std::string message;
    bool messageOk = true;
    std::vector<std::string> banks;
};

struct MovieState {
    int sel = 0;
    std::string pickPath;
    MovieCheck pick;
    bool havePick = false;
    std::string message;
    bool messageOk = true;
};

struct State {
    bool want = false, open = false;
    MediaTab wantTab = MediaTab::Texts;
    int forceTab = -1;
    std::string mod;
    TextState text;
    AudioState audio;
    MovieState movie;
} S;

// ---- texts ----

int defaultLang() { return i18nLanguage() == StudioLang::Spanish ? 4 : 0; }

void refreshModFiles(TextState &t) {
    t.modHas.clear();
    const std::string dir = S.mod.empty() ? "" : recordModDir(S.mod);
    if (dir.empty()) return;
    std::error_code ec;
    std::set<std::string> names;
    for (const auto &e : fs::directory_iterator(fs::path(dir) / "text" / gameTextLangCode(t.lang), ec)) names.insert(lower(e.path().filename().string()));
    for (int k = 0; k < gameTextFiles(); k++)
        if (names.count(lower(fs::path(gameTextRel(t.lang, k)).filename().string())) != 0) t.modHas.insert(k);
}

void openText(int lang, int file) {
    TextState &t = S.text;
    t.openedMod = S.mod;
    t.lang = lang;
    t.file = file;
    t.sel = -1;
    t.bufFor = -2;
    t.dirty = true;
    t.message.clear();
    t.problems.clear();
    refreshModFiles(t);
    if (file < 0) {
        t.doc.close();
        return;
    }
    std::string why;
    if (!t.doc.open(S.mod, lang, file, why)) {
        t.message = why;
        t.messageOk = false;
    }
}

void trySwitch(int lang, int file) {
    TextState &t = S.text;
    if (t.doc.isOpen() && t.doc.changed()) {
        t.pendingLang = lang;
        t.pendingFile = file;
        return;
    }
    openText(lang, file);
}

void rebuildVisible() {
    TextState &t = S.text;
    t.dirty = false;
    t.visible.clear();
    if (!t.doc.isOpen()) return;
    for (int i = 0; i < t.doc.count(); i++) {
        if (t.onlyChanged && !t.doc.at(i).has) continue;
        if (!t.doc.matches(i, t.search)) continue;
        t.visible.push_back(i);
    }
}

// Words and chips on lines that wrap at `width`; a line break chip starts a new row.
void drawChips(const std::vector<TextChip> &chips, float width) {
    const float gap = ImGui::CalcTextSize(" ").x;
    float x = 0;
    bool first = true;
    auto place = [&](float w) {
        if (!first && x + gap + w <= width) {
            ImGui::SameLine(0, gap);
            x += gap + w;
        } else {
            x = w;
        }
        first = false;
    };
    for (const TextChip &c : chips) {
        if (c.code) {
            const float w = ImGui::CalcTextSize(c.text.c_str()).x + ImGui::GetFontSize();
            place(w);
            uiBadge(c.text.c_str(), c.text == "\\n" ? themeTextMuted() : themeInfo());
            if (ImGui::IsItemHovered() && !c.tip.empty()) uiTooltipText(c.tip.c_str());
            if (c.text == "\\n") first = true; // the next piece starts a new row
            continue;
        }
        size_t i = 0;
        while (i < c.text.size()) {
            while (i < c.text.size() && c.text[i] == ' ') i++;
            size_t j = c.text.find(' ', i);
            if (j == std::string::npos) j = c.text.size();
            if (j == i) break;
            const std::string word = c.text.substr(i, j - i);
            place(ImGui::CalcTextSize(word.c_str()).x);
            ImGui::TextUnformatted(word.c_str());
            i = j;
        }
    }
    if (chips.empty()) ImGui::TextDisabled("%s", tr("(empty)"));
}

const char *boxWord(TextFit::Kind k) {
    switch (k) {
    case TextFit::OneLine: return tr("one-line box");
    case TextFit::TalkBox: return tr("talk box");
    case TextFit::MessageBox: return tr("message box");
    default: return tr("no known box");
    }
}

void drawFit(const TextFit &f) {
    if (f.measured) {
        std::string line = trf("Widest line: %d px", f.px);
        if (f.budget > 0) line += " / " + trf("%d px", f.budget);
        line += "  (" + std::string(boxWord(f.kind)) + ")";
        ImGui::TextColored(f.ok ? themeOk() : themeError(), "%s %s", f.ok ? ICON_CHECK : ICON_CIRCLE_ALERT, line.c_str());
    }
    if (!f.note.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, f.ok ? themeTextMuted() : themeError());
        ImGui::TextWrapped("%s", f.note.c_str());
        ImGui::PopStyleColor();
    }
}

void insertCode(TextState &t, const char *code) {
    if (std::strlen(t.buf) + std::strlen(code) + 1 >= sizeof t.buf) return;
    std::strcat(t.buf, code);
    t.doc.set(t.sel, t.buf);
    t.dirty = true;
}

void drawEntryEditor(TextState &t, float em) {
    if (t.sel < 0 || t.sel >= t.doc.count()) {
        ImGui::TextDisabled("%s", tr("Pick a line above to read it and write yours."));
        return;
    }
    if (t.bufFor != t.sel) {
        std::snprintf(t.buf, sizeof t.buf, "%s", t.doc.shown(t.sel).c_str());
        t.bufFor = t.sel;
    }
    const GameTexts::Entry &e = t.doc.at(t.sel);
    ImGui::TextColored(themeText(), "%s %s", gameTextTitle(gameTextBase(t.doc.file())).c_str(), (t.doc.label(t.sel) == t.doc.numbers(t.sel) ? std::string(tr("line")) + " " + t.doc.label(t.sel) : t.doc.label(t.sel)).c_str());
    if (ImGui::IsItemHovered()) uiTooltipText(t.doc.numbers(t.sel).c_str());
    const float width = ImGui::GetContentRegionAvail().x - em * 2;
    ImGui::TextColored(themeTextMuted(), "%s", (std::string(tr("The game's text")) + " - " + gameTextLangLabel(t.lang)).c_str());
    ImGui::PushID("orig");
    drawChips(textChips(e.original), width);
    ImGui::PopID();
    ImGui::Spacing();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Your text"));
    ImGui::BeginDisabled(S.mod.empty());
    if (ImGui::InputTextMultiline("##modtext", t.buf, sizeof t.buf, ImVec2(-1, ImGui::GetTextLineHeight() * 3.6f))) {
        t.doc.set(t.sel, t.buf);
        t.dirty = true;
        t.message.clear();
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Write the line as the game shows it. {pagina}, {fin}, {hablante} and the codes in braces are control codes: keep them where the game has them. Leave it equal to the game's text to keep the original."));
    struct Code { const char *label, *code, *tip; };
    const Code codes[] = {
        {TR_NOOP("+ page"), "{pagina}", TR_NOOP("Adds {pagina} at the end: waits for a button, then starts a new page.")},
        {TR_NOOP("+ end"), "{fin}", TR_NOOP("Adds {fin} at the end: the text is over; it waits for a button and closes the box.")},
        {TR_NOOP("+ speaker"), "{hablante}", TR_NOOP("Adds {hablante}: put the speaker's name between two of these at the start of a line.")},
        {TR_NOOP("+ line break"), "\n", TR_NOOP("Adds a line break: the next words start a new line of the box.")},
    };
    ImGui::BeginDisabled(S.mod.empty());
    for (size_t i = 0; i < 4; i++) {
        if (i > 0) ImGui::SameLine();
        if (ImGui::SmallButton((std::string(tr(codes[i].label)) + "###code" + std::to_string(i)).c_str())) insertCode(t, codes[i].code);
        if (ImGui::IsItemHovered()) uiTooltipText(tr(codes[i].tip));
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(!e.has);
    if (ImGui::SmallButton((std::string(ICON_UNDO_2 "  ") + tr("Back to the game's text") + "###revert").c_str())) {
        t.doc.revert(t.sel);
        t.bufFor = -2;
        t.dirty = true;
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    if (e.has) {
        ImGui::TextColored(themeTextMuted(), "%s", tr("What it looks like"));
        ImGui::PushID("mod");
        drawChips(textChips(e.mod), width);
        ImGui::PopID();
    }
    drawFit(t.doc.fit(t.sel));
}

void drawTextsTab() {
    TextState &t = S.text;
    const float em = ImGui::GetFontSize();
    // the language
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(themeTextMuted(), "%s", tr("Language"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(em * 14);
    if (ImGui::BeginCombo("##textlang", gameTextLangLabel(t.lang).c_str())) {
        for (int l = 0; l < kGameTextLangs; l++)
            if (ImGui::Selectable(gameTextLangLabel(l).c_str(), l == t.lang) && l != t.lang) trySwitch(l, t.file);
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    uiHelpMarker(tr("These are the languages the game reads from a mod. The Spanish file serves both Spanish variants of the game (Spain and Latin America): a mod's Spanish text wins over the Latin American overlay too."));
    if (S.mod.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(themeError(), "%s", tr("Select a mod in the Mods panel first: the texts are written into it."));
    }
    if (t.pendingFile != -2) { // unsaved lines
        ImGui::TextColored(themeWarn(), "%s %s", ICON_TRIANGLE_ALERT, tr("This file has lines you did not save."));
        ImGui::SameLine();
        if (ImGui::SmallButton(trId("Save and switch"))) {
            std::string why;
            if (t.doc.save(why)) {
                const int l = t.pendingLang, f = t.pendingFile;
                t.pendingFile = -2;
                openText(l, f);
            } else {
                t.message = why;
                t.messageOk = false;
                t.pendingFile = -2;
            }
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(trId("Discard and switch"))) {
            const int l = t.pendingLang, f = t.pendingFile;
            t.pendingFile = -2;
            openText(l, f);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(trId("Cancel"))) t.pendingFile = -2;
    }
    const float footer = ImGui::GetStyle().ItemSpacing.y;
    const float height = std::max(em * 10, ImGui::GetContentRegionAvail().y - footer);
    // the files
    ImGui::BeginChild("##textfiles", ImVec2(em * 13, height), true);
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##filesearch", (std::string(ICON_SEARCH "  ") + tr("Find a file")).c_str(), t.fileSearch, sizeof t.fileSearch);
    for (int k = 0; k < gameTextFiles(); k++) {
        const std::string base = gameTextBase(k);
        const std::string title = gameTextTitle(base);
        if (t.fileSearch[0] != '\0' && !hasWords(title + " " + base, t.fileSearch)) continue;
        const bool mine = t.modHas.count(k) != 0;
        const std::string label = (mine ? "* " : "  ") + title + "###file" + std::to_string(k);
        ImGui::PushStyleColor(ImGuiCol_Text, mine ? themeOk() : themeText());
        if (ImGui::Selectable(label.c_str(), k == t.file) && k != t.file) trySwitch(t.lang, k);
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) uiTooltipText(((mine ? tr("The mod has a file for this text.") : tr("The game's text file; the mod does not change it yet.")) + std::string("\n") + trf("File: %s", base.c_str())).c_str());
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##textlines", ImVec2(0, height), false);
    if (t.file < 0 || !t.doc.isOpen()) {
        if (!t.message.empty() && !t.messageOk) ImGui::TextColored(themeError(), "%s", t.message.c_str());
        else uiEmptyHint(ICON_PENCIL, tr("Pick a text file on the left to read its lines."));
        ImGui::EndChild();
        return;
    }
    if (t.dirty) rebuildVisible();
    ImGui::TextColored(themeText(), "%s", trf("%s: %d lines, %d changed by the mod", gameTextTitle(gameTextBase(t.file)).c_str(), t.doc.count(), t.doc.overrides()).c_str());
    ImGui::SameLine();
    ImGui::BeginDisabled(!t.doc.changed() || S.mod.empty());
    if (ImGui::Button((std::string(ICON_SAVE "  ") + tr("Save the texts") + "###textsave").c_str())) {
        std::string why;
        t.messageOk = t.doc.save(why);
        if (t.messageOk) {
            t.message = trf("Written: %s", t.doc.path().c_str());
            t.problems = t.doc.problems();
            refreshModFiles(t);
        } else {
            t.message = why;
        }
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Writes only the lines you changed into the mod's text file (format overlay-v1), then reads the file back with the game's own reader and encoder."));
    if (!t.message.empty()) ImGui::TextColored(t.messageOk ? themeOk() : themeError(), "%s", t.message.c_str());
    else if (t.doc.changed()) ImGui::TextColored(themeWarn(), "%s", tr("Edited, not saved"));
    for (const std::string &p : t.problems) ImGui::TextColored(themeError(), "%s %s", ICON_CIRCLE_ALERT, p.c_str());
    if (t.messageOk && !t.message.empty() && t.problems.empty() && t.doc.verified()) ImGui::TextColored(themeTextMuted(), "%s", tr("Read back with the game's reader and encoder: every line is accepted."));
    ImGui::SetNextItemWidth(em * 18);
    if (ImGui::InputTextWithHint("##linesearch", (std::string(ICON_SEARCH "  ") + tr("Search the lines")).c_str(), t.search, sizeof t.search)) t.dirty = true;
    ImGui::SameLine();
    if (ImGui::Checkbox(trId("Only the mod's lines"), &t.onlyChanged)) t.dirty = true;
    ImGui::SameLine();
    ImGui::TextDisabled("%s", trf("%d results", static_cast<int>(t.visible.size())).c_str());
    const float listH = em * 5.2f;
    ImGui::BeginChild("##linelist", ImVec2(0, listH), true);
    ImGuiListClipper clip;
    clip.Begin(static_cast<int>(t.visible.size()));
    while (clip.Step()) {
        for (int r = clip.DisplayStart; r < clip.DisplayEnd; r++) {
            const int i = t.visible[static_cast<size_t>(r)];
            const GameTexts::Entry &e = t.doc.at(i);
            std::string words = talkWords(t.doc.shown(i), 90);
            if (words.empty()) words = "...";
            const std::string label = std::string(e.has ? "* " : "  ") + t.doc.label(i) + "   " + words + "###line" + std::to_string(i);
            ImGui::PushStyleColor(ImGuiCol_Text, e.has ? themeOk() : themeText());
            if (ImGui::Selectable(label.c_str(), i == t.sel)) {
                t.sel = i;
                t.message.clear();
            }
            if (ImGui::IsItemHovered()) uiTooltipText(t.doc.numbers(i).c_str());
            ImGui::PopStyleColor();
        }
    }
    ImGui::EndChild();
    drawEntryEditor(t, em);
    ImGui::EndChild();
}

// ---- audio ----

void openBank(const std::string &bank) {
    AudioState &a = S.audio;
    a.bank = bank;
    a.items = bank.empty() ? std::vector<SoundItem>() : soundItems(bank);
    a.sel = -1;
    a.havePick = false;
    a.pickPath.clear();
    a.message.clear();
    soundPreviewStop();
    for (size_t i = 0; i < a.items.size(); i++)
        if (a.items[i].file == a.itemFile) a.sel = static_cast<int>(i);
}

void takeWav(AudioState &a, const std::string &chosen) {
    a.pickPath = chosen;
    a.pick = soundCheck(a.pickPath, a.sel >= 0 && a.items[static_cast<size_t>(a.sel)].song);
    a.havePick = true;
    a.message.clear();
}

// `a` is the Studio's own audio state (S.audio): it outlives the picker
void pickWav(AudioState &a) {
    FileDialogRequest req;
    req.title = tr("Choose a sound");
    req.patterns = {"*.wav"};
    req.description = tr("WAV sound (.wav)");
    fileDialogOpen(req, [&a](const std::string &path) { takeWav(a, path); });
}

void drawAudioTab() {
    AudioState &a = S.audio;
    const float em = ImGui::GetFontSize();
    if (a.banks.empty()) a.banks = soundBanks();
    soundPreviewPump();
    if (a.banks.empty()) {
        uiEmptyHint(ICON_WAVES, tr("The game's sounds are not exported. Export the game's data first (File > Export the game's data...)."));
        return;
    }
    const float footer = ImGui::GetFrameHeightWithSpacing() * 2.2f;
    const float height = std::max(em * 10, ImGui::GetContentRegionAvail().y - footer);
    ImGui::BeginChild("##banks", ImVec2(em * 12, height), true);
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##banksearch", (std::string(ICON_SEARCH "  ") + tr("Find a bank")).c_str(), a.bankSearch, sizeof a.bankSearch);
    for (const std::string &bank : a.banks) {
        if (a.bankSearch[0] != '\0' && !hasWords(bank, a.bankSearch)) continue;
        const int mine = soundModCount(S.mod, bank);
        const std::string label = std::string(mine > 0 ? "* " : "  ") + bank + "###bank" + bank;
        ImGui::PushStyleColor(ImGuiCol_Text, mine > 0 ? themeOk() : themeText());
        if (ImGui::Selectable(label.c_str(), bank == a.bank) && bank != a.bank) {
            a.itemFile.clear();
            openBank(bank);
        }
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered()) uiTooltipText(mine > 0 ? trf("The mod replaces %d sounds of this bank.", mine).c_str() : tr("A sound bank of the game; the mod does not replace anything in it yet."));
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("##sounds", ImVec2(0, height), false);
    if (a.bank.empty()) {
        uiEmptyHint(ICON_WAVES, tr("Pick a bank on the left to see its sound effects and songs."));
        ImGui::EndChild();
        return;
    }
    ImGui::SetNextItemWidth(em * 16);
    ImGui::InputTextWithHint("##soundsearch", (std::string(ICON_SEARCH "  ") + tr("Search the sounds")).c_str(), a.search, sizeof a.search);
    ImGui::SameLine();
    ImGui::Checkbox(trId("Only the mod's"), &a.onlyMine);
    ImGui::BeginChild("##soundlist", ImVec2(0, std::max(em * 6, ImGui::GetContentRegionAvail().y * 0.4f)), true);
    for (size_t i = 0; i < a.items.size(); i++) {
        const SoundItem &it = a.items[i];
        const bool mine = !soundModPath(S.mod, a.bank, it).empty();
        if (a.onlyMine && !mine) continue;
        if (a.search[0] != '\0' && !hasWords(it.title + " " + it.file + " " + it.detail, a.search)) continue;
        const std::string label = std::string(mine ? "* " : "  ") + it.title + "   " + it.detail + "###snd" + it.file;
        ImGui::PushStyleColor(ImGuiCol_Text, mine ? themeOk() : themeText());
        if (ImGui::Selectable(label.c_str(), static_cast<int>(i) == a.sel) && static_cast<int>(i) != a.sel) {
            a.sel = static_cast<int>(i);
            a.havePick = false;
            a.pickPath.clear();
            a.message.clear();
            soundPreviewStop();
        }
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    if (a.sel < 0 || a.sel >= static_cast<int>(a.items.size())) {
        ImGui::TextDisabled("%s", tr("Pick a sound above to replace it."));
        ImGui::EndChild();
        return;
    }
    const SoundItem &it = a.items[static_cast<size_t>(a.sel)];
    ImGui::TextColored(themeText(), "%s  (%s)", it.title.c_str(), it.file.c_str());
    ImGui::TextColored(themeTextMuted(), "%s", (std::string(tr("The loader reads")) + ": mods/" + (S.mod.empty() ? "<mod>" : S.mod) + "/audio/" + a.bank + "/" + it.file).c_str());
    ImGui::TextWrapped("%s", it.song ? tr("Rule: a 16-bit PCM WAV, mono or stereo, at any rate from 1000 to 384000 Hz. It plays in place of the song; the loop is the WAV's own smpl loop, a .json beside it, or the whole file when the original loops forever (audio_mod.h, E3d).")
                                     : tr("Rule: a 16-bit PCM WAV, mono or stereo, at any rate from 1000 to 384000 Hz. It is resampled to 44100 Hz and keeps the pitch, volume and envelope of the sound it replaces; a smpl loop makes it repeat (audio_mod.h, E3c)."));
    const std::string have = soundModPath(S.mod, a.bank, it);
    if (!have.empty()) {
        const SoundCheck now = soundCheck(have, it.song);
        ImGui::TextColored(now.ok ? themeOk() : themeError(), "%s %s: %s", now.ok ? ICON_CHECK : ICON_CIRCLE_ALERT, tr("In the mod now"), now.ok ? now.summary.c_str() : now.why.c_str());
    } else {
        ImGui::TextColored(themeTextMuted(), "%s", tr("The mod does not replace this sound yet: the game's own plays."));
    }
    if (ImGui::Button((std::string(ICON_FOLDER_OPEN "  ") + tr("Choose a WAV...") + "###wavpick").c_str())) pickWav(a);
    if (ImGui::IsItemHovered()) uiTooltipText(tr("Any WAV of yours. The Studio never takes sound from the game's disc."));
    ImGui::SameLine();
    ImGui::TextColored(themeTextMuted(), "%s", a.havePick ? a.pickPath.c_str() : tr("no file yet"));
    if (a.havePick) ImGui::TextColored(a.pick.ok ? themeOk() : themeError(), "%s %s", a.pick.ok ? ICON_CHECK : ICON_CIRCLE_ALERT, a.pick.ok ? a.pick.summary.c_str() : a.pick.why.c_str());
    ImGui::BeginDisabled(!a.havePick || !a.pick.ok || S.mod.empty());
    if (ImGui::Button((std::string(ICON_SAVE "  ") + tr("Write into the mod") + "###wavwrite").c_str())) {
        std::string summary, why;
        a.messageOk = soundInstall(S.mod, a.bank, it, a.pickPath, summary, why);
        a.message = a.messageOk ? trf("Written: %s", soundModPath(S.mod, a.bank, it).c_str()) : why;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Copies the file where the loader reads it, then checks the copy again with the loader's own reader."));
    ImGui::SameLine();
    ImGui::BeginDisabled(have.empty());
    if (soundPreviewActive()) {
        if (ImGui::Button((std::string(ICON_X "  ") + tr("Stop") + "###wavstop").c_str())) soundPreviewStop();
    } else if (ImGui::Button((std::string(ICON_PLAY "  ") + tr("Play the mod's sound") + "###wavplay").c_str())) {
        std::string why;
        a.messageOk = soundPreview(a.bank, it, why);
        a.message = a.messageOk ? "" : why;
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) uiTooltipText(tr("Plays what the game's loader makes of the mod's file, through the same code the game plays it with."));
    ImGui::SameLine();
    ImGui::BeginDisabled(have.empty());
    if (ImGui::Button((std::string(ICON_TRASH_2 "  ") + tr("Remove from the mod") + "###wavremove").c_str())) {
        std::string why;
        a.messageOk = soundRemove(S.mod, a.bank, it, why);
        a.message = a.messageOk ? tr("Removed: the game's own sound plays again.") : why;
    }
    ImGui::EndDisabled();
    if (!a.message.empty()) ImGui::TextColored(a.messageOk ? themeOk() : themeError(), "%s", a.message.c_str());
    ImGui::EndChild();
}

// ---- movies ----

void takeAvi(MovieState &m, const std::string &chosen) {
    m.pickPath = chosen;
    m.pick = movieCheck(m.pickPath);
    m.havePick = true;
    m.message.clear();
}

// `m` is the Studio's own movie state (S.movie): it outlives the picker
void pickAvi(MovieState &m) {
    FileDialogRequest req;
    req.title = tr("Choose a movie");
    req.patterns = {"*.avi"};
    req.description = tr("AVI movie (.avi)");
    fileDialogOpen(req, [&m](const std::string &path) { takeAvi(m, path); });
}

void drawMoviesTab() {
    MovieState &m = S.movie;
    const float em = ImGui::GetFontSize();
    const std::vector<MovieItem> movies = movieItems();
    ImGui::TextWrapped("%s", tr("The game plays a movie of the disc; a mod replaces it with an AVI of its own (video_mod.h). Rule: MJPEG video and, if you want sound, 16-bit PCM audio, at 1 to 60 frames per second and any picture size (it is scaled to the game's 320x416 area)."));
    ImGui::BeginChild("##movielist", ImVec2(em * 22, std::max(em * 8, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 2.2f)), true);
    for (size_t i = 0; i < movies.size(); i++) {
        const bool mine = !movieModPath(S.mod, movies[i].name).empty();
        const std::string label = std::string(mine ? "* " : "  ") + movies[i].name + "   " + movies[i].detail + "###movie" + movies[i].name;
        ImGui::PushStyleColor(ImGuiCol_Text, mine ? themeOk() : themeText());
        if (ImGui::Selectable(label.c_str(), static_cast<int>(i) == m.sel) && static_cast<int>(i) != m.sel) {
            m.sel = static_cast<int>(i);
            m.havePick = false;
            m.message.clear();
        }
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginGroup();
    if (m.sel >= 0 && m.sel < static_cast<int>(movies.size())) {
        const std::string &name = movies[static_cast<size_t>(m.sel)].name;
        ImGui::TextColored(themeText(), "%s", name.c_str());
        ImGui::TextColored(themeTextMuted(), "%s", (std::string(tr("The loader reads")) + ": mods/" + (S.mod.empty() ? "<mod>" : S.mod) + "/video/" + name + ".avi").c_str());
        const std::string have = movieModPath(S.mod, name);
        if (!have.empty()) {
            const MovieCheck now = movieCheck(have);
            ImGui::TextColored(now.ok ? themeOk() : themeError(), "%s %s: %s", now.ok ? ICON_CHECK : ICON_CIRCLE_ALERT, tr("In the mod now"), now.ok ? now.summary.c_str() : now.why.c_str());
        } else {
            ImGui::TextColored(themeTextMuted(), "%s", tr("The mod does not replace this movie yet: the game's own plays."));
        }
        if (ImGui::Button((std::string(ICON_FOLDER_OPEN "  ") + tr("Choose an AVI...") + "###avipick").c_str())) pickAvi(m);
        ImGui::SameLine();
        ImGui::TextColored(themeTextMuted(), "%s", m.havePick ? m.pickPath.c_str() : tr("no file yet"));
        if (m.havePick) ImGui::TextColored(m.pick.ok ? themeOk() : themeError(), "%s %s", m.pick.ok ? ICON_CHECK : ICON_CIRCLE_ALERT, m.pick.ok ? m.pick.summary.c_str() : m.pick.why.c_str());
        ImGui::BeginDisabled(!m.havePick || !m.pick.ok || S.mod.empty());
        if (ImGui::Button((std::string(ICON_SAVE "  ") + tr("Write into the mod") + "###aviwrite").c_str())) {
            std::string summary, why;
            m.messageOk = movieInstall(S.mod, name, m.pickPath, summary, why);
            m.message = m.messageOk ? trf("Written: %s", movieModPath(S.mod, name).c_str()) : why;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(have.empty());
        if (ImGui::Button((std::string(ICON_TRASH_2 "  ") + tr("Remove from the mod") + "###aviremove").c_str())) {
            std::string why;
            m.messageOk = movieRemove(S.mod, name, why);
            m.message = m.messageOk ? tr("Removed: the game's own movie plays again.") : why;
        }
        ImGui::EndDisabled();
        if (!m.message.empty()) ImGui::TextColored(m.messageOk ? themeOk() : themeError(), "%s", m.message.c_str());
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
        ImGui::TextWrapped("%s %s", ICON_INFO, tr("The Studio has no movie player: the game plays movies through its own decoder. Test the movie in the game from its title screen."));
        ImGui::PopStyleColor();
    }
    ImGui::EndGroup();
}

void selectBankFor(const std::string &bank, const std::string &item) {
    S.audio.banks = soundBanks();
    S.audio.itemFile = item;
    openBank(bank);
}

} // namespace

void mediaEditorRequest(const std::string &mod, MediaTab tab) {
    S.want = true;
    S.mod = mod;
    S.wantTab = tab;
}

void mediaEditorShowText(const std::string &mod, int lang, const std::string &file, int entry) {
    mediaEditorRequest(mod, MediaTab::Texts);
    const int k = gameTextFileOf(file);
    S.text.doc.close();
    S.text.pendingFile = -2;
    openText(lang < 0 ? defaultLang() : lang, k);
    if (S.text.doc.isOpen() && entry >= 0) {
        for (int i = 0; i < S.text.doc.count(); i++)
            if (S.text.doc.at(i).index == entry) {
                S.text.sel = i;
                break;
            }
    }
}

void mediaEditorShowAudio(const std::string &mod, const std::string &bank, const std::string &item) {
    mediaEditorRequest(mod, MediaTab::Audio);
    selectBankFor(bank, item);
}

void mediaEditorShowMovies(const std::string &mod, const std::string &movie) {
    mediaEditorRequest(mod, MediaTab::Movies);
    const std::vector<MovieItem> list = movieItems();
    for (size_t i = 0; i < list.size(); i++)
        if (list[i].name == movie) S.movie.sel = static_cast<int>(i);
}

bool mediaEditorIsOpen() { return S.open; }

void drawMediaEditor(const StageBrowser &b) {
    (void)b;
    if (S.want) {
        S.want = false;
        S.open = true;
        S.forceTab = static_cast<int>(S.wantTab);
        if (S.text.openedMod != S.mod || S.text.lang < 0) openText(S.text.file >= 0 ? S.text.lang : defaultLang(), S.text.file);
        refreshModFiles(S.text);
        S.audio.banks = soundBanks();
        ImGui::OpenPopup("###mediaEditor");
    }
    if (!S.open) return;
    const float em = ImGui::GetFontSize();
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(em * 78, vp->Size.y * 0.92f), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(em * 50, em * 24), ImVec2(vp->Size.x * 0.97f, vp->Size.y * 0.97f));
    const std::string title = std::string(tr("Texts and sounds")) + (S.mod.empty() ? "" : " - " + S.mod) + "###mediaEditor";
    bool keepOpen = true;
    if (!ImGui::BeginPopupModal(title.c_str(), &keepOpen, ImGuiWindowFlags_NoSavedSettings)) {
        S.open = false;
        soundPreviewStop();
        return;
    }
    ImGui::BeginChild("##mediabody", ImVec2(0, ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() - ImGui::GetStyle().ItemSpacing.y * 2), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (ImGui::BeginTabBar("##mediatabs")) {
        const int force = S.forceTab;
        S.forceTab = -1;
        const ImGuiTabItemFlags want = ImGuiTabItemFlags_SetSelected;
        if (ImGui::BeginTabItem(trId("Texts"), nullptr, force == 0 ? want : 0)) {
            drawTextsTab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(trId("Audio"), nullptr, force == 1 ? want : 0)) {
            drawAudioTab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(trId("Movies"), nullptr, force == 2 ? want : 0)) {
            drawMoviesTab();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::EndChild();
    ImGui::Separator();
    if (ImGui::Button(trId("Close"))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}
