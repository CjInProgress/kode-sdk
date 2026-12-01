/* SPDX-License-Identifier: GPL-3.0-or-later */
// Each of the six buttons plays its own vibration, and the screen names the last one.

KodeWidget buzzLine;  // The line with the last vibration's name.

void buzzOn(const char *button, const char *vibration) {
  if (Kode.button.wasPressed(button)) {
    Kode.haptic.play(vibration);
    buzzLine.setText("%s: %s", button, vibration);
  }
}

void setup() {
  Kode.screen.show("Buzz");
  buzzLine = Kode.screen.addText("Press any button");
}

void loop() {
  buzzOn(KODE_BUTTON_UP, KODE_HAPTIC_CLICK);
  buzzOn(KODE_BUTTON_DOWN, KODE_HAPTIC_TICK);
  buzzOn(KODE_BUTTON_LEFT, KODE_HAPTIC_DOUBLE);
  buzzOn(KODE_BUTTON_RIGHT, KODE_HAPTIC_SUCCESS);
  buzzOn(KODE_BUTTON_TOP, KODE_HAPTIC_WARNING);
  buzzOn(KODE_BUTTON_BOTTOM, KODE_HAPTIC_ERROR);
}
