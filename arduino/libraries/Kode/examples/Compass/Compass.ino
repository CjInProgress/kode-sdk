/* SPDX-License-Identifier: GPL-3.0-or-later */
// The direction the Dot's top points, in degrees from north, on the screen. Until the compass
// is calibrated the screen says so; the top button starts the calibration, which guides you.

const uint32_t HEADING_EVERY_MS = 250;  // How often the heading is read.

KodeWidget headingValue;     // The heading, in big figures.
KodeWidget statusLine;       // Why there is no heading, or nothing.
String shownHeading = "--";  // What the heading shows.
String shownStatus = "";     // What the status line shows.

void change(KodeWidget widget, String &shown, const String &text) {
  if (text != shown) {
    widget.setText(text);
    shown = text;
  }
}

void setup() {
  Kode.screen.show("Compass");
  headingValue = Kode.screen.addValue("--", "degrees");
  statusLine = Kode.screen.addText("");
}

void loop() {
  if (Kode.button.wasPressed(KODE_BUTTON_TOP)) {
    if (!Kode.mag.calibrate()) {
      Kode.printf("No calibration: %s", Kode.error());
    }
  }

  float heading = Kode.mag.heading();
  String why = Kode.error();
  if (!isnan(heading)) {
    change(headingValue, shownHeading, String((int)heading));
    change(statusLine, shownStatus, "");
  } else {
    if (!Kode.mag.isCalibrated()) {
      why = "Not calibrated: press the top button";
    }
    change(headingValue, shownHeading, "--");
    change(statusLine, shownStatus, why);
  }
  delay(HEADING_EVERY_MS);
}
