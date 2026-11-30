/* SPDX-License-Identifier: GPL-3.0-or-later */
// Arduino's own Blink, as the IDE ships it, and the LED's pin read back: LED_BUILTIN on a Kode Dot.

const uint32_t LED_HALF_MS = 1000;  // How long the LED stays on, and off.

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
}

void loop() {
  digitalWrite(LED_BUILTIN, HIGH);
  delay(LED_HALF_MS);
  digitalWrite(LED_BUILTIN, LOW);
  delay(LED_HALF_MS);
  digitalWrite(LED_BUILTIN, !digitalRead(LED_BUILTIN));
  delay(LED_HALF_MS);
}
