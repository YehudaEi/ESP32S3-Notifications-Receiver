#ifndef SHARED_H_
#define SHARED_H_

#define DEV_WATCH    0
#define DEV_PHONE    1
#define DEV_STRANGER 2

/* When the stranger shows up. The phone is done long before. */
#define STRANGER_START_S 30

/* More than there are radio buffers */
#define TEST_DISMISSED 25
#define TEST_ID    0xdeadbeef
#define TEST_TITLE "אמא"
#define TEST_TEXT                                                                                  \
	"שלום! זו הודעה ארוכה שלא נכנסת בחבילה אחת, כדי לבדוק שהיא מגיעה שלמה. "                 \
	"This sentence makes it longer still, so that it takes more than one write. "             \
	"וסיום בעברית 🎉"

#endif /* SHARED_H_ */
