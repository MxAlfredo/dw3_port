/* Host test of core/zip.c: write, read back, a deflate archive made by another tool, and corrupt archives. Links only libdw3core.a. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/zip.h"

static int failures;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

/* python's zipfile, deflated: mod/a.txt = "hello deflate " x 200 */
static const unsigned char kDeflateZip[] = {
    0x50, 0x4b, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0x4f, 0x7c, 0x79, 0x5d, 0x8e, 0x38,
    0xea, 0x45, 0x26, 0x00, 0x00, 0x00, 0xf0, 0x0a, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x6d, 0x6f,
    0x64, 0x2f, 0x61, 0x2e, 0x74, 0x78, 0x74, 0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0x57, 0x48, 0x49, 0x4d,
    0xcb, 0x49, 0x2c, 0x49, 0x55, 0xc8, 0x18, 0xe5, 0x8d, 0xf2, 0x46, 0x79, 0xa3, 0xbc, 0x51, 0xde,
    0x28, 0x6f, 0x94, 0x37, 0xca, 0x1b, 0xe5, 0x8d, 0xf2, 0x86, 0x15, 0x0f, 0x00, 0x50, 0x4b, 0x01,
    0x02, 0x14, 0x03, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0x4f, 0x7c, 0x79, 0x5d, 0x8e, 0x38, 0xea,
    0x45, 0x26, 0x00, 0x00, 0x00, 0xf0, 0x0a, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x01, 0x00, 0x00, 0x00, 0x00, 0x6d, 0x6f, 0x64, 0x2f, 0x61,
    0x2e, 0x74, 0x78, 0x74, 0x50, 0x4b, 0x05, 0x06, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00,
    0x37, 0x00, 0x00, 0x00, 0x4d, 0x00, 0x00, 0x00, 0x00, 0x00
};

static void put(const char *path, const void *data, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (f) { fwrite(data, 1, n, f); fclose(f); }
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    char p[512], q[512], why[160];
    ZipReader z;
    uint8_t *d;
    size_t n;

    snprintf(p, sizeof p, "%s/in.bin", dir);
    snprintf(q, sizeof q, "%s/out.zip", dir);
    static uint8_t blob[100000];
    for (size_t i = 0; i < sizeof blob; i++) blob[i] = (uint8_t)(i * 7 + (i >> 8));
    put(p, blob, sizeof blob);
    ZipWriter w;
    uint64_t size = 0;
    CHECK(zipWriterOpen(&w, q) == 0);
    CHECK(zipAddDir(&w, "mod") == 0);
    CHECK(zipAddFile(&w, "mod/blob.bin", p, &size) == 0 && size == sizeof blob);
    put(p, "", 0);
    CHECK(zipAddFile(&w, "mod/empty.txt", p, &size) == 0 && size == 0);
    CHECK(zipAddFile(&w, "mod/missing.txt", "/nonexistent/x", &size) != 0); /* a vanished file does not poison the archive */
    CHECK(zipWriterClose(&w) == 0);

    CHECK(zipOpen(&z, q, why, sizeof why) == 0 && z.n == 3);
    CHECK(strcmp(z.e[0].name, "mod/") == 0 && z.e[0].isDir);
    CHECK(zipReadEntry(&z, 1, &d, &n, 1 << 20, why, sizeof why) == 0 && n == sizeof blob && memcmp(d, blob, n) == 0);
    free(d);
    CHECK(zipReadEntry(&z, 2, &d, &n, 1 << 20, why, sizeof why) == 0 && n == 0);
    free(d);
    CHECK(zipReadEntry(&z, 1, &d, &n, 1000, why, sizeof why) != 0); /* over the size limit */
    zipClose(&z);

    /* a deflate archive from another tool */
    put(q, kDeflateZip, sizeof kDeflateZip);
    CHECK(zipOpen(&z, q, why, sizeof why) == 0 && z.n == 1 && z.e[0].method == 8);
    CHECK(zipReadEntry(&z, 0, &d, &n, 1 << 20, why, sizeof why) == 0 && n == 2800 && memcmp(d, "hello deflate hello deflate ", 28) == 0);
    free(d);
    zipClose(&z);

    /* a flipped data byte: the checksum (or the inflate) refuses it */
    unsigned char bad[sizeof kDeflateZip];
    memcpy(bad, kDeflateZip, sizeof bad);
    bad[40] ^= 0x55;
    put(q, bad, sizeof bad);
    CHECK(zipOpen(&z, q, why, sizeof why) == 0);
    CHECK(zipReadEntry(&z, 0, &d, &n, 1 << 20, why, sizeof why) != 0);
    zipClose(&z);

    /* not a zip, truncated, empty */
    put(q, "this is not a zip file at all", 29);
    CHECK(zipOpen(&z, q, why, sizeof why) != 0);
    put(q, kDeflateZip, sizeof kDeflateZip - 10);
    CHECK(zipOpen(&z, q, why, sizeof why) != 0);
    put(q, "", 0);
    CHECK(zipOpen(&z, q, why, sizeof why) != 0);
    CHECK(zipCrc32(0, (const uint8_t *)"123456789", 9) == 0xCBF43926u);

    printf(failures ? "ziptest: %d FAILED\n" : "ziptest: ok\n", failures);
    return failures != 0;
}
