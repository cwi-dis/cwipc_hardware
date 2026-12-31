# Millisecond Gray code counter

This project drives an 18-LED NeoPixel strip to show a pattern that changes every frame. Moreover, each pattern will differ **in only one led** from the previous pattern.

This means that if you capture the strip with two cameras that _should_ be frame accurately synchronized you can determine whether this is actually the case: if the frame duration is less than `2**x ms` at most `x` LEDs may have a different value (or an indeterminate half-on-half-off value).

## Construction

As-is the project uses a _Lolin 32 Lite_ ESP32 board. This board was selected because it can be operated from a lipo battery, and has an on-board charger.

You need an 18 LED NeoPixel strip, 60 LEDs per meter or even 30 LEDs per meter preferred. Connect

- strip GND to Lolin GND, 
- strip 5V to Lolin GPIO 13 (_indeed!_), 
- strip DATA-IN to GPIO 12. 

Powering the strip through GPIO 13 will shut off power to the strip when the esp32 hibernates. This saves approximately 20mA (the neopixels use a little over a milliamp when powered and not active.

Build the project with `platformio` and flash it to the board. On reboot it should go through a full 65 second sequence.

You probably want a lipo battery, so you do not have to power the board. t is nice to have a pushbutton for _Reset_, connect between _EN_ and _GND_. 

Below is a picture of the assembled board:

![Assembled board](hardware/board-construction.jpeg)

If you want to get fancy you can 3D print a case. In directory `hardware/3dmodel` you find the needed files. You can directly print `Housing.stl` and `Lid.stl`, or you can import `SyncLedStripHousing.f3d` into _Fusion 3D` and modify it for your needs.

![Board complete with housing](hardware/complete.jpeg)

There is also a `LedStripBase.stl` and the accompanying `.f3d`, if you print two of these and glue the strip to it you can be sure they are in a straight line.

We have found that using a permanent marker to make the strips as black as possible (with the exception of the LED windows, obviously) helps detection.

Here is the complete result:
![Board in operation](hardware/inoperation.jpeg)

## Building the software

- Install `vscode`
- Open this directory.
- VSCode will probably suggest you install the `Platformio IDE`, otherwise do so yourself from the extensions page.
- After reloading vscode the PlatformIO extension will download all the needed compilers and frameworks for this project.
- You will get a _Platformio: build_ button in your bottom bar, or else you use the platformio tab and build from there.
- Connect your Lolin 32lite board with USB.
- Use _PlatformIO: Serial Monitor_ to test that you can connect to the board.
	- I have seen issues with this. sometimes you have to reverse the USB-C connector. Sometimes something else needs to be done.
- If you now press the RESET on the board you should see all sorts of output in the serial monitor, either from the firmware that is factory-flashed into the Lolin or from whatever you previously ran on theis board.
- Now use _PlatformIO: Upload_ to build and flash to the board.
- The board now prints (on the serial monitor) all sorts of debugging output.
- Now try to connect to the board over WiFi (see below).
- You may want to set the board's hostname , for example to `graystrip`. This will change the WiFi name to `config-graystrip`, and you will also be able to access the board's webpage as `http://graystrip.local`.

## Prepare for use

- Charge the lipo.
- Reset the board. It will start flashing.
- At the same time it will start a WiFi access point, and it will start a webserver on that wifi network. The network will be called something like `config-ledstrip` or `config-iotsa12345678`. This wifi network and webserver will disappear again when leds stop flashing, so you have about one minute to do the next steps. Try again if you fail to do it in time.
- Get a laptop/phone/tablet and connect to that open WiFi network.
- Open a webbrowser to `http://192.168.4.1`.
- Go to the graycounter configuration page.
- The most important parameter to set is _Target Frame Rate_. This should be the frame rate of your fastest camera. The ledstrip will change at twice this frequency.
- You may also want to change _Clapboard interval_, LED brightness, total sequence duration, some more.

Your settings will be remembered.

### Setting up over Bluetooth

If you have the [iotsa command line tool](https://github.com/cwi-dis/iotsa/tree/develop/extras/python) and a computer with Bluetooth you can also set the name of a new board, and connect it to your WiFi network, without changing to another WiFi network. Reset the board first: Bluetooth is only available while the LEDs are flashing.

```
iotsa bleTargets
iotsa -t iotsa12345678 --protocol hps config hostName=graystrip wifiConfig ssid=MyNetwork ssidPassword=MyPassword
```

The first command shows the name of the new board, use that in the second one. Keep `hostName` first: once the board has WiFi settings, changing the name needs configuration mode. Reset the board again if it does not show up as `http://graystrip.local`.

Leave out `wifiConfig` and what follows it if you only want to set the name.


## Use

After you have configure the GrayCounter you are ready for taking measurements.
Charge the lipo.

When you `RESET` the board it will go through the whole sequence, and after that (just over a minute, by default) it will go to deep sleep. It will also power down the NeoPixel strip, so power consumption should be absolutely minimal (micro-amps).

The first and last LEDs are fixed: RED and BLUE. All other LEDs are either GREEN or OFF, and show the Gray code.

> Except for a _Clapperboard Pattern_ shown at an interval (default every 5 seconds) when all data LEDs light up in pink, by default for the duration of two frames (_Clapboard duration_). These are very useful to get a first coarse-grained synchronization. The counter keeps counting during the clapboard, so the value afterwards is where it would have been without it.

The counter steps at exactly twice the _Target frame rate_ on average: step _k_ starts at _k_ / (2 × fps) seconds after the start. Its value is the step number modulo 2<sup>16</sup>.

Maybe one day we will add the code to `cwipc_register` so that it can automatically find the LED strips in the captured RGB images, but for now you have do this yourself (you, the human):

- Capture a set of RGB images, one from each camera, that you expect to be synchronized.
- The gray codes changes every half-frame, so all cameras are expected to see the same pattern with one "LED of uncertainty"
## Reading the GrayCounter over the network

While the GrayCounter is awake, `GET http://<name>.local/api/graycounter` returns its settings and what the strip shows at the moment of the reply (JSON). Every request also postpones the power-down by _Wake duration_.

- `RED_I`, `GREEN_I`, `BLUE_I`, `target_fps`, `clapboard`, `clapboard_frames`, `wake_duration`: the settings, as on the web page. `PUT` changes them.
- `step`: the number of steps since the start. The strip shows `step` modulo 2<sup>16</sup> in Gray code.
- `ms_since_step`: how long ago (ms) this step started.
- `ms_since_clapboard_start`, `ms_since_clapboard_end`: how long ago (ms) the most recent clapboard started and ended. During a clapboard its end is still to come, so `ms_since_clapboard_end` is negative. Both are missing before the first clapboard.

The times are relative to the moment of the reply, so the GrayCounter needs no synchronised clock. To convert them to your own clock, take the moment you received the reply; half the round-trip time is the uncertainty.
