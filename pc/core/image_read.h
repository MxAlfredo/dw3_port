#ifndef CORE_IMAGE_READ_H
#define CORE_IMAGE_READ_H

/*
 * Small readers for the pictures a modder may have besides a PNG (the Studio's "New emote..." takes any picture): GIF (still or animated, every frame composed
 * on the logical screen) and BMP (uncompressed 1, 4, 8, 24 and 32 bits). JPEG is read by shim/jpeg_read.h and PNG by png_read.h. Portable C, libc only, no state;
 * a damaged file never reads outside the data and fails with a reason. Written for the port (no vendored library).
 */

#include <stddef.h>
#include <stdint.h>

#define IMG_MAX_SIDE 4096
#define IMG_MAX_PIXELS (4L * 1024 * 1024)       /* one picture (a 2048 x 2048 one): its RGBA is 16 MB */
#define IMG_MAX_GIF_FRAMES 600
#define IMG_MAX_GIF_PIXELS (16L * 1024 * 1024)  /* all the frames of a GIF together: at most 64 MB of RGBA (more frames are dropped) */

typedef struct ImgFrame {
    int w, h;
    uint8_t *rgba; /* w * h * 4, alpha 0 transparent */
    int delayCs;   /* a GIF frame's delay in hundredths of a second (0 when the file says none); 0 for a BMP */
} ImgFrame;

/* 0 and *frames (malloc'ed array of *n, each with its own rgba), or -1 with the reason in err */
int imgDecodeGif(const uint8_t *data, size_t len, ImgFrame **frames, int *n, char *err, size_t errCap);
int imgDecodeBmp(const uint8_t *data, size_t len, ImgFrame *out, char *err, size_t errCap);
void imgFramesFree(ImgFrame *frames, int n);

#endif
