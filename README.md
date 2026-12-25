# YNotificator

A small round screen that shows your phone's notifications, so the phone can stay in
the other room. Zephyr firmware for the
[Waveshare ESP32-S3-Touch-LCD-1.28](https://docs.zephyrproject.org/latest/boards/waveshare/esp32s3_touch_lcd_1_28/doc/index.html),
and an Android app that feeds it over Bluetooth Low Energy.

![The watch: clock, notification, quick replies, quick settings, media, call, pairing, find](docs/images/watch.png)

> **Status:** used on the real board with an Android 15 phone, and tested in simulation.
> Not tried on hardware yet: answering real calls, deleting from the phone to the watch,
> "delete all", finding the watch, the battery, coming back from out of range and a whole day
> of use.

## What it does

- **Notifications** open by themselves, in Hebrew, English and emoji in colour. Swipe between
  them, and delete them on the phone too or only from the watch. What you delete on one side disappears from the other,
  also after being out of range. What arrived meanwhile alerts when you are back.
- **App icons** next to the name of the app, from the phone itself, so every app has its own.
- **Answers:** quick replies and the notification's own actions, from the watch.
- **Calls:** who is calling, with answer, decline and silence.
- **Media:** what is playing and how far it is, with play and skip. The rim is the song,
  and turns yellow to show the volume of the phone when that changes.
- **Find** the phone from the watch, at full volume even on silent and with a window that
  stops it, and the watch from the phone.
- **Clock** that follows the phone, with how many notifications wait and how many of them
  are new, both batteries, and a warning when the signal
  gets weak, before the phone is out of range. The watch is in Hebrew or in
  English, like the phone.
- **Quiet:** do not disturb on the watch, quiet hours, and per app rules on the phone.
- **Private:** the link is encrypted, pairing takes a code from the watch's screen, and
  only one phone can be paired.

## On the watch

| From | Do | |
| --- | --- | --- |
| Clock | swipe up | notifications |
| | swipe down | quick settings: brightness, screen time, do not disturb, wake on motion, find phone, forget phone |
| | swipe left | media |
| Notification | swipe left or right | next, previous |
| | swipe up at the end of the text | remove from the watch only, with undo |
| | swipe down | back to the clock |
| | list button | actions and replies |
| | bin | delete on the phone too, with undo |
| | hold the bin | delete all, or clear only the watch |

## Install

1. Download `ynotificator-watch.bin` and `ynotificator-phone.apk`: sign in to GitHub, open the
   latest [successful run on master](../../actions/workflows/ci.yml?query=branch%3Amaster+is%3Asuccess),
   and they are at the bottom, for 90 days. Not from other runs: those can be of anyone's code.
   Or build them: [docs/development.md](docs/development.md).
2. Connect the watch to the computer and flash it (`pipx install esptool`, version 5):
   `esptool --chip esp32s3 write-flash 0x0 ynotificator-watch.bin`. When it does not start, or
   the watch had a version before 2.0: [Firmware](docs/development.md#firmware).
   Open the APK on the phone to install the app. Each run signs it with another key, so
   remove the installed app first. Its settings go with it.
3. In the app, choose the watch and type the code it shows.
4. Allow what the app lists as missing. If Android calls it a restricted setting: Settings, Apps,
   YNotificator, the menu, "Allow restricted settings".

To pair another phone, choose "Forget phone" on the watch first.

![The app: apps, settings, watch](docs/images/app.png)

## Good to know

- Bluetooth reaches roughly one or two rooms. Out of range, the watch keeps what it has
  and catches up on return.
- Android 8 or newer. From Android 15, the system may hide one-time codes from apps
  that read notifications.

## More

- [docs/development.md](docs/development.md): building, simulator, tests
- [docs/protocol.md](docs/protocol.md): what goes over the air

Licensed under the [AGPL-3.0](LICENSE). The fonts are under the
[Open Font License](src/ui/fonts/OFL.txt).
