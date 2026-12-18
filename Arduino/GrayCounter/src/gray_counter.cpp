#include <Arduino.h>
#include <esp_sleep.h>
#include <Adafruit_NeoPixel.h>
#include "gray_counter.h"
#include "iotsaConfigFile.h"

// Which GPIO pin on the esp32 is connected to the NeoPixels?
const int PIN = 12;

// Which GPIO pin is used for sourcing power to the strip?
const int POWER_PIN = 13;

// Which pin is 
// How many NeoPixels are attached? The first pixel is red, the last pixel is blue,
// to allow finding the strip automatically. So the Gray
// code will be displayed in NUMPIXELS-2 bits.
const int NUMPIXELS = 18;

// Intensity values (0..255) for red, green and blue pixels.
// Select these values so the colors are bright enough so the cameras can see them,
// but not so bright the color is drowned out.
int RED_I = 32;
int GREEN_I = 32;
int BLUE_I = 32;

// Target frame rate, and interval in microseconds between changes in pattern (computed as 1/(2*fps))
float target_fps = 30;
ulong interval_us = 0;

// Interval in seconds between "clapboard" flashes (All LEDs same color for 1/(fps/2) seconds)
int clapboard = 5;
ulong next_clapboard_us = 0;
ulong end_clapboard_us = 0;

// After how many seconds will the esp32 power down? Reset every time the web interface is accessed.
int wake_duration = 60;
int sleep_after_millis_time = 0;

// Every so many steps we print something to serial (mainly for debugging)
int print_step_interval = 1000;

// Our neopixel strip
Adafruit_NeoPixel pixels(NUMPIXELS, PIN, NEO_GRB + NEO_KHZ800);

// Most recent pattern change time
ulong last_timestamp_us = 0;

// How many pattern changes we have done since startup. Note: must have more bits
// than the number 
uint32_t step_num = 0;

// Current gray code value (transcoding of step_num)
uint32_t grayValue;
// Individual bits of the current gray code
uint8_t grayBits[32];

void initPower() {
  pinMode(POWER_PIN, OUTPUT);
  gpio_set_drive_capability((gpio_num_t)POWER_PIN, GPIO_DRIVE_CAP_3);
  digitalWrite(POWER_PIN, 1);
}

void shutdownPower() {
  digitalWrite(POWER_PIN, 0);
  pinMode(POWER_PIN, INPUT);
}

void initStrip() {
  pixels.begin();
}

void shutdownStrip() {
  pixels.clear();
  pixels.show();
}

void refreshStrip() {
  uint32_t onColor = pixels.Color(0, GREEN_I, 0);
  pixels.clear();
  pixels.setPixelColor(0, pixels.Color(RED_I, 0, 0));
  pixels.setPixelColor(NUMPIXELS-1, pixels.Color(0, 0, BLUE_I));
  for(int i=1; i<NUMPIXELS-1; i++) {
    if (grayBits[i-1]) {
      pixels.setPixelColor(i, onColor);
    }
  }
  pixels.show();
}

void step() {
  step_num++;
  grayValue = step_num ^ (step_num >> 1);
  uint32_t tmpGray = grayValue;
  for(int i=0; i<32; i++) {
    grayBits[i] = tmpGray & 1;
    tmpGray >>= 1;
  }
  refreshStrip();
  if (step_num % print_step_interval == 0) {
    Serial.printf("step %4d, gray %d%d%d%d%d%d%d%d%d%d%d%d%d%d%d%d\n", step_num, grayBits[0],grayBits[1],grayBits[2],grayBits[3],grayBits[4],grayBits[5],grayBits[6],grayBits[7],grayBits[8],grayBits[9],grayBits[10],grayBits[11],grayBits[12],grayBits[13],grayBits[14],grayBits[15]);
  }
}

void show_clapboard() {
  IOTSA_LOG_DEBUG("graycounter", "clapboard");
  uint32_t onColor = pixels.Color(RED_I, 0, BLUE_I);
  pixels.clear();
  pixels.setPixelColor(0, pixels.Color(RED_I, 0, 0));
  pixels.setPixelColor(NUMPIXELS-1, pixels.Color(0, 0, BLUE_I));
  for(int i=1; i<NUMPIXELS-1; i++) {
    pixels.setPixelColor(i, onColor);
  }
  pixels.show();
}

bool done() {
  return millis() > sleep_after_millis_time;
}

void shutdown() {
  shutdownStrip();
  Serial.println("shutdown");
  Serial.println();
  shutdownPower();
  esp_deep_sleep_start();
}

void IotsaGraycounterMod::setup() {
  // put your setup code here, to run once:
  initPower();
  Serial.begin(115200);
  initStrip();
  configLoad();
}
void IotsaGraycounterMod::lateSetup() {
  api.setup("graycounter", true, true);
  name = "graycounter";
}

void IotsaGraycounterMod::configLoad() {
  IotsaConfigFileLoad cf("/config/graycounter.cfg");
  cf.get("RED_I", RED_I, RED_I);
  cf.get("GREEN_I", GREEN_I, GREEN_I);
  cf.get("BLUE_I", BLUE_I, BLUE_I);
  cf.get("target_fps", target_fps, target_fps);
  cf.get("clapboard", clapboard, clapboard);
  cf.get("wake_duration", wake_duration, wake_duration);
  update_vars();
}

void IotsaGraycounterMod::configSave() {
  IotsaConfigFileSave cf("/config/graycounter.cfg");
  cf.put("RED_I", RED_I);
  cf.put("GREEN_I", GREEN_I);
  cf.put("BLUE_I", BLUE_I);
  cf.put("target_fps", target_fps);
  cf.put("clapboard", clapboard);
  cf.put("wake_duration", wake_duration);
  update_vars();
}

void IotsaGraycounterMod::update_vars() {
  interval_us = (ulong)(1000000.0 / (2*target_fps));
  next_clapboard_us = micros() + (clapboard * 1000000);
  keep_awake();
  IOTSA_LOG_DEBUG("graycounter", "interval_us=%lu, next_clapboard_us=%lu, sleep_after_millis_time=%d", interval_us, next_clapboard_us, sleep_after_millis_time);
}

// Every access over the network postpones the power-down.
void IotsaGraycounterMod::keep_awake() {
  sleep_after_millis_time = millis() + (wake_duration * 1000);
}

String IotsaGraycounterMod::info() {
  String message = "<p>Flashes a LED strip to allow determining whether multiple video cameras capture in sync.<br>See <a href=\"/graycounter\">/graycounter</a> to change settings</p>";
  return message;
};
void IotsaGraycounterMod::putHandler(IotsaApiContext& ctx) {
  keep_awake();
  ctx.arg("RED_I", RED_I, IotsaApiContext::Saved);
  ctx.arg("GREEN_I", GREEN_I, IotsaApiContext::Saved);
  ctx.arg("BLUE_I", BLUE_I, IotsaApiContext::Saved);
  ctx.arg("target_fps", target_fps, IotsaApiContext::Saved);
  ctx.arg("clapboard", clapboard, IotsaApiContext::Saved);
  ctx.arg("wake_duration", wake_duration, IotsaApiContext::Saved);
}

void IotsaGraycounterMod::getHandler(IotsaApiContext& ctx) {
  keep_awake();
  ctx.show("RED_I", RED_I);
  ctx.show("GREEN_I", GREEN_I);
  ctx.show("BLUE_I", BLUE_I);
  ctx.show("target_fps", target_fps);
  ctx.show("clapboard", clapboard);
  ctx.show("wake_duration", wake_duration);
}

#ifdef IOTSA_WITH_WEB
void IotsaGraycounterMod::formHandler_args(IotsaWebContext& ctx) {
  keep_awake();
  ctx.arg("RED_I", RED_I, IotsaWebContext::Saved);
  ctx.arg("GREEN_I", GREEN_I, IotsaWebContext::Saved);
  ctx.arg("BLUE_I", BLUE_I, IotsaWebContext::Saved);
  ctx.arg("target_fps", target_fps, IotsaWebContext::Saved);
  ctx.arg("clapboard", clapboard, IotsaWebContext::Saved);
  ctx.arg("wake_duration", wake_duration, IotsaWebContext::Saved);
}

void IotsaGraycounterMod::formHandler_fields(IotsaWebContext& ctx) {
  if (!ctx.includesSettings()) return;
  IotsaWebContext::Form form(ctx, "Set");
  ctx << "<h3>LED brightness</h3>";
  ctx.showField("Intensity R", "RED_I", RED_I, IotsaWebContext::Saved);
  ctx.showField("Intensity G", "GREEN_I", GREEN_I, IotsaWebContext::Saved);
  ctx.showField("Intensity B", "BLUE_I", BLUE_I, IotsaWebContext::Saved);
  ctx << "<h3>Pattern timing</h3>";
  ctx.showField("Target frame rate", "target_fps", target_fps, IotsaWebContext::Saved, "pattern will change at twice this rate");
  ctx.showField("Clapboard interval", "clapboard", clapboard, IotsaWebContext::Saved, "every so many seconds all LEDs will be the same color for 2 frame durations");
  ctx << "<h3>Power saving</h3>";
  ctx.showField("Wake duration", "wake_duration", wake_duration, IotsaWebContext::Saved, "after this many seconds the device will power off");
}
#endif // IOTSA_WITH_WEB

void IotsaGraycounterMod::loop() {
  ulong now_us = micros();
  if (now_us > next_clapboard_us) {
    if (end_clapboard_us == 0) {
      // First time we get here this clapboard cycle.
      show_clapboard();
      end_clapboard_us = now_us + 4 * interval_us;
    }
    // First check whether the clapboard should be finished already
    if (now_us > end_clapboard_us ) {
      next_clapboard_us = now_us + clapboard * 1000000;
      end_clapboard_us = 0;
    } else {
      // Still showing the clapboard. Don't do anything else.
      return;
    }
  }
  if (now_us < last_timestamp_us) {
    // Microsecond clock has wrapped.
    last_timestamp_us = 0;
    next_clapboard_us = 0;
  }
  if (now_us > last_timestamp_us + interval_us) {
    // Time to do a next step
    last_timestamp_us = now_us;
    step();
  }
  // If we are done shutdown the esp32
  if (done()) {
    shutdown();
  }
}
