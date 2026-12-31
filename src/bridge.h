/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef NX_BRIDGE_H
#define NX_BRIDGE_H

#include <stdbool.h>
#include <stddef.h>

#define RELEASE "0.9.2"
#define SPEAKS 1 /* the lines: another number when a program that knows the old ones would not understand them */

#define CARD "/mnt/SDCARD"
#define SHARED CARD "/.userdata/shared"
#define SINK_FILE "/tmp/nx_audio_sink" /* NX Redux's audiomon writes there where the sound goes */

/* ------------------------------------------------------------- small things (small.c) */

/* `path`, or the same one in NX_BRIDGE_ROOT, for tests. In one of a few places that are used in turn. */
const char* at(const char* format, ...) __attribute__((format(printf, 1, 2)));
bool is_file(const char* path);
bool text_of(const char* path, char* out, size_t size); /* its first line */
int number_of(const char* path, int otherwise);
bool put(const char* path, const char* text); /* into a file that is there */
bool put_number(const char* path, int value);
bool run(const char* command); /* by the shell; true: it went well */
long long now_ms(void);
/* Out of the settings both systems keep in one file */
int setting(const char* name, int otherwise);
bool setting_text(const char* name, char* out, size_t size);

/* A line to whoever has started this. Words in it are apart by one space; one of their own is written as in a URL. */
void say(const char* format, ...) __attribute__((format(printf, 1, 2)));
const char* coded(const char* text);
/* The value of "name=..." in a line, as it was before `coded`. False: it is not there, and `out` is empty. */
bool word_of(const char* line, const char* name, char* out, size_t size);
int number_in(const char* line, const char* name, int otherwise);

extern volatile int ends; /* somebody wants it to end */

/* ------------------------------------------------------------- which device and system it is (device.c) */

typedef enum { CHIP_A133,
			   CHIP_A523,
			   CHIP_H700 } Chip; /* tg5040, tg5050, h700 */
Chip Device_chip(void);
bool Device_is(const char* name); /* "brick", "smartpros", "rg35xxh"... */
bool Device_hasNextUI(void);
void Device_say(void); /* the lines "device", "keys" and "look" */

typedef struct {
	int battery; /* %; -1: not known */
	bool charging, fed;
	int lid; /* 1 open, 0 closed; -1: it has none */
} Charge;
Charge Device_charge(void);
int Signal_now(void); /* of the Wi-Fi: 3 strong, 2, 1 weak; 0: not known, or not connected (signal.c) */
bool Wifi_can(void);
bool Wifi_rest(bool on); /* without its network, or in it again; false: nobody does that */
void Wifi_begin(void);	 /* in it again, if one that was killed has left it without */
int Device_lid(void);

/* ------------------------------------------------------------- where the sound goes (sound.c) */

typedef struct {
	const char *out, *route;
	int card;	/* of a DAC; else -1 */
	bool fixed; /* that has no volume to turn: whoever plays has to */
	int chip;	/* the card of the device's own chip, while that is heard and may be opened without the system's mixer; else -1 */
	char rates[96], name[96];
	bool taken; /* another program has it open */
} Sound;
const Sound* Sound_now(void);
void Sound_volume(bool on); /* as it is set; or silent, whatever is set */

/* ------------------------------------------------------------- light, panel (screen.c) and the processor (clock.c) */

void Screen_begin(void);
bool Screen_canSleep(void);
void Screen_light(bool on);
void Screen_panel(bool on);
void Screen_back(void); /* on, if it was turned off here */

bool Clock_can(void);
bool Clock_set(const char* how); /* false: there is no such word */
void Clock_sleep(bool on);		 /* as slow as it can go for as long as the device sleeps; then as it was */
void Clock_back(void);

/* The coloured lights, as the systems have them say it (lamps.c). Whenever something may have changed */
void Lamps_follow(const Charge* charge, bool sleeps);

/* ------------------------------------------------------------- the Brick's bottom port (port.c) */

typedef enum { PORT_OFF,
			   PORT_CHARGER,
			   PORT_READY,
			   PORT_CONNECTED,
			   PORT_FAILED } PortState;
void Port_begin(void);
bool Port_can(void);
void Port_set(bool dac);
PortState Port_now(char* name, size_t size);
bool Port_isFedByUs(void); /* the 5 V at it are its own */
void Port_dark(bool on);
void Port_sleep(void); /* it is what the system expects, until Port_wake */
void Port_wake(void);
void Port_back(void);

/* ------------------------------------------------------------- sleep and off (power.c); NX Redux's player (keep.c) */

void Power_begin(void); /* what sleeps yet since another one was killed is woken */
bool Power_sleep(void); /* false: it could not, and is being switched off */
void Power_off(void);
bool Power_isOff(void);

bool Keep_can(void);
/* What it goes on with is taken over by the app: only if it plays; or in any case, for it was the app that has started it;
 * or the app only wants to know where it was. */
typedef enum { KEPT_OTHERS,
			   KEPT_MINE,
			   KEPT_PLACE } Kept;
void Keep_tell(Kept wanted);
bool Keep_take(const char* line);
bool Keep_goOn(int position_ms);

#endif
