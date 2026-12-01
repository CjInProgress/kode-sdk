/* SPDX-License-Identifier: GPL-3.0-or-later */
// Joins the Wi-Fi network the board remembers and sends one line over UDP at each press of the
// top button. On the computer at UDP_HOST, `nc -u -l 4210` prints the lines as they come.

const char *UDP_HOST = "192.168.1.10";  // The computer the lines go to: put yours here.
const uint16_t UDP_PORT = 4210;         // The port it listens on.

KodeWidget sendLine;  // What happened to the last line.
int presses = 0;      // How many times the top button has been pressed.

void setup() {
  Kode.screen.show("UDP send");
  sendLine = Kode.screen.addText("Press the top button");
}

void loop() {
  if (Kode.button.wasPressed(KODE_BUTTON_TOP)) {
    presses++;
    String line = "Press " + String(presses) + " from the Kode Dot\n";
    if (!Kode.wifi.isConnected() && !Kode.wifi.connect()) {
      sendLine.setText("No network: %s", Kode.error());
    } else if (!Kode.udp.send(UDP_HOST, UDP_PORT, line.c_str(), line.length())) {
      sendLine.setText("Not sent: %s", Kode.error());
    } else {
      sendLine.setText("Sent press %d", presses);
    }
  }
}
