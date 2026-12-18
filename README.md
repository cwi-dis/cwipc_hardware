# cwipc_hardware

Hardware and firmware used with [cwipc](https://github.com/cwi-dis/cwipc): devices for checking
camera sync, timestamps and latency.

- [Arduino](Arduino/README.md): microcontroller programs (ESP32, PlatformIO), such as the
  GrayCounter, a Gray code counter on a NeoPixel strip that cameras can film, read by
  `cwipc.sync` (cwi-dis/cwipc#411).

The history of `Arduino/` before this repository was created (December 2026) comes from the
`Arduino` folder of cwi-dis/cwipc_test, which is not public.
