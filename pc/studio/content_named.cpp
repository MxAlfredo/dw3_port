// The named summaries of the Inspector; see content_named.h.
#include "content_named.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

#include "i18n.h"
#include "partner_model.h"
#include "records_model.h"

#define PC_EXT_PLAIN 1
extern "C" {
#include "../core/json.h"
}

namespace {

using Rows = std::vector<std::pair<std::string, std::string>>;

std::string strOf(const ExtJson *o, const char *key) {
    const ExtJson *v = o != nullptr ? extJsonGet(o, key) : nullptr;
    return v != nullptr && v->t == 1 && v->str != nullptr ? v->str : "";
}

bool numOf(const ExtJson *o, const char *key, long &out) {
    const ExtJson *v = o != nullptr ? extJsonGet(o, key) : nullptr;
    if (v == nullptr || v->t != 0) return false;
    out = static_cast<long>(v->num);
    return true;
}

std::string statWord(const std::string &k) {
    if (k == "strength") return tr("Strength");
    if (k == "attack") return tr("Attack");
    if (k == "defense") return tr("Defense");
    if (k == "spirit") return tr("Spirit");
    if (k == "wisdom") return tr("Wisdom");
    if (k == "speed") return tr("Speed");
    if (k == "charisma") return tr("Charisma");
    return k;
}

// "dw3:tech/56" or "<mod>:<key>" as the name a person reads
std::string refName(const ContentIndex &ix, ContentType t, const std::string &ref) {
    if (ref.empty() || ref == "0") return tr("none");
    const char *word = t == ContentType::Tech ? "tech/" : "item/";
    std::string key = ref, source;
    if (ref.find_first_not_of("0123456789") == std::string::npos) key = std::string("dw3:") + word + ref;
    else if (ref.rfind("dw3:", 0) != 0) source = ref.substr(0, ref.find(':'));
    const ContentEntry *e = contentAt(ix, t, source, key);
    if (e != nullptr && e->title.size() >= 2) return e->title;
    if (source.empty() && key.rfind("dw3:", 0) == 0) return recordPlainFallback(t, std::atoi(key.c_str() + key.rfind('/') + 1));
    return ref;
}

std::string group(const ExtJson *o, const char *key, bool shortForm) {
    const ExtJson *g = o != nullptr ? extJsonGet(o, key) : nullptr;
    std::string out;
    for (int i = 0; g != nullptr && g->t == 2 && i < g->n; i++) {
        if (g->v[i].t != 0) continue;
        out += (out.empty() ? "" : ", ") + statWord(g->keys[i]) + " " + std::to_string(static_cast<long>(g->v[i].num));
    }
    (void)shortForm;
    return out;
}

std::string join(const std::vector<std::string> &v) {
    std::string out;
    for (const std::string &s : v) out += (out.empty() ? "" : ", ") + s;
    return out;
}

void texts(Rows &rows, const ExtJson *obj, const char *key, const std::string &fallback) {
    const ExtJson *t = extJsonGet(obj, key);
    std::string eng = t != nullptr && t->t == 1 && t->str != nullptr ? t->str : strOf(t, "eng");
    rows.emplace_back(tr("name"), eng.empty() ? fallback : eng);
    int langs = 0;
    std::string codes;
    for (int l = 0; l < kRecordLangs && t != nullptr && t->t == 2; l++)
        if (!strOf(t, recordLangCode(l)).empty()) {
            langs++;
            codes += (codes.empty() ? "" : ", ") + std::string(recordLangCode(l));
        }
    if (langs > 1) rows.emplace_back(tr("languages"), trf("%d languages", langs) + " (" + codes + ")");
}

void digimonRows(Rows &rows, const ContentEntry &e, const ExtJson *obj, const ContentIndex &ix) {
    const ExtJson *facet = extJsonGet(obj, "partner") != nullptr ? extJsonGet(obj, "partner") : extJsonGet(obj, "enemy");
    const ExtJson *v = facet != nullptr ? facet : obj; // a change of an original keeps its numbers under "partner" or "enemy"
    std::string kind = strOf(obj, "kind");
    const std::string base = strOf(obj, "base");
    if (!base.empty()) {
        const int id = recordOriginalNamed(ContentType::Digimon, base);
        const int k = id > 0 ? recordDigimonKind(id) : 0;
        if (k == 1) kind = "partner";
        else if (k == 2) kind = "enemy";
        const ContentEntry *b = contentAt(ix, ContentType::Digimon, "", base);
        rows.emplace_back(tr("values come from"), b != nullptr ? b->title : base);
    } else if (facet != nullptr) {
        kind = extJsonGet(obj, "partner") != nullptr ? "partner" : "enemy";
    }
    if (!kind.empty()) rows.emplace_back(tr("kind"), kind == "partner" ? tr("partner form") : tr("enemy"));
    long n = 0;
    if (numOf(v, "hp", n)) rows.emplace_back(tr("HP"), std::to_string(n));
    if (numOf(v, "mp", n)) rows.emplace_back(tr("MP"), std::to_string(n));
    const std::string stats = group(v, "stats", false);
    if (!stats.empty()) rows.emplace_back(tr("stats"), stats);
    const std::string growth = group(v, "statGrowth", false);
    if (!growth.empty()) rows.emplace_back(tr("growth"), growth);
    // techniques: a partner form's slots ("skills": {"6": {"tech", "level"}}) or an enemy's ("techs": {"1": ref})
    std::vector<std::string> techs;
    const ExtJson *sk = extJsonGet(v, "skills");
    for (int i = 0; sk != nullptr && sk->t == 2 && i < sk->n; i++) {
        const std::string t = strOf(&sk->v[i], "tech");
        long lv = 0;
        const bool has = numOf(&sk->v[i], "level", lv);
        techs.push_back(refName(ix, ContentType::Tech, t) + (has ? " (" + trf("slot %s", sk->keys[i]) + ", " + trf("level %ld", lv) + ")" : ""));
    }
    const ExtJson *te = extJsonGet(v, "techs");
    for (int i = 0; te != nullptr && te->t == 2 && i < te->n; i++) techs.push_back(refName(ix, ContentType::Tech, te->v[i].t == 1 && te->v[i].str != nullptr ? te->v[i].str : std::to_string(static_cast<long>(te->v[i].num))));
    if (!techs.empty()) rows.emplace_back(tr("techniques"), (techs.size() == 1 ? std::string(tr("1 technique")) : trf("%d techniques", static_cast<int>(techs.size()))) + ": " + join(techs));
    const std::string item = strOf(v, "item");
    if (!item.empty() || extJsonGet(v, "item") != nullptr) {
        long chance = 0;
        const bool has = numOf(v, "itemChance", chance);
        rows.emplace_back(tr("item drop"), refName(ix, ContentType::Item, item.empty() && extJsonGet(v, "item") != nullptr ? std::to_string(static_cast<long>(extJsonGet(v, "item")->num)) : item) + (has ? " (" + trf("chance %ld", chance) + ")" : ""));
    }
    const ExtJson *model = extJsonGet(obj, "model");
    if (model != nullptr && model->t == 2) {
        std::set<std::string> donors;
        for (const char *k : {"model", "motions", "effects", "from"}) {
            const std::string d = strOf(model, k);
            if (!d.empty()) {
                const ContentEntry *c = contentAt(ix, ContentType::Digimon, "", d);
                donors.insert(c != nullptr ? c->title : d);
            }
        }
        std::vector<std::string> names(donors.begin(), donors.end());
        rows.emplace_back(tr("model"), trf("by reference to %s", join(names).c_str()));
    } else if (model != nullptr && model->t == 1) {
        rows.emplace_back(tr("model"), tr("its own folder"));
    }
    (void)e;
}

void partnerRows(Rows &rows, const ContentEntry &e, const ExtJson *obj, const ContentIndex &ix) {
    const bool team = e.file.size() >= 10 && e.file.compare(e.file.size() - 10, 10, "teams.json") == 0;
    if (team) {
        texts(rows, obj, "name", e.title);
        const ExtJson *p = extJsonGet(obj, "partners");
        std::vector<std::string> names;
        for (int i = 0; p != nullptr && p->t == 4 && i < p->n; i++) names.push_back(partnerChoiceTitle(ix, p->v[i].t == 1 && p->v[i].str != nullptr ? p->v[i].str : "dw3:partner/" + std::to_string(static_cast<int>(p->v[i].num))));
        rows.emplace_back(tr("members"), trf("%d partners", static_cast<int>(names.size())) + ": " + join(names));
        return;
    }
    const ExtJson *disc = extJsonGet(obj, "disc");
    texts(rows, obj, "title", e.title);
    const std::string id = strOf(disc, "id");
    if (!id.empty()) rows.emplace_back(tr("number"), trf("partner %s", id.substr(id.rfind('/') + 1).c_str()));
    const std::string base = strOf(obj, "base");
    if (!base.empty()) rows.emplace_back(tr("values come from"), partnerChoiceTitle(ix, base));
    const std::string first = strOf(obj, "firstForm");
    if (!first.empty()) rows.emplace_back(tr("starts as"), partnerFormTitle(ix, first));
    const ExtJson *evo = extJsonGet(obj, "evolution");
    std::vector<std::string> forms;
    for (int i = 0; evo != nullptr && evo->t == 4 && i < evo->n; i++) forms.push_back(partnerFormTitle(ix, strOf(&evo->v[i], "digimon")));
    if (!forms.empty()) rows.emplace_back(tr("learns"), (forms.size() == 1 ? std::string(tr("1 form")) : trf("%d forms", static_cast<int>(forms.size()))) + ": " + join(forms));
    const ExtJson *eq = extJsonGet(obj, "equip");
    const ExtJson *set = extJsonGet(obj, "equipSet");
    if (eq != nullptr || set != nullptr) {
        std::vector<std::string> bits;
        const ExtJson *a = extJsonGet(eq, "allow"), *d = extJsonGet(eq, "deny");
        if (a != nullptr && a->t == 4 && a->n > 0) bits.push_back(a->n == 1 ? std::string(tr("1 item allowed")) : trf("%d items allowed", a->n));
        if (d != nullptr && d->t == 4 && d->n > 0) bits.push_back(d->n == 1 ? std::string(tr("1 item forbidden")) : trf("%d items forbidden", d->n));
        if (set != nullptr) bits.push_back(tr("a set of 4 pieces"));
        const std::string like = strOf(eq, "like");
        if (!like.empty()) bits.push_back(trf("equips like %s", partnerChoiceTitle(ix, like).c_str()));
        if (!bits.empty()) rows.emplace_back(tr("equipment"), join(bits));
    }
}

} // namespace

std::vector<std::pair<std::string, std::string>> contentNamedSummary(const ContentEntry &e, const ContentIndex &ix) {
    Rows rows;
    if (e.file.empty() || (e.type != ContentType::Digimon && e.type != ContentType::Partner)) return rows;
    const std::string text = recordReadFile(e.file);
    ExtJson j = ExtJson();
    if (text.empty() || extJsonParse(reinterpret_cast<const uint8_t *>(text.data()), text.size(), &j) != 0) return rows;
    const ExtJson *obj = &j;
    if (!e.container.empty()) {
        obj = extJsonGet(&j, e.container.c_str());
        obj = obj != nullptr ? extJsonGet(obj, e.member.c_str()) : nullptr;
    }
    if (obj != nullptr && obj->t == 2) {
        if (e.type == ContentType::Digimon) {
            texts(rows, obj, extJsonGet(obj, "title") != nullptr ? "title" : "eng", e.title);
            digimonRows(rows, e, obj, ix);
        } else {
            partnerRows(rows, e, obj, ix);
        }
    }
    extJsonFree(&j);
    return rows;
}
