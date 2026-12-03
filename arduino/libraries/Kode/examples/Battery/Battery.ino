/* SPDX-License-Identifier: GPL-3.0-or-later */
// The battery's level, whether it is charging and its voltage, each on its own line of the screen.

const uint32_t LOOK_EVERY_MS = 1000;  // How often the battery is read.

KodeWidget levelLine;     // The level's line.
KodeWidget chargingLine;  // The charging line.
KodeWidget voltageLine;   // The voltage's line.
String shownLevel;        // What the level's line says.
String shownCharging;     // What the charging line says.
String shownVoltage;      // What the voltage's line says.

void showLine(KodeWidget line, String &shown, String text) {
  if (text != shown) {
    line.setText(text);
    shown = text;
  }
}

void setup() {
  Kode.screen.show("Battery");
  levelLine = Kode.screen.addText("");
  chargingLine = Kode.screen.addText("");
  voltageLine = Kode.screen.addText("");
}

void loop() {
  String level = "Level: " + String(Kode.battery.level()) + " %";
  String why = Kode.error();
  if (why.length() > 0) {
    level = "No battery reading: " + why;
  }
  showLine(levelLine, shownLevel, level);

  String charging = "Not charging";
  if (Kode.battery.isCharging()) {
    charging = "Charging";
  }
  showLine(chargingLine, shownCharging, charging);

  showLine(voltageLine, shownVoltage, "Voltage: " + String(Kode.battery.voltageMv()) + " mV");
  delay(LOOK_EVERY_MS);
}
