/* A persistent child policy belongs to one account and profile on this device.
   The old device lock wins until its original parent PIN clears it. */
#ifndef SB_KIDSLOCK_H
#define SB_KIDSLOCK_H

#define KIDS_SWITCH (-2)
#define KIDS_REMOVE (-1)
int kids_profile_limit(const char *scope); /* -1 for a regular profile */
int kids_profile_set(int index, int age, const char *pin);
int kids_profile_manage(int age, const char *pin); /* new ceiling, KIDS_SWITCH or KIDS_REMOVE */
int kids_profile_current(void);
int kids_profile_forget(const char *scope);
int kids_switch_permitted(void);
void kids_switch_end(void);
int device_kids_active(void); /* the lock is set */
int device_kids_limit(void); /* its age ceiling, -1 when it is not set */
int device_kids_live(void); /* the parent allowed Live TV channels */
int device_kids_pin_ok(const char *pin); /* the parent's PIN (false when there is no lock) */
/* Start Kids mode for the profile in use (index). A Stremio account's profile: its own PIN is the parent's. A Nuvio
   account's: pin is a new one (4 to 8 digits) kept here only, the account's PIN is left as it is. 1: the lock is
   saved. 0: refused (not the profile in use, a wrong PIN, a lock already set). -1: it could not be saved, and nothing
   changed */
int device_kids_start(int index, int age, int live, const char *pin);
/* Leave Kids mode with the parent's PIN. 1: the lock is gone and saved. 0: wrong PIN, or no lock. -1: it could not be
   saved, and the lock stays. -2: too many wrong PINs, the PIN was not tried (device_kids_exit_wait: seconds left).
   After 5 wrong PINs in a row each one adds a wait, 30 s doubling up to 32 min, which a restart does not reset */
int device_kids_exit(const char *pin);
int device_kids_exit_wait(void);
#endif
