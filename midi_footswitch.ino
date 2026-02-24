// MIDI Footswitch Controller for Seeed XIAO ESP32-C3
// Two modes: Boost Selector and MIDI Clock
// Hold footswitch 2+ seconds to toggle mode

#include <Arduino.h>

// --- Pin Definitions ---
// Footswitch: momentary, normally open, wired between pin and GND
static const int PIN_FOOTSWITCH = D1;  // GPIO3 - safe general-purpose pin

// RGB LED: common-cathode, each colour via current-limiting resistor
static const int PIN_LED_R = D3;  // GPIO5 - PWM
static const int PIN_LED_G = D4;  // GPIO6 - PWM
static const int PIN_LED_B = D5;  // GPIO7 - PWM

// MIDI TX on hardware serial (D6 / GPIO21)
// MIDI RX on D7 / GPIO20 (unused but reserved by Serial1)

// --- MIDI Constants ---
static const long MIDI_BAUD       = 31250;
static const uint8_t MIDI_CC      = 0xB0;  // CC on channel 1
static const uint8_t BOOST_CC_NUM = 22;

// CC values for each boost state
static const uint8_t CC_VAL_RM      = 1;  // Rangemaster
static const uint8_t CC_VAL_OFF     = 2;  // Boost off
static const uint8_t CC_VAL_TREBLE  = 3;  // Treble boost

// --- MIDI Clock ---
static const uint8_t MIDI_CLOCK_TICK  = 0xF8;
static const uint8_t MIDI_CLOCK_START = 0xFA;
static const uint8_t MIDI_CLOCK_STOP  = 0xFC;
static const int     PPQN             = 24;  // pulses per quarter note

// --- Timing ---
static const unsigned long LONG_PRESS_MS   = 2000;
static const unsigned long DEBOUNCE_MS     = 50;
static const unsigned long TAP_TIMEOUT_MS  = 2000;  // reset tap buffer if no tap within this window

// --- LED Colours (R, G, B) 0-255 ---
// Boost mode colours
static const uint8_t COL_TREBLE[3]  = {  0, 255,   0};  // green
static const uint8_t COL_RM[3]      = {255,   0,   0};  // red
static const uint8_t COL_OFF[3]     = {  0,   0,   0};  // off

// Mode-switch flash colour
static const uint8_t COL_CLOCK[3]   = {  0,   0, 255};  // blue = clock mode
static const uint8_t COL_BOOST[3]   = {  0, 255,   0};  // green = boost mode

// --- Enums ---
enum Mode {
  MODE_BOOST,
  MODE_CLOCK
};

enum BoostState {
  BOOST_OFF,
  BOOST_TREBLE,
  BOOST_RM,
  BOOST_COUNT  // = 3
};

// --- State ---
Mode     currentMode      = MODE_BOOST;
BoostState boostState     = BOOST_OFF;

// Button state machine
bool     buttonDown       = false;
bool     buttonHandled    = false;  // true once we've consumed this press (long-press)
unsigned long pressStart  = 0;
unsigned long lastDebounce = 0;
bool     lastRawState     = HIGH;

// MIDI Clock
float    clockBPM         = 100.0;
unsigned long clockInterval_us = 0;  // microseconds between clock ticks
unsigned long lastClockTick_us = 0;
bool     clockRunning     = false;

// Clock beat LED pulse
unsigned long clockTickCount  = 0;
unsigned long beatLedOnTime   = 0;
bool     beatLedOn            = false;

// Tap tempo buffer
static const int TAP_BUFFER_SIZE = 4;
unsigned long tapTimes[TAP_BUFFER_SIZE];
int      tapCount         = 0;
unsigned long lastTapTime = 0;

// --- Forward Declarations ---
void setLED(uint8_t r, uint8_t g, uint8_t b);
void setLEDFromArray(const uint8_t col[3]);
void sendCC(uint8_t cc, uint8_t value);
void sendMidiClockTick();
void sendMidiClockStart();
void sendMidiClockStop();
void updateClockInterval();
void handleBoostPress();
void handleClockTap();
void flashLED(const uint8_t col[3], int times, int onMs, int offMs);
void applyBoostLED();

// ============================================================
void setup() {
  // Footswitch with internal pull-up; switch connects pin to GND
  pinMode(PIN_FOOTSWITCH, INPUT_PULLUP);

  // RGB LED outputs
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  setLED(0, 0, 0);

  // Hardware serial for MIDI output
  // Serial1 on XIAO ESP32-C3: TX=GPIO21 (D6), RX=GPIO20 (D7)
  Serial1.begin(MIDI_BAUD, SERIAL_8N1, /* RX */ 20, /* TX */ 21);

  // USB serial for debug (optional)
  Serial.begin(115200);
  Serial.println("MIDI Footswitch ready");

  // Initialise clock interval
  updateClockInterval();

  // Boot indication: brief green flash
  flashLED(COL_BOOST, 2, 100, 100);

  // Send initial boost-off state
  sendCC(BOOST_CC_NUM, CC_VAL_OFF);
  applyBoostLED();
}

// ============================================================
void loop() {
  // --- Read and debounce footswitch ---
  bool rawState = digitalRead(PIN_FOOTSWITCH);

  if (rawState != lastRawState) {
    lastDebounce = millis();
    lastRawState = rawState;
  }

  bool stableDown = false;
  if ((millis() - lastDebounce) > DEBOUNCE_MS) {
    stableDown = (rawState == LOW);  // active low
  }

  // --- Button press/release detection ---
  if (stableDown && !buttonDown) {
    // Button just pressed
    buttonDown    = true;
    buttonHandled = false;
    pressStart    = millis();
  }

  if (!stableDown && buttonDown) {
    // Button just released
    buttonDown = false;
    if (!buttonHandled) {
      // Short press: handle mode-specific action
      unsigned long held = millis() - pressStart;
      if (held < LONG_PRESS_MS) {
        if (currentMode == MODE_BOOST) {
          handleBoostPress();
        } else {
          handleClockTap();
        }
      }
    }
    buttonHandled = false;
  }

  // --- Long press detection (while held) ---
  if (buttonDown && !buttonHandled) {
    if ((millis() - pressStart) >= LONG_PRESS_MS) {
      buttonHandled = true;  // consume this press

      // Toggle mode
      if (currentMode == MODE_BOOST) {
        currentMode = MODE_CLOCK;
        // Start MIDI clock
        clockRunning = true;
        clockTickCount = 0;
        beatLedOn = false;
        lastClockTick_us = micros();
        sendMidiClockStart();
        flashLED(COL_CLOCK, 3, 100, 100);
        Serial.println("Mode: MIDI Clock");
      } else {
        // Stop MIDI clock, switch to boost
        if (clockRunning) {
          sendMidiClockStop();
          clockRunning = false;
        }
        currentMode = MODE_BOOST;
        flashLED(COL_BOOST, 3, 100, 100);
        applyBoostLED();
        // Re-send current boost state
        switch (boostState) {
          case BOOST_TREBLE: sendCC(BOOST_CC_NUM, CC_VAL_TREBLE); break;
          case BOOST_RM:     sendCC(BOOST_CC_NUM, CC_VAL_RM);     break;
          default:           sendCC(BOOST_CC_NUM, CC_VAL_OFF);    break;
        }
        Serial.println("Mode: Boost Selector");
      }
    }
  }

  // --- MIDI Clock output ---
  if (currentMode == MODE_CLOCK && clockRunning) {
    unsigned long now_us = micros();
    if ((now_us - lastClockTick_us) >= clockInterval_us) {
      lastClockTick_us += clockInterval_us;  // maintain accurate timing
      sendMidiClockTick();
      clockTickCount++;

      // Flash blue LED on each beat (every 24 ticks)
      if (clockTickCount % PPQN == 0) {
        setLEDFromArray(COL_CLOCK);
        beatLedOnTime = millis();
        beatLedOn = true;
      }
    }

    // Turn off beat LED after 50ms
    if (beatLedOn && (millis() - beatLedOnTime) >= 50) {
      setLED(0, 0, 0);
      beatLedOn = false;
    }
  }
}

// ============================================================
// LED
// ============================================================
void setLED(uint8_t r, uint8_t g, uint8_t b) {
  analogWrite(PIN_LED_R, r);
  analogWrite(PIN_LED_G, g);
  analogWrite(PIN_LED_B, b);
}

void setLEDFromArray(const uint8_t col[3]) {
  setLED(col[0], col[1], col[2]);
}

void flashLED(const uint8_t col[3], int times, int onMs, int offMs) {
  for (int i = 0; i < times; i++) {
    setLEDFromArray(col);
    delay(onMs);
    setLED(0, 0, 0);
    if (i < times - 1) delay(offMs);
  }
}

void applyBoostLED() {
  switch (boostState) {
    case BOOST_TREBLE: setLEDFromArray(COL_TREBLE); break;
    case BOOST_RM:     setLEDFromArray(COL_RM);     break;
    default:           setLED(0, 0, 0);             break;
  }
}

// ============================================================
// MIDI
// ============================================================
void sendCC(uint8_t cc, uint8_t value) {
  Serial1.write(MIDI_CC);
  Serial1.write(cc & 0x7F);
  Serial1.write(value & 0x7F);
  Serial.printf("CC %d = %d\n", cc, value);
}

void sendMidiClockTick() {
  Serial1.write(MIDI_CLOCK_TICK);
}

void sendMidiClockStart() {
  Serial1.write(MIDI_CLOCK_START);
  Serial.println("MIDI Clock Start");
}

void sendMidiClockStop() {
  Serial1.write(MIDI_CLOCK_STOP);
  Serial.println("MIDI Clock Stop");
}

// ============================================================
// Clock BPM
// ============================================================
void updateClockInterval() {
  // MIDI clock sends 24 PPQN
  // interval_us = 60,000,000 / (BPM * 24)
  clockInterval_us = (unsigned long)(60000000.0 / (clockBPM * PPQN));
  Serial.printf("BPM: %.1f  interval: %lu us\n", clockBPM, clockInterval_us);
}

// ============================================================
// Boost Selector
// ============================================================
void handleBoostPress() {
  // Cycle: OFF -> TREBLE -> RM -> OFF -> ...
  boostState = (BoostState)((boostState + 1) % BOOST_COUNT);

  switch (boostState) {
    case BOOST_TREBLE:
      sendCC(BOOST_CC_NUM, CC_VAL_TREBLE);
      break;
    case BOOST_RM:
      sendCC(BOOST_CC_NUM, CC_VAL_RM);
      break;
    default:
      sendCC(BOOST_CC_NUM, CC_VAL_OFF);
      break;
  }
  applyBoostLED();
  Serial.printf("Boost: %d\n", boostState);
}

// ============================================================
// Tap Tempo
// ============================================================
void handleClockTap() {
  unsigned long now = millis();

  // If too long since last tap, reset the buffer
  if (tapCount > 0 && (now - lastTapTime) > TAP_TIMEOUT_MS) {
    tapCount = 0;
  }

  lastTapTime = now;

  // Store this tap time
  if (tapCount < TAP_BUFFER_SIZE) {
    tapTimes[tapCount] = now;
    tapCount++;
  } else {
    // Shift buffer left, add new tap at end
    for (int i = 0; i < TAP_BUFFER_SIZE - 1; i++) {
      tapTimes[i] = tapTimes[i + 1];
    }
    tapTimes[TAP_BUFFER_SIZE - 1] = now;
  }

  // Need at least 2 taps to calculate BPM
  if (tapCount >= 2) {
    // Calculate average interval from all stored taps
    int intervals = tapCount - 1;
    unsigned long totalInterval = tapTimes[tapCount - 1] - tapTimes[0];
    float avgInterval = (float)totalInterval / intervals;

    // Convert to BPM
    float newBPM = 60000.0 / avgInterval;

    // Clamp to reasonable range
    if (newBPM >= 30.0 && newBPM <= 300.0) {
      clockBPM = newBPM;
      updateClockInterval();
    }
  }

  // Visual feedback: brief white flash
  setLED(64, 64, 64);
  delay(30);
  // In clock mode, show blue
  setLEDFromArray(COL_CLOCK);
}
