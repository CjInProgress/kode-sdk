/* SPDX-License-Identifier: GPL-3.0-or-later */
// A line on the screen that counts the presses of the top button, with a tap for each.

KodeWidget pressLine;  // The line with the count.
int presses = 0;       // How many times the top button has been pressed.

void setup() {
  Kode.screen.show("Hello");
  pressLine = Kode.screen.addText("Press the top button");
}

void loop() {
  if (Kode.button.wasPressed("top")) {
    presses++;
    pressLine.setText("Presses: %d", presses);
    Kode.haptic.play("click");
  }
}
