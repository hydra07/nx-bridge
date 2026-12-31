/* SPDX-License-Identifier: GPL-3.0-only */
/* Which device it is, what is printed on its buttons, what the user has set for all apps, and the battery. */
#include "bridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "msettings.h"

#define BATTERY "/sys/class/power_supply/axp2202-battery/"
#define CHARGER "/sys/class/power_supply/axp2202-usb/online"

static const struct {
	const char *name, *says, *inches; /* `name` as the systems have it in DEVICE */
	int w, h;
} all[] = {
	/* longer names first: they are also looked for in what the maker calls it */
	{"brickpro", "TrimUI Brick Pro", "3.95", 1024, 768},
	{"brick", "TrimUI Brick", "3.2", 1024, 768},
	{"smartpros", "TrimUI Smart Pro S", "4.96", 1280, 720},
	{"smartpro", "TrimUI Smart Pro", "4.96", 1280, 720},
	{"rg28xx", "Anbernic RG28XX", "2.83", 640, 480},
	{"rg34xxsp", "Anbernic RG34XX SP", "3.4", 720, 480},
	{"rg34xx", "Anbernic RG34XX", "3.4", 720, 480},
	{"rg35xxsp", "Anbernic RG35XX SP", "3.5", 640, 480},
	{"rg35xxpro", "Anbernic RG35XX Pro", "3.5", 640, 480},
	{"rg35xxh", "Anbernic RG35XX H", "3.5", 640, 480},
	{"rg35xxplus", "Anbernic RG35XX", "3.5", 640, 480},
	{"rg40xxh", "Anbernic RG40XX H", "4.0", 640, 480},
	{"rg40xxv", "Anbernic RG40XX V", "4.0", 640, 480},
	{"rgcubexx", "Anbernic RG CubeXX", "3.95", 720, 720},
	{"rgsp", "Anbernic RG SP", NULL, 720, 480},
};
#define DEVICES (int)(sizeof(all) / sizeof(all[0]))

static const char* platform(void) {
	const char* name = getenv("PLATFORM");
	return name ? name : "tg5040";
}

Chip Device_chip(void) {
	return strcmp(platform(), "h700") == 0 ? CHIP_H700 : strcmp(platform(), "tg5050") == 0 ? CHIP_A523
																						   : CHIP_A133;
}

/* DEVICE is the system's name for it; TRIMUI_MODEL ("Trimui Brick Pro") comes from the maker's own start script. */
static bool is_known;
static int which(void) {
	static int found = -1;
	const char *name = getenv("DEVICE"), *model = getenv("TRIMUI_MODEL");
	for (int i = 0; i < DEVICES && found < 0; i++)
		if (name ? strcmp(name, all[i].name) == 0 : model && strncmp(all[i].says, "TrimUI ", 7) == 0 && strstr(model, all[i].says + 7))
			found = i;
	is_known = is_known || found >= 0;
	for (int i = 0; i < DEVICES && found < 0; i++) /* a new one: it works like the first of its kind, whatever its screen is */
		if (strcmp(all[i].name, Device_chip() == CHIP_H700 ? "rg35xxplus" : Device_chip() == CHIP_A523 ? "smartpros"
																									   : "brick") == 0)
			found = i;
	return found;
}

bool Device_is(const char* name) {
	return strcmp(all[which()].name, name) == 0;
}

/* Only NX Redux's library has this one (main.c: weak). */
#pragma weak InitSettingsNoApply
bool Device_hasNextUI(void) {
	return !InitSettingsNoApply;
}

// ------------------------------------------------------------------ what is said once

/* Codes of the kernel (linux/input-event-codes.h); "abs2" is an axis that counts from 0 up. The cross is a hat (axes 16
 * and 17) or the four of BTN_DPAD on all of them, and is not told. */
static void say_keys(void) {
	if (Device_chip() == CHIP_H700) { /* they are counted there: the first is A, whatever the code's name says */
		say("keys a=304 b=305 x=307 y=306 l1=308 r1=309 l2=314 r2=315 select=310 start=311 menu=312 power=116 plus=115 minus=114");
		return;
	}
	/* The Brick has no sticks: what they would click is its two keys at the top. */
	const char* more = Device_is("brick") ? " f1=317 f2=318" : Device_is("brickpro") ? " f1=59 f2=60"
																					 : "";
	/* The maker's own service makes them a pad like that of a well-known console, on USB. It is told apart by its name. */
	say("keys a=305 b=304 x=308 y=307 l1=310 r1=311 l2=abs2 r2=abs5 select=314 start=315 menu=316 power=116 plus=115 minus=114%s pad=TRIMUI%%20Player1", more);
}

/* The user's font is one of the system's two, or with NextUI any file beside them. */
static const char* font(void) {
	char name[64] = "";
	(void)setting_text("font", name, sizeof(name));
	const bool own = strchr(name, '.') && !strchr(name, '/');
	const int chosen = own || !name[0] || atoi(name) == 1 ? 1 : 2;
	const char* const places[] = {at(CARD "/.system/res/%s", own ? name : "none"), at(CARD "/.system/res/font%d.ttf", chosen),
								  at(CARD "/.system/res/font%d.ttf", 3 - chosen)};
	for (int i = 0; i < 3; i++)
		if (is_file(places[i]))
			return places[i];
	return "";
}

static void say_look(void) {
	static const unsigned usual[] = {0, 0xFFFFFF, 0x9B2257, 0x1E2329, 0xFFFFFF, 0x000000, 0xFFFFFF, 0x000000};
	char line[256], name[16], text[32];
	size_t length = 0;
	for (int i = 1; i <= 7; i++) {
		unsigned color = usual[i];
		snprintf(name, sizeof(name), "color%d", i);
		if (setting_text(name, text, sizeof(text)) && sscanf(text, "0x%x", &color) == 1 && strlen(text) > 8)
			color >>= 8; /* 0xRRGGBBAA; it was 0xRRGGBB once */
		length += (size_t)snprintf(line + length, sizeof(line) - length, "%s=%06X ", name, color & 0xFFFFFF);
	}
	say("look %sclock24=%d dim=%d clock=%d percent=%d font=%s", line, setting("clock24h", 1) != 0, setting("screentimeout", 60), setting("showclock", 0) != 0,
		setting("batteryperc", 0) != 0, coded(font()));
}

void Device_say(void) {
	const int i = which();
	const char *name = getenv("DEVICE"), *system = Device_hasNextUI() ? "nextui" : "nx-redux";
	if (is_known)
		say("device name=%s says=%s system=%s platform=%s w=%d h=%d%s%s", all[i].name, coded(all[i].says), system, platform(), all[i].w, all[i].h,
			all[i].inches ? " inches=" : "", all[i].inches ? all[i].inches : "");
	else
		say("device name=%s system=%s platform=%s", coded(name ? name : "unknown"), system, platform());
	say_keys();
	say_look();
}

// ------------------------------------------------------------------ the battery and the lid

int Device_lid(void) {
	return Device_chip() == CHIP_H700 ? number_of(at(BATTERY "hallkey"), -1) : -1;
}

/* Charging is what the systems call so, or an app's sign says other than theirs: there is a cable, and the driver counts how
 * long it takes. Full is not charging. What does not count is asked what it does. */
Charge Device_charge(void) {
	char status[32] = "";
	Charge now = {.battery = number_of(at(BATTERY "capacity"), -1), .fed = number_of(at(CHARGER), 0) != 0, .lid = Device_lid()};
	const int left = number_of(at(BATTERY "time_to_full_now"), -1);
	if (left < 0)
		(void)text_of(at(BATTERY "status"), status, sizeof(status));
	now.charging = now.fed && !Port_isFedByUs() && (left > 0 || strcmp(status, "Charging") == 0);
	return now;
}
