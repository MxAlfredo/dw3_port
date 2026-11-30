#ifndef CORE_JSON_H
#define CORE_JSON_H

/*
 * The headless JSON reader (ADR-018 section 1), part of libdw3core: portable C99, libc only (no game header, no mods,
 * no log, no global state). The content core (shim/content.h) re-exports it, so its callers do not change.
 */

#include <stddef.h>
#include <stdint.h>

/* t: 0 number, 1 string, 2 object, 3 other (a boolean: num is 1 for true, 0 for false and null; a null also has str "null", so the writer keeps it), 4 list (the elements in v, n of them; keys NULL) */
typedef struct ExtJson {
    int t;
    double num;
    char *str;
    int n;
    char **keys;
    struct ExtJson *v;
} ExtJson;

/* 0 and an object in *out, or -1 (not JSON, or not an object; nothing to free) */
int extJsonParse(const uint8_t *data, size_t len, ExtJson *out);
void extJsonFree(ExtJson *j);
const ExtJson *extJsonGet(const ExtJson *o, const char *key); /* NULL when absent or `o` is no object */
int extWhole(double d, long lo, long hi);                      /* d is a whole number in lo..hi */
int extValidKey(const char *key);                              /* 1-48 characters of a-z, 0-9, - and _ */


/*
 * Writing. extJsonWrite prints a tree with stable 2-space formatting: an object member or a list element a line,
 * a list of scalars on one line, a trailing newline. The same text comes back from parse -> write -> parse -> write
 * (a null is kept as a null). The pieces below let a caller write a typed model in the same layout by hand.
 */
typedef struct ExtJsonBuf {
    char *data; /* NUL-terminated */
    size_t len, cap;
    int failed; /* out of memory: the rest of the calls do nothing */
} ExtJsonBuf;

void extJsonBufFree(ExtJsonBuf *b);
void extJsonBufPut(ExtJsonBuf *b, const char *s);
void extJsonPutString(ExtJsonBuf *b, const char *s);             /* quoted and escaped */
void extJsonPutNumber(ExtJsonBuf *b, double d);                  /* whole numbers without a fraction */
void extJsonPutSep(ExtJsonBuf *b, int depth, int first);         /* before a member or element: newline, and a comma unless `first` */
void extJsonPutKey(ExtJsonBuf *b, int depth, int first, const char *key); /* a separator and `"key": ` */
void extJsonPutClose(ExtJsonBuf *b, int depth, int any, char ch);  /* the closing } or ] (on its own line when `any`) */
void extJsonPutValue(ExtJsonBuf *b, const ExtJson *j, int depth);
/* 0 and a malloc'ed text in *out (with its length), or -1 out of memory */
int extJsonWrite(const ExtJson *j, char **out, size_t *len);

#endif
