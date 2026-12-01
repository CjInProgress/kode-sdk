/* SPDX-License-Identifier: GPL-3.0-or-later */
// The board's own id, its serial, on the screen and as a line in the board's log.

void setup() {
  Kode.screen.show("Device id");
  const char *id = Kode.device.id();
  if (strlen(id) > 0) {
    Kode.screen.addText(id);
    Kode.printf("device id %s", id);
  } else {
    KodeWidget whyLine = Kode.screen.addText("");
    whyLine.setText("No id: %s", Kode.error());
  }
}

void loop() {
}
