#ifndef PC_ZIP_H
#define PC_ZIP_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/*
 * A small .zip reader and writer (Studio: export a mod, install one from an archive).
 *
 * Portable C99, libc only (the reader's inflate is pngInflate of png_read.c, so the archive's entries may be
 * stored or deflated by any zip tool). Not supported, and refused with a reason: encryption, zip64 (4 GiB
 * entries or 65535 entries or more), multi-disk archives, compression other than store and deflate. The
 * writer stores (the files of a mod are mostly PNG, WAV and JPEG already). Names are UTF-8 with '/' separators.
 *
 * This unit never touches the file system beyond the archive itself: deciding where an entry goes is the
 * caller's job (and the place to refuse "../" and absolute names).
 */

typedef struct ZipEntry {
    char *name;
    uint32_t crc, csize, usize, localOff;
    uint16_t method; /* 0 stored, 8 deflate */
    int isDir;       /* the name ends in '/' */
} ZipEntry;

typedef struct ZipReader {
    FILE *f;
    ZipEntry *e;
    int n;
    uint64_t fileSize;
} ZipReader;

/* 0 on success; else -1 with a short reason in why (NULL allowed). */
int zipOpen(ZipReader *z, const char *path, char *why, size_t whySize);
void zipClose(ZipReader *z);
/* The entry's bytes, malloc'ed (*len may be 0, *data is then a valid 1-byte block), CRC-32 checked. -1 on a corrupt entry or one over maxSize. */
int zipReadEntry(ZipReader *z, int i, uint8_t **data, size_t *len, size_t maxSize, char *why, size_t whySize);

typedef struct ZipWriter {
    FILE *f;
    ZipEntry *e;
    int n, cap;
    uint64_t pos;
    int failed;
} ZipWriter;

int zipWriterOpen(ZipWriter *w, const char *path);
/* A folder entry ("<name>/" is written). */
int zipAddDir(ZipWriter *w, const char *name);
/* The file at srcPath as the entry `name`; *size gets its length. -1 when it cannot be read or is over 4 GiB. */
int zipAddFile(ZipWriter *w, const char *name, const char *srcPath, uint64_t *size);
/* Writes the central directory and closes the file; -1 when anything failed along the way (the partial file is left for the caller to remove). */
int zipWriterClose(ZipWriter *w);

uint32_t zipCrc32(uint32_t crc, const uint8_t *data, size_t n);

#endif
