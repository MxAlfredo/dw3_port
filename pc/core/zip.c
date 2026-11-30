#include "zip.h"
#include "png_read.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

static void why_(char *why, size_t n, const char *msg)
{
    if (why != NULL && n > 0) snprintf(why, n, "%s", msg);
}

uint32_t zipCrc32(uint32_t crc, const uint8_t *data, size_t n)
{
    static uint32_t table[256];
    static int ready;
    if (!ready) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = 1;
    }
    crc = ~crc;
    for (size_t i = 0; i < n; i++) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

static uint32_t rd16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | rd16(p + 2) << 16; }
static void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { wr16(p, v & 0xFFFF); wr16(p + 2, v >> 16); }

/* ---- reader ---- */

static int seekTo(FILE *f, uint64_t off)
{
    return fseek(f, (long)off, SEEK_SET);
}

void zipClose(ZipReader *z)
{
    if (z == NULL) return;
    for (int i = 0; i < z->n; i++) free(z->e[i].name);
    free(z->e);
    if (z->f != NULL) fclose(z->f);
    memset(z, 0, sizeof *z);
}

int zipOpen(ZipReader *z, const char *path, char *why, size_t whySize)
{
    memset(z, 0, sizeof *z);
    z->f = fopen(path, "rb");
    if (z->f == NULL) { why_(why, whySize, "the file cannot be opened"); return -1; }
    if (fseek(z->f, 0, SEEK_END) != 0) goto bad_io;
    long size = ftell(z->f);
    if (size < 22) { why_(why, whySize, "it is not a .zip file"); goto bad; }
    z->fileSize = (uint64_t)size;
    size_t tail = size < 65557 ? (size_t)size : 65557;
    uint8_t *buf = (uint8_t *)malloc(tail);
    if (buf == NULL) goto bad_io;
    if (seekTo(z->f, (uint64_t)size - tail) != 0 || fread(buf, 1, tail, z->f) != tail) { free(buf); goto bad_io; }
    long eocd = -1;
    for (long i = (long)tail - 22; i >= 0; i--)
        if (rd32(buf + i) == 0x06054b50u) { eocd = i; break; }
    if (eocd < 0) { free(buf); why_(why, whySize, "it is not a .zip file"); goto bad; }
    uint32_t disk = rd16(buf + eocd + 4), total = rd16(buf + eocd + 10), cdSize = rd32(buf + eocd + 12), cdOff = rd32(buf + eocd + 16);
    uint32_t entriesOnDisk = rd16(buf + eocd + 8);
    free(buf);
    if (disk != 0 || entriesOnDisk != total) { why_(why, whySize, "multi-disk archives are not supported"); goto bad; }
    if (total == 0xFFFF || cdSize == 0xFFFFFFFFu || cdOff == 0xFFFFFFFFu) { why_(why, whySize, "zip64 archives are not supported"); goto bad; }
    if ((uint64_t)cdOff + cdSize > z->fileSize) { why_(why, whySize, "the archive's directory is damaged"); goto bad; }
    uint8_t *cd = (uint8_t *)malloc(cdSize > 0 ? cdSize : 1);
    if (cd == NULL) goto bad_io;
    if (seekTo(z->f, cdOff) != 0 || fread(cd, 1, cdSize, z->f) != cdSize) { free(cd); goto bad_io; }
    z->e = (ZipEntry *)calloc(total > 0 ? total : 1, sizeof(ZipEntry));
    if (z->e == NULL) { free(cd); goto bad_io; }
    size_t at = 0;
    for (uint32_t i = 0; i < total; i++) {
        if (at + 46 > cdSize || rd32(cd + at) != 0x02014b50u) { free(cd); why_(why, whySize, "the archive's directory is damaged"); goto bad; }
        const uint8_t *h = cd + at;
        uint32_t flags = rd16(h + 8), method = rd16(h + 10), nameLen = rd16(h + 28), extraLen = rd16(h + 30), commentLen = rd16(h + 32);
        if (at + 46 + nameLen + extraLen + commentLen > cdSize) { free(cd); why_(why, whySize, "the archive's directory is damaged"); goto bad; }
        if (flags & 1) { free(cd); why_(why, whySize, "encrypted archives are not supported"); goto bad; }
        if (method != 0 && method != 8) { free(cd); why_(why, whySize, "an entry uses a compression this reader does not know (only store and deflate)"); goto bad; }
        ZipEntry *e = &z->e[i];
        e->name = (char *)malloc((size_t)nameLen + 1);
        if (e->name == NULL) { free(cd); z->n = (int)i; goto bad_io; }
        memcpy(e->name, h + 46, nameLen);
        e->name[nameLen] = '\0';
        z->n = (int)i + 1;
        e->crc = rd32(h + 16);
        e->csize = rd32(h + 20);
        e->usize = rd32(h + 24);
        e->localOff = rd32(h + 42);
        e->method = (uint16_t)method;
        e->isDir = nameLen > 0 && e->name[nameLen - 1] == '/';
        if (e->csize == 0xFFFFFFFFu || e->usize == 0xFFFFFFFFu || e->localOff == 0xFFFFFFFFu) { free(cd); why_(why, whySize, "zip64 archives are not supported"); goto bad; }
        at += 46 + nameLen + extraLen + commentLen;
    }
    free(cd);
    z->n = (int)total;
    return 0;
bad_io:
    why_(why, whySize, "the archive cannot be read");
bad:
    zipClose(z);
    return -1;
}

int zipReadEntry(ZipReader *z, int i, uint8_t **data, size_t *len, size_t maxSize, char *why, size_t whySize)
{
    *data = NULL;
    *len = 0;
    if (i < 0 || i >= z->n) { why_(why, whySize, "no such entry"); return -1; }
    const ZipEntry *e = &z->e[i];
    if (e->usize > maxSize) { why_(why, whySize, "an entry is bigger than the size limit"); return -1; }
    uint8_t lh[30];
    if (seekTo(z->f, e->localOff) != 0 || fread(lh, 1, 30, z->f) != 30 || rd32(lh) != 0x04034b50u) { why_(why, whySize, "an entry's header is damaged"); return -1; }
    uint64_t dataOff = (uint64_t)e->localOff + 30 + rd16(lh + 26) + rd16(lh + 28);
    if (dataOff + e->csize > z->fileSize) { why_(why, whySize, "an entry runs past the end of the archive"); return -1; }
    uint8_t *out = (uint8_t *)malloc((size_t)e->usize + 1);
    uint8_t *raw = (uint8_t *)malloc((size_t)e->csize + 1);
    if (out == NULL || raw == NULL) { free(out); free(raw); why_(why, whySize, "out of memory"); return -1; }
    int ok = seekTo(z->f, dataOff) == 0 && fread(raw, 1, e->csize, z->f) == e->csize;
    if (!ok) why_(why, whySize, "the archive cannot be read");
    if (ok && e->method == 0) {
        ok = e->csize == e->usize;
        if (ok) memcpy(out, raw, e->usize);
        else why_(why, whySize, "an entry's sizes do not match");
    } else if (ok) {
        size_t produced = 0;
        ok = pngInflate(raw, e->csize, out, e->usize, &produced) == 0 && produced == e->usize;
        if (!ok) why_(why, whySize, "an entry is corrupt (it does not inflate)");
    }
    free(raw);
    if (ok && zipCrc32(0, out, e->usize) != e->crc) {
        ok = 0;
        why_(why, whySize, "an entry's checksum does not match");
    }
    if (!ok) { free(out); return -1; }
    *data = out;
    *len = e->usize;
    return 0;
}

/* ---- writer ---- */

int zipWriterOpen(ZipWriter *w, const char *path)
{
    memset(w, 0, sizeof *w);
    w->f = fopen(path, "wb");
    return w->f != NULL ? 0 : -1;
}

static void dosTime(uint16_t *t, uint16_t *d)
{
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    int y = tm != NULL ? tm->tm_year + 1900 : 1980;
    if (y < 1980) y = 1980;
    *t = tm != NULL ? (uint16_t)(tm->tm_hour << 11 | tm->tm_min << 5 | tm->tm_sec / 2) : 0;
    *d = tm != NULL ? (uint16_t)((y - 1980) << 9 | (tm->tm_mon + 1) << 5 | tm->tm_mday) : 0x21;
}

static int addEntry(ZipWriter *w, const char *name, int isDir, const char *src, uint64_t *size)
{
    if (w->f == NULL || w->failed) return -1;
    size_t nameLen = strlen(name);
    if (nameLen == 0 || nameLen > 0xFFFF || w->pos > 0x7FFF0000u) { w->failed = 1; return -1; }
    FILE *in = NULL;
    uint32_t crc = 0;
    uint64_t len = 0;
    if (!isDir) {
        in = fopen(src, "rb");
        if (in == NULL) return -1; /* a file that vanished: the caller decides; the archive stays consistent */
        uint8_t buf[65536];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
            crc = zipCrc32(crc, buf, n);
            len += n;
        }
        if (ferror(in) || len > 0x7FFF0000u) { fclose(in); return -1; }
        rewind(in);
    }
    if (w->n == w->cap) {
        int cap = w->cap > 0 ? w->cap * 2 : 64;
        if (cap > 0xFFFE) { if (in) fclose(in); w->failed = 1; return -1; }
        ZipEntry *e = (ZipEntry *)realloc(w->e, (size_t)cap * sizeof(ZipEntry));
        if (e == NULL) { if (in) fclose(in); w->failed = 1; return -1; }
        w->e = e;
        w->cap = cap;
    }
    ZipEntry *e = &w->e[w->n];
    memset(e, 0, sizeof *e);
    e->name = (char *)malloc(nameLen + 2);
    if (e->name == NULL) { if (in) fclose(in); w->failed = 1; return -1; }
    memcpy(e->name, name, nameLen);
    if (isDir && name[nameLen - 1] != '/') e->name[nameLen++] = '/';
    e->name[nameLen] = '\0';
    e->isDir = isDir;
    e->crc = crc;
    e->csize = e->usize = (uint32_t)len;
    e->localOff = (uint32_t)w->pos;
    uint16_t t, d;
    dosTime(&t, &d);
    uint8_t h[30];
    memset(h, 0, sizeof h);
    wr32(h, 0x04034b50u);
    wr16(h + 4, 20);
    wr16(h + 6, 0x0800); /* UTF-8 names */
    wr16(h + 10, t);
    wr16(h + 12, d);
    wr32(h + 14, crc);
    wr32(h + 18, e->csize);
    wr32(h + 22, e->usize);
    wr16(h + 26, (uint32_t)nameLen);
    int ok = fwrite(h, 1, 30, w->f) == 30 && fwrite(e->name, 1, nameLen, w->f) == nameLen;
    w->pos += 30 + nameLen;
    if (ok && in != NULL) {
        uint8_t buf[65536];
        uint64_t left = len;
        while (ok && left > 0) {
            size_t want = left < sizeof buf ? (size_t)left : sizeof buf;
            ok = fread(buf, 1, want, in) == want && fwrite(buf, 1, want, w->f) == want;
            left -= want;
        }
        w->pos += len - left;
    }
    if (in != NULL) fclose(in);
    w->n++;
    if (!ok) { w->failed = 1; return -1; }
    if (size != NULL) *size = len;
    return 0;
}

int zipAddDir(ZipWriter *w, const char *name) { return addEntry(w, name, 1, NULL, NULL); }

int zipAddFile(ZipWriter *w, const char *name, const char *srcPath, uint64_t *size) { return addEntry(w, name, 0, srcPath, size); }

int zipWriterClose(ZipWriter *w)
{
    int ok = w->f != NULL && !w->failed;
    uint32_t cdOff = (uint32_t)w->pos;
    uint16_t t, d;
    dosTime(&t, &d);
    uint64_t cdSize = 0;
    for (int i = 0; ok && i < w->n; i++) {
        const ZipEntry *e = &w->e[i];
        size_t nameLen = strlen(e->name);
        uint8_t h[46];
        memset(h, 0, sizeof h);
        wr32(h, 0x02014b50u);
        wr16(h + 4, 20);
        wr16(h + 6, 20);
        wr16(h + 8, 0x0800);
        wr16(h + 12, t);
        wr16(h + 14, d);
        wr32(h + 16, e->crc);
        wr32(h + 20, e->csize);
        wr32(h + 24, e->usize);
        wr16(h + 28, (uint32_t)nameLen);
        if (e->isDir) wr32(h + 38, 0x10); /* MS-DOS directory attribute */
        wr32(h + 42, e->localOff);
        ok = fwrite(h, 1, 46, w->f) == 46 && fwrite(e->name, 1, nameLen, w->f) == nameLen;
        cdSize += 46 + nameLen;
    }
    if (ok) {
        uint8_t h[22];
        memset(h, 0, sizeof h);
        wr32(h, 0x06054b50u);
        wr16(h + 8, (uint32_t)w->n);
        wr16(h + 10, (uint32_t)w->n);
        wr32(h + 12, (uint32_t)cdSize);
        wr32(h + 16, cdOff);
        ok = fwrite(h, 1, 22, w->f) == 22;
    }
    if (w->f != NULL && fclose(w->f) != 0) ok = 0;
    for (int i = 0; i < w->n; i++) free(w->e[i].name);
    free(w->e);
    memset(w, 0, sizeof *w);
    return ok ? 0 : -1;
}
