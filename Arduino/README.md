# Microcontroller programs

PlatformIO projects for ESP32 boards, built on [iotsa](https://github.com/cwi-dis/iotsa). CI
builds both on every push and once a month.

- [GrayCounter](GrayCounter/README.md): a Gray code counter on an 18-LED NeoPixel strip, for
  checking with the cameras' RGB images whether they capture in sync. Battery-powered, set up
  over its own WiFi network. Read by `cwipc.sync` (cwi-dis/cwipc#411).
- [RSSyncTool](RSSyncTool/README.md): reads a RealSense, genlock or LTC sync signal, shows its
  frame rate, and outputs RealSense and genlock sync, optionally divided, or free-running at
  a set frame rate.

## Historical

Earlier experiments, kept for reference in `historical/`. Each was taken over by one of the
programs above. They aren't built by CI and may not build any more.

- `neopixelsync`: Gray code on a NeoPixel strip, stepping every millisecond, on an Arduino
  Nano. Taken over by GrayCounter.
- `detect_sync_signal`: prints the time between RealSense sync pulses on GPIO 34. Taken over by
  RSSyncTool, which shows the same as a frame rate.
- `SyncGenerator`: a fixed 15 fps sync signal, 3.3 V on GPIO 12 and 1.8 V from the DAC on
  GPIO 25. Taken over by RSSyncTool's free-running mode (which makes the 1.8 V RealSense level
  with a resistor divider in stead of the DAC).
