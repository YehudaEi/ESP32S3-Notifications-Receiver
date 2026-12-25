# Development

## Setup

Needed: Linux (or WSL), Python 3.12 or newer, and the tools from Zephyr's
[Getting Started Guide](https://docs.zephyrproject.org/latest/develop/getting_started/index.html).
Zephyr itself is pinned in `west.yml`, and goes next to this repository, not inside it:

```bash
mkdir ynotificator-ws && cd ynotificator-ws
python3 -m venv .venv && . .venv/bin/activate && pip install west
git clone https://github.com/YehudaEi/ESP32S3-Notifications-Receiver ynotificator
west init -l ynotificator
west update --narrow -o=--depth=1
west packages pip --install
west sdk install -t xtensa-espressif_esp32s3_zephyr-elf
west blobs fetch hal_espressif
```

The `blobs` step is needed again when Zephyr's version changes.

## Firmware

From the `ynotificator` directory:

```bash
west build -b esp32s3_touch_lcd_1_28/esp32s3/procpu
west flash
west espressif monitor
```

If the board does not enter flash mode: hold BOOT, press RESET, release BOOT.

A board that ran a firmware from before 2.0 needs its settings erased once, or no
phone can pair with it:

```bash
esptool --port /dev/ttyACM0 erase-region 0xfb0000 0x30000
```

## Simulator

The same UI in a window on the computer, without Bluetooth. Needs SDL2
(`libsdl2-dev`).

```bash
west build -b native_sim/native/64 -d build-sim
build-sim/zephyr/zephyr.exe
```

The mouse is the finger. The terminal is a shell that plays the phone:

| Command | |
| --- | --- |
| `phone demo` | connect and send a set of notifications |
| `phone notify <app> <title> <text>` | one notification, ASCII only |
| `phone call <name>`, `phone find on` | a call, find the watch |
| `phone volume <percent>` | the volume changed on the phone |
| `phone list` | what the watch holds |
| `signal weak`, `signal good` | the end of the range |
| `pair 123456`, `pair` | show and hide a pairing code |

## Tests

| What | How |
| --- | --- |
| Protocol, store, link, time, battery | `west build -b native_sim/native/64 -d build-unit tests/unit -t run` |
| UI, from touches to events, with screenshots | `scripts/simulator.py build-sim/zephyr/zephyr.exe -o shots` |
| Bluetooth over a simulated radio | `tests/bsim/run.sh` |
| The app | `cd AndroidApp && ./gradlew testDebugUnitTest lintDebug assembleDebug` |

`simulator.py` needs Xvfb, xdotool and ImageMagick. The app needs JDK 21 and the
Android SDK. Its tests draw the screens into `app/build/outputs/screens`.

The simulated radio is [BabbleSim](https://babblesim.github.io), on Linux only. Once,
from the workspace directory (needs `libfftw3-dev` and `gcc-multilib`):

```bash
west config manifest.group-filter -- +babblesim && west update
make -C tools/bsim everything -j4
```

and in every shell:

```bash
export ZEPHYR_BASE=$PWD/zephyr BSIM_OUT_PATH=$PWD/tools/bsim BSIM_COMPONENTS_PATH=$PWD/tools/bsim/components
```

## Fonts

`scripts/gen_fonts.sh` regenerates `src/ui/fonts` (needs Node.js and Python). Run it to
add characters or sizes. The sources are Rubik, Noto Emoji and Noto Color Emoji, under the
Open Font License.

The emoji are pictures and not letters: `emoji.bin`, about 2 MB, which
`scripts/gen_emoji.py` makes and `font_emoji.c` shows.
