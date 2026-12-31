# What is new in nx-bridge

## 0.9.2

- The panel sleeps every time it is asked to. On the A133 it only did for the first program that asked since the device was started: the kernel counts who needs the
  display, and one request too many was never taken back.

## 0.9.1

- Says how strong the Wi-Fi is (`signal`).
- Says that the device's own sound chip may be opened without the mixer (`chip`).
- Says of a USB DAC that it has no volume of its own (`fixed`), so that an app can do it.
- `charging` is what the system's own sign says: only with a cable, and not when it is full.
- The coloured lights follow the battery, the charger and the sleep, as they do in the system's own programs.
- While the device waits to sleep deeply the processor is slow; the Smart Pro S's large cores are off the power (NX Redux).
- Wakes the device should another one have been killed while it slept.
- `wifi rest` and `wifi back`: the Wi-Fi leaves its network for as long as nobody needs it. It is in it again when the app ends, however it does.

## 0.9.0

The first one, for NX Redux and NextUI on TrimUI's handhelds and on Anbernic's with the H700.

- Says which device it is, what its buttons send, and what the user has set for the whole system: colours, clock, font.
- Says how things are, and again when they change: volume, light, the way the sound goes out and what it takes, battery, lid.
- Volume, light, the panel's sleep, the processor's clock, the Brick's bottom port for a DAC, sleep and switching off.
- Music that goes on without its app, with NX Redux.
- Puts back whatever it has changed, also when the app has crashed.
