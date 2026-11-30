Inter, https://rsms.me/inter (SIL Open Font License 1.1, LICENSE.txt). Version 4.1 (Inter-4.1.zip, extras/ttf/Inter-Regular.ttf).

Source: https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip
sha256 of the zip: 9883fdd4a49d4fb66bd8177ba6625ef9a64aa45899767dde3d36aa425756b11e

inter-subset.ttf (24 KB, sha256 7a111a2b00c66aca049a0537b58109d816a78427c974a9519e678cb2c4f9eb55) is Inter Regular cut down to
Basic Latin, Latin-1, Latin Extended-A (Spanish accents, n with tilde, the inverted ? and !), general punctuation, the euro sign,
arrows and the minus and times signs:

  pyftsubset Inter-Regular.ttf --unicodes=U+0020-007E,U+00A0-00FF,U+0100-017F,U+2010-2027,U+2030-203A,U+20AC,U+2190-2193,U+2212,U+00D7 \
      --output-file=inter-subset.ttf --layout-features='' --no-hinting --name-IDs='*'

Inter declares no Reserved Font Name, so the subset keeps its name. The Studio embeds the file as a C array
(pc/studio/font_data.cpp, made by pc/studio/tools/make_icon_font.py).
