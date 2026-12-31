#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""nx-bridge on a PC, with a made-up device in a folder: what it says of it, that a change is told by itself, that everything
asked for reaches the kernel's files or the settings library, and that it puts all of it back, however it ends.
Sleep in memory and switching off are not asked for here, only the sleep before it."""
import faulthandler
import os
import pathlib
import re
import shutil
import signal
import socket
import struct
import subprocess
import tempfile
import threading
import time

HERE = pathlib.Path(__file__).resolve().parent
CPU = 'sys/devices/system/cpu/cpufreq/policy%d/'
PORT = 'sys/devices/platform/soc/usbc0/'
CHARGER = 'sys/class/power_supply/axp2202-usb/online'
BATTERY = 'sys/class/power_supply/axp2202-battery/'


def compiled(folder, system):
    """With the settings library of NX Redux, or with that of NextUI, which has two functions less"""
    program = folder / f'nx-bridge-{system}'
    cc = next(c for c in ('clang-18', 'clang', 'cc') if shutil.which(c) and subprocess.run([c, '--version'], capture_output=True).returncode == 0)
    build = [cc, '-std=gnu99', '-D_GNU_SOURCE', '-Wall', '-Wextra', '-Werror', '-g', f'-I{HERE.parent}/src', *map(str, sorted((HERE.parent / 'src').glob('*.c'))),
             str(HERE / 'msettings.c'), f'-D{system}', '-DPORT_MS(ms)=((ms)/20)', '-o', str(program), '-lpthread', '-ldl']
    if subprocess.run([*build, '-fsanitize=address,undefined'], capture_output=True).returncode:  # not every clang has the checkers with it
        subprocess.run(build, check=True)
    return program


class Bridge:
    """A device in a folder, and the program that is asked about it"""

    def __init__(self, program, folder, **env):
        self.program, self.root = program, folder / 'root'
        shutil.rmtree(self.root, ignore_errors=True)
        self.state, self.called = folder / 'state', folder / 'calls'
        self.env = dict(os.environ, TEST_STATE=str(self.state), TEST_CALLS=str(self.called), NX_BRIDGE_ROOT=str(self.root), HOME='/home', DEVICE='brick', PLATFORM='tg5040')
        self.env.update(env)
        self.is_set()
        self.put('mnt/SDCARD/.userdata/shared/minuisettings.txt', 'color2=0x336699FF\nscreentimeout=90\nfont=0\nkeepAwakeUSB=1\n')
        self.put('mnt/SDCARD/.system/res/font2.ttf', '')
        self.put(BATTERY + 'capacity', '83\n')
        self.put(BATTERY + 'status', 'Discharging\n')
        self.put(CHARGER, '0\n')
        (self.root / 'tmp').mkdir()

    def is_set(self, **more):
        values = dict(volume=8, music=14, light=5, warmth=20, **more)
        self.state.write_text(''.join(f'{k} {v}\n' for k, v in values.items()))

    def put(self, path, text):
        (self.root / path).parent.mkdir(parents=True, exist_ok=True)
        (self.root / path).write_text(text)

    def has(self, path):
        return (self.root / path).read_text().strip()

    def clocks(self, core, governor, *steps, most=None):
        for name, text in {'scaling_governor': governor, 'scaling_available_governors': 'performance schedutil powersave',
                           'scaling_available_frequencies': ' '.join(str(s * 1000) for s in steps), 'scaling_min_freq': steps[0] * 1000,
                           'scaling_max_freq': (most or steps[-1]) * 1000}.items():
            self.put(CPU % core + name, f'{text}\n')

    def clock(self, core=0):
        return self.has(CPU % core + 'scaling_governor'), *(int(self.has(CPU % core + f'scaling_{end}_freq') or 0) // 1000 for end in ('min', 'max'))

    def begin(self):
        self.called.unlink(missing_ok=True)
        self.process = subprocess.Popen([str(self.program)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1, env=self.env)
        self.first = [self.says() for _ in range(6)]
        assert [line.split()[0] for line in self.first] == ['nx-bridge', 'device', 'keys', 'look', 'can', 'state'], self.first
        return self

    def says(self):
        line = self.process.stdout.readline().rstrip('\n')
        if line.startswith('state '):
            self.now = self.words(line)
        return line

    def words(self, line):
        return dict(word.split('=', 1) for word in line.split()[1:])

    def ask(self, line, answer='ok'):
        """What it says until it has answered"""
        self.process.stdin.write(line + '\n')
        self.process.stdin.flush()
        said = []
        while (now := self.says()) != f'{answer} {line}':
            assert now and now.split()[0] not in ('ok', 'failed', 'off', 'unknown'), (line, now)
            said.append(now)
        return said

    def until(self, **wanted):
        for _ in range(100):
            if all(self.now.get(k) == v for k, v in wanted.items()):
                return self.now
            self.says()
        raise AssertionError(wanted)

    def calls(self):
        return self.called.read_text().splitlines() if self.called.exists() else []

    def ended(self):
        code = self.process.wait(timeout=5)
        self.process.stdin.close()
        self.process.stdout.close()
        return code


def talk(program, folder, nextui):
    b = Bridge(program, folder).begin()
    device, look = b.words(b.first[1]), b.words(b.first[3])
    assert b.first[0] == 'nx-bridge 1'
    assert device['name'] == 'brick' and device['says'] == 'TrimUI%20Brick' and (device['w'], device['h']) == ('1024', '768')
    assert device['system'] == ('nextui' if nextui else 'nx-redux')
    assert 'a=305 b=304 x=308 y=307' in b.first[2] and 'f1=317' in b.first[2]
    assert look['color2'] == '336699' and look['color1'] == 'FFFFFF' and look['dim'] == '90' and look['font'].endswith('/res/font2.ttf')
    assert b.first[4] == 'can', b.first[4]  # nothing of it is in this folder
    state = b.words(b.first[5])
    assert state == dict(volume='8', music='20' if nextui else '14', light='5', warmth='20', out='speaker', route='default', rates='48000', taken='0', elsewhere='0',
                         battery='83', charging='0', stay='0'), state
    assert b.calls() == ['init and apply 0' if nextui else 'init 0'], b.calls()
    assert b.ask('state') == [b.first[5]]

    # a change of the device is told without a question, once; also before the answer to something else
    b.is_set(sink=1)
    b.until(out='bluetooth')
    b.is_set(jack=1)
    b.until(out='headphones')
    b.is_set()
    assert b.words(b.ask('pace 5000')[0])['out'] == 'speaker'
    b.ask('pace 50')

    b.ask('mute')
    assert b.calls()[-1] == 'raw volume 0'
    b.ask('volume')
    assert b.calls()[-1] == 'volume 8'
    b.ask('light 0')
    assert b.calls()[-1] == 'raw light 0'
    b.ask('light 1')
    assert b.calls()[-2:] == ['raw light 8', 'light 5']
    for nonsense in 'make coffee', 'clock work', 'light':
        b.ask(nonsense, 'unknown')
    b.process.stdin.write('x' * 9000 + '\n')  # longer than any line is: cut off, and not written past the end
    b.process.stdin.flush()
    assert b.says().startswith('unknown xxx')

    # its input is closed, or it is told to end
    b.process.stdin.close()
    assert b.ended() == 0 and b.calls()[-2:] == ['light 5', 'quit 0']  # there was nothing to put back
    b.begin().ask('mute')
    b.ask('light 0')
    b.process.stdin.write('bye\n')
    b.process.stdin.flush()
    assert b.ended() == 0 and b.calls()[-4:] == ['raw light 8', 'light 5', 'volume 8', 'quit 0']


def sound(program, folder, nextui):
    """Which way, which card, what rates"""
    b = Bridge(program, folder)
    b.put('home/.asoundrc', 'pcm.nx_music { type plug; }\n')
    b.put('proc/asound/card2/usbid', '1234:5678\n')
    b.put('proc/asound/card2/stream0', 'FiiO at usb\n\nCapture:\n    Rates: 8000\n\nPlayback:\n    Format: S16_LE\n    Rates: 44100, 48000, 96000\n  Interface 2\n    Rates: 8000\n')
    b.put('proc/asound/cards', ' 0 [audiocodec     ]: audiocodec - audiocodec\n 2 [K3             ]: USB-Audio - FiiO K3\n                      FiiO at usb\n')
    if not nextui:  # its audiomon says it in a file
        b.put('tmp/nx_audio_sink', 'sink=default\nrates=48000\n')
    b.begin()
    assert b.words(b.first[5])['route'] == ('default' if nextui else 'nx_music')
    if not nextui:
        b.put('tmp/nx_audio_sink', 'sink=usb\nrate=48000\nrates=48000 44100\ncard=2\n')
    b.is_set(sink=2)
    state = b.until(out='usb', card='2')
    assert state['name'] == 'FiiO%20K3' and state['rates'] == ('44100,48000,96000' if nextui else '48000,44100'), state
    b.is_set()
    b.until(out='speaker')
    b.put('sys/class/sound/card2/device/x', '')
    b.put('sys/class/sound/card2/product', '%' * 200 + '\n')  # a name that is three times as long in a line
    b.is_set(sink=2)
    assert b.until(card='2')['name'] == '%25' * 95
    b.put('tmp/trimui_music/audio-open', '1 7\n')
    b.until(taken='1')
    b.put('tmp/trimui_music/audio-open', f'{os.getpid()} 7\n')  # whoever has started it
    b.until(taken='0')
    b.process.terminate()
    assert b.ended() == 0


def clock(program, folder, nextui):
    b = Bridge(program, folder)
    b.clocks(0, 'performance', 408, 600, 816, 1008, 1200, 1416, 1608, 1800, 2000)
    b.begin()
    assert b.first[4] == 'can clock'
    b.ask('clock page')
    assert b.clock() == ('schedutil', 1008, 1008)
    b.ask('clock rest')
    assert b.clock() == ('schedutil', 408, 816)
    b.ask('clock most')
    assert b.clock() == ('schedutil', 1008, 2000)
    b.ask('clock 1300')
    assert b.clock() == ('schedutil', 1416, 1416)
    b.ask('clock back')
    assert b.clock() == ('performance', 408, 2000)
    b.ask('clock rest')
    b.process.send_signal(signal.SIGTERM)  # as when the app has died
    assert b.ended() == 0 and b.clock() == ('performance', 408, 2000)

    b = Bridge(program, folder, PLATFORM='tg5050', DEVICE='smartpros')  # two kinds of cores; NX Redux lets the larger ones rest
    b.clocks(0, 'schedutil', 408, 672, 1008, 1200, 1416)
    b.clocks(4, 'schedutil', 408, 1008, 2160, most=408)
    b.put('sys/devices/system/cpu/cpu4/online', '1\n')
    b.put('sys/devices/system/cpu/cpu5/online', '0\n')
    b.begin().ask('clock page')
    assert b.clock() == ('schedutil', 1008, 1416) and b.clock(4) == ('schedutil', 408, 408)
    cores = [b.has(f'sys/devices/system/cpu/cpu{n}/online') for n in (4, 5)]
    assert cores == ['1' if nextui else '0', '0'], cores  # off the power, where the system turns it on again itself
    b.process.stdin.close()
    assert b.ended() == 0 and b.clock() == ('schedutil', 408, 1416) and b.has('sys/devices/system/cpu/cpu4/online') == '1' and b.has('sys/devices/system/cpu/cpu5/online') == '0'


LAMPS = 'sys/class/led_anim/'
ZONES = 'f1', 'f2', 'm', 'lr'


def lamps_of(b):
    """What a light is told: how bright, and each zone's effect, colour and how often"""
    return (b.has(LAMPS + 'max_scale'), b.has(LAMPS + 'max_scale_f1f2'),
            *(' '.join(b.has(f'{LAMPS}effect_{what}{zone}') for what in ('', 'rgb_hex_', 'cycles_', 'duration_')) for zone in ('f1', 'm')))


def with_lamps(program, folder, **env):
    b = Bridge(program, folder, **env)
    for scale in '', '_lr', '_f1f2':
        b.put(LAMPS + 'max_scale' + scale, 'as it was')
    for what in '', 'rgb_hex_', 'cycles_', 'duration_':
        for zone in ZONES:
            b.put(f'{LAMPS}effect_{what}{zone}', 'as it was')
    b.put('mnt/SDCARD/.userdata/shared/ledsettings_brick.txt', '[FN 1 key]\neffect=1\ncolor1=0x112233\nspeed=700\nbrightness=40\ninbrightness=60\n\n'
          '[FN 2 key]\neffect=9\ncolor1=0xABCDEF\nbrightness=10\n\n[Topbar]\neffect=6\ncolor1=0x445566\nspeed=900\nbrightness=0\ninbrightness=30\n')
    b.put('mnt/SDCARD/.userdata/shared/minuisettings.txt', 'fnLeds=1\nsuspendTimeout=0\n')
    return b


UNTOUCHED = ('as it was',) * 2 + ('as it was as it was as it was as it was',) * 2
USUAL = '0', '40', '1 112233 -1 700', '0 445566 -1 900'


def lamps(program, folder):
    """The coloured lights say how the battery is, and nothing is written as long as nothing has changed. The state is looked at
    again when it has slept, so that the test need not wait."""
    b = with_lamps(program, folder)
    b.put(BATTERY + 'time_to_full_now', '5400\n')
    os.mkfifo(b.root / 'power')  # the power button
    (b.root / 'dev/input').mkdir(parents=True)
    (b.root / 'dev/input/event0').symlink_to(b.root / 'power')
    b.clocks(0, 'performance', 408, 816, 1008, 2000)
    b.begin().ask('clock page')
    assert lamps_of(b) == UNTOUCHED

    def sleeps(asleep, awake, meanwhile=lambda: None, clock=('schedutil', 408, 816)):
        b.process.stdin.write('sleep\n')
        b.process.stdin.flush()
        # with the lights it begins to wait for the button; nobody has the other end of it before
        for _ in range(1000):
            if lamps_of(b) == asleep and (b.root / 'tmp/nx-bridge-asleep').exists() and 'raw volume 0' in b.calls() and b.clock() == clock:
                break
            time.sleep(0.02)
        assert lamps_of(b) == asleep, (lamps_of(b), asleep)
        assert b.clock() == clock
        meanwhile()
        with open(b.root / 'power', 'wb', buffering=0) as button:
            for down in 1, 0:
                button.write(struct.pack('qqHHi', 0, 0, 1, 116, down))
            while not b.says().startswith('ok sleep'):
                pass
        assert lamps_of(b) == awake, (lamps_of(b), awake)
        assert b.clock() == ('schedutil', 1008, 1008) and not (b.root / 'tmp/nx-bridge-asleep').exists()
        assert b.calls()[-2:] == ['light 5', 'volume 8']

    dark, charging = ('30', '60', '2 112233 5 700', '2 445566 5 900'), ('30', '60', '2 00FF00 -1 700', '2 00FF00 -1 900')
    sleeps(dark, USUAL)
    sleeps(dark, charging, lambda: b.put(CHARGER, '1\n'))
    sleeps(charging, ('30', '60', '3 FF3300 -1 700', '3 FF3300 -1 900'), lambda: (b.put(CHARGER, '0\n'), b.put(BATTERY + 'capacity', '15\n')))
    b.put(BATTERY + 'capacity', '5\n')
    empty = '30', '60', '3 FF0000 -1 700', '3 FF0000 -1 900'
    sleeps(empty, empty, lambda: b.is_set(switch=1))  # the switch on the side is not worth more than that
    b.put(BATTERY + 'capacity', '80\n')
    off = '0', '0', '0 112233 -1 700', '0 445566 -1 900'
    sleeps(off, USUAL, lambda: b.is_set())
    b.put('tmp/leds_disabled', '')  # the user has turned them off
    sleeps(off, off)
    b.process.kill()
    b.ended()
    b.put('tmp/nx-bridge-asleep', '')  # as if it had been killed while it slept: the next one wakes the device
    b.begin()
    assert b.calls() == ['init 0', 'raw light 8', 'light 5', 'volume 8'] and not (b.root / 'tmp/nx-bridge-asleep').exists()
    b.process.stdin.close()
    b.process.wait(timeout=5)


def panel(program, folder):
    """It sleeps when nobody needs it, in every program that asks for it since the device was started, also after others who asked once too
    often and after one that was killed; and somebody needs it, once, as soon as it is seen."""
    b = Bridge(program, folder)
    allowed, needed = 'sys/class/disp/disp/attr/runtime_enable', 'sys/devices/platform/soc/6000000.disp/power/runtime_usage'
    b.put('dev/disp', '')
    b.put(allowed, '0\n')
    b.put(needed, '0\n')
    how = lambda: (int(b.has(needed)), b.has(allowed)[0])
    for others in 0, 0, 10, -2:
        b.put(needed, f'{int(b.has(needed)) + others}\n')
        b.begin()
        for _ in range(3):
            b.ask('light 0')
            b.ask('panel 0')
            assert how() == (0, '1'), (others, how())
            b.ask('panel 0')
            assert how() == (0, '1')
            b.ask('light 1')
            assert how() == (1, '0'), (others, how())
        b.ask('panel 0')
        b.process.terminate()
        assert b.ended() == 0 and how() == (1, '0')
    b.begin().ask('panel 0')
    b.process.kill()
    b.ended()
    assert how() == (0, '1') and (b.root / 'tmp/nx-bridge-panel').exists()
    b.begin()
    assert how() == (1, '0') and not (b.root / 'tmp/nx-bridge-panel').exists()
    b.process.terminate()
    assert b.ended() == 0
    (b.root / needed).unlink()  # a kernel that does not say it
    b.begin().ask('panel 0')
    assert b.has(allowed) == '0'
    b.process.terminate()
    assert b.ended() == 0


def anbernic(program, folder):
    b = Bridge(program, folder, PLATFORM='h700', DEVICE='rg35xxsp')
    b.put(BATTERY + 'hallkey', '1\n')
    b.put(BATTERY + 'work_led', '1\n')
    b.put('sys/class/graphics/fb0/blank', '0\n')
    b.begin()
    assert 'a=304 b=305 x=307 y=306 ' in b.first[2] and b.first[4] == 'can panel lid' and b.words(b.first[5])['lid'] == '1'
    b.put(BATTERY + 'hallkey', '0\n')
    b.until(lid='0')
    b.ask('light 0')
    assert (b.has('sys/class/graphics/fb0/blank'), b.has(BATTERY + 'work_led')) == ('1', '0')
    b.process.terminate()
    assert b.ended() == 0 and (b.has('sys/class/graphics/fb0/blank'), b.has(BATTERY + 'work_led')) == ('0', '1') and 'light 5' in b.calls()


def newcomer(program, folder):
    """A device that nobody has told it of: its screen is not known, its buttons are like those of the others"""
    b = Bridge(program, folder, PLATFORM='h700', DEVICE='rg99xx').begin()
    assert b.words(b.first[1]) == dict(name='rg99xx', system='nextui', platform='h700') and 'a=304' in b.first[2]
    b.process.terminate()
    assert b.ended() == 0


def port(program, folder):
    """The Brick's bottom port. A thread plays the kernel, on files, twenty times as fast."""
    b = Bridge(program, folder)
    b.put(PORT + 'axp_5v', '0')
    b.put(PORT + 'otg_role', 'usb_device')
    b.put(PORT + 'usb_host', '')
    b.put(PORT + 'usb_device', '')
    device = b.root / 'sys/bus/usb/devices/3-1'
    device.parent.mkdir(parents=True)
    world = {'dac': False, 'charger': True, 'ends': False, 'both': 0}

    def kernel():
        while not world['ends']:
            powered = b.has(PORT + 'axp_5v') == '1'
            b.put(CHARGER, '1' if world['charger'] or powered else '0') if (b.has(CHARGER) == '1') != (world['charger'] or powered) else None
            world['both'] += powered and world['charger']
            if (powered and world['dac'] and b.has(PORT + 'otg_role') == 'usb_host') != device.exists():
                shutil.rmtree(device) if device.exists() else (device.mkdir(), (device / 'product').write_text('A DAC\n'))
            time.sleep(0.002)

    thread = threading.Thread(target=kernel)
    thread.start()
    try:
        b.begin()
        assert b.first[4] == 'can port' and b.words(b.first[5])['port'] == 'off'
        b.ask('port dac')
        b.until(port='charger')
        world['charger'] = False
        b.until(port='ready')
        assert b.has(PORT + 'otg_role') == 'usb_host' and (b.root / 'tmp/nx-usb-dac-port').exists()
        world['dac'] = True
        b.until(port='connected', port_name='A%20DAC', stay='0')  # it is its own 5 V, no charger
        b.ask('light 0')  # what is connected goes on in the dark
        time.sleep(0.3)
        assert b.words(b.ask('state')[-1])['port'] == 'connected'
        b.process.kill()  # nobody can put anything back then: the next one does
        assert b.ended() == -signal.SIGKILL and b.has(PORT + 'axp_5v') == '1'
        b.begin()
        assert b.has(PORT + 'axp_5v') == '0' and b.has(PORT + 'otg_role') == 'usb_device' and not (b.root / 'tmp/nx-usb-dac-port').exists()
        b.ask('port dac')
        b.until(port='connected')
        b.process.stdin.close()
        assert b.ended() == 0 and b.has(PORT + 'axp_5v') == '0' and b.has(PORT + 'otg_role') == 'usb_device' and world['both'] == 0
    finally:
        world['ends'] = True
        thread.join()


PLAYER = '''#!/bin/sh
# Stands in for musicplayerd.elf and musicplayerctl.elf
place=$NX_BRIDGE_ROOT/mnt/SDCARD/.userdata/shared/music-player/resume.cfg socket=$NX_BRIDGE_ROOT/tmp/trimui_music/control.sock
echo "$(basename "$0") $*" >>"$NX_BRIDGE_ROOT/played"
case "$(basename "$0") $1" in
"musicplayerd.elf ") mkdir -p "$(dirname "$socket")"; : >"$socket" ;;
*snapshot) echo "source=$(sed -n s/^source=//p "$place") source_state=0 state=$(cat "$NX_BRIDGE_ROOT/plays") path=$(sed -n s/^track_path=//p "$place") url=$(sed -n s/^radio_url=//p "$place")" ;;
*shutdown) rm -f "$socket" ;;
esac
'''


def keep(program, folder):
    """Music that goes on without its app, and back"""
    b = Bridge(program, folder)
    for name in 'musicplayerd.elf', 'musicplayerctl.elf':
        b.put(f'mnt/SDCARD/.system/bin/{name}', PLAYER)
        (b.root / f'mnt/SDCARD/.system/bin/{name}').chmod(0o755)
    place = 'mnt/SDCARD/.userdata/shared/music-player/resume.cfg'
    b.put(place, '')
    b.put('plays', '2')
    b.begin()
    assert b.first[4] == 'can keep' and b.ask('kept') == ['kept plays=0 what=nothing']
    b.ask('keep path= name=x', 'failed')
    song = 'kind=1 folder=/mnt/SDCARD/Music/Đà%20Lạt playlist= path=/mnt/SDCARD/Music/Đà%20Lạt/100%25%20sương.mp3 name=100%25%20sương index=3 position=61000 shuffle=1 repeat=0'
    b.ask('keep ' + song)
    kept = dict(line.split('=', 1) for line in b.has(place).splitlines())
    assert kept == dict(source='1', transport='2', type='1', folder_path='/mnt/SDCARD/Music/Đà Lạt', playlist_path='', track_path='/mnt/SDCARD/Music/Đà Lạt/100% sương.mp3',
                        track_name='100% sương', track_index='3', position_ms='61000', shuffle='1', repeat='0'), kept
    b.ask('keep go position=61500')
    assert b.has('played').splitlines()[-2:] == ['musicplayerctl.elf seek 61500', 'musicplayerctl.elf play']
    # what waits may stay, unless it was the app that has started it; what plays is taken over
    where = b.words(b.ask('kept place')[0])
    assert where == dict(b.words('x ' + song), what='song', plays='0'), where
    assert b.ask('kept') == ['kept plays=0 what=nothing'] and (b.root / 'tmp/trimui_music/control.sock').exists()
    b.put('plays', '1')
    said = b.ask('kept mine')
    assert len(said) == 1 and b.words(said[0]) == dict(b.words('x ' + song), what='song', plays='1'), said
    assert not (b.root / 'tmp/trimui_music/control.sock').exists()
    b.ask('keep kind=1 url=http://a.b/c?d=e shuffle=0 repeat=1')
    assert b.words(b.ask('kept')[0]) == dict(plays='1', what='station', url='http://a.b/c?d=e', kind='1', shuffle='0', repeat='1')
    b.process.terminate()
    assert b.ended() == 0


def chip(program, folder):
    """The device's own sound chip may be opened by itself: that of the A133, and only while it is what is heard"""
    for platform, card, sink, says in (('tg5040', 'audiocodec', 0, '0'), ('tg5040', 'audiocodec', 1, None), ('tg5040', 'other', 0, None), ('tg5050', 'audiocodec', 0, None)):
        b = Bridge(program, folder, PLATFORM=platform)
        b.put('proc/asound/card0/id', card + '\n')
        b.is_set(sink=sink)
        b.begin()
        assert b.words(b.first[5]).get('chip') == says, (platform, card, sink, b.first[5])
        b.process.stdin.close()
        b.process.wait(timeout=5)


def charge(program, folder):
    """Charging is what the systems call so: a cable, and a time until it is full. A driver without that is asked what it does."""
    for cable, left, status, says in ((1, 5400, 'Charging', 1), (0, 5400, 'Charging', 0), (1, 0, 'Full', 0), (1, None, 'Charging', 1), (0, None, 'Charging', 0),
                                      (1, None, 'Full', 0)):
        b = Bridge(program, folder)
        b.put(CHARGER, f'{cable}\n')
        b.put(BATTERY + 'status', status + '\n')
        if left is not None:
            b.put(BATTERY + 'time_to_full_now', f'{left}\n')
        b.begin()
        assert b.words(b.first[5])['charging'] == str(says), (cable, left, status)
        b.process.stdin.close()
        b.process.wait(timeout=5)


def wifi(program, folder):
    """The Wi-Fi's strength, from a stand-in for wpa_supplicant; without one nothing is said of it"""
    for says, bars in ((b'RSSI=-42\nLINKSPEED=72\n', '3'), (b'RSSI=-66\n', '2'), (b'RSSI=-80\n', '1'), (b'FAIL\n', None), (None, None)):
        b = Bridge(program, folder)
        place = b.root / 'etc/wifi/sockets/wlan0'
        place.parent.mkdir(parents=True)
        with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as station:
            station.bind(str(place))

            def answer(says=says):
                question, whose = station.recvfrom(100)
                assert question == b'SIGNAL_POLL'
                if says:
                    station.sendto(says, whose)

            thread = threading.Thread(target=answer)
            thread.start()
            b.begin()
            thread.join(timeout=5)
            assert b.words(b.first[5]).get('signal') == bars, (says, b.first[5])
            b.process.stdin.close()
            b.process.wait(timeout=5)


def wifi_rests(program, folder):
    """It leaves its network when it is told to, and is in it again whatever happens: asked for, at the end, and after one that was killed"""
    b = Bridge(program, folder)
    place = b.root / 'etc/wifi/sockets/wlan0'
    place.parent.mkdir(parents=True)
    heard = []
    with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as station:
        station.bind(str(place))
        station.settimeout(20)

        def answer():
            while True:
                try:
                    question, whose = station.recvfrom(100)
                except (OSError, TimeoutError):
                    return
                if question == b'end':
                    return
                if question != b'SIGNAL_POLL':
                    heard.append(question.decode())
                station.sendto(b'RSSI=-50\n' if question == b'SIGNAL_POLL' else b'OK\n', whose)

        thread = threading.Thread(target=answer)
        thread.start()
        b.begin()
        assert 'wifi' in b.first[4].split(), b.first[4]
        b.ask('wifi back')
        assert not heard
        b.ask('wifi rest')
        b.ask('wifi rest')
        assert heard == ['DISCONNECT'] and (b.root / 'tmp/nx-bridge-wifi').exists()
        b.ask('wifi back')
        assert heard == ['DISCONNECT', 'RECONNECT'] and not (b.root / 'tmp/nx-bridge-wifi').exists()
        b.ask('wifi rest')
        b.process.stdin.close()  # as when the app has died
        b.process.wait(timeout=5)
        assert heard[2:] == ['DISCONNECT', 'RECONNECT']
        b.begin()
        b.ask('wifi rest')
        b.process.kill()
        b.process.wait(timeout=5)
        assert heard[4:] == ['DISCONNECT']
        b.begin()
        b.ask('state')
        assert heard[5:] == ['RECONNECT'] and not (b.root / 'tmp/nx-bridge-wifi').exists()
        b.process.stdin.close()
        b.process.wait(timeout=5)
        with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as end:
            end.sendto(b'end', str(place))
        thread.join(timeout=5)
    assert len(heard) == 6, heard
    b = Bridge(program, folder).begin()  # nobody is there
    assert 'wifi' not in b.first[4].split()
    b.ask('wifi rest', 'failed')
    b.process.stdin.close()
    b.process.wait(timeout=5)


def as_the_firmware_has_it():
    """What src/msettings.h says of the settings library, against NX Redux's header, if there is a copy of NX Redux (NX_ROOT)"""
    theirs = pathlib.Path(os.environ.get('NX_ROOT', '/nowhere')) / 'workspace/tg5040/libmsettings/msettings.h'
    if not theirs.is_file():
        return
    text = theirs.read_text()
    for line in re.findall(r'^(?:int|void) \w+\(.*\);', (HERE.parent / 'src/msettings.h').read_text(), re.M):
        assert re.search('^' + re.escape(line), text, re.M), f'{theirs}: has no "{line}"'
    for number, name in enumerate(('DEFAULT', 'BLUETOOTH', 'USBDAC')):
        assert re.search(rf'^#define AUDIO_SINK_{name} {number}\b', text, re.M), f'{theirs}: AUDIO_SINK_{name} is not {number}'


def says_its_version(program):
    """As CHANGES.md has it, whose first one may be the next, and with the number it greets with"""
    newest = re.findall(r'^## (\S+)', (HERE.parent / 'CHANGES.md').read_text(), re.M)[:2]
    said = subprocess.run([str(program), '--version'], capture_output=True, text=True).stdout
    assert said in [f'nx-bridge {version}, speaks 1\n' for version in newest], said


def main():
    as_the_firmware_has_it()
    faulthandler.dump_traceback_later(90, exit=True)  # it waits for a line that never comes
    folder = pathlib.Path(tempfile.mkdtemp(prefix='nx-bridge-'))
    for system in 'REDUX', 'NEXTUI':
        program = compiled(folder, system)
        for part in talk, sound, clock:
            part(program, folder, system == 'NEXTUI')
    says_its_version(program)
    panel(program, folder)
    anbernic(program, folder)
    newcomer(program, folder)
    program = folder / 'nx-bridge-REDUX'
    charge(program, folder)
    chip(program, folder)
    wifi(program, folder)
    wifi_rests(program, folder)
    lamps(program, folder)
    port(program, folder)
    keep(program, folder)
    shutil.rmtree(folder)
    print('nx-bridge: passed, with NX Redux and with NextUI')


if __name__ == '__main__':
    main()
