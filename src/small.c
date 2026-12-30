/* SPDX-License-Identifier: GPL-3.0-only */
#include "bridge.h"

#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

volatile int ends;

const char* at(const char* format, ...) {
	static __thread char paths[8][512];
	static __thread int next;
	const char* root = getenv("NX_BRIDGE_ROOT");
	char* path = paths[next++ % 8];
	const int length = snprintf(path, sizeof(paths[0]), "%s", root ? root : "");
	va_list values;
	va_start(values, format);
	vsnprintf(path + length, sizeof(paths[0]) - (size_t)length, format, values);
	va_end(values);
	return path;
}

bool is_file(const char* path) {
	return access(path, F_OK) == 0;
}

bool text_of(const char* path, char* out, size_t size) {
	const int fd = open(path, O_RDONLY | O_CLOEXEC);
	const ssize_t got = fd < 0 ? -1 : read(fd, out, size - 1);
	if (fd >= 0)
		close(fd);
	out[got > 0 ? got : 0] = '\0';
	out[strcspn(out, "\r\n")] = '\0';
	return got > 0;
}

int number_of(const char* path, int otherwise) {
	char text[32];
	return text_of(path, text, sizeof(text)) ? atoi(text) : otherwise;
}

bool put(const char* path, const char* text) {
	const int fd = open(path, O_WRONLY | O_TRUNC | O_CLOEXEC);
	if (fd < 0)
		return false;
	const bool fine = write(fd, text, strlen(text)) == (ssize_t)strlen(text);
	close(fd);
	return fine;
}

bool put_number(const char* path, int value) {
	char text[16];
	snprintf(text, sizeof(text), "%d", value);
	return put(path, text);
}

bool run(const char* command) {
	return system(command) == 0;
}

long long now_ms(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

bool setting_text(const char* name, char* out, size_t size) {
	char line[256];
	const size_t length = strlen(name);
	bool found = false;
	FILE* file = fopen(at(SHARED "/minuisettings.txt"), "r");
	while (file && fgets(line, sizeof(line), file))
		if (strncmp(line, name, length) == 0 && line[length] == '=') {
			line[strcspn(line, "\r\n")] = '\0';
			snprintf(out, size, "%s", line + length + 1);
			found = true;
		}
	if (file)
		fclose(file);
	return found;
}

int setting(const char* name, int otherwise) {
	char text[32];
	return setting_text(name, text, sizeof(text)) ? atoi(text) : otherwise;
}

// ------------------------------------------------------------------ words in a line

const char* coded(const char* text) {
	static char all[4][1600];
	static int next;
	char* out = all[next++ % 4];
	size_t length = 0;
	for (const unsigned char* c = (const unsigned char*)text; *c && length + 4 < sizeof(all[0]); c++)
		if (*c <= ' ' || *c == '%' || *c == 127)
			length += (size_t)snprintf(out + length, 4, "%%%02X", *c);
		else
			out[length++] = (char)*c;
	out[length] = '\0';
	return out;
}

bool word_of(const char* line, const char* name, char* out, size_t size) {
	const size_t length = strlen(name);
	const char* word = line;
	size_t n = 0;
	out[0] = '\0';
	while (word && !(strncmp(word, name, length) == 0 && word[length] == '='))
		word = strchr(word, ' ') ? strchr(word, ' ') + 1 : NULL;
	if (!word)
		return false;
	for (const char* c = word + length + 1; *c && *c != ' ' && n + 1 < size; c++) {
		unsigned value;
		if (*c == '%' && sscanf(c + 1, "%2x", &value) == 1 && value) {
			out[n++] = (char)value;
			c += 2;
		} else
			out[n++] = *c;
	}
	out[n] = '\0';
	return true;
}

int number_in(const char* line, const char* name, int otherwise) {
	char text[32];
	return word_of(line, name, text, sizeof(text)) ? atoi(text) : otherwise;
}
