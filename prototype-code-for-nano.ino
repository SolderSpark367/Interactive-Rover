// ROVER - Arduino Nano motor controller (prototype)
// Receives "M,<left>,<right>\n" from the Hosyond ESP32 (values -255..255)
// and drives two TT motors through an L298N.
//
// Wiring (Nano -> L298N):
//   D5 -> ENA   D7 -> IN1   D8 -> IN2    (left motor)
//   D6 -> ENB   D9 -> IN3   D10 -> IN4   (right motor)
//   Remove the ENA/ENB jumpers on the L298N so PWM controls speed.
// Link from ESP32:
//   ESP32 TX pin -> Nano D2 (software RX)
//   ESP32 GND    -> Nano GND  (common ground is required)
// If a side spins the wrong way, swap that motor's two wires.

#include <SoftwareSerial.h>

SoftwareSerial link(2, 3);  // RX = D2, TX = D3 (TX unused)

const uint8_t ENA = 5, IN1 = 7, IN2 = 8;
const uint8_t ENB = 6, IN3 = 9, IN4 = 10;

const int MIN_PWM = 70;                  // below this TT motors just hum; raise if they stall
const unsigned long TIMEOUT_MS = 500;    // stop if no command arrives for this long

unsigned long lastCmd = 0;
char buf[24];
uint8_t len = 0;

void setMotor(int speed, uint8_t en, uint8_t a, uint8_t b) {
  speed = constrain(speed, -255, 255);
  if (speed == 0) {
    digitalWrite(a, LOW);
    digitalWrite(b, LOW);
    analogWrite(en, 0);
    return;
  }
  bool fwd = speed > 0;
  digitalWrite(a, fwd ? HIGH : LOW);
  digitalWrite(b, fwd ? LOW : HIGH);
  int pwm = map(abs(speed), 1, 255, MIN_PWM, 255);
  analogWrite(en, pwm);
}

void stopAll() {
  setMotor(0, ENA, IN1, IN2);
  setMotor(0, ENB, IN3, IN4);
}

void handleLine() {
  int l, r;
  if (sscanf(buf, "M,%d,%d", &l, &r) == 2) {
    setMotor(l, ENA, IN1, IN2);
    setMotor(r, ENB, IN3, IN4);
    lastCmd = millis();
  }
}

void setup() {
  pinMode(ENA, OUTPUT); pinMode(IN1, OUTPUT); pinMode(IN2, OUTPUT);
  pinMode(ENB, OUTPUT); pinMode(IN3, OUTPUT); pinMode(IN4, OUTPUT);
  stopAll();
  link.begin(9600);
  Serial.begin(115200);  // debug over USB
  Serial.println(F("Rover Nano ready"));
}

void loop() {
  while (link.available()) {
    char c = link.read();
    if (c == '\n') {
      buf[len] = 0;
      handleLine();
      len = 0;
    } else if (c != '\r' && len < sizeof(buf) - 1) {
      buf[len++] = c;
    }
  }

  // Failsafe: lost Wi-Fi / phone / ESP32 -> stop
  if (millis() - lastCmd > TIMEOUT_MS) stopAll();
}
