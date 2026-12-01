/* SPDX-License-Identifier: GPL-3.0-or-later */
// The screen says how many times this sketch has started. The count is kept in the board's
// settings, under the name SettingsStarts, across restarts.

const char *STARTS_KEY = "SettingsStarts";  // The setting's name.

void setup() {
  Kode.screen.show("Settings");
  KodeWidget startsLine = Kode.screen.addText("");
  int starts = String(Kode.setting.get(STARTS_KEY)).toInt() + 1;
  if (Kode.setting.set(STARTS_KEY, String(starts).c_str())) {
    startsLine.setText("Started %d times", starts);
  } else {
    startsLine.setText("Not kept: %s", Kode.error());
  }
}

void loop() {
}
