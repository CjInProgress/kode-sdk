/* SPDX-License-Identifier: GPL-3.0-or-later */
// The buttons' and the touch's events as they happen: the last one on the screen, and every one
// as a line in the board's log, by name.

const uint32_t IDLE_MS = 1000;  // How long loop() sleeps: the listener does the work.

KodeWidget lastLine;  // The last event's line.

void showEvent(const KodeEvent *e) {
  lastLine.setText(e->name);
  Kode.printf("event %s from \"%s\"", e->name, e->source);
}

void setup() {
  Kode.screen.show("Events");
  lastLine = Kode.screen.addText("Press a button or touch the glass");

  const char *events[] = {
    KODE_EVENT_BUTTON_UP_PRESSED, KODE_EVENT_BUTTON_DOWN_PRESSED, KODE_EVENT_BUTTON_LEFT_PRESSED,
    KODE_EVENT_BUTTON_RIGHT_PRESSED, KODE_EVENT_BUTTON_TOP_PRESSED, KODE_EVENT_BUTTON_TOP_HELD,
    KODE_EVENT_BUTTON_BOTTOM_PRESSED, KODE_EVENT_TOUCH_PRESSED, KODE_EVENT_TOUCH_RELEASED,
  };
  for (const char *name : events) {
    if (!Kode.event.addListener(name, showEvent)) {
      Kode.printf("No listener for %s: %s", name, Kode.error());
    }
  }
}

void loop() {
  delay(IDLE_MS);
}
