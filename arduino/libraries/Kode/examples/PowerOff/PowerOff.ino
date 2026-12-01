/* SPDX-License-Identifier: GPL-3.0-or-later */
// The screen says whether the USB cable is in. A press of the top button switches the board off,
// and only the bottom button wakes it; on a cable the board stays on and the screen says why.

const uint32_t LOOK_EVERY_MS = 100;  // How often the cable and the button are looked at.

KodeWidget cableLine;  // Whether the cable is in.
KodeWidget whyLine;    // Why the board did not switch off.
String shownCable;     // What the cable's line says.

void setup() {
  Kode.screen.show("Power off");
  cableLine = Kode.screen.addText("");
  Kode.screen.addText("Press the top button to switch off");
  whyLine = Kode.screen.addText("");
}

void loop() {
  String cable = "Cable out";
  if (Kode.power.isUsbConnected()) {
    cable = "Cable in";
  }
  if (cable != shownCable) {
    cableLine.setText(cable);
    shownCable = cable;
  }

  if (Kode.button.wasPressed(KODE_BUTTON_TOP)) {
    if (!Kode.power.off()) {
      whyLine.setText("Still on: %s", Kode.error());
    }
  }
  delay(LOOK_EVERY_MS);
}
