/* SPDX-License-Identifier: GPL-3.0-only */
/* How fast the processor goes. Both systems leave that to their own programs: NextUI starts every app with the clock held
 * at the top ("performance"), where the chip needs the most voltage, and it stays there until the app ends.
 *
 * Here the kernel chooses (schedutil), but within a range for what is being done. Left alone it goes by how busy the last
 * hundredths of a second were: a page that takes 4 ms of each frame would run at the lowest clock, where it takes 10, and
 * a frame that needs twice that comes too late. Up to about 1 GHz these chips have their lowest voltage: held there the
 * same work costs no more, and is done soonest. */
#include "bridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define REST_MHZ 816
#define PAGE_MHZ 1008 /* the last step with the lowest voltage, or nearly so */

typedef struct {
	char folder[96];
	int steps[24], count; /* kHz, upwards */
	char governor[32];	  /* as it was found, and the range */
	int lowest, highest;
} Policy;
static Policy all[4]; /* one for each kind of core; the first is the one apps run on */
static int policies = -1;
static bool changed;
static char asked[16];				  /* the last word; "": none, or it was given back */
static int resting[4], resting_count; /* the larger cores that have no power now */

static int by_size(const void* a, const void* b) {
	return *(const int*)a - *(const int*)b;
}

static bool read_policy(Policy* p) {
	char text[512], *rest = text;
	if (!text_of(at("%s/scaling_governor", p->folder), p->governor, sizeof(p->governor)))
		return false;
	p->lowest = number_of(at("%s/scaling_min_freq", p->folder), 0);
	p->highest = number_of(at("%s/scaling_max_freq", p->folder), 0);
	(void)text_of(at("%s/scaling_available_frequencies", p->folder), text, sizeof(text));
	for (char* word; (word = strsep(&rest, " \t")) && p->count < 24;)
		if (atoi(word) > 0)
			p->steps[p->count++] = atoi(word);
	if (!p->count) { /* it does not say: its two ends */
		p->steps[p->count++] = number_of(at("%s/cpuinfo_min_freq", p->folder), p->lowest);
		p->steps[p->count++] = number_of(at("%s/cpuinfo_max_freq", p->folder), p->highest);
	}
	qsort(p->steps, (size_t)p->count, sizeof(int), by_size);
	return true;
}

static void find(void) {
	if (policies >= 0)
		return;
	policies = 0;
	for (int core = 0; core < 8 && policies < 4; core++) {
		Policy p = {0};
		snprintf(p.folder, sizeof(p.folder), "/sys/devices/system/cpu/cpufreq/policy%d", core);
		if (core == 0 && !is_file(at("%s", p.folder)))
			snprintf(p.folder, sizeof(p.folder), "/sys/devices/system/cpu/cpu0/cpufreq");
		if (read_policy(&p))
			all[policies++] = p;
	}
}

bool Clock_can(void) {
	find();
	return policies > 0 && access(at("%s/scaling_max_freq", all[0].folder), W_OK) == 0;
}

static int step_from(const Policy* p, int mhz) {
	for (int i = 0; i < p->count; i++)
		if (p->steps[i] >= mhz * 1000)
			return p->steps[i];
	return p->steps[p->count - 1];
}

/* The kernel refuses a lowest one above the highest one, so one of the two has to go first: the lowest twice. */
static void range(const Policy* p, int lowest, int highest) {
	(void)put_number(at("%s/scaling_min_freq", p->folder), lowest);
	(void)put_number(at("%s/scaling_max_freq", p->folder), highest);
	(void)put_number(at("%s/scaling_min_freq", p->folder), lowest);
}

static void let_kernel_choose(const Policy* p) {
	char can[128], is[32];
	(void)text_of(at("%s/scaling_governor", p->folder), is, sizeof(is));
	if (strcmp(is, "schedutil") != 0 && text_of(at("%s/scaling_available_governors", p->folder), can, sizeof(can)) && strstr(can, "schedutil"))
		(void)put(at("%s/scaling_governor", p->folder), "schedutil");
}

/* The Smart Pro S has a few large cores beside the small ones. NX Redux's own launcher takes theirs off the power while its
 * pages are seen, for one that only waits at its lowest clock keeps it; it turns them on before every program and again after
 * it, so nothing is lost should this one be killed. NextUI does not, so there they are left alone. */
static void rest_large_cores(void) {
	if (Device_chip() != CHIP_A523 || Device_hasNextUI())
		return;
	for (int core = 4; core < 8; core++)
		if (number_of(at("/sys/devices/system/cpu/cpu%d/online", core), 0) == 1 && put(at("/sys/devices/system/cpu/cpu%d/online", core), "0"))
			resting[resting_count++] = core;
}

static void wake_large_cores(void) {
	while (resting_count)
		(void)put(at("/sys/devices/system/cpu/cpu%d/online", resting[--resting_count]), "1");
}

bool Clock_set(const char* how) {
	const int held = atoi(how);
	if (strcmp(how, "back") == 0) {
		Clock_back();
		return true;
	}
	if (held <= 0 && strcmp(how, "rest") != 0 && strcmp(how, "page") != 0 && strcmp(how, "most") != 0)
		return false;
	if (!Clock_can())
		return true;
	snprintf(asked, sizeof(asked), "%s", how);
	const Policy* p = &all[0];
	const int least = p->steps[0], most = p->steps[p->count - 1], page = step_from(p, PAGE_MHZ);
	if (!changed) {
		for (int i = 0; i < policies; i++)
			let_kernel_choose(&all[i]);
		rest_large_cores();
	}
	changed = true;
	if (held > 0)
		range(p, step_from(p, held), step_from(p, held));
	else if (*how == 'r')
		range(p, least, step_from(p, REST_MHZ));
	else if (*how == 'p')
		range(p, page, policies > 1 ? most : page); /* the smaller cores of a chip that has two kinds need some more now and then */
	else
		range(p, page, most);
	return true;
}

void Clock_sleep(bool on) {
	static char before[sizeof(asked)];
	if (on) {
		memcpy(before, asked, sizeof(before));
		(void)Clock_set("rest");
	} else
		(void)Clock_set(before[0] ? before : "back");
}

void Clock_back(void) {
	wake_large_cores(); /* first: without its cores there is no clock to set */
	asked[0] = '\0';
	for (int i = 0; changed && i < policies; i++) {
		range(&all[i], all[i].lowest, all[i].highest);
		(void)put(at("%s/scaling_governor", all[i].folder), all[i].governor);
	}
	changed = false;
}
