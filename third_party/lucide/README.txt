Lucide icons, https://lucide.dev (ISC License, LICENSE.txt). Version 0.468.0 (npm package lucide-static).

lucide-subset.ttf is the icon font of lucide-static (font/lucide.ttf) cut down to the glyphs the DW3 Mod Studio draws
(the codepoints in icons.json), so it is 13 KB instead of 680 KB:

  pyftsubset lucide.ttf --unicodes=<codepoints of icons.json> --output-file=lucide-subset.ttf --layout-features='' --no-hinting

The Studio embeds the file as a C array (pc/studio/icon_font_data.cpp, made by pc/studio/tools/make_icon_font.py) and
names the glyphs in pc/studio/icons.h.
