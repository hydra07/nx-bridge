/* SPDX-License-Identifier: GPL-3.0-only */
/* Where the sound goes: what the settings library knows, and what the kernel says of a DAC. */
#include "bridge.h"

#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sound/asound.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "msettings.h"

#define TAKEN "/tmp/trimui_music/audio-open" /* with NX Redux: which program has the sound open */
#define USUAL "48000"

static Sound now = {.out = "speaker", .route = "default", .card = -1, .chip = -1, .rates = USUAL};

/* By anybody else than whoever has started this. A program that died with it open does not count. */
static bool is_taken(void) {
	char text[64];
	const int pid = text_of(at(TAKEN), text, sizeof(text)) ? atoi(text) : 0;
	return pid > 0 && pid != getppid() && (kill(pid, 0) == 0 || errno == EPERM);
}

// ------------------------------------------------------------------ headphones in the jack

/* The settings library is told by keymon. NextUI's for the H700 does not look yet: there the kernel is asked, if one of
 * its input devices has such a switch. */
static bool jack_by_kernel(void) {
	static int jack = -2;
	unsigned long has[SW_CNT / (8 * sizeof(long)) + 1];
	if (jack == -2) {
		jack = -1;
		DIR* folder = opendir(at("/dev/input"));
		for (struct dirent* e; folder && jack < 0 && (e = readdir(folder));) {
			const int fd = strncmp(e->d_name, "event", 5) == 0 ? open(at("/dev/input/%s", e->d_name), O_RDONLY | O_NONBLOCK | O_CLOEXEC) : -1;
			memset(has, 0, sizeof(has));
			if (fd >= 0 && ioctl(fd, EVIOCGBIT(EV_SW, sizeof(has)), has) >= 0 && (has[0] >> SW_HEADPHONE_INSERT & 1))
				jack = fd;
			else if (fd >= 0)
				close(fd);
		}
		if (folder)
			closedir(folder);
	}
	memset(has, 0, sizeof(has));
	return jack >= 0 && ioctl(jack, EVIOCGSW(sizeof(has)), has) >= 0 && (has[0] >> SW_HEADPHONE_INSERT & 1);
}

static bool has_headphones(void) {
	return GetJack() || (Device_chip() == CHIP_H700 && jack_by_kernel());
}

// ------------------------------------------------------------------ a DAC

static int usb_card(void) {
	for (int card = 0; card < 8; card++)
		if (is_file(at("/proc/asound/card%d/usbid", card)))
			return card;
	return -1;
}

/* The settings library turns the first control with "Volume" in its name, and "PCM" or "Playback". Some DACs have none: they
 * are as loud as they can be whatever the keys say. Only where the kernel lists them all and there is none of that kind. */
static bool has_no_volume(int card) {
	struct snd_ctl_elem_list list = {0};
	bool none = false;
	const int fd = open(at("/dev/snd/controlC%d", card), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0 || ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0 || list.count > 1000)
		goto out;
	none = true;
	list.space = list.count;
	list.pids = list.count ? calloc(list.count, sizeof(*list.pids)) : NULL;
	if (list.count && (!list.pids || ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0))
		none = false;
	for (unsigned i = 0; none && i < list.used; i++) {
		const char* name = (const char*)list.pids[i].name;
		none = !((strstr(name, "PCM") || strstr(name, "Playback")) && (strstr(name, "Volume") || strstr(name, "volume")));
	}
	free(list.pids);
out:
	if (fd >= 0)
		close(fd);
	return none;
}

/* "Rates: 44100, 48000" or "Rates: 8000 - 48000 (continuous)", once for each format it takes. The first one counts. */
static void rates_of_card(int card, char* out, size_t size) {
	static const int usual[] = {44100, 48000, 88200, 96000, 176400, 192000};
	char line[256];
	size_t length = 0;
	bool plays = false;
	FILE* file = fopen(at("/proc/asound/card%d/stream0", card), "r");
	out[0] = '\0';
	while (file && !length && fgets(line, sizeof(line), file)) {
		plays = strncmp(line, "Playback:", 9) == 0 || (plays && strncmp(line, "Capture:", 8) != 0);
		const char* rates = plays ? strstr(line, "Rates: ") : NULL;
		int lowest, highest;
		if (rates && sscanf(rates, "Rates: %d - %d", &lowest, &highest) == 2) {
			for (int i = 0; i < 6 && length < size; i++)
				if (usual[i] >= lowest && usual[i] <= highest)
					length += (size_t)snprintf(out + length, size - length, "%s%d", length ? "," : "", usual[i]);
		} else if (rates)
			for (const char* c = rates + 7; *c && *c != '\n' && length + 1 < size; c++)
				if (*c != ' ')
					out[length++] = *c, out[length] = '\0';
	}
	if (file)
		fclose(file);
}

static void name_of_card(int card, char* out, size_t size) {
	char line[256];
	if (card < 0 || text_of(at("/sys/class/sound/card%d/device/../product", card), out, size))
		return;
	FILE* file = fopen(at("/proc/asound/cards"), "r");
	for (int number; file && fgets(line, sizeof(line), file);)
		if (sscanf(line, " %d [", &number) == 1 && number == card && strstr(line, " - ")) {
			line[strcspn(line, "\r\n")] = '\0';
			snprintf(out, size, "%s", strstr(line, " - ") + 3);
			break;
		}
	if (file)
		fclose(file);
}

/* The systems mix all sound to 48 kHz and 16 bits. The chip under it takes more: that of the A133 44.1, 48, 96 and 192 kHz with
 * 24 bits (tried on a Brick; it says yes to any other rate, and then refuses it). Whoever is the only one to be heard may open
 * "hw:0,0" itself. Of the other chips nobody has tried it yet. */
static int own_chip(const char* out) {
	char id[32];
	const bool heard = strcmp(out, "speaker") == 0 || strcmp(out, "headphones") == 0;
	return heard && Device_chip() == CHIP_A133 && text_of(at("/proc/asound/card0/id"), id, sizeof(id)) && strcmp(id, "audiocodec") == 0 ? 0 : -1;
}

// ------------------------------------------------------------------ a headset by Bluetooth

/* NX Redux's audiomon says what rate it has agreed on with the headset. NextUI's does not, and what is played at another
 * one goes through ALSA's plainest converter; so ALSA is asked here, with the library the device has. */
static int rate_of_headset(void) {
	char line[256], name[64], mac[32] = "";
	const char* home = getenv("HOME");
	unsigned rate = 0;
	FILE* file = fopen(at("%s/.asoundrc", home ? home : ""), "r");
	while (file && !mac[0] && fgets(line, sizeof(line), file))
		(void)sscanf(line, " device \"%31[0-9A-Fa-f:]\"", mac);
	if (file)
		fclose(file);
	void* alsa = mac[0] ? dlopen("libasound.so.2", RTLD_NOW) : NULL;
	if (!alsa)
		return 0;
	int (*open_it)(void**, const char*, int, int) = (int (*)(void**, const char*, int, int))dlsym(alsa, "snd_pcm_open");
	int (*make)(void**) = (int (*)(void**))dlsym(alsa, "snd_pcm_hw_params_malloc");
	int (*any)(void*, void*) = (int (*)(void*, void*))dlsym(alsa, "snd_pcm_hw_params_any");
	int (*highest)(void*, unsigned*, int*) = (int (*)(void*, unsigned*, int*))dlsym(alsa, "snd_pcm_hw_params_get_rate_max");
	void (*drop)(void*) = (void (*)(void*))dlsym(alsa, "snd_pcm_hw_params_free");
	int (*close_it)(void*) = (int (*)(void*))dlsym(alsa, "snd_pcm_close");
	void *pcm = NULL, *params = NULL;
	int direction = 0;
	snprintf(name, sizeof(name), "bluealsa:DEV=%s,PROFILE=a2dp", mac);
	if (open_it && make && any && highest && drop && close_it && open_it(&pcm, name, 0, 1) >= 0) { /* to play, without waiting */
		if (make(&params) >= 0 && any(pcm, params) >= 0 && highest(params, &rate, &direction) < 0)
			rate = 0;
		if (params)
			drop(params);
		close_it(pcm);
	}
	return rate >= 8000 && rate <= 192000 ? (int)rate : 0; /* anything is what it says while it still shakes hands */
}

// ------------------------------------------------------------------ all of it

/* "rates=44100 48000", "card=1" */
static void read_sink(Sound* s) {
	char line[256];
	FILE* file = fopen(at(SINK_FILE), "r");
	while (file && fgets(line, sizeof(line), file)) {
		line[strcspn(line, "\r\n")] = '\0';
		if (strncmp(line, "card=", 5) == 0)
			s->card = atoi(line + 5);
		if (strncmp(line, "rates=", 6) == 0 && line[6]) {
			snprintf(s->rates, sizeof(s->rates), "%s", line + 6);
			for (char* c = s->rates; *c; c++)
				*c = *c == ' ' ? ',' : *c;
			for (size_t n = strlen(s->rates); n && s->rates[n - 1] == ',';)
				s->rates[--n] = '\0';
		}
	}
	if (file)
		fclose(file);
}

/* NX Redux's audiomon keeps a way for music beside that of the games, which has a volume of its own. */
static bool has_music_route(void) {
	char line[256];
	const char* home = getenv("HOME");
	bool found = false;
	FILE* file = Device_hasNextUI() ? NULL : fopen(at("%s/.asoundrc", home ? home : ""), "r");
	while (file && !found && fgets(line, sizeof(line), file))
		found = strstr(line, "pcm.nx_music") != NULL;
	if (file)
		fclose(file);
	return found;
}

const Sound* Sound_now(void) {
	static struct timespec written;
	static bool known;
	static int tries;
	const int sink = GetAudioSink();
	const char* out = sink == AUDIO_SINK_BLUETOOTH ? "bluetooth" : sink == AUDIO_SINK_USBDAC ? "usb"
															   : GetHDMI()					 ? "hdmi"
															   : has_headphones()			 ? "headphones"
																							 : "speaker";
	struct stat info = {0};
	(void)stat(at(SINK_FILE), &info);
	now.taken = is_taken();
	const bool other = strcmp(out, now.out) != 0 || info.st_mtim.tv_sec != written.tv_sec || info.st_mtim.tv_nsec != written.tv_nsec;
	if (known && !other && !tries)
		return &now;
	tries = other ? 5 : tries ? tries - 1
							  : 0; /* a new card has its name a moment after it is there */
	known = true;
	written = info.st_mtim;
	now.out = out;
	now.chip = own_chip(out);
	now.card = -1;
	now.fixed = false;
	now.name[0] = '\0';
	now.route = has_music_route() ? "nx_music" : "default";
	snprintf(now.rates, sizeof(now.rates), USUAL);
	read_sink(&now);
	if (sink == AUDIO_SINK_USBDAC) {
		if (now.card < 0)
			now.card = usb_card();
		if (now.card >= 0 && !is_file(at(SINK_FILE)))
			rates_of_card(now.card, now.rates, sizeof(now.rates));
		now.fixed = now.card >= 0 && has_no_volume(now.card);
		name_of_card(now.card, now.name, sizeof(now.name));
		if (now.card >= 0 && now.name[0])
			tries = 0;
	} else {
		now.card = -1;
		if (sink != AUDIO_SINK_BLUETOOTH)
			tries = 0;
		else if (Device_hasNextUI()) { /* asked once: by the next time the app has it */
			const int rate = rate_of_headset();
			if (rate)
				snprintf(now.rates, sizeof(now.rates), "%d", rate);
			tries = 0;
		}
	}
	if (!now.rates[0])
		snprintf(now.rates, sizeof(now.rates), USUAL);
	return &now;
}

void Sound_volume(bool on) {
	if (on)
		SetVolume(GetVolume());
	else
		SetRawVolume(0);
}
