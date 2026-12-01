/* SPDX-License-Identifier: GPL-3.0-or-later */
// Learns the next infrared code a remote sends at the Dot and says so on the screen; then each
// press of the top button sends that code back out, so the Dot works the remote's device.

const uint32_t LISTEN_MS = 1000;  // How long one listen for a remote lasts.

const KodeIrRaw *code = nullptr;  // The code learned, kept until the next raw read; none yet.
KodeWidget codeLine;              // Whether a code is learned.
KodeWidget sendLine;              // What happened to the last send.
int sends = 0;                    // How many times the code has gone out.

void setup() {
  Kode.screen.show("IR repeat");
  codeLine = Kode.screen.addText("Point a remote at the Dot and press a key");
  sendLine = Kode.screen.addText("");
}

void loop() {
  if (code == nullptr) {
    const KodeIrRaw *heard = Kode.ir.receiveRaw(LISTEN_MS);
    if (heard->count > 0) {
      code = heard;
      codeLine.setText("Learned a code: press the top button to send it");
    }
    Kode.button.wasPressed(KODE_BUTTON_TOP);  // A press before a code is learned does nothing.
  } else if (Kode.button.wasPressed(KODE_BUTTON_TOP)) {
    if (Kode.ir.sendRaw(code->us, code->count, code->carrier_hz)) {
      sends++;
      sendLine.setText("Sent %d times", sends);
    } else {
      sendLine.setText("Not sent: %s", Kode.error());
    }
  }
}
