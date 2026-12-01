/* SPDX-License-Identifier: GPL-3.0-or-later */
// The local time on the screen, changed once a second, or "Time not set" while the board does
// not know the time.

const uint32_t LOOK_EVERY_MS = 100;        // How often the clock is read.
const char *NO_TIME_TEXT = "Time not set";  // What shows while the board does not know the time.

KodeWidget timeLine;   // The time, or NO_TIME_TEXT.
int shownSecond = -1;  // The second the screen shows; -1 while it shows NO_TIME_TEXT.

void setup() {
  Kode.screen.show("Clock");
  timeLine = Kode.screen.addText(NO_TIME_TEXT);
}

void loop() {
  KodeTime now;
  if (Kode.time.local(&now)) {
    if (now.second != shownSecond) {
      timeLine.setText("%02d:%02d:%02d", now.hour, now.minute, now.second);
      shownSecond = now.second;
    }
  } else if (shownSecond != -1) {
    timeLine.setText(NO_TIME_TEXT);
    shownSecond = -1;
  }
  delay(LOOK_EVERY_MS);
}
