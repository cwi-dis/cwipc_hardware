#include <Arduino.h>
#include <esp_sleep.h>
#include <esp_timer.h>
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

// Target frame rate. The pattern steps at twice this rate.
float target_fps = 30;

// Interval in seconds between "clapboard" flashes: all data LEDs the same color
// for clapboard_frames frames at target_fps (2 steps per frame). The counter
// keeps counting during a clapboard, it is only not shown.
int clapboard = 5;
int clapboard_frames = 2;

// After how many seconds will the esp32 power down? Reset every time the web interface is accessed.
int wake_duration = 60;
int sleep_after_millis_time = 0;

// Every so many steps we print something to serial (mainly for debugging)
int print_step_interval = 1000;

// Our neopixel strip
Adafruit_NeoPixel pixels(NUMPIXELS, PIN, NEO_GRB + NEO_KHZ800);

// Timing (cwi-dis/cwipc_hardware#1). Step k starts at start_us + k * step_us, so
// the average rate is exact: a late loop() shows a step late, but doesn't make
// it longer. All times from esp_timer_get_time(), 64 bits, so no wrap-around.
double step_us = 0;           // duration of one step, 1/(2*fps) seconds
int64_t start_us = 0;         // when step 0 started
uint32_t clapboard_period = 0; // steps from one clapboard to the next, 0: none
uint32_t clapboard_steps = 4;  // steps a clapboard lasts

// The step at time t_us (esp_timer_get_time()), and the time step k starts.
static uint32_t step_at(int64_t t_us) { return (uint32_t)((t_us - start_us) / step_us); }
static int64_t step_start(uint32_t k) { return start_us + (int64_t)(k * step_us); }

// The first step of the most recent clapboard that started at or before step k.
// False if there was none yet: the first comes clapboard seconds after the start.
static bool last_clapboard(uint32_t k, uint32_t& first) {
  if (clapboard_period == 0 || k < clapboard_period) return false;
  first = k - k % clapboard_period;
  return true;
}

// The step now shown, and whether it is shown as the clapboard.
uint32_t step_num = 0;
bool step_is_clapboard = false;
bool step_shown = false;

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

void show_step() {
  // The strip shows the step modulo 2^16: the Gray code of the low 16 bits. The
  // low 16 bits of the Gray code of the whole step would differ in bit 15 once
  // the step passes 65535, and the strip would count down (cwi-dis/cwipc_hardware#5).
  uint32_t shown = step_num & 0xFFFF;
  grayValue = shown ^ (shown >> 1);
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
  cf.get("clapboard_frames", clapboard_frames, clapboard_frames);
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
  cf.put("clapboard_frames", clapboard_frames);
  cf.put("wake_duration", wake_duration);
  update_vars();
}

// (Re)compute the timing from the settings. The step count goes on from where
// it is: start_us moves so that the current step starts now.
void IotsaGraycounterMod::update_vars() {
  step_us = 1000000.0 / (2*target_fps);
  clapboard_period = clapboard > 0 ? (uint32_t)lround(clapboard * 2 * target_fps) : 0;
  clapboard_steps = 2 * clapboard_frames;
  start_us = esp_timer_get_time() - (int64_t)(step_num * step_us);
  keep_awake();
  IOTSA_LOG_DEBUG("graycounter", "step_us=%.1f, clapboard_period=%u steps, clapboard_steps=%u, sleep_after_millis_time=%d", step_us, (unsigned)clapboard_period, (unsigned)clapboard_steps, sleep_after_millis_time);
}

// Every access over the network postpones the power-down.
void IotsaGraycounterMod::keep_awake() {
  sleep_after_millis_time = millis() + (wake_duration * 1000);
}

String IotsaGraycounterMod::info() {
  String message = "<p>Flashes a LED strip to allow determining whether multiple video cameras capture in sync.<br>See <a href=\"/graycounter\">/graycounter</a> to change settings</p>";
  return message;
};
// The settings, for both the REST API and the web form. A change goes through
// configSave(), which calls update_vars().
template<typename Ctx> static void putSettings(Ctx& ctx) {
  ctx.arg("RED_I", RED_I, Ctx::Saved);
  ctx.arg("GREEN_I", GREEN_I, Ctx::Saved);
  ctx.arg("BLUE_I", BLUE_I, Ctx::Saved);
  float s_target_fps = target_fps;
  if (ctx.arg("target_fps", s_target_fps, Ctx::Saved)) {
    if (s_target_fps > 0) {
      target_fps = s_target_fps;
    } else {
      ctx.error(400, "target_fps must be more than 0");
    }
  }
  ctx.arg("clapboard", clapboard, Ctx::Saved);
  int s_clapboard_frames = clapboard_frames;
  if (ctx.arg("clapboard_frames", s_clapboard_frames, Ctx::Saved)) {
    if (s_clapboard_frames >= 1) {
      clapboard_frames = s_clapboard_frames;
    } else {
      ctx.error(400, "clapboard_frames must be at least 1");
    }
  }
  ctx.arg("wake_duration", wake_duration, Ctx::Saved);
}

void IotsaGraycounterMod::putHandler(IotsaApiContext& ctx) {
  keep_awake();
  putSettings(ctx);
}

// Besides the settings, what the strip shows now (cwi-dis/cwipc_hardware#1), so
// a receiver can relate it to its own clock. Times are in ms before the moment
// of this reply, so the device needs no synchronised clock.
void IotsaGraycounterMod::getHandler(IotsaApiContext& ctx) {
  keep_awake();
  ctx.show("RED_I", RED_I);
  ctx.show("GREEN_I", GREEN_I);
  ctx.show("BLUE_I", BLUE_I);
  ctx.show("target_fps", target_fps);
  ctx.show("clapboard", clapboard);
  ctx.show("clapboard_frames", clapboard_frames);
  ctx.show("wake_duration", wake_duration);

  int64_t now_us = esp_timer_get_time();
  uint32_t k = step_at(now_us);
  // step: steps since the start; the strip shows step mod 2^(NUMPIXELS-2) in
  // Gray code. ms_since_step: since step started.
  ctx.show("step", k);
  ctx.show("ms_since_step", (now_us - step_start(k)) / 1000.0);
  uint32_t first;
  if (last_clapboard(k, first)) {
    // During a clapboard its end is still to come: ms_since_clapboard_end < 0.
    ctx.show("ms_since_clapboard_start", (now_us - step_start(first)) / 1000.0);
    ctx.show("ms_since_clapboard_end", (now_us - step_start(first + clapboard_steps)) / 1000.0);
  }
}

#ifdef IOTSA_WITH_WEB
void IotsaGraycounterMod::formHandler_args(IotsaWebContext& ctx) {
  keep_awake();
  putSettings(ctx);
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
  ctx.showField("Clapboard interval", "clapboard", clapboard, IotsaWebContext::Saved, "every so many seconds all data LEDs will be the same color");
  ctx.showField("Clapboard duration", "clapboard_frames", clapboard_frames, IotsaWebContext::Saved, "in frames at the target frame rate");
  ctx << "<h3>Power saving</h3>";
  ctx.showField("Wake duration", "wake_duration", wake_duration, IotsaWebContext::Saved, "after this many seconds the device will power off");
}
#endif // IOTSA_WITH_WEB

void IotsaGraycounterMod::loop() {
  int64_t now_us = esp_timer_get_time();
  uint32_t k = step_at(now_us);
  if (!step_shown || k != step_num) {
    step_num = k;
    step_shown = true;
    step_is_clapboard = clapboard_period > 0 && k >= clapboard_period && k % clapboard_period < clapboard_steps;
    if (step_is_clapboard) {
      show_clapboard();
    } else {
      show_step();
    }
  }
  // If we are done shutdown the esp32
  if (done()) {
    shutdown();
  }
}
