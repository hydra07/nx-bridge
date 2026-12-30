/* SPDX-License-Identifier: GPL-3.0-only */
/* The Brick's bottom USB-C port as one for a DAC.
 *
 * The top port is a USB host and nothing else. The bottom one can be either end: the system keeps it a device, which charges
 * and speaks adb, and a DAC in it gets neither power nor an answer. Turned on here, a thread makes the port a host and gives
 * it 5 V; the rest is the system's: audiomon hears of the new sound card and routes to it, as at the top.
 *
 * A charger must not meet those 5 V. While nothing is plugged in they come and go every few seconds; whatever voltage there
 * is in between is somebody else's, and the port is one for charging again until it is gone. */
#include "bridge.h"

#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define PORT "/sys/devices/platform/soc/usbc0/"
#define CHARGER "/sys/class/power_supply/axp2202-usb/online"
#define USB_DEVICES "/sys/bus/usb/devices"
#define MARK "/tmp/nx-usb-dac-port" /* it is a host: for the next one, should this one be killed meanwhile */

#ifndef PORT_MS /* tests are quicker */
#define PORT_MS(ms) (ms)
#endif
#define ROLE_SETTLES_MS PORT_MS(250)
#define POWERED_MS PORT_MS(3000) /* long enough for a DAC to start and answer */
#define UNPOWERED_MS PORT_MS(2000)
#define LOOK_MS PORT_MS(2000) /* at a charger, or at what is connected */
#define GONE_MS PORT_MS(5000) /* some DACs start in two steps, up to 2 s apart (HiBy FC5): cut off there, they begin anew for ever */

#define note(...) fprintf(stderr, __VA_ARGS__)

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static pthread_t thread;
static bool running, wanted, dark, asleep, leaving; /* under lock */
static bool given_back = true;						/* under lock: the port is the system's */
static PortState state;								/* under lock */
static char device_name[64];						/* under lock */

static void init_once(void) {
	pthread_condattr_t attr;
	pthread_condattr_init(&attr);
	pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
	pthread_cond_init(&changed, &attr);
	pthread_condattr_destroy(&attr);
}

// ------------------------------------------------------------------ the port

static bool is_host(void) {
	char role[32];
	return text_of(at(PORT "otg_role"), role, sizeof(role)) && strcmp(role, "usb_host") == 0;
}

static bool is_fed(void) {
	char online[8];
	/* cannot tell: then it is */
	return !text_of(at(CHARGER), online, sizeof(online)) || atoi(online) != 0;
}

/* The nodes named after a role are triggers: whoever reads one switches the port to it.
 * otg_role is the only one that can be looked at. */
static bool switch_role(const char* role) {
	char text[64];
	const bool host = strcmp(role, "usb_host") == 0;
	(void)text_of(at(PORT "%s", role), text, sizeof(text));
	usleep(ROLE_SETTLES_MS * 1000);
	if (is_host() != host) {
		(void)put(at(PORT "otg_role"), role);
		usleep(ROLE_SETTLES_MS * 1000);
	}
	return is_host() == host;
}

static void feed(bool on) {
	if (!put(at(PORT "axp_5v"), on ? "1" : "0"))
		note("usb port: 5 V do not turn %s\n", on ? "on" : "off");
}

/* What is plugged into the bottom port. The top one has a controller of its own, ehci1 (and
 * ohci1, for what is slow); hubs' own entries are usb1, usb2..., interfaces have a colon. */
static bool find_device(char* name, size_t size) {
	DIR* dir = opendir(at(USB_DEVICES));
	struct dirent* entry;
	bool found = false;
	name[0] = '\0';
	while (dir && !found && (entry = readdir(dir))) {
		char real[1024];
		if (entry->d_name[0] == '.' || strncmp(entry->d_name, "usb", 3) == 0 || strchr(entry->d_name, ':'))
			continue;
		if (!realpath(at(USB_DEVICES "/%s", entry->d_name), real) || strstr(real, "hci1"))
			continue;
		found = true;
		(void)text_of(at(USB_DEVICES "/%s/product", entry->d_name), name, size);
	}
	if (dir)
		closedir(dir);
	return found;
}

// ------------------------------------------------------------------ the thread

static bool may_run(bool connected) {
	return wanted && !leaving && !asleep && (!dark || connected);
}

/* False: the port has to be given back now. */
static bool wait_ms(int ms, bool connected) {
	struct timespec until;
	clock_gettime(CLOCK_MONOTONIC, &until);
	until.tv_sec += ms / 1000;
	until.tv_nsec += (long)(ms % 1000) * 1000000L;
	if (until.tv_nsec >= 1000000000L) {
		until.tv_sec++;
		until.tv_nsec -= 1000000000L;
	}
	pthread_mutex_lock(&lock);
	while (may_run(connected) && pthread_cond_timedwait(&changed, &lock, &until) == 0)
		;
	const bool go_on = may_run(connected);
	pthread_mutex_unlock(&lock);
	return go_on;
}

static void tell(PortState now, const char* name) {
	static const char* const words[] = {"as the system has it", "a charger is on it", "ready for a DAC", "connected:", "does not follow"};
	pthread_mutex_lock(&lock);
	if (state != now || strcmp(device_name, name) != 0)
		note("usb port: %s %s\n", words[now], name);
	state = now;
	snprintf(device_name, sizeof(device_name), "%s", name);
	pthread_mutex_unlock(&lock);
}

/* From here on Port_sleep waits, so it must not have been called yet. */
static bool may_take_port(void) {
	pthread_mutex_lock(&lock);
	const bool may = may_run(false);
	if (may)
		given_back = false;
	pthread_mutex_unlock(&lock);
	return may;
}

static bool take_port(void) {
	int mark = open(at(MARK), O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
	if (mark >= 0)
		close(mark);
	return switch_role("usb_host");
}

static void give_port_back(void) {
	pthread_mutex_lock(&lock);
	const bool nothing_to_do = given_back;
	pthread_mutex_unlock(&lock);
	if (nothing_to_do)
		return;
	feed(false);
	usleep(ROLE_SETTLES_MS * 1000);
	if (switch_role("usb_device"))
		(void)unlink(at(MARK));
	else
		note("usb port: does not go back to charging\n"); /* Port_begin tries again */
	pthread_mutex_lock(&lock);
	given_back = true;
	pthread_cond_broadcast(&changed);
	pthread_mutex_unlock(&lock);
}

/* From a port nobody feeds until it has to be given back, or is fed. */
static void be_host(void) {
	char name[64];
	if (!may_take_port())
		return;
	if (!take_port()) {
		tell(PORT_FAILED, "");
		pthread_mutex_lock(&lock);
		wanted = false; /* until it is asked for again */
		pthread_mutex_unlock(&lock);
		return;
	}
	tell(PORT_READY, "");
	for (;;) {
		feed(true);
		bool connected = false, go_on = true;
		for (int waited = 0; go_on && !connected && waited < POWERED_MS; waited += ROLE_SETTLES_MS) {
			go_on = wait_ms(ROLE_SETTLES_MS, false);
			connected = find_device(name, sizeof(name));
		}
		while (connected) {
			tell(PORT_CONNECTED, name);
			go_on = wait_ms(LOOK_MS, true);
			connected = go_on && find_device(name, sizeof(name));
			for (int waited = 0; go_on && !connected && waited < GONE_MS; waited += ROLE_SETTLES_MS) {
				go_on = wait_ms(ROLE_SETTLES_MS, true);
				connected = go_on && find_device(name, sizeof(name));
			}
		}
		tell(PORT_READY, "");
		if (!go_on)
			return;
		feed(false);
		if (!wait_ms(UNPOWERED_MS, false) || is_fed())
			return;
	}
}

static void* look_after_it(void* unused) {
	(void)unused;
	pthread_mutex_lock(&lock);
	while (!leaving) {
		if (!may_run(false)) {
			if (state != PORT_FAILED)
				state = PORT_OFF;
			pthread_cond_wait(&changed, &lock);
			continue;
		}
		pthread_mutex_unlock(&lock);
		if (is_fed()) {
			tell(PORT_CHARGER, "");
			(void)wait_ms(LOOK_MS, false);
		} else {
			be_host();
			give_port_back();
		}
		pthread_mutex_lock(&lock);
	}
	pthread_mutex_unlock(&lock);
	return NULL;
}

// ------------------------------------------------------------------ for the others

bool Port_can(void) {
	/* The Brick Pro and the Smart Pro have a different second port. Nobody has tried this there. */
	return Device_is("brick") && access(at(PORT "axp_5v"), W_OK) == 0 && access(at(PORT "otg_role"), R_OK) == 0;
}

void Port_begin(void) {
	pthread_once(&once, init_once);
	if (!is_file(at(MARK)) || !Port_can())
		return;
	given_back = false;
	give_port_back();
}

void Port_set(bool dac) {
	if (dac && !Port_can())
		return;
	pthread_mutex_lock(&lock);
	if (dac && !running && is_host()) {
		/* The system has made it a host already: then it is not ours to change. */
		state = PORT_READY;
		pthread_mutex_unlock(&lock);
		note("usb port: is a host already\n");
		return;
	}
	wanted = dac;
	if (state == PORT_FAILED)
		state = PORT_OFF;
	if (dac && !running) {
		sigset_t none_of_them, before;
		sigfillset(&none_of_them);
		pthread_sigmask(SIG_BLOCK, &none_of_them, &before); /* signals are for the main thread, which waits for them */
		leaving = false;
		running = pthread_create(&thread, NULL, look_after_it, NULL) == 0;
		pthread_sigmask(SIG_SETMASK, &before, NULL);
	}
	pthread_cond_broadcast(&changed);
	pthread_mutex_unlock(&lock);
}

PortState Port_now(char* name, size_t size) {
	pthread_mutex_lock(&lock);
	const PortState now = state;
	if (name && size)
		snprintf(name, size, "%s", now == PORT_CONNECTED ? device_name : "");
	pthread_mutex_unlock(&lock);
	return now;
}

bool Port_isFedByUs(void) {
	pthread_mutex_lock(&lock);
	const bool ours = !given_back;
	pthread_mutex_unlock(&lock);
	return ours;
}

/* A port nobody has plugged anything into rests while the screen is dark. */
void Port_dark(bool on) {
	pthread_mutex_lock(&lock);
	dark = on;
	pthread_cond_broadcast(&changed);
	pthread_mutex_unlock(&lock);
}

void Port_sleep(void) {
	pthread_mutex_lock(&lock);
	asleep = true;
	pthread_cond_broadcast(&changed);
	while (running && !given_back) /* a second at most */
		pthread_cond_wait(&changed, &lock);
	pthread_mutex_unlock(&lock);
}

void Port_wake(void) {
	pthread_mutex_lock(&lock);
	asleep = false;
	pthread_cond_broadcast(&changed);
	pthread_mutex_unlock(&lock);
}

void Port_back(void) {
	pthread_mutex_lock(&lock);
	const bool join = running;
	running = false;
	leaving = true;
	wanted = false;
	pthread_cond_broadcast(&changed);
	pthread_mutex_unlock(&lock);
	if (join)
		pthread_join(thread, NULL);
}
