/* SPDX-License-Identifier: GPL-3.0-or-later */
// The board shows up on a phone as "Kode counter" with one value, the top button's presses as
// text, notified at each press. Only a phone paired with the board in kodeOS can read it.

const char *BOARD_NAME = "Kode counter";  // The name a phone lists.
const char COUNT_NAME[] = "presses";      // The value's name.

const KodeBleCharacteristic COUNTER_CHARS[] = {  // The service's one value: the count.
  { COUNT_NAME, "6c76b30e-87c2-4086-8e14-c5daaf5e2f31", KODE_BLE_READ | KODE_BLE_NOTIFY },
};
KODE_BLE_SERVICE("e730dd63-8f46-4f2d-ab0b-29731bfd33ff", COUNTER_CHARS);

KodeWidget countLine;  // The count, or why it did not reach the radio.
int presses = 0;       // How many times the top button has been pressed.

void setup() {
  Kode.screen.show("BLE counter");
  countLine = Kode.screen.addText("Presses: 0");
  if (!Kode.ble.setName(BOARD_NAME) || !Kode.ble.setValue(COUNT_NAME, "0", 1)) {
    countLine.setText("No Bluetooth: %s", Kode.error());
  }
}

void loop() {
  if (Kode.button.wasPressed(KODE_BUTTON_TOP)) {
    presses++;
    String count = String(presses);
    if (Kode.ble.notify(COUNT_NAME, count.c_str(), count.length())) {
      countLine.setText("Presses: %d", presses);
    } else {
      countLine.setText("Not sent: %s", Kode.error());
    }
  }
}
