#!/usr/bin/env bash
# Regenerates src/ui/fonts. Needs Node.js; the output is committed, so a normal
# build does not. Rubik and Noto Emoji are under the SIL Open Font License.
set -euo pipefail

out="$(cd "$(dirname "$0")/.." && pwd)/src/ui/fonts"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cd "$work"
npm init -y >/dev/null
npm install --silent lv_font_conv@1.5.3 @fontsource/rubik@5 @fontsource/noto-emoji@5

rubik=node_modules/@fontsource/rubik/files
emoji_dir=node_modules/@fontsource/noto-emoji/files

text_font() { # name size weight
  npx lv_font_conv --size "$2" --bpp 4 --format lvgl --no-compress \
    --font "$rubik/rubik-latin-$3-normal.woff" \
    -r 0x20-0x7E -r 0xA0-0xFF -r 0x2010-0x2027 -r 0x2030-0x203A -r 0x20AC -r 0x2122 \
    --font "$rubik/rubik-latin-ext-$3-normal.woff" -r 0x100-0x17F \
    --font "$rubik/rubik-hebrew-$3-normal.woff" -r 0x5B0-0x5F4 -r 0x20AA \
    --font "$rubik/rubik-cyrillic-$3-normal.woff" -r 0x400-0x45F \
    --lv-font-name "$1" --lv-include lvgl.h --lv-fallback font_emoji -o "$out/$1.c"
}

text_font font_small 14 400
text_font font_body 18 400
text_font font_title 22 500

npx lv_font_conv --size 60 --bpp 4 --format lvgl --no-compress \
  --font "$rubik/rubik-latin-500-normal.woff" --symbols '0123456789:-' \
  --lv-font-name font_clock --lv-include lvgl.h -o "$out/font_clock.c"

# Noto Emoji is split over many files, and the converter rejects a range that a
# file does not have. unicode.json lists what is in each one.
cat > emoji.js <<'JS'
const fs = require('fs');
const wanted = [[0x203c, 0x203c], [0x2049, 0x2049], [0x2190, 0x21ff], [0x2300, 0x23ff],
  [0x25a0, 0x27bf], [0x2900, 0x297f], [0x2b00, 0x2bff], [0x1f300, 0x1f64f],
  [0x1f680, 0x1f6ff], [0x1f7e0, 0x1f7eb], [0x1f900, 0x1faff]];
const subsets = JSON.parse(fs.readFileSync('node_modules/@fontsource/noto-emoji/unicode.json'));
for (const [name, list] of Object.entries(subsets)) {
  const ranges = [];
  for (const part of list.replace(/U\+/gi, '').split(',')) {
    const [lo, hi = lo] = part.split('-');
    for (const [a, b] of wanted) {
      const from = Math.max(parseInt(lo, 16), a), to = Math.min(parseInt(hi, 16), b);
      if (from <= to) ranges.push(`-r\n0x${from.toString(16)}-0x${to.toString(16)}`);
    }
  }
  if (ranges.length) {
    const id = name.replace(/[[\]]/g, '');
    console.log(`--font\n${process.argv[2]}/noto-emoji-${id}-400-normal.woff\n${ranges.join('\n')}`);
  }
}
JS
mapfile -t args < <(node emoji.js "$emoji_dir")
npx lv_font_conv --size 18 --bpp 2 --format lvgl --no-compress "${args[@]}" \
  --lv-font-name font_emoji --lv-include lvgl.h -o "$out/font_emoji.c"

# The generated header records the full command, and with it the local path
sed -i "s#-o $out/#-o src/ui/fonts/#" "$out"/*.c

ls -la "$out"
