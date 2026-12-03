/* SPDX-License-Identifier: GPL-3.0-or-later */
// The pad's up and down buttons make the screen brighter and dimmer, and the screen says the
// level. The brightness the user chose comes back when the sketch ends.

const int START_PERCENT = 50;                             // The level the sketch starts at.
const int STEP_PERCENT = 10;                              // How much one press changes it.
const int LOWEST_PERCENT = KODE_DISPLAY_BRIGHTNESS_MIN;   // The dimmest lit level.
const int HIGHEST_PERCENT = KODE_DISPLAY_BRIGHTNESS_MAX;  // The brightest level.

KodeWidget levelValue;      // The level, as a big number.
int level = START_PERCENT;  // The level now, in per cent.

void setLevel(int next) {
  level = next;
  if (level < LOWEST_PERCENT) {
    level = LOWEST_PERCENT;
  }
  if (level > HIGHEST_PERCENT) {
    level = HIGHEST_PERCENT;
  }
  if (Kode.display.setBrightness(level)) {
    levelValue.setText("%d", level);
  } else {
    Kode.printf("No brightness: %s", Kode.error());
  }
}

void setup() {
  Kode.screen.show("Brightness");
  levelValue = Kode.screen.addValue("", "%");
  setLevel(START_PERCENT);
}

void loop() {
  if (Kode.button.wasPressed(KODE_BUTTON_UP)) {
    setLevel(level + STEP_PERCENT);
  }
  if (Kode.button.wasPressed(KODE_BUTTON_DOWN)) {
    setLevel(level - STEP_PERCENT);
  }
}
