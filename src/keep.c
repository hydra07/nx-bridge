/* SPDX-License-Identifier: GPL-3.0-only */
/* Music that goes on without its app. NX Redux has a player of its own for that, musicplayerd, which every game mixes with.
 * It looks at a file for what to play when it starts, and is told the rest by a command. */
#include "bridge.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define SERVICE CARD "/.system/bin/musicplayerd.elf"
#define COMMAND CARD "/.system/bin/musicplayerctl.elf"
#define SOCKET "/tmp/trimui_music/control.sock"
#define PLACE SHARED "/music-player/resume.cfg"
#define GONE_MS 1000
#define START_MS 4000 /* it takes 0.8 s on a Brick that has not had it open yet */

/* The numbers of its file and of its answers */
enum { SOURCE_SONG = 1,
	   SOURCE_STATION };
enum { STATE_PLAYING = 1,
	   STATE_PAUSED };
enum { STATION_CONNECTING = 1,
	   STATION_PLAYING = 3 };

/* What stands in its file for a song, and what it is called in a line */
static const struct {
	const char *file, *line;
} words[] = {{"type", "kind"}, {"folder_path", "folder"}, {"playlist_path", "playlist"}, {"track_path", "path"}, {"track_name", "name"}, {"track_index", "index"}, {"position_ms", "position"}, {"shuffle", "shuffle"}, {"repeat", "repeat"}};
#define WORDS (sizeof(words) / sizeof(words[0]))

static char answer[4096]; /* what the last command said */

bool Keep_can(void) {
	return access(at(SERVICE), X_OK) == 0 && access(at(COMMAND), X_OK) == 0;
}

static bool is_there(void) {
	return is_file(at(SOCKET));
}

// ------------------------------------------------------------------ the two programs

static void become(const char* path, const char* word, const char* value, int out) {
	const int nothing = open("/dev/null", O_RDWR);
	dup2(nothing, STDIN_FILENO);
	dup2(out >= 0 ? out : nothing, STDOUT_FILENO);
	dup2(nothing, STDERR_FILENO);
	for (int fd = STDERR_FILENO + 1; fd < 1024; fd++)
		close(fd);
	if (chdir("/") == 0)
		execl(path, path, word, value, (char*)NULL);
	_exit(127);
}

static bool start(void) {
	const pid_t child = fork(); /* this program ends soon: init gets the service */
	if (child == 0) {
		setsid();
		become(at(SERVICE), NULL, NULL, -1);
	}
	return child > 0;
}

/* One command. False at once when the service is not there. */
static bool tell(const char* word, const char* value) {
	int pipe_ends[2], status = -1;
	size_t length = 0;
	if (pipe(pipe_ends) != 0)
		return false;
	const pid_t child = fork();
	if (child == 0)
		become(at(COMMAND), word, value, pipe_ends[1]);
	close(pipe_ends[1]);
	for (ssize_t got; child > 0 && length + 1 < sizeof(answer) && (got = read(pipe_ends[0], answer + length, sizeof(answer) - 1 - length)) > 0;)
		length += (size_t)got;
	answer[length] = '\0';
	close(pipe_ends[0]);
	return child > 0 && waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

/* It has saved its place and let go of the sound when its socket is gone. */
static void end_it(void) {
	(void)tell("shutdown", NULL);
	for (int ms = 0; ms < GONE_MS && is_there(); ms += 10)
		usleep(10000);
}

// ------------------------------------------------------------------ from it to the app

static void tell_place(bool plays) {
	char line[1024], all[4096] = "", url[512] = "";
	size_t length = 0;
	int source = SOURCE_SONG;
	bool song = false;
	FILE* f = fopen(at(PLACE), "r");
	while (f && fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = '\0';
		char* value = strchr(line, '=');
		if (!value)
			continue;
		*value++ = '\0';
		if (strcmp(line, "source") == 0)
			source = atoi(value);
		else if (strcmp(line, "radio_url") == 0)
			snprintf(url, sizeof(url), "%s", value);
		song = song || (strcmp(line, "track_path") == 0 && *value);
		for (size_t i = 0; i < WORDS && length < sizeof(all); i++)
			if (strcmp(line, words[i].file) == 0)
				length += (size_t)snprintf(all + length, sizeof(all) - length, " %s=%s", words[i].line, coded(value));
	}
	if (f)
		fclose(f);
	if (source == SOURCE_STATION && url[0])
		say("kept plays=%d what=station url=%s%s", plays, coded(url), all);
	else if (source == SOURCE_SONG && song)
		say("kept plays=%d what=song%s", plays, all);
	else
		say("kept plays=0 what=nothing");
}

void Keep_tell(Kept wanted) {
	int source = 0, detail = 0, state = 0;
	bool plays = false;
	if (wanted != KEPT_PLACE && is_there() && Keep_can() && tell("snapshot", NULL) && sscanf(answer, "source=%d source_state=%d state=%d", &source, &detail, &state) == 3) {
		/* a station that is still being reached calls itself paused */
		plays = state == STATE_PLAYING || (source == SOURCE_STATION && detail >= STATION_CONNECTING && detail <= STATION_PLAYING);
		/* It may stay and wait, unless it is the app that has started it: the buttons of a headset would be heard by both. */
		if (plays || wanted == KEPT_MINE)
			end_it();
	}
	if (plays || wanted != KEPT_OTHERS)
		tell_place(plays);
	else
		say("kept plays=0 what=nothing");
}

// ------------------------------------------------------------------ and from the app to it

bool Keep_take(const char* line) {
	char value[1024], url[512], path[1024], other[600];
	int source = 0;
	const bool station = word_of(line, "url", url, sizeof(url));
	(void)word_of(line, "path", path, sizeof(path));
	if (!Keep_can() || (!station && !path[0]))
		return false;
	if (is_there())
		end_it(); /* it looks at its file when it starts */
	snprintf(other, sizeof(other), "%s.tmp", at(PLACE));
	FILE* f = fopen(other, "w");
	if (!f)
		return false;
	fprintf(f, "source=%d\ntransport=%d\n", station ? SOURCE_STATION : SOURCE_SONG, STATE_PAUSED);
	if (station)
		fprintf(f, "radio_url=%s\n", url);
	for (size_t i = 0; i < WORDS; i++)
		if (word_of(line, words[i].line, value, sizeof(value)) || !station)
			fprintf(f, "%s=%s\n", words[i].file, value);
	const bool written = !ferror(f);
	if (fclose(f) != 0 || !written || rename(other, at(PLACE)) != 0 || !start())
		return false;
	for (int ms = 0; ms < START_MS; ms += 20) {
		if (is_there() && tell("snapshot", NULL)) /* it answers when it has opened the song */
			return sscanf(answer, "source=%d", &source) == 1 && source != 0 && strstr(answer, station ? url : path);
		usleep(20000);
	}
	return false;
}

bool Keep_goOn(int position_ms) {
	char ms[16];
	if (position_ms >= 0) {
		snprintf(ms, sizeof(ms), "%d", position_ms);
		(void)tell("seek", ms);
	}
	return tell("play", NULL);
}
