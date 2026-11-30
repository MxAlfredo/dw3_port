// The Story guide; see story_guide.h.
#include "story_guide.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <set>

#include "i18n.h"
#include "icons.h"
#include "imgui.h"
#include "panels.h"
#include "stage_browser.h"
#include "story.h"
#include "story_extras.h"
#include "story_parts.h"
#include "catalogue.h"
#include "theme.h"
#include "ui_widgets.h"
#include "usage.h"

const char *const kStoryWindow = TR_NOOP("Story guide");

namespace {

std::string lowerOf(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

StoryGuide gGuide;
size_t gGuideKey = static_cast<size_t>(-1);

// The enemies of the encounter that event battle `battle` of `stage` starts ("" when the export does not hold the stage or the slot is empty).
std::string extraEnemies(const UsageCatalogue &use, int stage, int battle) {
    const auto it = use.evidence.fights.find(stage);
    if (battle < 0 || it == use.evidence.fights.end() || static_cast<size_t>(battle) >= it->second.size() || it->second[static_cast<size_t>(battle)] <= 0) return std::string();
    const EncounterEntry *e = findEncounter(catalogue(), std::to_string(it->second[static_cast<size_t>(battle)]));
    return e != nullptr ? e->title : std::string();
}

StoryGuideExtra buildExtra(const StageBrowser *browser, const UsageCatalogue &use, size_t index, const std::string &groupTitle) {
    const StoryExtra &x = storyExtras()[index];
    StoryGuideExtra g;
    g.index = index;
    g.proven = x.proven;
    g.stageName = "s" + std::to_string(x.stage);
    g.place = storyPlaceTitle(browser, x.stage);
    g.enemies = extraEnemies(use, x.stage, x.battle);
    g.name = x.single && !g.enemies.empty() ? g.enemies : std::string(tr(x.title));
    g.detail = g.place + (x.euOnly ? "  -  " + std::string(tr("EU extra chapter")) : std::string()) + (!x.single && !g.enemies.empty() ? "  -  " + g.enemies : std::string()) + (x.proven ? std::string() : "  -  " + std::string(tr("unconfirmed")));
    std::string tip = trf("Stage %s", g.stageName.c_str()) + " (" + g.place + ")";
    if (x.otherStage >= 0) tip += "\n" + trf("Also in stage s%d (the same fight in the other version of the place).", x.otherStage);
    if (x.battle >= 0) tip += "\n" + trf("Starts event battle %d of that stage", x.battle) + (g.enemies.empty() ? std::string() : ": " + g.enemies);
    if (*x.startFlag != '\0') tip += "\n" + trf("Flag %s is set when the fight starts.", x.startFlag);
    if (*x.beatenFlag != '\0') tip += "\n" + trf("Flag %s marks it as done.", x.beatenFlag);
    if (*x.reward != '\0') tip += "\n" + trf("Afterwards it gives: %s.", storyItemName(x.reward).c_str());
    if (x.gate == ExtraGate::Epics) {
        std::string items;
        for (const std::string &t : storyExtraEpicItems()) items += (items.empty() ? "" : ", ") + storyItemName(t);
        tip += "\n" + trf("The talk needs all five epic weapons in the bag: %s.", items.c_str());
    } else if (x.gate == ExtraGate::Leaders) {
        tip += std::string("\n") + tr("The talk at the front desk needs the four leaders beaten (flags 10:D to 10:10).");
    }
    if (x.euOnly) tip += std::string("\n") + tr("Only in the European version's extra chapter.");
    if (!x.proven || *x.unconfirmed != '\0') tip += "\n" + trf("Not confirmed: %s.", tr(x.unconfirmed));
    g.tip = tip;
    g.search = lowerOf(g.name + " " + tr(x.title) + " " + groupTitle + " " + g.place + " " + g.enemies + " " + g.stageName);
    return g;
}

StoryGuide build(const StageBrowser *browser) {
    const UsageCatalogue &use = usageCatalogue(browser);
    const StoryData &story = storyData();
    StoryGuide out;
    auto flagOf = [&](const std::string &k) {
        const auto f = use.flagStory.find(k);
        StoryGuideFlag g;
        g.key = k;
        g.plain = f != use.flagStory.end() ? f->second.plain : k;
        g.detail = f != use.flagStory.end() ? f->second.detail : "";
        g.stage = f != use.flagStory.end() ? f->second.stage : -1;
        return g;
    };
    std::set<int> done; // two steps can share a value: the flags show under the first
    for (const StoryStep &st : story.steps) { // story order: by step number, never grouped by area
        const StoryMilestone m = storyMilestone(browser, st, use.evidence);
        const StoryContext ctx = storyContext(browser, st, storyNextStep(st.value), use.evidence);
        StoryGuideStep s;
        s.value = st.value;
        s.kind = m.kind;
        s.place = storyPlaceTitle(browser, st.stage);
        s.what = m.title;
        s.chapter = storyChapterTitle(browser, st.area);
        const StoryPart *part = storyPartOfProgress(s.value);
        s.part = part != nullptr ? part->number : 0;
        s.detail = trf("progress %d", s.value) + "  -  " + s.chapter + (ctx.summary.empty() ? "" : "  -  " + ctx.summary);
        for (const std::string &l : ctx.lines) s.tip += (s.tip.empty() ? "" : "\n") + l;
        s.stageName = st.stageName;
        s.eventId = st.eventId;
        if (done.insert(st.value).second)
            for (const auto &kv : use.flagStory)
                if (kv.second.area == st.area && kv.second.step == st.value) s.flags.push_back(flagOf(kv.first));
        s.search = lowerOf(trf("step %d", s.value) + " " + trf("progress %d", s.value) + " " + storyPartLabelOfProgress(s.value) + " " + s.place + " " + s.what + " " + s.chapter + " " + s.tip);
        for (const StoryGuideFlag &f : s.flags) s.search += " " + lowerOf(f.key + " " + f.plain + " " + f.detail);
        out.steps.push_back(std::move(s));
    }
    for (const StoryPart &p : storyParts()) { // the parts of the walkthrough, a part with no step of its own stays listed
        StoryGuidePart g;
        g.number = p.number;
        g.label = storyPartLabel(p);
        g.title = tr(p.title);
        for (size_t i = 0; i < out.steps.size(); i++)
            if (out.steps[i].part == p.number) g.steps.push_back(i);
        if (p.first < 0) g.note = trf("No story step of its own: the game keeps progress %d while this part is played (it runs on flags).", storyPartHeldProgress(p));
        g.search = lowerOf(g.label);
        out.parts.push_back(std::move(g));
    }
    for (const ExtraGroup g : {ExtraGroup::AsukaBosses, ExtraGroup::AmaterasuBosses, ExtraGroup::DungeonMasters, ExtraGroup::Leaders, ExtraGroup::Kurt, ExtraGroup::Gym}) {
        StoryGuideExtraGroup eg;
        eg.group = g;
        eg.title = storyExtraGroupTitle(g);
        eg.note = storyExtraGroupNote(g);
        const std::vector<StoryExtra> &all = storyExtras();
        for (size_t i = 0; i < all.size(); i++)
            if (all[i].group == g) eg.entries.push_back(buildExtra(browser, use, i, eg.title));
        out.extras.push_back(std::move(eg));
    }
    for (const StoryChapter &c : story.chapters) { // the flags no step ties to, by area (the areas in story order)
        StoryGuideArea a;
        a.title = storyChapterTitle(browser, c.area);
        for (const auto &kv : use.flagStory)
            if (kv.second.area == c.area && kv.second.step < 0) a.flags.push_back(flagOf(kv.first));
        if (!a.flags.empty()) out.areas.push_back(std::move(a));
    }
    // flags of stages the table does not know
    StoryGuideArea other;
    other.title = storyAreaTitle("");
    for (const auto &kv : use.flagStory)
        if (storyChapterOrder(kv.second.area) >= (1 << 20)) other.flags.push_back(flagOf(kv.first));
    if (!other.flags.empty()) out.areas.push_back(std::move(other));
    return out;
}

bool flagMatches(const StoryGuideFlag &f, const std::string &q) { return q.empty() || lowerOf(f.key + " " + f.plain + " " + f.detail).find(q) != std::string::npos; }

bool stepHits(const StoryGuideStep &s, const std::string &q) {
    bool hit = q.empty() || s.search.find(q) != std::string::npos;
    for (const StoryGuideFlag &f : s.flags) hit = hit || flagMatches(f, q);
    return hit;
}

void drawFlagRow(const StoryGuideFlag &f, StoryRequest &req) {
    ImGui::PushID(f.key.c_str());
    const ImVec4 colour = themeFamilyColour(ColourFamily::Resource);
    const std::string tip = f.key + "\n" + (f.stage >= 0 ? trf("Flag %s. Click to open the stage that sets it.", f.key.c_str()) : trf("Flag %s.", f.key.c_str()));
    if (uiTwoLineRow("##row", ICON_FLAG, &colour, f.plain, f.detail, false, tip) && f.stage >= 0) {
        req.open = true;
        req.stage = "s" + std::to_string(f.stage);
        req.eventId = -1;
    }
    ImGui::PopID();
}

ImVec4 kindColour(StoryMilestoneKind k) {
    switch (k) {
    case StoryMilestoneKind::Fight:
    case StoryMilestoneKind::Duel: return themeFamilyColour(ColourFamily::Combat);
    case StoryMilestoneKind::Item: return themeFamilyColour(ColourFamily::Resource);
    case StoryMilestoneKind::Talk:
    case StoryMilestoneKind::Scene: return themeFamilyColour(ColourFamily::Script);
    case StoryMilestoneKind::Place: return themeFamilyColour(ColourFamily::Movement);
    default: return themeTextMuted();
    }
}

const char *kindIcon(StoryMilestoneKind k) {
    switch (k) {
    case StoryMilestoneKind::Fight:
    case StoryMilestoneKind::Duel: return ICON_SWORDS;
    case StoryMilestoneKind::Item: return ICON_GIFT;
    case StoryMilestoneKind::Talk: return ICON_USER;
    case StoryMilestoneKind::Scene: return ICON_ZAP;
    case StoryMilestoneKind::Place: return ICON_MAP_PIN;
    default: return ICON_CHEVRON_RIGHT;
    }
}

// A collapsible header row (no filled bar: uiHeaderRow) with `label` at the left and the muted `count` at the right edge.
bool drawCountedHeader(const char *id, const std::string &label, const std::string &count) {
    const bool open = uiHeaderRow(id);
    const ImVec2 lo = ImGui::GetItemRectMin(), hi = ImGui::GetItemRectMax();
    const float w = count.empty() ? 0.0f : ImGui::CalcTextSize(count.c_str()).x + ImGui::GetFontSize() * 0.6f;
    const float textY = lo.y + (hi.y - lo.y - ImGui::GetFontSize()) * 0.5f;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(ImVec2(lo.x, lo.y), ImVec2(hi.x - w - ImGui::GetFontSize() * 0.3f, hi.y), true);
    dl->AddText(ImVec2(lo.x + ImGui::GetTreeNodeToLabelSpacing(), textY), ImGui::GetColorU32(ImGuiCol_Text), label.c_str());
    dl->PopClipRect();
    if (!count.empty()) dl->AddText(ImVec2(hi.x - w, textY), ImGui::GetColorU32(themeTextMuted()), count.c_str());
    return open;
}

} // namespace

namespace {
int gShotFrames = 0;
} // namespace

void storyGuideRequestShot() {
    panelOpen(PANEL_STORY) = true;
    gShotFrames = 12;
}

std::vector<size_t> storyGuideSearch(const StoryGuide &guide, const std::string &query) {
    std::vector<size_t> out;
    for (size_t i = 0; i < guide.steps.size(); i++)
        if (stepHits(guide.steps[i], query)) out.push_back(i);
    return out;
}

std::vector<const StoryGuideExtra *> storyGuideExtraSearch(const StoryGuide &guide, const std::string &query) {
    std::vector<const StoryGuideExtra *> out;
    for (const StoryGuideExtraGroup &g : guide.extras)
        for (const StoryGuideExtra &e : g.entries)
            if (query.empty() || e.search.find(query) != std::string::npos) out.push_back(&e);
    return out;
}

const StoryGuide &storyGuide(const StageBrowser *browser) {
    const UsageCatalogue &use = usageCatalogue(browser);
    const size_t key = use.flagStory.size() * 1000003u + use.progress.size() * 131u + use.evidence.talks.size() * 17u + use.evidence.events.size() * 3u + (browser != nullptr ? browser->originals.size() : 0) + (i18nLanguage() == StudioLang::Spanish ? 7u : 0u);
    if (gGuideKey != key) {
        gGuide = build(browser);
        gGuideKey = key;
    }
    return gGuide;
}

void drawStoryGuide(const StageBrowser *browser, StoryRequest &request) {
    if (!panelOpen(PANEL_STORY)) return;
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 34, ImGui::GetFontSize() * 30), ImGuiCond_FirstUseEver);
    if (gShotFrames > 0) ImGui::SetNextWindowFocus();
    if (!ImGui::Begin(trId(kStoryWindow), &panelOpen(PANEL_STORY))) {
        ImGui::End();
        return;
    }
    const StoryGuide &guide = storyGuide(browser);
    if (usageCatalogue(browser).flagStory.empty() && usageCatalogue(browser).stages == 0) {
        uiEmptyHint(ICON_INFO, tr("The game's data is not exported: open the Studio with the game's disc first. The guide names places and items from it."));
        ImGui::End();
        return;
    }
    static char search[64] = "";
    ImGui::SetNextItemWidth(-uiHelpMarkerWidth());
    ImGui::InputTextWithHint("##storysearch", tr("search a part, place, item, person, flag or extra boss"), search, sizeof search);
    ImGui::SameLine();
    uiHelpMarker(tr("The story of the game in the order it happens, in the 25 parts of the community walkthrough plus the European extra chapter. Each step is a moment where the game moves the story on (the \"progress\" number stored in the save), named by what you do to reach it, with the area and what is said there; hover for more, click to open the place. A part with no step of its own is played while the game keeps the progress of the step before it. Flags are the game's yes-or-no memory: the ones under a step are set there or only matter from there until the next step."));
    const std::string q = lowerOf(search);
    ImGui::Spacing();
    bool any = false;
    for (const StoryGuidePart &gp : guide.parts) { // one collapsible header per part of the walkthrough
        std::vector<size_t> shown;
        for (const size_t si : gp.steps)
            if (stepHits(guide.steps[si], q)) shown.push_back(si);
        const bool titleHit = !q.empty() && gp.search.find(q) != std::string::npos;
        if (!q.empty() && shown.empty() && !titleHit) continue;
        any = true;
        ImGui::PushID(gp.number);
        if (!q.empty()) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        const std::string count = gp.steps.empty() ? std::string() : gp.steps.size() == 1 ? tr("1 step") : trf("%d steps", static_cast<int>(gp.steps.size()));
        const bool open = drawCountedHeader("###part", gp.label, count); // the label is drawn over it, so the count at the right edge never overlaps it
        if (open) {
            if (!gp.note.empty()) {
                ImGui::Indent(ImGui::GetFontSize() * 0.6f);
                ImGui::PushStyleColor(ImGuiCol_Text, themeTextMuted());
                ImGui::TextWrapped("%s", gp.note.c_str());
                ImGui::PopStyleColor();
                ImGui::Unindent(ImGui::GetFontSize() * 0.6f);
            }
            for (const size_t si : gp.steps) {
                if (!q.empty() && !titleHit && !stepHits(guide.steps[si], q)) continue;
                const StoryGuideStep &s = guide.steps[si];
                ImGui::PushID(static_cast<int>(si));
                const ImVec4 colour = kindColour(s.kind);
                const std::string tip = (s.tip.empty() ? "" : s.tip + "\n\n") + tr("Click to open this place in the map.");
                if (uiTwoLineRow("##step", kindIcon(s.kind), &colour, s.what, s.detail, false, tip)) {
                    request.open = true;
                    request.stage = s.stageName;
                    request.eventId = s.eventId;
                }
                ImGui::Indent(ImGui::GetFontSize() * 1.6f);
                for (const StoryGuideFlag &f : s.flags)
                    if (flagMatches(f, q) || s.search.find(q) != std::string::npos) drawFlagRow(f, request);
                ImGui::Unindent(ImGui::GetFontSize() * 1.6f);
                ImGui::PopID();
            }
        }
        ImGui::PopID();
    }
    { // the extras: optional bosses, dungeon masters, post-game leaders, Kurt and the Legendary Gym
        const std::vector<const StoryGuideExtra *> hits = storyGuideExtraSearch(guide, q);
        size_t total = 0;
        for (const StoryGuideExtraGroup &g : guide.extras) total += g.entries.size();
        const std::string title = tr("Extras");
        const bool titleHit = !q.empty() && lowerOf(title).find(q) != std::string::npos;
        if (q.empty() || titleHit || !hits.empty()) {
            any = true;
            ImGui::PushID("extras");
            if (!q.empty()) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            else if (gShotFrames > 0) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            if (gShotFrames > 0) ImGui::SetScrollHereY(0.0f);
            if (drawCountedHeader("###extras", title, trf("%d fights", static_cast<int>(total)))) {
                if (ImGui::IsItemHovered()) uiTooltipText(tr("The optional fights the community walkthrough lists apart from the story. Each one is read from the stage code: the stage, the battle that starts it and the flags around it; hover a row for them, click to open the place."));
                for (const StoryGuideExtraGroup &g : guide.extras) {
                    std::vector<const StoryGuideExtra *> shown;
                    for (const StoryGuideExtra &e : g.entries)
                        if (q.empty() || titleHit || std::find(hits.begin(), hits.end(), &e) != hits.end()) shown.push_back(&e);
                    if (shown.empty()) continue;
                    ImGui::PushID(static_cast<int>(g.group));
                    if (!q.empty()) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
                    else ImGui::SetNextItemOpen(true, ImGuiCond_Once);
                    const bool groupOpen = ImGui::TreeNodeEx("##extragroup", ImGuiTreeNodeFlags_SpanAvailWidth, "%s", (g.title + "  (" + std::to_string(shown.size()) + ")").c_str());
                    if (ImGui::IsItemHovered()) uiTooltipText(g.note.c_str());
                    if (groupOpen) {
                        for (const StoryGuideExtra *e : shown) {
                            ImGui::PushID(static_cast<int>(e->index));
                            const ImVec4 colour = e->proven ? themeFamilyColour(ColourFamily::Combat) : themeTextMuted();
                            if (uiTwoLineRow("##extra", ICON_SWORDS, &colour, e->name, e->detail, false, e->tip + "\n\n" + std::string(tr("Click to open this place in the map.")))) {
                                request.open = true;
                                request.stage = e->stageName;
                                request.eventId = -1;
                            }
                            ImGui::PopID();
                        }
                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                }
            }
            ImGui::PopID();
        }
    }
    for (size_t ai = 0; ai < guide.areas.size(); ai++) {
        const StoryGuideArea &a = guide.areas[ai];
        bool hit = q.empty() || lowerOf(a.title).find(q) != std::string::npos;
        for (const StoryGuideFlag &f : a.flags) hit = hit || flagMatches(f, q);
        if (!hit) continue;
        any = true;
        ImGui::PushID(1000000 + static_cast<int>(ai));
        if (!q.empty()) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        if (ImGui::TreeNode("##areaflags", "%s", trf("Other flags: %s (%d)", a.title.c_str(), static_cast<int>(a.flags.size())).c_str())) {
            int shown = 0;
            for (const StoryGuideFlag &f : a.flags) {
                if (!flagMatches(f, q)) continue;
                if (++shown > 200) {
                    ImGui::TextDisabled("%s", tr("... type more to narrow the list"));
                    break;
                }
                drawFlagRow(f, request);
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }
    if (!any) uiEmptyHint(ICON_SEARCH, tr("Nothing in the story matches that search."));
    if (gShotFrames > 0) gShotFrames--;
    ImGui::End();
}
