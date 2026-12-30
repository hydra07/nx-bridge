/* SPDX-License-Identifier: GPL-3.0-only */
/* The light behind the panel, and the panel itself. The firmware's way of turning the screen off is to turn the light off:
 * the panel goes on showing the page to nobody, and the display engine reads it from memory sixty times a second. The
 * kernel can put both to sleep. */
#include "bridge.h"

#include <fcntl.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "msettings.h"

/* The display driver of Allwinner's 4.9 kernel, as the Brick has it: blanking is refused until it is allowed, and the first
 * request to unblank since the device was started is passed over, so there is one before the first sleep. */
#define DISP_BLANK 0x0C
#define ALLOWED "/sys/class/disp/disp/attr/runtime_enable"
#define MARK "/tmp/nx-bridge-panel" /* it sleeps: for the next one, should this one be killed meanwhile */
/* Anbernic's */
#define BLANK "/sys/class/graphics/fb0/blank"
#define LAMP "/sys/class/power_supply/axp2202-battery/work_led"

static bool lit = true, sleeps;

static bool blank(bool on) {
	unsigned long arguments[4] = {0, on, 0, 0};
	const int fd = open(at("/dev/disp"), O_RDWR | O_CLOEXEC);
	const bool fine = fd >= 0 && ioctl(fd, DISP_BLANK, arguments) >= 0;
	if (fd >= 0)
		close(fd);
	return fine;
}

bool Screen_canSleep(void) {
	return Device_chip() == CHIP_H700 || (Device_chip() == CHIP_A133 && access(at(ALLOWED), W_OK) == 0);
}

static void sleep_panel(void) {
	static bool asked;
	if (sleeps || !Screen_canSleep() || Device_chip() != CHIP_A133 || !put(at(ALLOWED), "1"))
		return;
	if (!asked)
		(void)blank(false);
	asked = true;
	const int mark = open(at(MARK), O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
	if (mark >= 0)
		close(mark);
	sleeps = blank(true);
	if (!sleeps) {
		(void)put(at(ALLOWED), "0");
		(void)unlink(at(MARK));
	}
}

static void wake_panel(void) {
	if (!sleeps)
		return;
	sleeps = false;
	(void)blank(false);
	(void)put(at(ALLOWED), "0");
	(void)unlink(at(MARK));
}

void Screen_panel(bool on) {
	if (Device_chip() == CHIP_H700) { /* there it goes with the light, but it may come first */
		if (on && !GetHDMI())
			(void)put(at(BLANK), "0");
	} else if (on)
		wake_panel();
	else
		sleep_panel();
}

void Screen_light(bool on) {
	const bool anbernic = Device_chip() == CHIP_H700;
	lit = on;
	if (anbernic) {
		(void)put_number(at(LAMP), on); /* it has a lamp for being on */
		if (GetHDMI())
			return;
	}
	if (!on) {
		SetRawBrightness(0);
		if (anbernic)
			(void)put(at(BLANK), "1");
		return;
	}
	Screen_panel(true);
	if (Device_is("brick") || Device_is("brickpro")) /* their light does not come up from the lowest steps by itself */
		SetRawBrightness(8);
	SetBrightness(GetBrightness());
}

void Screen_begin(void) {
	if (!is_file(at(MARK)) || Device_chip() != CHIP_A133 || !put(at(ALLOWED), "1"))
		return;
	(void)blank(false); /* this may be the one that is passed over */
	(void)blank(false);
	(void)put(at(ALLOWED), "0");
	(void)unlink(at(MARK));
	Screen_light(true);
}

void Screen_back(void) {
	Screen_panel(true);
	if (!lit)
		Screen_light(true);
}
