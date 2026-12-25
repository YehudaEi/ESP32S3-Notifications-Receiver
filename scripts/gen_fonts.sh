#!/usr/bin/env bash
# Regenerates src/ui/fonts. Needs Node.js and Python; the output is committed, so a normal
# build does not. Rubik, Noto Emoji and Noto Color Emoji
# are under the SIL Open Font License.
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

# The moon of "do not disturb", in one colour so that the watch can paint it.
# Noto Emoji is split over many files, and unicode.json lists what is in each one.
moon=$(node -p "Object.entries(require('./$emoji_dir/../unicode.json')).find(([, list]) =>
  list.split(',').some((part) => {
    const [low, high = low] = part.replace(/U\\+/i, '').split('-').map((n) => parseInt(n, 16));
    return low <= 0x1f319 && 0x1f319 <= high;
  }))[0].replace(/[[\\]]/g, '')")
npx lv_font_conv --size 18 --bpp 4 --format lvgl --no-compress \
  --font "$emoji_dir/noto-emoji-$moon-400-normal.woff" -r 0x1F319 \
  --lv-font-name font_moon --lv-include lvgl.h -o "$out/font_moon.c"

# The emoji in colour
noto=https://raw.githubusercontent.com/googlefonts/noto-emoji/v2026-09-24-unicode18_0
curl -sSfL -o NotoColorEmoji.ttf "$noto/2D/fonts/NotoColorEmoji.ttf"
python3 -m venv venv
venv/bin/pip install --quiet fonttools==4.60.1 pillow==13.0.0
venv/bin/python "$out/../../../scripts/gen_emoji.py" NotoColorEmoji.ttf "$out"

# The generated header records the full command, and with it the local path
sed -i "s#-o $out/#-o src/ui/fonts/#" "$out"/font_{small,body,title,clock,moon}.c

ls -la "$out"
