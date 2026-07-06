/*
  Arduino Uno - System Controller
  --------------------------------
  - Reads physical buttons for mode switching (and any other future
    controls).
  - Sends a single-character mode command to the ESP32-CAM over
    SoftwareSerial whenever the mode changes.
  - Debounces buttons in software.

  Wiring to ESP32-CAM (after ESP32-CAM has already been flashed,
  with GPIO0 disconnected from GND for normal operation):

    Uno D2 (SoftwareSerial RX) <--- ESP32-CAM U0T (TX)
    Uno D3 (SoftwareSerial TX) ---> ESP32-CAM U0R (RX)
    Uno GND                    --- ESP32-CAM GND
    Uno 5V                     --- ESP32-CAM 5V

  Buttons: one pin per mode, using INPUT_PULLUP (button connects pin
  to GND when pressed). Add/remove modes as needed.
*/

#include <SoftwareSerial.h>

// SoftwareSerial pins to talk to ESP32-CAM
const uint8_t ESP_RX_PIN = 2; // Uno receives on this pin  <- ESP32-CAM TX
const uint8_t ESP_TX_PIN = 3; // Uno transmits on this pin -> ESP32-CAM RX

SoftwareSerial espSerial(ESP_RX_PIN, ESP_TX_PIN);

// Mode buttons: each button pin maps to a mode character sent to ESP32-CAM
struct ModeButton {
  uint8_t pin;
  char modeChar;
  const char* label;
};

ModeButton modeButtons[] = {
  { 4, '1', "Normal Mode"   },
  { 5, '2', "High-Res Mode" },
  { 6, '3', "Fast Mode"     },
};

const uint8_t NUM_MODE_BUTTONS = sizeof(modeButtons) / sizeof(modeButtons[0]);

// Debounce tracking
const unsigned long DEBOUNCE_DELAY_MS = 50;
bool lastRawState[NUM_MODE_BUTTONS];
bool stableState[NUM_MODE_BUTTONS];
unsigned long lastChangeTime[NUM_MODE_BUTTONS];

char currentMode = '1'; // default mode, matches ESP32-CAM default

void setup() {
  Serial.begin(9600);       // USB debug (Serial Monitor)
  espSerial.begin(9600);    // Link to ESP32-CAM

  for (uint8_t i = 0; i < NUM_MODE_BUTTONS; i++) {
    pinMode(modeButtons[i].pin, INPUT_PULLUP);
    lastRawState[i] = HIGH;
    stableState[i]  = HIGH;
    lastChangeTime[i] = 0;
  }

  Serial.println("Uno controller ready.");
}

void loop() {
  unsigned long now = millis();

  for (uint8_t i = 0; i < NUM_MODE_BUTTONS; i++) {
    bool raw = digitalRead(modeButtons[i].pin);

    if (raw != lastRawState[i]) {
      lastChangeTime[i] = now;
      lastRawState[i] = raw;
    }

    if ((now - lastChangeTime[i]) > DEBOUNCE_DELAY_MS && raw != stableState[i]) {
      stableState[i] = raw;

      // Button press = pin goes LOW (INPUT_PULLUP wiring)
      if (stableState[i] == LOW) {
        if (currentMode != modeButtons[i].modeChar) {
          currentMode = modeButtons[i].modeChar;
          espSerial.print(currentMode); // send mode command to ESP32-CAM

          Serial.print("Switched to: ");
          Serial.println(modeButtons[i].label);
        }
      }
    }
  }

  // Listen for ACK / status messages coming back from ESP32-CAM
  if (espSerial.available() > 0) {
    String line = espSerial.readStringUntil('\n');
    line.trim();
    if (line.length() > 0) {
      Serial.print("ESP32-CAM: ");
      Serial.println(line);
    }
  }
}
