/* SPDX-License-Identifier: GPL-3.0-or-later */
// The top button records five seconds from the microphone into sd/recording.wav, and the
// bottom button plays it on the speaker; the screen says what it is doing. Needs a card.

const char *RECORDING_PATH = "sd/recording.wav";  // The file the recording goes to.
const uint32_t RECORD_MS = 5000;                   // How long one recording lasts.

KodeWidget stateLine;  // What the board is doing.

void setup() {
  Kode.screen.show("Recorder");
  Kode.screen.addText("Top: record   Bottom: play");
  stateLine = Kode.screen.addText("Ready");
}

void loop() {
  if (Kode.button.wasPressed(KODE_BUTTON_TOP)) {
    stateLine.setText("Recording...");
    if (Kode.audio.recordFile(RECORDING_PATH, RECORD_MS)) {
      stateLine.setText("Recorded");
    } else {
      stateLine.setText("Not recorded: %s", Kode.error());
    }
  }

  if (Kode.button.wasPressed(KODE_BUTTON_BOTTOM)) {
    stateLine.setText("Playing...");
    if (Kode.audio.play(RECORDING_PATH)) {
      stateLine.setText("Ready");
    } else {
      stateLine.setText("Not played: %s", Kode.error());
    }
  }
}
