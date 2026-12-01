/* The first-run screen's model; see first_run.h */
#include "first_run.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN /* no winsock: it clashes with the port's u_long & co. */
#include <windows.h>
#else
#include <time.h>
#endif

unsigned long frNowMs(void) {
#ifdef _WIN32
    return (unsigned long)GetTickCount64();
#else
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long)ts.tv_sec * 1000ul + (unsigned long)(ts.tv_nsec / 1000000L);
#endif
}

void frInit(FrModel *m, int spanish, unsigned long nowMs) {
    memset(m, 0, sizeof *m);
    m->spanish = spanish != 0;
    m->startMs = nowMs;
}

static void setName(FrModel *m, const char *name) {
    snprintf(m->name, sizeof m->name, "%s", name != NULL ? name : "");
}

void frSetStep(FrModel *m, int n, int total, const char *name) {
    m->step = n;
    m->steps = total;
    setName(m, name);
}

/* the exporters' log tags that run before the counted steps (text and images are exported while the game's data layers start) */
static const char *tagName(const char *tag) {
    if (tag == NULL) return "";
    if (!strcmp(tag, "text")) return "Text";
    if (!strcmp(tag, "images")) return "Images";
    if (!strcmp(tag, "stages")) return "Stage data";
    return tag;
}

void frCountFile(FrModel *m, const char *tag) {
    if (tag == NULL) return; /* a bare write tick: only a redraw */
    m->files++;
    if (m->step == 0) {
        setName(m, tagName(tag)); /* before the first counted step the tag is the only name there is */
    }
}

int frShouldDraw(const FrModel *m, unsigned long nowMs) {
    if (nowMs - m->startMs < FR_SHOW_AFTER_MS) return 0;
    return !m->shown || nowMs - m->lastDrawMs >= FR_REDRAW_MS;
}

void frDrawn(FrModel *m, unsigned long nowMs) {
    m->shown = 1;
    m->lastDrawMs = nowMs;
}

float frFraction(const FrModel *m) {
    if (m->steps <= 0) return -1.0f;
    if (m->step <= 0) return 0.0f;
    return (float)(m->step - 1) / (float)m->steps;
}

const char *frTitle(void) { return "DIGIMON WORLD 3"; }

const char *frHeadline(int spanish) {
    return spanish ? "Preparando los datos del juego desde tu disco (solo la primera vez; puede tardar unos minutos). No cierres la aplicación."
                   : "Preparing the game data from your disc (first time only, it can take a few minutes). Please do not close the app.";
}

static const struct {
    const char *en, *es;
} kNames[] = {
    {"Text", "Textos"},          {"Images", "Imágenes"},      {"Stage data", "Datos de escenarios"}, {"Raw", "Archivos originales"},
    {"Partners", "Compañeros"},  {"Menus", "Menús"},          {"Stage objects", "Objetos de escenarios"},
    {"Cards", "Cartas"},         {"Sprites", "Sprites"},      {"Models", "Modelos"}, {"Stages", "Escenarios"},
    {"Audio", "Audio"},          {"Videos", "Videos"},
};

const char *frStepName(const char *name, int spanish) {
    size_t i;

    if (name == NULL) return "";
    for (i = 0; i < sizeof kNames / sizeof kNames[0]; i++) {
        if (!strcmp(name, kNames[i].en)) return spanish ? kNames[i].es : kNames[i].en;
    }
    return name;
}

void frStepLine(const FrModel *m, char *out, int cap) {
    const char *name = frStepName(m->name, m->spanish);

    if (m->step > 0 && m->steps > 0) {
        snprintf(out, (size_t)cap, m->spanish ? "Paso %d de %d: %s" : "Step %d of %d: %s", m->step, m->steps, name);
    } else {
        snprintf(out, (size_t)cap, "%s", name);
    }
}

void frFilesLine(const FrModel *m, char *out, int cap) {
    snprintf(out, (size_t)cap, m->spanish ? "%ld archivos" : "%ld files", m->files);
}

/* ---- text ---- */

unsigned frNext(const char **p) {
    const unsigned char *s = (const unsigned char *)*p;
    unsigned c = s[0];
    int n, i;

    if (c == 0) return 0;
    if (c < 0x80) {
        *p += 1;
        return c;
    }
    n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    if (n == 0) {
        *p += 1;
        return '?';
    }
    c &= (unsigned)(0x3F >> n);
    for (i = 1; i <= n; i++) {
        if ((s[i] & 0xC0) != 0x80) {
            *p += i;
            return '?';
        }
        c = (c << 6) | (s[i] & 0x3Fu);
    }
    *p += n + 1;
    return c;
}

static int cpCount(const char *s, size_t bytes) {
    char tmp[FR_LINE_CAP * 4];
    const char *q = tmp;
    int n = 0;

    if (bytes >= sizeof tmp) bytes = sizeof tmp - 1;
    memcpy(tmp, s, bytes);
    tmp[bytes] = '\0';
    while (frNext(&q) != 0) n++;
    return n;
}

int frWrap(const char *text, int maxCols, char lines[][FR_LINE_CAP], int maxLines) {
    int n = 0;
    size_t len = 0;
    const char *p = text;

    if (maxLines <= 0 || maxCols <= 0) return 0;
    lines[0][0] = '\0';
    while (*p != '\0' && n < maxLines) {
        const char *w = p;
        size_t wl;
        int wc;

        while (*p != '\0' && *p != ' ') p++;
        wl = (size_t)(p - w);
        while (*p == ' ') p++;
        wc = cpCount(w, wl);
        if (wc > maxCols) { /* a word longer than a line: cut it at the line's width (bytes of a character stay together) */
            wl = 0;
            wc = 0;
            while (wc < maxCols) {
                const char *q = w + wl;
                (void)frNext(&q);
                wl = (size_t)(q - w);
                wc++;
            }
            p = w + wl;
        }
        if (len > 0 && cpCount(lines[n], len) + 1 + wc > maxCols) {
            if (++n >= maxLines) return maxLines;
            len = 0;
            lines[n][0] = '\0';
        }
        if (len > 0 && len < FR_LINE_CAP - 1) lines[n][len++] = ' ';
        if (len + wl >= FR_LINE_CAP) wl = FR_LINE_CAP - 1 - len;
        memcpy(lines[n] + len, w, wl);
        len += wl;
        lines[n][len] = '\0';
    }
    return len > 0 || n > 0 ? n + 1 : 0;
}

/* ---- the font: 5x7 capitals, digits and the few marks the texts use. Row bits: 0x10 is the leftmost column. ---- */

static const unsigned char kDigits[10][7] = {
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}, {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F},
    {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}, {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E},
    {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E},
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C},
};

static const unsigned char kLetters[26][7] = {
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}, {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E},
    {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}, {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10},
    {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}, {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E},
    {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}, {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F},
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11}, {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}, {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11},
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E},
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}, {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}, {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11},
    {0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04}, {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F},
};

static const struct {
    char c;
    unsigned char rows[7];
} kMarks[] = {
    {'.', {0, 0, 0, 0, 0, 0x0C, 0x0C}},       {',', {0, 0, 0, 0, 0x0C, 0x04, 0x08}},    {':', {0, 0x0C, 0x0C, 0, 0x0C, 0x0C, 0}},
    {';', {0, 0x0C, 0x0C, 0, 0x0C, 0x04, 0x08}}, {'-', {0, 0, 0, 0x1F, 0, 0, 0}},       {'(', {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}},
    {')', {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}}, {'/', {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10}}, {'%', {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}},
    {'!', {0x04, 0x04, 0x04, 0x04, 0x04, 0, 0x04}}, {'?', {0x0E, 0x11, 0x01, 0x02, 0x04, 0, 0x04}},
};

int frGlyph(unsigned cp, unsigned char rows[7], int *accent) {
    size_t i;
    int base = 0;

    *accent = 0;
    memset(rows, 0, 7);
    switch (cp) {
    case 0xC1: case 0xE1: base = 'A'; *accent = 1; break;
    case 0xC9: case 0xE9: base = 'E'; *accent = 1; break;
    case 0xCD: case 0xED: base = 'I'; *accent = 1; break;
    case 0xD3: case 0xF3: base = 'O'; *accent = 1; break;
    case 0xDA: case 0xFA: base = 'U'; *accent = 1; break;
    case 0xDC: case 0xFC: base = 'U'; *accent = 3; break;
    case 0xD1: case 0xF1: base = 'N'; *accent = 2; break;
    default: base = (int)cp; break;
    }
    if (base >= 'a' && base <= 'z') base -= 'a' - 'A';
    if (base >= 'A' && base <= 'Z') {
        memcpy(rows, kLetters[base - 'A'], 7);
        return 1;
    }
    if (base >= '0' && base <= '9') {
        memcpy(rows, kDigits[base - '0'], 7);
        return 1;
    }
    for (i = 0; i < sizeof kMarks / sizeof kMarks[0]; i++) {
        if (kMarks[i].c == base) {
            memcpy(rows, kMarks[i].rows, 7);
            return 1;
        }
    }
    return 0;
}
