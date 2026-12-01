/* SPDX-License-Identifier: GPL-3.0-or-later */
// Each press of the top button adds a line to sd/presses.txt on the card, and the screen says
// how many bytes the file holds; with no card, it says why.

const char *FILE_PATH = "sd/presses.txt";  // The file the lines go to.

KodeWidget sizeLine;  // The file's size, or why it could not be read.
int presses = 0;      // How many times the top button has been pressed.

void showSize() {
  KodeFileStatus file = Kode.file.status(FILE_PATH);
  String why = Kode.error();
  if (why.length() > 0) {
    sizeLine.setText("No file: %s", why);
  } else {
    sizeLine.setText("The file holds " + String(file.size) + " bytes");
  }
}

void setup() {
  Kode.screen.show("Files");
  Kode.screen.addText("Press the top button to add a line");
  sizeLine = Kode.screen.addText("");
  showSize();
}

void loop() {
  if (Kode.button.wasPressed(KODE_BUTTON_TOP)) {
    presses++;
    String line = "press " + String(presses) + "\n";
    if (Kode.file.append(FILE_PATH, line.c_str())) {
      showSize();
    } else {
      sizeLine.setText("Not written: %s", Kode.error());
    }
  }
}
