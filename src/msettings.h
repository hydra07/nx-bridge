/* SPDX-License-Identifier: GPL-3.0-only */
/* What nx-bridge calls in libmsettings.so, which is on the device: the functions that keep the volume, the light and the way
 * the sound goes out. Their names are the firmware's; both systems have them, but for those that are taken as weak.
 * With NX_ROOT set, tests/test_bridge.py looks whether NX Redux's own header still has every line of this. */
#ifndef NX_BRIDGE_MSETTINGS_H
#define NX_BRIDGE_MSETTINGS_H
enum { AUDIO_SINK_DEFAULT,
	   AUDIO_SINK_BLUETOOTH,
	   AUDIO_SINK_USBDAC };
void InitSettings(void);
void InitSettingsNoApply(void);
void QuitSettings(void);
int GetVolume(void);
int GetMusicVolume(void);
int GetBrightness(void);
int GetColortemp(void);
int GetAudioSink(void);
int GetHDMI(void);
int GetJack(void);
int GetFnMode(void);
void SetVolume(int value);
void SetRawVolume(int value);
void SetBrightness(int value);
void SetRawBrightness(int value);
#endif
