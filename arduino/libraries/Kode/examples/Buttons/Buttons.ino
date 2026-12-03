/* SPDX-License-Identifier: GPL-3.0-or-later */
// A line for each of the board's six buttons: whether it is held down now, and how many times
// it has been pressed.

const int BUTTON_COUNT = 6;         // How many buttons the board has.
const uint32_t LOOK_EVERY_MS = 20;  // How often the buttons are looked at.

const char *BUTTON_NAMES[BUTTON_COUNT] = {  // The buttons, by the names kode.h gives them.
  KODE_BUTTON_UP, KODE_BUTTON_DOWN, KODE_BUTTON_LEFT,
  KODE_BUTTON_RIGHT, KODE_BUTTON_TOP, KODE_BUTTON_BOTTOM,
};

KodeWidget lines[BUTTON_COUNT];  // One line per button.
int presses[BUTTON_COUNT];       // Each button's presses since the sketch started.
bool held[BUTTON_COUNT];         // Whether each button was down at the last look.

void showButton(int i) {
  String state = "up";
  if (held[i]) {
    state = "held";
  }
  lines[i].setText("%s: %s, presses %d", BUTTON_NAMES[i], state, presses[i]);
}

void setup() {
  Kode.screen.show("Buttons");
  for (int i = 0; i < BUTTON_COUNT; i++) {
    lines[i] = Kode.screen.addText("");
    showButton(i);
  }
}

void loop() {
  for (int i = 0; i < BUTTON_COUNT; i++) {
    uint32_t added = Kode.button.getPresses(BUTTON_NAMES[i]);
    bool down = Kode.button.isPressed(BUTTON_NAMES[i]);
    if (added > 0 || down != held[i]) {
      presses[i] += added;
      held[i] = down;
      showButton(i);
    }
  }
  delay(LOOK_EVERY_MS);
}
