/* SPDX-License-Identifier: GPL-3.0-only */
/* How strong the Wi-Fi is, asked of wpa_supplicant, which both systems connect with. The kernels of these devices do not tell:
 * they have neither /proc/net/wireless nor the old calls behind it.
 *
 * And its rest: it leaves its network, and comes back to it when it is told to. A chip that has a network listens for it ten times a
 * second and is woken by whatever anybody in it calls out to all. Its address, and the programs that look after it, stay. */
#include "bridge.h"

#include <fcntl.h>
#include <poll.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define ANSWER_MS 150
#define RESTS "/tmp/nx-bridge-wifi" /* it does: for the next one, should this one be killed meanwhile */

static int line = -1;

static void hang_up(void) {
	if (line >= 0)
		close(line);
	line = -1;
}

static bool call(void) {
	static const char* const places[] = {"/etc/wifi/sockets/wlan0", "/var/run/wpa_supplicant/wlan0", "/run/wpa_supplicant/wlan0", "/tmp/wpa_supplicant/wlan0"};
	const struct sockaddr_un mine = {.sun_family = AF_UNIX};
	for (size_t i = 0; line < 0 && i < sizeof(places) / sizeof(places[0]); i++) {
		struct sockaddr_un there = {.sun_family = AF_UNIX};
		if (snprintf(there.sun_path, sizeof(there.sun_path), "%s", at("%s", places[i])) >= (int)sizeof(there.sun_path) || !is_file(there.sun_path))
			continue;
		line = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
		/* with nothing but the family the kernel gives it a name of its own, which is no file: the answer needs somewhere to go */
		if (line >= 0 && (bind(line, (const struct sockaddr*)&mine, offsetof(struct sockaddr_un, sun_path)) != 0 ||
						  connect(line, (const struct sockaddr*)&there, sizeof(there)) != 0))
			hang_up();
	}
	return line >= 0;
}

/* What it answers; false: nothing */
static bool ask(const char* question, char* answer, size_t size) {
	ssize_t got = -1;
	if (!call())
		return false;
	while (recv(line, answer, size, 0) > 0) /* one that came too late the last time */
		;
	struct pollfd in = {.fd = line, .events = POLLIN};
	if (send(line, question, strlen(question), 0) > 0 && poll(&in, 1, ANSWER_MS) > 0)
		got = recv(line, answer, size - 1, 0);
	if (got <= 0) { /* it was started anew: called again the next time */
		hang_up();
		return false;
	}
	answer[got] = '\0';
	return true;
}

/* 3, 2 or 1, divided where the systems do it for their own sign; 0: nobody says, or there is no connection. */
int Signal_now(void) {
	char answer[512];
	const char* said = ask("SIGNAL_POLL", answer, sizeof(answer)) ? strstr(answer, "RSSI=") : NULL;
	const int dbm = said ? atoi(said + 5) : 0;
	return dbm >= 0 ? 0 : dbm >= -60 ? 3
					  : dbm >= -70	 ? 2
									 : 1;
}

// ------------------------------------------------------------------ its rest

static bool rests;

bool Wifi_can(void) {
	return call();
}

bool Wifi_rest(bool on) {
	char answer[64];
	if (on == rests)
		return true;
	if (on) { /* said before it is done: nobody may be left without a Wi-Fi */
		const int mark = open(at(RESTS), O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
		if (mark < 0)
			return false;
		close(mark);
	}
	const bool fine = ask(on ? "DISCONNECT" : "RECONNECT", answer, sizeof(answer)) && strncmp(answer, "OK", 2) == 0;
	rests = fine ? on : rests; /* nobody has answered: it is asked for again the next time */
	if (!rests)
		(void)unlink(at(RESTS));
	return fine;
}

void Wifi_begin(void) {
	rests = is_file(at(RESTS));
	(void)Wifi_rest(false);
}
