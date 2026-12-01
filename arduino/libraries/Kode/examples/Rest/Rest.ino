/* SPDX-License-Identifier: GPL-3.0-or-later */
// The top button puts the screen, the sound and the card away and lights the LED blue while
// they rest; the next press brings them back. The board's log says when a part will not rest.

const uint32_t REST_PARTS = KODE_REST_SCREEN | KODE_REST_SOUND | KODE_REST_CARD;  // What rests.

bool resting = false;  // Whether the parts are put away.

void setup() {
  Kode.screen.show("Rest");
  Kode.screen.addText("Press the top button to rest, and again to wake");
}

void loop() {
  if (Kode.button.wasPressed(KODE_BUTTON_TOP)) {
    if (!resting) {
      if (Kode.rest.begin(REST_PARTS)) {
        Kode.led.setColor(KODE_PURE_BLUE);
        resting = true;
      } else {
        Kode.printf("No rest: %s", Kode.error());
      }
    } else {
      if (!Kode.rest.end()) {
        Kode.printf("Not all back: %s", Kode.error());
      }
      Kode.led.off();
      resting = false;
    }
  }
}
