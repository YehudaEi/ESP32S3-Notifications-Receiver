---
paths:
  - "boards/**"
  - "prj.conf"
  - "src/display/**"
  - "src/battery/**"
  - "src/motion/**"
  - "west.yml"
---

# הלוח

- **‏GPIO5 ו-GPIO4 הם קווי הפסיקה של המגע ושל ה-IMU.** הגדרת הלוח של Zephyr משייכת אותם
  גם ל-PWM, ולכן ה-overlay מסיר אותם משם. בלי זה המגע לא מגיב.
- תאורה ב-20kHz: תדר נמוך נשמע ומהבהב.
- סוללה: מחלק מתח 200k/100k על ADC1 ערוץ 0. האחוז מעקומה ב-`battery_curve.c`, ולא ישר.
- הרדיו של Wi-Fi כבוי. הוא יחלוק עם BLE את האנטנה ואת ה-RAM (‏`dram0` כבר בכ-70%).
- ‏`bluetooth.conf` נפרד כי גם `tests/bsim` משתמש בו: מה שנבדק הוא מה שנשלח.
- **שדרוג Zephyr:** הגרסה ב-`west.yml`, אחר כך `west update`, ‏`west blobs fetch`, וכל
  הבדיקות. חבילה חדשה שנדרשת חייבת להיכנס ל-`name-allowlist`.
