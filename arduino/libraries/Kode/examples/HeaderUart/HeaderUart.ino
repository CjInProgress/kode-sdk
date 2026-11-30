/* SPDX-License-Identifier: GPL-3.0-or-later */
// A line every second on Serial1: out at the header's IO8, in at IO9.
// An adapter powered from J3's 3.3 V needs Kode.header.power3v3(true) in setup().

const uint32_t UART_BAUD = 115200;    // The line's speed, in bits per second.
const uint32_t UART_EVERY_MS = 1000;  // How often a line goes out.

int lines = 0;  // How many lines have gone out.

void setup() {
  Serial1.begin(UART_BAUD, SERIAL_8N1, EXP2, EXP1);
}

void loop() {
  lines++;
  Serial1.print("line ");
  Serial1.println(lines);
  delay(UART_EVERY_MS);
}
