/* SPDX-License-Identifier: GPL-3.0-only */
/*
 * nx-bridge: what an app needs of a handheld and its firmware, asked for in plain lines.
 *
 * NX Redux and NextUI keep the volume, the light, the way the sound goes out and how the device sleeps in their own
 * libraries and services, and each device they run on has its own buttons, panel and processor. This program knows them.
 * An app that does not want to be built on the firmware, nor to know any of the devices, starts it and talks to it: a line
 * for each thing, by its standard input and output. It is a program of its own and useful to any other one, from a shell as
 * well:
 *
 *     $ ( echo volume; sleep 1 ) | ./nx-bridge
 *
 * README.md has all of it. What it has changed in the device it puts back when it ends, also when the app has died.
 *
 * Copyright (C) 2026 hydra07. It follows NX Redux (https://github.com/nx-redux/nx-handheld, GPL-3.0): how the device goes to
 * sleep and wakes (power.c) is done as in its workspace/all/common/api.c, which comes from NextUI as that was under the
 * GPL-3.0. NextUI has another licence now (PolyForm Noncommercial); no code of it since then is in here.
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License,
 * version 3, as published by the Free Software Foundation. It comes without any warranty; see LICENSE.
 */
#include "bridge.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <unistd.h>

#include "msettings.h"

/* One program for both: what only one of them has is not there with the other, and is asked for before it is used. */
#pragma weak InitSettingsNoApply
#pragma weak GetMusicVolume

#define CHARGE_MS 5000		 /* so often the battery is looked at: it takes its driver a moment */
#define CHARGE_DARK_MS 30000 /* and so often when nobody sees it */
#define SLOW_MS 250			 /* whoever wants changes no sooner has a dark screen */
#define DARK_SLACK_NS 100000000UL

static FILE* out; /* what is said; stdout itself is for the settings library and the programs it calls, and nobody reads it */
static int pace_ms = 100;
static bool muted;

void say(const char* format, ...) {
	va_list values;
	va_start(values, format);
	vfprintf(out, format, values);
	va_end(values);
	fputc('\n', out);
}

// ------------------------------------------------------------------ the state

static struct {
	bool stays_awake; /* the user wants that on a charger. Read when it begins and after a sleep: elsewhere it cannot be changed meanwhile */
	Charge charge;
	int signal;
	long long looked;
} slow;

static void read_slow(void) {
	slow.stays_awake = setting("keepAwakeUSB", 0) || setting("keepAwakeWhenUSB", 0);
	slow.charge = Device_charge();
	slow.signal = Signal_now();
	slow.looked = now_ms();
	Lamps_follow(&slow.charge, false);
}

static void tell_state(bool always) {
	static const char* const ports[] = {"off", "charger", "ready", "connected", "failed"};
	static char before[1400];
	char now[1400], more[700] = "", device[64]; /* names may be three times as long as they are */
	if (now_ms() - slow.looked >= (pace_ms > SLOW_MS ? CHARGE_DARK_MS : CHARGE_MS)) {
		slow.charge = Device_charge();
		slow.signal = pace_ms > SLOW_MS ? slow.signal : Signal_now(); /* a sign that nobody sees */
		slow.looked = now_ms();
		Lamps_follow(&slow.charge, false);
	} else if (slow.charge.lid >= 0)
		slow.charge.lid = Device_lid();
	const Sound* sound = Sound_now();
	const PortState port = Port_now(device, sizeof(device));
	size_t length = 0;
	if (sound->card >= 0)
		length += (size_t)snprintf(more + length, sizeof(more) - length, " card=%d%s name=%s", sound->card, sound->fixed ? " fixed=1" : "", coded(sound->name));
	if (sound->chip >= 0)
		length += (size_t)snprintf(more + length, sizeof(more) - length, " chip=%d", sound->chip);
	if (slow.signal > 0)
		length += (size_t)snprintf(more + length, sizeof(more) - length, " signal=%d", slow.signal);
	if (slow.charge.lid >= 0)
		length += (size_t)snprintf(more + length, sizeof(more) - length, " lid=%d", slow.charge.lid);
	if (Port_can())
		snprintf(more + length, sizeof(more) - length, " port=%s port_name=%s", ports[port], coded(device));
	snprintf(now, sizeof(now), "volume=%d music=%d light=%d warmth=%d out=%s route=%s rates=%s taken=%d elsewhere=%d battery=%d charging=%d stay=%d%s", GetVolume(),
			 GetMusicVolume ? GetMusicVolume() : 20, GetBrightness(), GetColortemp(), sound->out, sound->route, sound->rates, sound->taken, GetHDMI() ? 1 : 0,
			 slow.charge.battery, slow.charge.charging, slow.stays_awake && slow.charge.fed && !Port_isFedByUs(), more);
	if (!always && strcmp(now, before) == 0)
		return;
	strcpy(before, now);
	say("state %s", now);
}

static void tell_abilities(void) {
	say("can%s%s%s%s%s%s", Screen_canSleep() ? " panel" : "", Clock_can() ? " clock" : "", Port_can() ? " port" : "", Keep_can() ? " keep" : "", Device_lid() >= 0 ? " lid" : "", Wifi_can() ? " wifi" : "");
}

// ------------------------------------------------------------------ what is asked

typedef enum { OK,
			   FAILED,
			   OFF,
			   UNKNOWN } Answer;

static Answer sleep_now(void) {
	(void)Wifi_rest(false); /* the system looks after it when it sleeps, and expects it as it was */
	if (!Power_sleep())
		return OFF;
	read_slow();
	muted = false;
	return OK;
}

static Answer do_it(const char* line) {
	int value = 0;
	char word[16] = "";
	if (strcmp(line, "state") == 0)
		tell_state(true);
	else if (strcmp(line, "volume") == 0)
		Sound_volume(true), muted = false;
	else if (strcmp(line, "mute") == 0)
		Sound_volume(false), muted = true;
	else if (sscanf(line, "light %d", &value) == 1) {
		Port_dark(value == 0);
		Screen_light(value != 0);
	} else if (sscanf(line, "panel %d", &value) == 1)
		Screen_panel(value != 0);
	else if (sscanf(line, "clock %15s", word) == 1)
		return Clock_set(word) ? OK : UNKNOWN;
	else if (sscanf(line, "pace %d", &value) == 1) {
		pace_ms = value < 50 ? 50 : value > 5000 ? 5000
												 : value;
		prctl(PR_SET_TIMERSLACK, pace_ms > SLOW_MS ? DARK_SLACK_NS : 0UL); /* the kernel may wait for something else that wakes the processor; 0: as usual */
	} else if (strcmp(line, "port dac") == 0)
		Port_set(true);
	else if (strcmp(line, "port charge") == 0)
		Port_set(false);
	else if (strcmp(line, "wifi rest") == 0)
		return Wifi_rest(true) ? OK : FAILED;
	else if (strcmp(line, "wifi back") == 0)
		return Wifi_rest(false) ? OK : FAILED;
	else if (strcmp(line, "kept") == 0)
		Keep_tell(KEPT_OTHERS);
	else if (strcmp(line, "kept mine") == 0)
		Keep_tell(KEPT_MINE);
	else if (strcmp(line, "kept place") == 0)
		Keep_tell(KEPT_PLACE);
	else if (strcmp(line, "keep go") == 0 || strncmp(line, "keep go ", 8) == 0)
		return Keep_goOn(number_in(line, "position", -1)) ? OK : FAILED;
	else if (strncmp(line, "keep ", 5) == 0)
		return Keep_take(line + 5) ? OK : FAILED;
	else if (strcmp(line, "sleep") == 0)
		return sleep_now();
	else if (strcmp(line, "off") == 0)
		Power_off();
	else
		return UNKNOWN;
	return OK;
}

static void answer(const char* line) {
	static const char* const words[] = {"ok", "failed", "off", "unknown"};
	const Answer is = do_it(line);
	if (is != UNKNOWN)
		tell_state(false); /* first: whoever has asked for something knows how things are when it is done */
	say("%s %s", words[is], line);
}

/* False: that was the last thing to be done. */
static bool listen(void) {
	static char line[8192], text[512];
	static size_t length;
	const ssize_t n = read(STDIN_FILENO, text, sizeof(text));
	if (n == 0 || (n < 0 && errno != EINTR && errno != EAGAIN))
		return false;
	for (ssize_t i = 0; i < n && !ends; i++)
		if (text[i] != '\n') {
			if (length + 1 < sizeof(line))
				line[length++] = text[i];
		} else {
			line[length] = '\0';
			length = 0;
			if (strcmp(line, "bye") == 0)
				return false;
			answer(line);
		}
	return true;
}

// ------------------------------------------------------------------ from the beginning to the end

static void on_signal(int number) {
	(void)number;
	ends = 1;
}

static void put_back(void) {
	(void)Wifi_rest(false);
	Clock_back();
	Port_back();
	if (Power_isOff())
		return;
	Screen_back();
	if (muted)
		Sound_volume(true);
}

int main(int count, char** words) {
	if (count > 1 && strcmp(words[1], "--version") == 0)
		return printf("nx-bridge %s, speaks %d\n", RELEASE, SPEAKS) < 0;
	const struct sigaction end = {.sa_handler = on_signal}; /* without SA_RESTART: what it waits in comes back */
	out = fdopen(fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 3), "w");
	if (!out || !freopen("/dev/null", "w", stdout))
		return 1;
	setvbuf(out, NULL, _IOLBF, 0);
	(void)!chdir("/"); /* what the system's scripts start after a sleep stays, and would hold on to the app's folder */
	signal(SIGPIPE, SIG_IGN);
	sigaction(SIGTERM, &end, NULL);
	sigaction(SIGINT, &end, NULL);
	sigaction(SIGHUP, &end, NULL);
	const pid_t starter = getppid();
	prctl(PR_SET_PDEATHSIG, SIGTERM); /* whoever started it is gone: nobody asks any more */
	/* What does not need the settings library comes first: that of NextUI sets everything to what it is, and takes a while. */
	say("nx-bridge %d", SPEAKS);
	Device_say();
	Port_begin();
	tell_abilities();
	if (Device_hasNextUI())
		InitSettings();
	else
		InitSettingsNoApply(); /* only a client: nothing is set anew */
	Screen_begin();
	Power_begin();
	Wifi_begin();
	read_slow();
	tell_state(true);
	while (!ends && getppid() == starter && !ferror(out)) {
		struct pollfd in = {.fd = STDIN_FILENO, .events = POLLIN};
		const int came = poll(&in, 1, pace_ms);
		if (came > 0 && !listen())
			break;
		if (came == 0)
			tell_state(false);
	}
	put_back();
	QuitSettings();
	return 0;
}
