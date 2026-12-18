#include <Arduino.h>
#include <esp_sleep.h>
#include <Adafruit_NeoPixel.h>
#include "rssync_tool.h"
#include "iotsaConfigFile.h"

#define PIN_SYNC_IN 3
#define PIN_SYNC_OUT_REALSENSE 0
#define PIN_SYNC_OUT_GENLOCK 1

// Realsense documentation (https://dev.intelrealsense.com/docs/multiple-depth-cameras-configuration)
// says the pulse duration is 100 microseconds. Assume this is the mimimum pulse duration, so use
// a bit more.
const unsigned long realsense_pulse_duration = 200;

enum SyncSource {
  FREE,
  REALSENSE,
  GENLOCK,
  LTC,
  _SYNC_SOURCE_COUNT, // Sentinel, not a valid SyncSource, here to know the number of elements
};

inline const char *syncSourceToString(enum SyncSource syncsource) {
  switch(syncsource) {
    case FREE: return "Free";
    case REALSENSE: return "RealSense";
    case GENLOCK: return "Genlock";
    case LTC: return "LTC";
  }
  return "Unknown";
}

enum SyncSource syncsource = FREE;

// FPS when free-running
float fps_free = 29.97;
hw_timer_t * free_timer = NULL;

// Free-running interval in microseconds
unsigned long free_interval = 0;
// Free-running next trigger time in microseconds
unsigned long free_next_micros = 0;

// Flag to remember whether input interrupt is configured.
bool input_interrupt_configured = false;

// Last input trigger time (microseconds)
unsigned long last_input_micros = 0;
int cur_input_count = 0;

// Last output trigger time (microseconds)
unsigned long last_output_micros = 0;
// When to reset the realsense output (microseconds)
unsigned long realsense_reset_micros = 0;
// When to reset the genlock output (microseconds)
unsigned long genlock_reset_micros = 0;

// How often to update the display (microseconds)
unsigned long display_interval = 1000000;
// When to display next (microseconds)
unsigned long display_next_micros = 0;
// Current incoming FPS (frames per second)
float fps_in;
// Divider between fps_in and fps_out
int divider = 1;
// Current outgoing FPS (frames per second)
float fps_out;

bool sync_pin_interruptable = true;

///
/// The variables below are all for LTC decoding
///

// The sync word that marks the start of an LTC frame
const uint16_t ltc_sync_word = 0b0011111111111101;

// Buffer for the sync in signal
uint16_t sync_in_buffer = 0;

// The time of the last edge in the sync_in input (microseconds)
unsigned long sync_in_last_edge_micros = 0;

// Flag to indicate where it is necessary to wait for half a bit
bool wait_for_half_a_bit = false;

// Whether the buffer has already been reset due to being half a bit off
bool buffer_already_reset = false;

// Estimated clock frequency in microseconds
unsigned long sync_in_clock_freq_micros = 0;
bool sync_in_clock_frequency_detected = false;

// Clock frequency estimation
#define NUM_EDGES_FOR_CLOCK_ESTIMATION 100
unsigned long sync_in_delta_micros[NUM_EDGES_FOR_CLOCK_ESTIMATION];
unsigned int sync_in_edge_count = 0;


// Static function to handle the output trigger
void outputSyncPulse() {
  unsigned long now = micros();
  if (last_output_micros == 0) {
    // The first output pulse we don't generate, we just record the time
    // so when we output a pulse we can calculate the FPS and also the duration.
    last_output_micros = now;
    return;
  }
  unsigned long delta = now - last_output_micros;
  fps_out = 1000000.0 / delta;
  // IotsaSerial.printf("Output trigger: %ld %ld %f\n", now, delta, fps_out);
  last_output_micros = now;
  unsigned long genlock_pulse_duration = delta / 3;
  digitalWrite(PIN_SYNC_OUT_REALSENSE, HIGH);
  digitalWrite(PIN_SYNC_OUT_GENLOCK, HIGH);
  genlock_reset_micros = now + genlock_pulse_duration;
  realsense_reset_micros = now + realsense_pulse_duration;

}

void inputTriggerWithTime(unsigned long now) {
  if (last_input_micros > 0) {
    unsigned long delta = now - last_input_micros;
    fps_in = 1000000.0 / delta;
    // IotsaSerial.printf("Input trigger: %ld %ld %f\n", now, delta, fps_in);
  }
  last_input_micros = now;
  cur_input_count++;
  if (cur_input_count >= divider) {
    cur_input_count = 0;
    outputSyncPulse();
  } 
}

// Output a sync pulse for every input sync pulse divided by the divider
void inputTrigger() {
  // This is a critical section, if a trigger gets delayed then the images will be out of sync.
  // Ideally we would remove the interruptions but this causes instruction access fault errors.
  // noInterrupts();

  inputTriggerWithTime(micros());
  
  // interrupts();
}

void resetLTCState() {
  sync_in_edge_count = 0;
  sync_in_clock_frequency_detected = false;
  sync_in_buffer = 0;
  wait_for_half_a_bit = false;
  buffer_already_reset = false;
}

// Estimate the sync in clock frequency using NUM_EDGES_FOR_CLOCK_ESTIMATION input (half) bits
void detectClockFrequency() {
  unsigned long now = micros();  
  if (sync_in_edge_count < NUM_EDGES_FOR_CLOCK_ESTIMATION) {
    if (sync_in_last_edge_micros > 0){
      sync_in_delta_micros[sync_in_edge_count] = now - sync_in_last_edge_micros;
      sync_in_edge_count++;
    }
  } else {
    // First find the value of 1 and half bit by doing the average, so that we can separate bit from half bits
    float avg_delta = 0;
    for (unsigned int i=0; i<NUM_EDGES_FOR_CLOCK_ESTIMATION; i++) {
      avg_delta += sync_in_delta_micros[i];
    }
    avg_delta /= NUM_EDGES_FOR_CLOCK_ESTIMATION;

    // Then estimate the clock frequency by doing the average, where the full bits times are halved
    sync_in_clock_freq_micros = 0;
    for (unsigned int i=0; i<NUM_EDGES_FOR_CLOCK_ESTIMATION; i++) {
      if (sync_in_delta_micros[i] < avg_delta) {
        sync_in_clock_freq_micros += sync_in_delta_micros[i];
      } else {
        sync_in_clock_freq_micros += sync_in_delta_micros[i] / 2;
      }
    }
    
    sync_in_clock_freq_micros = round(sync_in_clock_freq_micros / NUM_EDGES_FOR_CLOCK_ESTIMATION);
    IotsaSerial.printf("Detected LTC clock frequency: %lu microseconds\n", sync_in_clock_freq_micros);

    sync_in_clock_frequency_detected = true;
  }
  sync_in_last_edge_micros = now;
}

bool isClockOutOFSync(unsigned long time_delta) {
  // As the LTC is DM encoded, there must be an edge every 2 clock cycles, so mark as out of sync
  // if we have not seen an edge in 4 clock cycles
  if (time_delta > sync_in_clock_freq_micros * 4) {
    IotsaSerial.printf("Out of sync, %lu > %lu microseconds\n", time_delta, sync_in_clock_freq_micros * 4);
    return true;
  } 
  
  // Same for too short time delta with the last edge
  if (time_delta < sync_in_clock_freq_micros * 0.5) {
    IotsaSerial.printf("Out of sync, %lu < %lu microseconds\n", time_delta, round(sync_in_clock_freq_micros * 0.5));
    return false;
  }
  
  return false;
}

void printBitsInUInt16(uint16_t v) {
  for (int i = 15; i >= 0; --i) {
    IotsaSerial.print((v >> i) & 1);
  }
}

// Output a sync pulse for every input LTC package divided by the divider
// LTC uses Differential Manchester (DM) encoding
// In DM, each bit has 1 or 2 transitions
// A 0 has 1 transition (at the end)
// A 1 has 2 transitions (at the middle and at the end)
// https://en.wikipedia.org/wiki/Differential_Manchester_encoding
void detectLTCSyncWord() {
  unsigned long now = micros();

  unsigned long time_delta = now - sync_in_last_edge_micros;

  if (!sync_in_clock_frequency_detected || isClockOutOFSync(time_delta)) {
    resetLTCState();
    sync_in_last_edge_micros = now;
    return;
  }

  unsigned long one_half_clock_freq = round(sync_in_clock_freq_micros * 1.5);

  if (wait_for_half_a_bit) {
    wait_for_half_a_bit = false;
    sync_in_last_edge_micros = now;
    if (time_delta < one_half_clock_freq) {
      return;
    }
    
    if (!buffer_already_reset) {
      // We are half a bit off with the clock, reset the buffer
      sync_in_buffer = 0;
      IotsaSerial.printf("Reseting the buffer, %lu > %lu microseconds\n", time_delta, one_half_clock_freq);
      buffer_already_reset = true;
    } else {
      IotsaSerial.printf("Buffer already reset, clock must be out of sync, %lu > %lu microseconds\n", time_delta, one_half_clock_freq);
      resetLTCState();
      sync_in_last_edge_micros = now;
    }
    
    return;
  }
  
  // If the time delta is about the clock frequency, it's a 1
  // If it's about double the clock frequency, it's a 0
  // The threshold for this is set at 1.5 times the clock frequency
  if (time_delta < one_half_clock_freq) {
    sync_in_buffer = (sync_in_buffer << 1) | 1;
    wait_for_half_a_bit = true;
  } else {    
    sync_in_buffer = (sync_in_buffer << 1) | 0;
    wait_for_half_a_bit = false;
  }
  
  if (sync_in_buffer == ltc_sync_word) {
    inputTriggerWithTime(now);
    sync_in_buffer = 0;
  }
  
  sync_in_last_edge_micros = now;
}

unsigned long initPulseCount = 0;

void inputTriggerLTC(){
  // Ideally we would remove the interruptions
  // However each pulse comes every 200 microseconds for a 30 FPS signal
  // Starving the system from interruptions that long causes it to misbehave.
  // noInterrupts();

  // Ignore the first 10000 pulses, this leaves the board some time to initialize properly
  if(initPulseCount < 10000){
    initPulseCount += 1;
    sync_in_last_edge_micros = micros();
    return;
  }

  if(!sync_in_clock_frequency_detected){
    detectClockFrequency();
  } else {
    detectLTCSyncWord();
  }

  // interrupts();
}

void IotsaRSSyncToolMod::setup() {
  pinMode(PIN_SYNC_OUT_REALSENSE, OUTPUT);
  pinMode(PIN_SYNC_OUT_GENLOCK, OUTPUT);

  if (digitalPinToInterrupt(PIN_SYNC_IN) == -1) {
    IotsaSerial.printf("Pin %d is an invalid interrupt pin!", PIN_SYNC_IN);
    display.display("In pin error", 0, 0, 0);
    sync_pin_interruptable = false;
    return;
  }
  
  configLoad();
}

void IotsaRSSyncToolMod::lateSetup() {
  api.setup("rssynctool", true, true);
  name = "rssynctool";
}

void IotsaRSSyncToolMod::configLoad() {
  IotsaConfigFileLoad cf("/config/rssynctool.cfg");
  int s_syncsource;
  cf.get("syncsource", s_syncsource, (int)syncsource);
  syncsource = (enum SyncSource)s_syncsource;
  cf.get("fps_free", fps_free, fps_free);
  cf.get("divider", divider, divider);
  update_vars();
}

void IotsaRSSyncToolMod::configSave() {
  IotsaConfigFileSave cf("/config/rssynctool.cfg");
  cf.put("syncsource", (int)syncsource);
  cf.put("fps_free", fps_free);
  cf.put("divider", divider);
  update_vars();
}

void IotsaRSSyncToolMod::update_vars() {
  free_interval = 1000000 / fps_free;
  free_next_micros = 0;
  fps_in = 0;
  fps_out = 0;
  last_input_micros = micros();
  display_next_micros = 0;

  resetLTCState();

  // Clear the old timer or interrupt
  if (free_timer) {
    timerAlarmDisable(free_timer);
    timerDetachInterrupt(free_timer);
    timerEnd(free_timer);
    free_timer = NULL;
  }
  if (input_interrupt_configured) {
    detachInterrupt(PIN_SYNC_IN);
    input_interrupt_configured = false;
  }
  // Now setup the timer or the interrupt
  switch(syncsource) {
    case FREE: 
        free_timer = timerBegin(0, 80, true);
        timerAttachInterrupt(free_timer, inputTrigger, true);
        timerAlarmWrite(free_timer, free_interval, true);
        timerAlarmEnable(free_timer);
        break;
    case REALSENSE:
    case GENLOCK:
      pinMode(PIN_SYNC_IN, INPUT);
      attachInterrupt(PIN_SYNC_IN, inputTrigger, RISING);
      input_interrupt_configured = true;
      break;
    case LTC:
      pinMode(PIN_SYNC_IN, INPUT);
      attachInterrupt(PIN_SYNC_IN, inputTriggerLTC, CHANGE);
      input_interrupt_configured = true;
      break;
    default:
      IotsaSerial.printf("Error: Unknown sync source %d\n", syncsource);
      break;
  }  
}

String IotsaRSSyncToolMod::info() {
  String message = "<p>Convert RealSense sync signal to genlock.<br>See <a href=\"/rssynctool\">/rssynctool</a> to change settings.<br>";
  message += "Current sync source: " + String(syncSourceToString(syncsource)) + ".<br>";
  message += "Current incoming sync signal: " + String(fps_in) + "fps.<br>";
  message += "Current outgoing sync signal: " + String(fps_out) + "fps.<br>";
  message += "</p>";
  return message;
};

// The settings, for both the REST API and the web form. A change goes through
// configSave(), which calls update_vars().
template<typename Ctx> static void putSettings(Ctx& ctx) {
  ctx.arg("divider", divider, Ctx::Saved);
  float s_fps_free = fps_free;
  if (ctx.arg("fps_free", s_fps_free, Ctx::Saved)) {
    if (s_fps_free > 0) {
      fps_free = s_fps_free;
    } else {
      ctx.error(400, "Invalid fps_free");
    }
  }
  int s_syncsource = (int)syncsource;
  if (ctx.arg("syncsource", s_syncsource, Ctx::Saved)) {
    if (s_syncsource >= 0 && s_syncsource < _SYNC_SOURCE_COUNT) {
      syncsource = (enum SyncSource)s_syncsource;
    } else {
      ctx.error(400, "Invalid sync source");
    }
  }
}

void IotsaRSSyncToolMod::putHandler(IotsaApiContext& ctx) {
  putSettings(ctx);
}

void IotsaRSSyncToolMod::getHandler(IotsaApiContext& ctx) {
  ctx.show("syncsource", (int)syncsource);
  ctx.show("fps_free", fps_free);
  ctx.show("divider", divider);
  ctx.show("fps_in", fps_in);
  ctx.show("fps_out", fps_out);
}

#ifdef IOTSA_WITH_WEB
void IotsaRSSyncToolMod::formHandler_args(IotsaWebContext& ctx) {
  putSettings(ctx);
}

void IotsaRSSyncToolMod::formHandler_fields(IotsaWebContext& ctx) {
  if (!ctx.includesSettings()) return;
  static const char * const syncSourceNames[_SYNC_SOURCE_COUNT] = {
    syncSourceToString(FREE), syncSourceToString(REALSENSE), syncSourceToString(GENLOCK), syncSourceToString(LTC),
  };
  IotsaWebContext::Form form(ctx, "Set");
  ctx.showChoice("Sync source", "syncsource", (int)syncsource, syncSourceNames, _SYNC_SOURCE_COUNT, IotsaWebContext::Saved);
  ctx.showField("FPS when free-running", "fps_free", fps_free, IotsaWebContext::Saved);
  ctx.showField("Divider", "divider", divider, IotsaWebContext::Saved);
}
#endif // IOTSA_WITH_WEB

void IotsaRSSyncToolMod::loop() {
  if (!sync_pin_interruptable) {
    return;
  }

  unsigned long now = micros();
  if (realsense_reset_micros > 0 && now >= realsense_reset_micros) {
    digitalWrite(PIN_SYNC_OUT_REALSENSE, LOW);
    realsense_reset_micros = 0;
  }
  if (genlock_reset_micros > 0 && now >= genlock_reset_micros) {
    digitalWrite(PIN_SYNC_OUT_GENLOCK, LOW);
    genlock_reset_micros = 0;
  }
  if (now >= display_next_micros) {
    if (last_input_micros < now - 1000000) {
      // No input triggers in the last second, assume we have no input signal
      fps_in = 0;
    }
    if (last_output_micros < now - 1000000) {
      // No output triggers in the last second, assume we have no output signal
      fps_out = 0;
    } 
    display_next_micros = now + display_interval;
    display.display(syncSourceToString(syncsource), fps_in, fps_out, divider);
  }
}
