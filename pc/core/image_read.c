#include "image_read.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fail(char *err, size_t cap, const char *msg) {
    if (err && cap) snprintf(err, cap, "%s", msg);
}

void imgFramesFree(ImgFrame *f, int n) {
    int i;

    for (i = 0; f && i < n; i++) free(f[i].rgba);
    free(f);
}

static unsigned le16(const uint8_t *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }
static unsigned long le32(const uint8_t *p) { return (unsigned long)p[0] | (unsigned long)p[1] << 8 | (unsigned long)p[2] << 16 | (unsigned long)p[3] << 24; }

/* ---- GIF ---- */

/* Decodes the LZW data of one image (after its minimum code size byte) into idx[count]; sub-blocks are walked from *pos. 0, or -1 for damaged data */
static int gifLzw(const uint8_t *d, size_t len, size_t *pos, int minBits, uint8_t *idx, size_t count) {
    static uint16_t prefix[4096];
    static uint8_t suffix[4096], stack[4097];
    int clear, eoi, next, bits, prev = -1;
    unsigned long acc = 0;
    int have = 0;
    size_t out = 0, blockEnd = 0, p = *pos;
    int blockLen = 0;

    if (minBits < 2 || minBits > 8) return -1;
    clear = 1 << minBits;
    eoi = clear + 1;
    next = clear + 2;
    bits = minBits + 1;
    for (;;) {
        int code, sp = 0;

        while (have < bits) { /* next byte of the sub-blocks */
            if (blockLen == 0) {
                if (p >= len) return -1;
                blockLen = d[p++];
                if (blockLen == 0) { /* the data ended before the end code: what is there is kept */
                    *pos = p;
                    return out > 0 ? 0 : -1;
                }
                blockEnd = p + (size_t)blockLen;
                if (blockEnd > len) return -1;
            }
            acc |= (unsigned long)d[p++] << have;
            have += 8;
            blockLen--;
        }
        code = (int)(acc & (unsigned long)((1 << bits) - 1));
        acc >>= bits;
        have -= bits;
        if (code == clear) {
            next = clear + 2;
            bits = minBits + 1;
            prev = -1;
            continue;
        }
        if (code == eoi) break;
        if (prev < 0) {
            if (code >= clear) return -1;
            if (out < count) idx[out++] = (uint8_t)code;
            prev = code;
            continue;
        }
        {
            int c = code, first;

            if (code >= next) { /* the code being made: prev's string plus its first byte */
                if (code > next) return -1;
                c = prev;
            }
            while (c >= clear) {
                if (sp >= 4096) return -1;
                stack[sp++] = suffix[c];
                c = prefix[c];
            }
            first = c;
            stack[sp++] = (uint8_t)c;
            if (code >= next) {
                /* output prev's string then its first byte */
                int k;

                for (k = sp - 1; k >= 0 && out < count; k--) idx[out++] = stack[k];
                if (out < count) idx[out++] = (uint8_t)first;
            } else {
                int k;

                for (k = sp - 1; k >= 0 && out < count; k--) idx[out++] = stack[k];
            }
            if (next < 4096) {
                prefix[next] = (uint16_t)prev;
                suffix[next] = (uint8_t)first;
                next++;
                if (next == (1 << bits) && bits < 12) bits++;
            }
            prev = code;
        }
        if (out >= count) {
            /* all the pixels are there: skip to the end of the sub-blocks */
            break;
        }
    }
    /* skip what is left of the sub-blocks */
    p = p - 0;
    (void)blockEnd;
    if (blockLen > 0) p += (size_t)blockLen;
    while (p < len && d[p] != 0) p += (size_t)d[p] + 1;
    if (p < len) p++;
    *pos = p;
    return 0;
}

int imgDecodeGif(const uint8_t *d, size_t len, ImgFrame **frames, int *n, char *err, size_t cap) {
    int sw, sh, gsize = 0, nf = 0, delay = 0, transp = -1, disposal = 0, i;
    uint8_t gpal[256 * 3];
    uint8_t *canvas = NULL, *prevCanvas = NULL;
    ImgFrame *out = NULL;
    size_t pos, px;
    long total = 0;

    *frames = NULL;
    *n = 0;
    if (len < 13 || memcmp(d, "GIF8", 4) != 0) { fail(err, cap, "not a GIF file"); return -1; }
    sw = (int)le16(d + 6);
    sh = (int)le16(d + 8);
    if (sw < 1 || sh < 1 || sw > IMG_MAX_SIDE || sh > IMG_MAX_SIDE || (long)sw * (long)sh > IMG_MAX_PIXELS) { fail(err, cap, "the GIF has an unusable size"); return -1; }
    pos = 13;
    if (d[10] & 0x80) {
        gsize = 2 << (d[10] & 7);
        if (pos + (size_t)gsize * 3 > len) { fail(err, cap, "the GIF is cut short"); return -1; }
        memcpy(gpal, d + pos, (size_t)gsize * 3);
        pos += (size_t)gsize * 3;
    }
    px = (size_t)sw * (size_t)sh;
    canvas = (uint8_t *)calloc(px, 4);
    prevCanvas = (uint8_t *)calloc(px, 4);
    if (!canvas || !prevCanvas) { fail(err, cap, "out of memory"); goto bad; }
    while (pos < len) {
        int b = d[pos++];

        if (b == 0x3B) break;
        if (b == 0x21) { /* extension */
            int label;

            if (pos >= len) break;
            label = d[pos++];
            if (label == 0xF9 && pos + 5 < len && d[pos] == 4) {
                disposal = (d[pos + 1] >> 2) & 7;
                transp = (d[pos + 1] & 1) ? d[pos + 4] : -1;
                delay = (int)le16(d + pos + 2);
            }
            while (pos < len && d[pos] != 0) pos += (size_t)d[pos] + 1;
            pos++;
            continue;
        }
        if (b == 0x2C) { /* image */
            int ix, iy, iw, ih, lsize = 0, minBits, y, x, interlaced, pass = 0, row = 0;
            uint8_t lpal[256 * 3];
            const uint8_t *pal = gpal;
            int palN = gsize;
            uint8_t *idx;
            ImgFrame *grown;

            if (pos + 9 > len) { fail(err, cap, "the GIF is cut short"); goto bad; }
            ix = (int)le16(d + pos);
            iy = (int)le16(d + pos + 2);
            iw = (int)le16(d + pos + 4);
            ih = (int)le16(d + pos + 6);
            interlaced = (d[pos + 8] & 0x40) != 0;
            if (d[pos + 8] & 0x80) {
                lsize = 2 << (d[pos + 8] & 7);
                if (pos + 9 + (size_t)lsize * 3 > len) { fail(err, cap, "the GIF is cut short"); goto bad; }
                memcpy(lpal, d + pos + 9, (size_t)lsize * 3);
                pal = lpal;
                palN = lsize;
            }
            pos += 9 + (size_t)lsize * 3;
            if (pos >= len || iw < 1 || ih < 1 || iw > IMG_MAX_SIDE || ih > IMG_MAX_SIDE || (long)iw * (long)ih > IMG_MAX_PIXELS) { fail(err, cap, "the GIF has a bad image"); goto bad; }
            minBits = d[pos++];
            idx = (uint8_t *)malloc((size_t)iw * (size_t)ih);
            if (!idx) { fail(err, cap, "out of memory"); goto bad; }
            if (gifLzw(d, len, &pos, minBits, idx, (size_t)iw * (size_t)ih) != 0) { free(idx); fail(err, cap, "the GIF's picture data is damaged"); goto bad; }
            if (nf >= IMG_MAX_GIF_FRAMES || total + (long)px > IMG_MAX_GIF_PIXELS) { free(idx); break; }
            if (disposal == 3) memcpy(prevCanvas, canvas, px * 4);
            row = 0;
            for (y = 0; y < ih; y++) {
                int dy;

                if (interlaced) {
                    static const int start[4] = {0, 4, 2, 1}, step[4] = {8, 8, 4, 2};

                    while (pass < 4 && start[pass] + row * step[pass] >= ih) { pass++; row = 0; }
                    dy = start[pass < 4 ? pass : 3] + row * step[pass < 4 ? pass : 3];
                    row++;
                } else {
                    dy = y;
                }
                for (x = 0; x < iw; x++) {
                    int c = idx[(size_t)y * (size_t)iw + (size_t)x], cx = ix + x, cy = iy + dy;
                    uint8_t *o;

                    if (cx < 0 || cx >= sw || cy < 0 || cy >= sh || c == transp || c >= palN) continue;
                    o = canvas + ((size_t)cy * (size_t)sw + (size_t)cx) * 4;
                    o[0] = pal[c * 3];
                    o[1] = pal[c * 3 + 1];
                    o[2] = pal[c * 3 + 2];
                    o[3] = 255;
                }
            }
            free(idx);
            grown = (ImgFrame *)realloc(out, (size_t)(nf + 1) * sizeof *out);
            if (!grown) { fail(err, cap, "out of memory"); goto bad; }
            out = grown;
            out[nf].w = sw;
            out[nf].h = sh;
            out[nf].delayCs = delay;
            out[nf].rgba = (uint8_t *)malloc(px * 4);
            if (!out[nf].rgba) { fail(err, cap, "out of memory"); goto bad; }
            memcpy(out[nf].rgba, canvas, px * 4);
            nf++;
            total += (long)px;
            /* what the next frame starts from */
            if (disposal == 2) {
                for (y = 0; y < ih; y++)
                    for (x = 0; x < iw; x++) {
                        int cx = ix + x, cy = iy + y;

                        if (cx >= 0 && cx < sw && cy >= 0 && cy < sh) memset(canvas + ((size_t)cy * (size_t)sw + (size_t)cx) * 4, 0, 4);
                    }
            } else if (disposal == 3) {
                memcpy(canvas, prevCanvas, px * 4);
            }
            delay = 0;
            transp = -1;
            disposal = 0;
            continue;
        }
        break; /* anything else ends the stream */
    }
    free(canvas);
    free(prevCanvas);
    if (nf == 0) { fail(err, cap, "the GIF has no picture"); free(out); return -1; }
    *frames = out;
    *n = nf;
    return 0;
bad:
    free(canvas);
    free(prevCanvas);
    for (i = 0; out && i < nf; i++) free(out[i].rgba);
    free(out);
    return -1;
}

/* ---- BMP ---- */

int imgDecodeBmp(const uint8_t *d, size_t len, ImgFrame *out, char *err, size_t cap) {
    unsigned long dataOff, hdr, comp = 0, used = 0;
    long w, h;
    int bpp, topDown = 0, x, y;
    const uint8_t *pal;
    size_t palN = 0, stride;

    memset(out, 0, sizeof *out);
    if (len < 26 || d[0] != 'B' || d[1] != 'M') { fail(err, cap, "not a BMP file"); return -1; }
    dataOff = le32(d + 10);
    hdr = le32(d + 14);
    if ((hdr != 12 && hdr < 40) || 14 + hdr > len) { fail(err, cap, "the BMP header is damaged"); return -1; }
    if (hdr == 12) {
        w = (long)le16(d + 18);
        h = (long)le16(d + 20);
        bpp = (int)le16(d + 24);
    } else {
        w = (long)(int32_t)le32(d + 18);
        h = (long)(int32_t)le32(d + 22);
        bpp = (int)le16(d + 28);
        comp = le32(d + 30);
        used = le32(d + 46);
    }
    if (h < 0) { topDown = 1; h = -h; }
    if (w < 1 || h < 1 || w > IMG_MAX_SIDE || h > IMG_MAX_SIDE || w * h > IMG_MAX_PIXELS) { fail(err, cap, "the BMP has an unusable size"); return -1; }
    if (comp != 0 && !(comp == 3 && (bpp == 32 || bpp == 16))) { fail(err, cap, "only uncompressed BMP files are read"); return -1; }
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32) { fail(err, cap, "the BMP bit depth is not one of 1, 4, 8, 24 or 32"); return -1; }
    if (bpp <= 8) {
        palN = used ? used : (size_t)1 << bpp;
        if (palN > 256) palN = 256;
    }
    pal = d + 14 + hdr;
    {
        size_t pe = hdr == 12 ? 3 : 4;
        stride = (((size_t)w * (size_t)bpp + 31) / 32) * 4;
        if (14 + hdr + palN * pe > len || dataOff + stride * (size_t)h > len) { fail(err, cap, "the BMP is cut short"); return -1; }
        out->rgba = (uint8_t *)calloc((size_t)w * (size_t)h, 4);
        if (!out->rgba) { fail(err, cap, "out of memory"); return -1; }
        out->w = (int)w;
        out->h = (int)h;
        for (y = 0; y < h; y++) {
            const uint8_t *row = d + dataOff + stride * (size_t)(topDown ? y : h - 1 - y);
            uint8_t *o = out->rgba + (size_t)y * (size_t)w * 4;

            for (x = 0; x < w; x++, o += 4) {
                if (bpp >= 24) {
                    const uint8_t *p = row + (size_t)x * (size_t)(bpp / 8);

                    o[0] = p[2];
                    o[1] = p[1];
                    o[2] = p[0];
                    o[3] = bpp == 32 && p[3] != 0 ? p[3] : 255; /* a 32-bit BMP with every alpha 0 is opaque (most writers leave it unused) */
                } else {
                    unsigned v = bpp == 8 ? row[x] : bpp == 4 ? ((x & 1) ? row[x / 2] & 15 : row[x / 2] >> 4) : (row[x / 8] >> (7 - (x & 7))) & 1;
                    const uint8_t *c;

                    if (v >= palN) v = 0;
                    c = pal + (size_t)v * pe;
                    o[0] = c[2];
                    o[1] = c[1];
                    o[2] = c[0];
                    o[3] = 255;
                }
            }
        }
    }
    return 0;
}
