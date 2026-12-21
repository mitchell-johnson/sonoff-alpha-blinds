// Is each wire electrically attached to something? Compares it with empty pins.
#include <Arduino.h>
static const uint8_t PINS[] = {D1, D2, D5, D6, D7};
static const char *const NAMES[] = {"SCL", "SDA", "empty5", "empty6", "empty7"};

static uint32_t rise(uint8_t pin) {  // CPU cycles for the weak pull-up to charge the wire
  uint32_t total = 0;
  for (int i = 0; i < 64; i++) {
    pinMode(pin, OUTPUT); digitalWrite(pin, LOW); delayMicroseconds(50);
    noInterrupts();
    pinMode(pin, INPUT_PULLUP);
    const uint32_t start = ESP.getCycleCount();
    while (!(GPI & (1 << pin)) && ESP.getCycleCount() - start < 80000) {}
    total += ESP.getCycleCount() - start;
    interrupts();
  }
  return total / 64;
}
static int hold(uint8_t pin, int level) {  // does the wire keep the level it was left at?
  // Never drives high hard: the pull-up is enough to charge an open wire.
  if (level) { pinMode(pin, INPUT_PULLUP); } else { pinMode(pin, OUTPUT); digitalWrite(pin, LOW); }
  delayMicroseconds(200);
  pinMode(pin, INPUT); delayMicroseconds(100);
  return digitalRead(pin);
}
void setup() { Serial.begin(115200); }
void loop() {
  for (int i = 0; i < 5; i++)
    Serial.printf("%s rise=%u low->%d high->%d | ", NAMES[i], rise(PINS[i]), hold(PINS[i], 0), hold(PINS[i], 1));
  Serial.println();
  delay(700);
}
