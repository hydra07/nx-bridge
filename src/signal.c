/* SPDX-License-Identifier: GPL-3.0-only */
/* How strong the Wi-Fi is, asked of wpa_supplicant, which both systems connect with. The kernels of these devices do not tell:
 * they have neither /proc/net/wireless nor the old calls behind it. */
#include "bridge.h"

#include <poll.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define ANSWER_MS 150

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

/* 3, 2 or 1, divided where the systems do it for their own sign; 0: nobody says, or there is no connection. */
int Signal_now(void) {
	static const char question[] = "SIGNAL_POLL";
	char answer[512];
	ssize_t got = -1;
	if (!call())
		return 0;
	while (recv(line, answer, sizeof(answer), 0) > 0) /* one that came too late the last time */
		;
	struct pollfd in = {.fd = line, .events = POLLIN};
	if (send(line, question, sizeof(question) - 1, 0) > 0 && poll(&in, 1, ANSWER_MS) > 0)
		got = recv(line, answer, sizeof(answer) - 1, 0);
	if (got <= 0) { /* it was started anew: called again the next time */
		hang_up();
		return 0;
	}
	answer[got] = '\0';
	const char* said = strstr(answer, "RSSI=");
	const int dbm = said ? atoi(said + 5) : 0;
	return dbm >= 0 ? 0 : dbm >= -60 ? 3
					  : dbm >= -70	 ? 2
									 : 1;
}
