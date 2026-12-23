---
paths:
  - "tests/**"
  - "scripts/simulator.py"
  - "src/sim/**"
  - "AndroidApp/app/src/test/**"
  - ".github/workflows/**"
---

# בדיקות

| בדיקה | מכסה | לא מכסה |
| --- | --- | --- |
| `tests/unit` | פרוטוקול, מאגר, link, זמן, עקומת סוללה | מסך, רדיו |
| `scripts/simulator.py` | כל ה-UI, ממגע ועד האירוע לטלפון | דרייברים, Bluetooth (stub) |
| `tests/bsim` | ‏`bluetooth.c` והגדרות הרדיו האמיתיים מול טלפון מדומה | הבקר של ESP32, אנדרואיד |
| `testDebugUnitTest` | פרוטוקול, סשן, התראות אמיתיות, ציור המסכים | ‏GATT, צימוד, ריצה ברקע |

- **ה-shell של Zephyr מסנן כל מה שאינו ASCII.** עברית נבדקת דרך `phone demo`.
- **המגע וההמתנות ב-`simulator.py` הם בזמן של הסימולטור** (‏`phone touch`, ‏`phone wait`):
  על מחשב עמוס הוא מפגר, ומגע הלך לאיבוד ב-CI.
- ‏`phone link off` בסימולטור גורם לכל שליחה להיכשל, ו-`phone motion` מדמה תנועה.
- **ב-`tests/bsim` השעון והטלפון הם שני images.** ה-callbacks ב-`bluetooth.c` נרשמים
  סטטית, ובאותו image הם היו מופעלים גם אצל הטלפון.
- ‏`-RealEncryption=1` חובה: בלעדיו ההצפנה מדומה, וקוד שגוי עלול לעבור.
- הזמן ב-bsim מדומה: המתנה של 30 שניות עולה כלום, ולכן אין סיבה לקצר אותה.
- צילומי המסך של האפליקציה ב-`app/build/outputs/screens`. הבדיקה מוודאת רק שהם לא
  ריקים. להסתכל עליהם צריך אדם או סוכן.
