# nx-bridge

One small program that knows the handheld, so that your app does not have to.

TrimUI's and Anbernic's handhelds differ in screen, buttons, processor and panel, and [NX Redux](https://github.com/nx-redux/nx-handheld)
and [NextUI](https://github.com/LoveRetro/NextUI) each have their own way of keeping the volume, sending the sound out and going to
sleep. nx-bridge knows all of that and is asked for it in plain lines of text. Your app starts it and writes to it: no code of the
firmware, no library, no table of devices, and any language will do.

```sh
$ ( echo "clock page"; sleep 1 ) | ./nx-bridge
nx-bridge 1
device name=brick says=TrimUI%20Brick system=nx-redux platform=tg5040 w=1024 h=768 inches=3.2
keys a=305 b=304 x=308 y=307 l1=310 r1=311 l2=abs2 r2=abs5 select=314 start=315 menu=316 power=116 ...
look color1=FFFFFF color2=9B2257 ... clock24=1 dim=60 clock=0 percent=0 font=/mnt/SDCARD/.system/res/font1.ttf
can panel clock port keep
state volume=8 music=20 light=5 warmth=20 out=headphones route=nx_music rates=48000 taken=0 elsewhere=0 battery=83 ...
ok clock page
```

**Whatever it changes it puts back**: clock, light, panel and port are as they were when it ends, also when your app has crashed.

## Where it runs

| | NX Redux | NextUI |
|---|---|---|
| TrimUI Brick, Brick Pro, Smart Pro (`tg5040`) | yes | yes |
| TrimUI Smart Pro S (`tg5050`) | yes | yes |
| Anbernic with the H700: RG28XX, RG34XX, RG35XX, RG40XX, CubeXX, SP (`h700`) | | yes |

One file of about 50 kB for all of them. It was tried on a TrimUI Brick with NX Redux 2.5.1, in an early state of 0.9.1. All the rest has been tried on a PC only:
with the libraries of NX Redux and of NextUI for all three platforms, and a made-up device. If you run it on another one, please say how it went.

[Get it](https://github.com/hydra07/nx-bridge/releases/latest), put it beside your program, and start it from there. `nx-bridge --version` says which
one it is. The number it greets with, `nx-bridge 1`, is that of the lines it speaks: it stays for as long as a program that knows them can go on.

## How it is used

Start it with its standard input and output connected to your program. It begins with the lines above, `state` being the last of
them, and from then on:

- each line you write is one request. The answer comes when it is done, in the same order: the line again behind `ok`, `failed`
  or `unknown`;
- when something changes by itself (somebody turns the volume, headphones come), a new `state` line is written, once. One that has
  to do with a request comes before its answer.

It ends with `bye`, when its input is closed, or when the program that started it is gone. Words are apart by one space, and a
space or `%` within a value is written as in a URL (`%20`, `%25`). Later versions may add words and requests: pass over what you do
not know.

### What it says once

| `device` | |
|---|---|
| `name`, `says` | `brick`, and what is written on the box |
| `system`, `platform` | `nx-redux` or `nextui`; `tg5040`, `tg5050` or `h700` |
| `w`, `h`, `inches` | the screen as an app sees it. Missing for a device it does not know: ask SDL |

| `keys` | |
|---|---|
| `a`, `b`, `x`, `y`, `l1` ... `menu`, `power`, `plus`, `minus`, `f1`, `f2` | the code (`linux/input-event-codes.h`) that a button sends, by what is **printed** on it. `abs2` is an axis: a trigger that goes from 0 up. A button that is missing is not there |
| `pad` | the name of the input device they come from, where it pretends to be a controller on USB |

The cross is a hat (`ABS_HAT0X`, `ABS_HAT0Y`) on all of them.

| `look`: what the user has set for the whole system | |
|---|---|
| `color1` ... `color7` | the theme's colours, RRGGBB: 1 main, 2 accent, 7 background |
| `clock24`, `clock`, `percent` | 24 hours; the clock and the battery's percentage are to be shown |
| `dim` | so many seconds without a button until the device goes to sleep; 0: never |
| `font` | the font's file |

`can` has the words `panel`, `clock`, `port`, `keep`, `lid` and `wifi` as far as this device has them. Asked for something it cannot do, it
does nothing and says `ok`; only `keep` and `wifi` fail.

### What `state` says

| | |
|---|---|
| `volume` | 0 to 20, as the keys set it |
| `music` | 0 to 20, NX Redux's own volume for music on top of it, for your app to apply; 20 with NextUI |
| `light`, `warmth` | the backlight's brightness, 0 to 10, and its colour, 0 to 40 |
| `out` | `speaker`, `headphones`, `bluetooth`, `usb` or `hdmi` |
| `route` | the device to open with ALSA for music |
| `rates` | the sample rates that way takes without converting, in Hz |
| `card`, `name` | of a USB DAC: its number, for `hw:N`, and what it is called |
| `fixed` | 1: that DAC has no volume that could be turned, and is as loud as it can be: your app has to do it, by `volume`. Not there for others |
| `chip` | the card of the device's own sound chip, while it is what is heard: `hw:0,0` may be opened without the system's mixer, which makes 48 kHz and 16 bits of everything. The chip takes 44.1, 48, 96 and 192 kHz with 24 bits. Only there where that was tried (TrimUI with the A133) |
| `taken` | 1: another program has the sound open, such as NX Redux's own player |
| `battery`, `charging` | per cent (-1: not known); 1 while it is being charged, as the system's own sign has it: not when it is full |
| `signal` | of the Wi-Fi: 3 strong, 2, 1 weak; not there without a connection, or when nobody can say |
| `stay` | 1: it is on a charger, and the user wants it to stay awake there |
| `elsewhere` | 1: the picture is on a television |
| `lid` | of one that folds: 1 open, 0 closed |
| `port`, `port_name` | of the Brick: see `port dac` |

### What it can be asked for

| Request | What it does |
|---|---|
| `state` | writes the `state` line now |
| `volume` | the device as loud as it is set; also turns the amplifier on again after `mute` |
| `mute` | silent, whatever is set |
| `light 0`, `light 1` | the backlight off, or as bright as it is set |
| `panel 0`, `panel 1` | the panel itself and the display engine asleep, for an app that goes on in the dark. `panel 1` before you draw again: it takes some 0.2 s. `light 1` does it as well |
| `clock rest`, `page`, `most`, `1416`, `back` | how fast the processor goes: for a page that does nothing; for one that moves; for as much as there is; held at so many MHz; as it was found |
| `pace 500` | how often it looks for changes, in ms (50 to 5000; 100 at first). From 250 on it also looks at the battery less often |
| `port dac`, `port charge` | the Brick's bottom USB-C port as one for a DAC. `port` in `state` is then `charger` (something charges through it: unplug it), `ready`, `connected` or `failed`; `off` when it is for charging |
| `wifi rest`, `wifi back` | the Wi-Fi leaves its network and joins it again, which takes it some seconds: for an app that needs no net for a good while. Its address stays |
| `sleep` | to sleep, as the firmware does it: dark at once, deep after the time set in its settings. `ok sleep` when somebody has woken it. `off sleep`: it could not, and is being switched off; your app has to end |
| `off` | switches the device off, once your app has ended |

And for music that goes on without your app, in games too, which NX Redux has a player for (`can keep`):

| Request | What it does |
|---|---|
| `keep kind=1 folder=... path=... name=... index=3 position=61000 shuffle=0 repeat=0` | that player starts and opens the song. `kind=2 playlist=...` for one of a playlist, `kind=1 url=...` for a station |
| `keep go position=61500` | it plays, from there. Let go of the sound before |
| `kept` | what plays there is ended, for your app to go on with: `kept plays=1 what=song ...` comes before the `ok`, with the same words. `kept mine`: also when it waits, for it was your app that started it. `kept place`: only says it |

## What it does better than leaving it alone

- **Battery.** NextUI starts every app with the processor held at its highest clock and voltage. Here the kernel chooses within a
  range that fits what the app is doing: up to about 1 GHz these chips need no more voltage than at their slowest.
- **The dark.** Turning the backlight off leaves the panel and the display engine working, sixty times a second, for nobody.
- **The lights.** Around the keys and sticks of TrimUI's devices they say that it is charged, that the battery is low, and that it
  sleeps. In both systems each program does that for itself; here they follow while your app runs, as the user has set them.
- **Sleep.** Until the device sleeps deeply, which on a charger it does not, the processor goes as slowly as it can.
- **The Smart Pro S** has large cores that an app has no use for. NX Redux takes them off the power for its launcher; here they are
  while your app holds the clock.
- **DACs and headsets.** NextUI does not say which rates they take. nx-bridge asks the DAC's own description, and ALSA for what was
  agreed on with the headset, so that nothing is converted twice.

## Building

```sh
mise install    # zig and clang, once
mise run build  # build/tg5040/nx-bridge, for all of the devices
mise run test   # on this PC, with a made-up device in a folder
mise run format # lays the code out; `mise run check` is what GitHub looks at for a pull request
```

Nothing else is needed, no copy of either firmware either. Without [mise](https://mise.jdx.dev): `sh build.sh` needs only `zig` on the
path, `python3 tests/test_bridge.py` a C compiler.

The program uses the settings library that is on the device (`libmsettings.so`), so one build goes with both systems, and with every
version of them whose library still has the functions in `src/msettings.h`. With `NX_ROOT=/path/to/nx-redux` the test compares that with
NX Redux's own header.

| In `src` | |
|---|---|
| `main.c` | the lines, and the loop |
| `signal.c` | how strong the Wi-Fi is |
| `device.c` | which device it is: **a new one is a row in its table**; buttons, theme, battery, lid |
| `sound.c`, `screen.c`, `clock.c`, `port.c`, `power.c`, `keep.c` | one thing each |

With `NX_BRIDGE_ROOT` set, all of the system's files are looked for in that folder.

## Licence

GPL-3.0-only, see [LICENSE](LICENSE). It follows [NX Redux](https://github.com/nx-redux/nx-handheld), which is under the GPL-3.0 and
comes from NextUI as that was under the GPL-3.0 too: the way the device is put to sleep is theirs. NextUI has since moved to the
PolyForm Noncommercial licence. No code of it from after that is in here; nx-bridge only calls the settings library it finds on the device.

A program that only talks to nx-bridge by these lines is a program of its own.
