/* SPDX-License-Identifier: GPL-3.0-only */
/* What the test writes into a file is what the device is set to ("volume 8"), and what is set is written into another. */
#include "msettings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int value_of(const char* name) {
	char word[32];
	int value, found = 0;
	FILE* file = fopen(getenv("TEST_STATE"), "r");
	while (file && fscanf(file, "%31s %d", word, &value) == 2)
		if (strcmp(word, name) == 0)
			found = value;
	if (file)
		fclose(file);
	return found;
}

static void note(const char* what, int value) {
	FILE* file = fopen(getenv("TEST_CALLS"), "a");
	fprintf(file, "%s %d\n", what, value);
	fclose(file);
}

void InitSettings(void) {
	note("init and apply", 0);
}
#ifndef NEXTUI
void InitSettingsNoApply(void) {
	note("init", 0);
}
int GetMusicVolume(void) {
	return value_of("music");
}
int GetFnMode(void) {
	return value_of("switch");
}
#endif
void QuitSettings(void) {
	note("quit", 0);
}
int GetVolume(void) {
	return value_of("volume");
}
int GetBrightness(void) {
	return value_of("light");
}
int GetColortemp(void) {
	return value_of("warmth");
}
int GetAudioSink(void) {
	return value_of("sink");
}
int GetHDMI(void) {
	return value_of("hdmi");
}
int GetJack(void) {
	return value_of("jack");
}
void SetVolume(int value) {
	puts("state volume=99");
	fflush(stdout);
	note("volume", value);
} /* they talk, too */
void SetRawVolume(int value) {
	note("raw volume", value);
}
void SetBrightness(int value) {
	note("light", value);
}
void SetRawBrightness(int value) {
	note("raw light", value);
}
