/* SPDX-License-Identifier: GPL-3.0-only */
/* What the test writes into a file is what the device is set to ("volume 8"), and what is set is written into another. */
#include "msettings.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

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

/* The display driver of the Brick's kernel: refuses unless it is allowed, passes over the first request to unblank, and counts */
int ioctl(int fd, unsigned long request, ...) {
	va_list more;
	va_start(more, request);
	const unsigned long* what = va_arg(more, unsigned long*);
	va_end(more);
	char path[4][300];
	const char* const names[] = {"sys/class/disp/disp/attr/runtime_enable", "sys/devices/platform/soc/6000000.disp/power/runtime_usage", "tmp/begun"};
	if (request != 0x0C)
		return (int)syscall(SYS_ioctl, fd, request, what);
	for (int i = 0; i < 3; i++)
		snprintf(path[i], sizeof(path[i]), "%s/%s", getenv("NX_BRIDGE_ROOT"), names[i]);
	FILE* file = fopen(path[0], "r");
	const int allowed = file ? fgetc(file) : 0;
	if (file)
		fclose(file);
	if (allowed != '1')
		return -1;
	if (!what[1] && access(path[2], F_OK) != 0) {
		fclose(fopen(path[2], "w"));
		return 0;
	}
	int count = 0;
	file = fopen(path[1], "r+");
	if (!file || fscanf(file, "%d", &count) != 1)
		return -1;
	rewind(file);
	fprintf(file, "%d\n", count + (what[1] ? -1 : 1));
	fclose(file);
	return 0;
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
