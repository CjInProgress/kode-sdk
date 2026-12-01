/* SPDX-License-Identifier: GPL-3.0-or-later */
// The Wi-Fi networks in range, strongest first, with their signal, in the board's log; the
// screen counts them. A sweep covers both bands and the sketch waits for it, then rests.

const uint32_t SCAN_EVERY_MS = 30000;  // The pause between two sweeps.

KodeWifiNetwork networks[KODE_WIFI_SCAN_MAX];  // What the last sweep found.
KodeWidget countLine;                          // How many the last sweep found.

void setup() {
  Kode.screen.show("Wi-Fi scan");
  countLine = Kode.screen.addText("Looking...");
}

void loop() {
  int found = Kode.wifi.scan(networks, KODE_WIFI_SCAN_MAX);
  if (found < 0) {
    countLine.setText("No sweep: %s", Kode.error());
  } else {
    countLine.setText("%d networks", found);
    for (int i = 0; i < found; i++) {
      const char *name = networks[i].ssid;
      if (name[0] == '\0') {
        name = "(hidden)";
      }
      Kode.printf("%s, %d dBm, channel %d", name, networks[i].rssi, networks[i].channel);
    }
  }
  delay(SCAN_EVERY_MS);
}
