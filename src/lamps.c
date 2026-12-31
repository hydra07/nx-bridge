/* SPDX-License-Identifier: GPL-3.0-only */
/* The coloured lights around the keys and sticks of TrimUI's devices. They say that it is charged, that the battery is low, and
 * that it sleeps. In both systems every program does that for itself while it runs, so without this they would go on saying what
 * was so when the app was started: a light that breathes for a charger that is long gone, or shines all night beside a dark screen.
 *
 * Nothing is written until something has changed, for the launcher has left them right; nor after the user has turned them off. */
#include "bridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "msettings.h"

/* Only NX Redux's library has it: where the switch on the side stands. */
#pragma weak GetFnMode

#define LAMPS "/sys/class/led_anim/"
#define TURNED_OFF "/tmp/leds_disabled" /* by the user, in NX Redux's menu over the games */
#define LOW 20
#define EMPTY 10
#define EFFECTS 7
#define ZONES 5

enum { STILL = 4,
	   BREATHES = 2,
	   BLINKS = 3 };
typedef enum { SHOW_UNKNOWN,
			   SHOW_USUAL,
			   SHOW_CHARGING,
			   SHOW_LOW,
			   SHOW_EMPTY,
			   SHOW_SLEEP,
			   SHOW_OFF } Show;

/* What the user has chosen for one of them; `sign`: how bright it is when it has something to say */
typedef struct {
	int effect, speed, bright, sign;
	unsigned color;
} Lamp;

/* The files' names, in the order of the settings' file, and what the light is turned up with: f1 and f2 have one for both. */
static const struct {
	const char *device, *settings;
	struct {
		const char *name, *scale;
	} zones[ZONES];
} kinds[] = {
	{"brickpro", "ledsettings_brickpro.txt", {{"f1", "max_scale_f1f2"}, {"f2", NULL}, {"m", "max_scale"}, {"lr", "max_scale_lr"}, {"rear", "max_scale_rear"}}},
	{"brick", "ledsettings_brick.txt", {{"f1", "max_scale_f1f2"}, {"f2", NULL}, {"m", "max_scale"}, {"lr", "max_scale_lr"}}},
	{"smartpro", "ledsettings.txt", {{"l", "max_scale"}, {"r", "max_scale"}, {"m", "max_scale"}}},
	{"smartpros", "ledsettings.txt", {{"l", "max_scale"}, {"r", "max_scale"}, {"m", "max_scale"}}},
};

static int kind(void) {
	for (int i = 0; i < (int)(sizeof(kinds) / sizeof(kinds[0])); i++)
		if (Device_is(kinds[i].device))
			return i;
	return -1;
}

static void read_chosen(const char* name, Lamp* lamps) {
	char line[256];
	int zone = -1, value;
	unsigned color;
	for (int i = 0; i < ZONES; i++)
		lamps[i] = (Lamp){.effect = STILL, .speed = 1000, .bright = 5, .color = 0xFFFFFF};
	FILE* file = fopen(at(SHARED "/%s", name), "r");
	while (file && fgets(line, sizeof(line), file)) {
		if (line[0] == '[')
			zone++;
		if (zone < 0 || zone >= ZONES)
			continue;
		Lamp* lamp = &lamps[zone];
		if (sscanf(line, "effect=%d", &value) == 1)
			lamp->effect = value > EFFECTS ? STILL : value;
		else if (sscanf(line, "color1=%x", &color) == 1)
			lamp->color = color;
		else if (sscanf(line, "speed=%d", &value) == 1)
			lamp->speed = value;
		else if (sscanf(line, "brightness=%d", &value) == 1)
			lamp->bright = value;
		else if (sscanf(line, "inbrightness=%d", &value) == 1)
			lamp->sign = value;
	}
	if (file)
		fclose(file);
}

static void show_it(Show what) {
	Lamp lamps[ZONES];
	const int device = kind();
	read_chosen(kinds[device].settings, lamps);
	for (int i = 0; i < ZONES && kinds[device].zones[i].name; i++) {
		const char* name = kinds[device].zones[i].name;
		Lamp* lamp = &lamps[i];
		const int bright = what == SHOW_USUAL ? lamp->bright : what == SHOW_OFF ? 0
																				: lamp->sign;
		if (what == SHOW_CHARGING)
			lamp->color = 0x00FF00;
		if (what == SHOW_LOW || what == SHOW_EMPTY)
			lamp->color = what == SHOW_LOW ? 0xFF3300 : 0xFF0000;
		if (what == SHOW_CHARGING || what == SHOW_SLEEP)
			lamp->effect = BREATHES;
		if (what == SHOW_LOW || what == SHOW_EMPTY)
			lamp->effect = BLINKS;
		if (kinds[device].zones[i].scale)
			(void)put_number(at(LAMPS "%s", kinds[device].zones[i].scale), bright);
		(void)put(at(LAMPS "effect_cycles_%s", name), what == SHOW_SLEEP ? "5" : "-1"); /* then it is dark */
		(void)put_number(at(LAMPS "effect_duration_%s", name), lamp->speed);
		char color[16];
		snprintf(color, sizeof(color), "%06X", lamp->color & 0xFFFFFF);
		(void)put(at(LAMPS "effect_rgb_hex_%s", name), color);
		(void)put_number(at(LAMPS "effect_%s", name), bright ? lamp->effect : 0); /* the last one: with it the driver begins. Turned down alone it would go on */
	}
}

void Lamps_follow(const Charge* charge, bool sleeps) {
	static Show shown;
	static int there = -1;
	if (there < 0)
		there = kind() >= 0 && is_file(at(LAMPS "max_scale"));
	if (!there)
		return;
	const Show now = is_file(at(TURNED_OFF))							? SHOW_OFF
					 : charge->charging									? SHOW_CHARGING
					 : charge->battery >= 0 && charge->battery < EMPTY	? SHOW_EMPTY
					 : GetFnMode && GetFnMode() && setting("fnLeds", 0) ? SHOW_OFF
					 : charge->battery >= 0 && charge->battery < LOW	? SHOW_LOW
					 : sleeps											? SHOW_SLEEP
																		: SHOW_USUAL;
	if (shown != SHOW_UNKNOWN && shown != now)
		show_it(now);
	shown = now;
}
