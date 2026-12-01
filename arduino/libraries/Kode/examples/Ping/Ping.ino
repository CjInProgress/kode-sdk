/* SPDX-License-Identifier: GPL-3.0-or-later */
// Joins the Wi-Fi network the board remembers, finds google.com's address and pings it every
// five seconds, with the time each echo took in the board's log.

const char *PING_HOST = "google.com";  // The host that is pinged.
const uint32_t PING_EVERY_MS = 5000;   // The pause between two pings.

void setup() {
}

void loop() {
  uint32_t address = 0;
  if (!Kode.wifi.isConnected() && !Kode.wifi.connect()) {
    Kode.printf("No network: %s", Kode.error());
  } else if (!Kode.net.resolve(PING_HOST, &address)) {
    Kode.printf("No address: %s", Kode.error());
  } else {
    String dotted = IPAddress(address).toString();
    KodeNetPing ping = Kode.net.ping(dotted.c_str(), 1);
    if (!ping.ok) {
      Kode.printf("No ping: %s", Kode.error());
    } else if (ping.received == 0) {
      Kode.printf("%s (%s): no answer", PING_HOST, dotted);
    } else {
      Kode.printf("%s (%s): %lu ms", PING_HOST, dotted, ping.avg_ms);
    }
  }
  delay(PING_EVERY_MS);
}
