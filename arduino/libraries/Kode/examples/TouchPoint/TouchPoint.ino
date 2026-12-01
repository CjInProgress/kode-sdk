/* SPDX-License-Identifier: GPL-3.0-or-later */
// Where the finger is on the glass, in pixels from the top-left corner, or "No finger".

const uint32_t LOOK_EVERY_MS = 20;  // How often the glass is read.

KodeWidget pointLine;  // The finger's point, or "No finger".
String shownPoint;     // What the point's line says.

void setup() {
  Kode.screen.show("Touch point");
  pointLine = Kode.screen.addText("");
}

void loop() {
  int16_t x = 0;
  int16_t y = 0;
  String point = "No finger";
  if (Kode.touch.read(&x, &y)) {
    point = "x " + String(x) + ", y " + String(y);
  }
  if (point != shownPoint) {
    pointLine.setText(point);
    shownPoint = point;
  }
  delay(LOOK_EVERY_MS);
}
