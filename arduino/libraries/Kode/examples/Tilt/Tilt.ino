/* SPDX-License-Identifier: GPL-3.0-or-later */
// Gravity's pull on the board's three axes, in g, on the screen five times a second.
// Flat on a table z reads about 1; x points to the glass's left, y to its bottom.

const uint32_t TILT_EVERY_MS = 200;  // How often the axes are read.

KodeWidget xLine;  // The x axis's line.
KodeWidget yLine;  // The y axis's line.
KodeWidget zLine;  // The z axis's line.

void setup() {
  Kode.screen.show("Tilt");
  xLine = Kode.screen.addText("x: --");
  yLine = Kode.screen.addText("y: --");
  zLine = Kode.screen.addText("z: --");
}

void loop() {
  KodeImu imu = Kode.imu.read();
  if (isnan(imu.accel_x)) {
    Kode.printf("No reading: %s", Kode.error());
  } else {
    xLine.setText("x: %.2f g", imu.accel_x);
    yLine.setText("y: %.2f g", imu.accel_y);
    zLine.setText("z: %.2f g", imu.accel_z);
  }
  delay(TILT_EVERY_MS);
}
