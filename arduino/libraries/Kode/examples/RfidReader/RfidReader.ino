/* SPDX-License-Identifier: GPL-3.0-or-later */
// A screen with the last 125 kHz tag (EM4100) held to the Dot; each tag is answered with a tone.

const uint32_t TAG_WAIT_MS = 200;  // How long one look for a tag lasts.
const uint16_t TAG_TONE_HZ = 880;  // The tone a tag is answered with.
const uint32_t TAG_TONE_MS = 120;  // How long that tone sounds.

KodeWidget tagLine;  // The last tag's line.

void setup() {
  Kode.screen.show("RFID reader");
  tagLine = Kode.screen.addText("No tag yet");
}

void loop() {
  KodeTag tag = Kode.rfid.readId(TAG_WAIT_MS);
  if (tag.ok) {
    tagLine.setText("Tag %s", tag.id);
    Kode.audio.tone(TAG_TONE_HZ, TAG_TONE_MS);
  }
}
