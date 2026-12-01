/* SPDX-License-Identifier: GPL-3.0-or-later */
// On the public broker broker.hivemq.com, a message on LED_TOPIC ("red", "green", "blue" or
// "off") sets the LED, and the top button publishes a line on PRESS_TOPIC. Anyone can send.

const char *BROKER = "mqtt://broker.hivemq.com";    // The broker, open to everyone.
const char *LED_TOPIC = "kodedot/example/led";      // Messages here set the LED.
const char *PRESS_TOPIC = "kodedot/example/press";  // The button's lines go here.

KodeWidget stateLine;  // The connection, or why there is none.

void onLedMessage(const KodeEvent *e) {
  String color = e->text;
  if (color == "red") {
    Kode.led.setColor(KODE_RED);
  } else if (color == "green") {
    Kode.led.setColor(KODE_PURE_GREEN);
  } else if (color == "blue") {
    Kode.led.setColor(KODE_PURE_BLUE);
  } else if (color == "off") {
    Kode.led.off();
  }
}

void setup() {
  Kode.screen.show("MQTT LED");
  stateLine = Kode.screen.addText("Joining...");
  Kode.event.addListener(KODE_EVENT_MQTT_MESSAGE, onLedMessage);
  if (!Kode.wifi.connect() || !Kode.mqtt.connect(BROKER) || !Kode.mqtt.subscribe(LED_TOPIC)) {
    stateLine.setText("Offline: %s", Kode.error());
  } else {
    stateLine.setText("Connected: press the top button");
  }
}

void loop() {
  if (Kode.button.wasPressed(KODE_BUTTON_TOP)) {
    if (!Kode.mqtt.publish(PRESS_TOPIC, "The top button was pressed")) {
      stateLine.setText("Not sent: %s", Kode.error());
    }
  }
}
