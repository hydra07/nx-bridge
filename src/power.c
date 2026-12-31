/* SPDX-License-Identifier: GPL-3.0-only */
/* To sleep, as the firmware does it: dark at once, and in memory only after the time the user has set. Until then it is
 * there again with one press. */
#include "bridge.h"

#include <dirent.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "msettings.h"

#define KEYS 16
#define LOOK_MS 5000				 /* so often the battery is looked at, for the lights */
#define MARK "/tmp/nx-bridge-asleep" /* it sleeps: for the next one, should this one be killed meanwhile */

static bool off;

// ------------------------------------------------------------------ until somebody wakes it

static struct pollfd keys[KEYS];
static int key_count;
static int lid_was; /* when it was looked at last; -1: it has none */

static void open_keys(void) {
	DIR* folder = opendir(at("/dev/input"));
	for (struct dirent* e; folder && key_count < KEYS && (e = readdir(folder));) {
		const int fd = strncmp(e->d_name, "event", 5) == 0 ? open(at("/dev/input/%s", e->d_name), O_RDONLY | O_NONBLOCK | O_CLOEXEC) : -1;
		if (fd >= 0)
			keys[key_count++] = (struct pollfd){.fd = fd, .events = POLLIN};
	}
	if (folder)
		closedir(folder);
}

static void close_keys(void) {
	while (key_count)
		close(keys[--key_count].fd);
}

/* Power was pressed and let go within so long, or the lid was opened. While it is closed the button does not count. */
static bool woken_within(int ms) {
	static bool pressed;
	const long long until = now_ms() + ms;
	for (long long left; !ends && (left = until - now_ms()) > 0;) {
		const int came = poll(keys, (nfds_t)key_count, lid_was >= 0 && left > 250 ? 250 : (int)left), before = lid_was;
		lid_was = Device_lid();
		if (before == 0 && lid_was == 1)
			return true;
		if (came <= 0)
			continue;
		for (int i = 0; i < key_count; i++) {
			struct input_event events[16];
			if (keys[i].revents & (POLLERR | POLLHUP)) /* a controller that has gone */
				keys[i].fd = -1;
			for (ssize_t n; keys[i].fd >= 0 && (n = read(keys[i].fd, events, sizeof(events))) > 0;)
				for (size_t k = 0; k < (size_t)n / sizeof(events[0]); k++)
					if (events[k].type == EV_KEY && events[k].code == KEY_POWER && lid_was != 0) {
						if (pressed && !events[k].value) {
							pressed = false;
							return true;
						}
						pressed = events[k].value != 0;
					}
		}
	}
	return ends;
}

/* True: it has slept, and is awake again. False: it could not. */
static bool suspend(void) {
	const char* system_path = getenv("SYSTEM_PATH"); /* with NextUI there is one for each kind of device */
	char script[512];
	snprintf(script, sizeof(script), "%s", at(CARD "/.system/bin/suspend"));
	if (system_path && access(script, X_OK) != 0)
		snprintf(script, sizeof(script), "%s/bin/suspend", system_path);
	if (access(script, X_OK) == 0)
		return run(script);
	for (int i = 0; i < 5; i++) {
		if (i && woken_within(2000)) /* right after waking the kernel says that it is busy */
			return true;
		if (put(at("/sys/power/state"), "mem"))
			return true;
	}
	return false;
}

// ------------------------------------------------------------------ and what is around it

/* What looks after the keys, the sound and with NextUI the battery does not work while the device sleeps */
static void helpers(const char* signal_name) {
	char command[96];
	snprintf(command, sizeof(command), "killall -%s keymon.elf audiomon.elf%s", signal_name, Device_hasNextUI() ? " batmon.elf" : "");
	(void)run(command);
}

/* It keeps how long a game was played; and NX Redux's player is told, should it be there. */
static void tell_others(const char* games, const char* player) {
	char command[96];
	snprintf(command, sizeof(command), "gametimectl.elf %s", games);
	(void)run(command);
	if (Device_hasNextUI())
		return;
	snprintf(command, sizeof(command), "musicplayerctl.elf %s >/dev/null 2>&1", player);
	(void)run(command);
}

bool Power_isOff(void) {
	return off;
}

void Power_off(void) {
	off = true;
	Port_sleep();
	tell_others("stop_all", "shutdown");
	helpers("TERM");
	SetRawVolume(0);
	Screen_light(false);
	(void)run("rm -f /tmp/nextui_exec; touch /tmp/poweroff; sync"); /* the launcher does the rest when the app has ended */
}

void Power_begin(void) {
	if (!is_file(at(MARK)))
		return;
	helpers("CONT"); /* or no key for the volume works until the device is started anew */
	Screen_light(true);
	Sound_volume(true);
	(void)unlink(at(MARK));
}

bool Power_sleep(void) {
	const long long wait = (long long)setting("suspendTimeout", 30) * 1000;
	Port_sleep();		/* first: its own 5 V look like a computer on the cable, which would keep it awake */
	Screen_panel(true); /* the kernel turns it off itself, and expects it on */
	tell_others("stop_all", "sleep");
	Screen_light(false);
	SetRawVolume(0);
	const int mark = open(at(MARK), O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
	if (mark >= 0)
		close(mark);
	helpers("STOP");
	sync();
	Clock_sleep(true); /* a page may have held it up, and on a charger this can be a night */
	Charge charge = Device_charge();
	Lamps_follow(&charge, true);
	open_keys();
	lid_was = Device_lid();
	long long since = now_ms(), looked = since;
	bool fine = true;
	while (!woken_within(1000)) {
		if (now_ms() - looked >= LOOK_MS) {
			charge = Device_charge();
			Lamps_follow(&charge, true);
			looked = now_ms();
		}
		if (wait <= 0 || now_ms() - since < wait)
			continue;
		if (Device_charge().fed) { /* it does not sleep deeply on a charger: looked at again in a minute */
			since += 60000;
			continue;
		}
		fine = suspend();
		break;
	}
	close_keys();
	Clock_sleep(false);
	helpers("CONT");
	(void)unlink(at(MARK));
	if (!fine) {
		Power_off();
		return false;
	}
	Screen_light(true);
	Sound_volume(true);
	charge = Device_charge();
	Lamps_follow(&charge, false);
	tell_others("resume", "wake");
	Port_wake();
	return true;
}
