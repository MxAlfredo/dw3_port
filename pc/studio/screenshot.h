// Saves what the window shows as a PNG (the headless proof of `--studio-shot`).
#ifndef DW3_STUDIO_SCREENSHOT_H
#define DW3_STUDIO_SCREENSHOT_H

// Reads the framebuffer of the current GL context (call it after drawing, before the buffers swap) and writes a
// truecolour PNG. Returns true on success.
bool saveFramebufferPng(const char *path, int width, int height);

#endif
