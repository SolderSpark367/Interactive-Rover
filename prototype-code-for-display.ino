// ROVER - Hosyond 4" ESP32 touchscreen (prototype)
// - Makes its own Wi-Fi network. Join it on your phone, open http://192.168.4.1
// - Phone page has a joystick + sound buttons
// - Sends "M,<left>,<right>\n" to the Arduino Nano over serial
// - Draws an animated robot face and plays sounds on the speaker
//
// Libraries: TFT_eSPI (Bodmer). Board: ESP32 Dev Module (Arduino core 2.x or 3.x).
//
// !! CHECK AGAINST HOSYOND'S OWN DEMO / WIKI FOR YOUR EXACT BOARD !!
// TFT_eSPI needs a User_Setup. A typical one for this kind of 4" ST7796 board is:
//   #define ST7796_DRIVER
//   #define TFT_WIDTH 320
//   #define TFT_HEIGHT 480
//   #define TFT_MISO 12
//   #define TFT_MOSI 13
//   #define TFT_SCLK 14
//   #define TFT_CS   15
//   #define TFT_DC    2
//   #define TFT_RST  -1
//   #define SPI_FREQUENCY 40000000
// The backlight pin, speaker pin and a free GPIO for the Nano link are set below.
// Confirm all of them in the Hosyond documentation before powering up.

#include <WiFi.h>
#include <WebServer.h>
#include <TFT_eSPI.h>

// ---------- pins (VERIFY) ----------
const int BL_PIN   = 27;   // backlight
const int SPK_PIN  = 26;   // speaker amp input (DAC pin on these boards)
const int LINK_TX  = 22;   // free header pin -> Nano D2. Change if yours differs.

// ---------- Wi-Fi ----------
const char* AP_SSID = "RoverBot";
const char* AP_PASS = "rover1234";   // min 8 chars

TFT_eSPI tft = TFT_eSPI();
WebServer server(80);

// ---------- sound ----------
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  #define TONE_INIT() ledcAttach(SPK_PIN, 2000, 10)
  #define TONE(f)     ledcWriteTone(SPK_PIN, (f))
#else
  #define TONE_INIT() do { ledcSetup(0, 2000, 10); ledcAttachPin(SPK_PIN, 0); } while (0)
  #define TONE(f)     ledcWriteTone(0, (f))
#endif

struct Note { uint16_t freq; uint16_t ms; };   // freq 0 = rest, ms 0 = end
const Note M_STARTUP[] = {{523,120},{659,120},{784,120},{1047,260},{0,0}};
const Note M_BEEP[]    = {{880,100},{0,0}};
const Note M_HAPPY[]   = {{784,80},{988,80},{1319,160},{0,0}};
const Note M_SAD[]     = {{440,180},{392,180},{330,320},{0,0}};
const Note M_GO[]      = {{660,60},{880,80},{0,0}};
const Note* const SOUNDS[] = {M_BEEP, M_HAPPY, M_SAD, M_STARTUP};
const int NUM_SOUNDS = 4;

const Note* playing = nullptr;
int noteIdx = 0;
unsigned long noteEnd = 0;

void startMelody(const Note* m) {
  playing = m;
  noteIdx = 0;
  noteEnd = 0;
}

void updateSound() {
  if (!playing) return;
  if (millis() < noteEnd) return;
  const Note& n = playing[noteIdx];
  if (n.ms == 0) {
    TONE(0);
    playing = nullptr;
    return;
  }
  TONE(n.freq);
  noteEnd = millis() + n.ms;
  noteIdx++;
}

// ---------- face ----------
enum Expr { NEUTRAL, HAPPY, SURPRISED, SLEEPY };
const uint16_t BG = TFT_BLACK;
const uint16_t FG = 0x07FF;   // cyan

Expr curExpr = NEUTRAL;
int curLook = 0;
bool blinking = false;
unsigned long blinkEnd = 0, nextBlink = 0;
unsigned long happyUntil = 0;
bool faceDirty = true;

void drawFace(Expr e, int look, bool blink) {
  tft.fillScreen(BG);
  const int cy = 130;
  const int cxs[2] = {140, 340};
  for (int i = 0; i < 2; i++) {
    int cx = cxs[i] + look;
    if (blink || e == SLEEPY) {
      tft.fillRoundRect(cx - 45, cy - 4, 90, 8, 4, FG);
    } else if (e == SURPRISED) {
      tft.fillCircle(cx, cy, 55, FG);
      tft.fillCircle(cx + look / 2, cy, 18, BG);
    } else {
      tft.fillRoundRect(cx - 45, cy - 55, 90, 110, 25, FG);
      if (e == HAPPY) tft.fillCircle(cx, cy + 78, 66, BG);   // cuts a happy curve into the bottom
    }
  }
  // mouth
  const int mx = 240, my = 255;
  if (e == HAPPY) {
    for (int dx = -45; dx <= 45; dx++) tft.fillCircle(mx + dx, my + (dx * dx) / 90 - 10, 3, FG);
  } else if (e == SURPRISED) {
    tft.drawCircle(mx, my + 5, 14, FG);
    tft.drawCircle(mx, my + 5, 13, FG);
  } else if (e == SLEEPY) {
    tft.fillRoundRect(mx - 20, my, 40, 5, 2, FG);
  } else {
    tft.fillRoundRect(mx - 35, my, 70, 6, 3, FG);
  }
}

// ---------- drive ----------
int leftCmd = 0, rightCmd = 0;
unsigned long lastDriveMsg = 0, lastActivity = 0, lastSend = 0;
bool wasMoving = false;

void sendDrive() {
  Serial2.printf("M,%d,%d\n", leftCmd, rightCmd);
  lastSend = millis();
}

// ---------- web page ----------
const char PAGE[] PROGMEM = R"HTML(
<!doctype html><html><head>
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<title>Rover</title>
<style>
body{font-family:sans-serif;background:#111;color:#eee;text-align:center;margin:0;padding:12px;touch-action:none}
#pad{width:260px;height:260px;border-radius:50%;background:#222;border:3px solid #0cf;margin:16px auto;position:relative}
#knob{width:90px;height:90px;border-radius:50%;background:#0cf;position:absolute;left:85px;top:85px}
button{font-size:18px;margin:5px;padding:12px 16px;border-radius:10px;border:0;background:#0cf;color:#000}
</style></head><body>
<h2>Rover</h2>
<div id="pad"><div id="knob"></div></div>
<div>
<button onclick="snd(0)">Beep</button><button onclick="snd(1)">Happy</button>
<button onclick="snd(2)">Sad</button><button onclick="snd(3)">Song</button>
</div>
<script>
const pad=document.getElementById('pad'),knob=document.getElementById('knob');
let x=0,y=0,active=false;
function move(e){
  const r=pad.getBoundingClientRect(),R=r.width/2;
  let dx=(e.clientX-(r.left+R))/R, dy=(e.clientY-(r.top+R))/R;
  const m=Math.hypot(dx,dy); if(m>1){dx/=m;dy/=m;}
  x=dx; y=-dy;
  knob.style.left=(85+dx*85)+'px'; knob.style.top=(85+dy*85)+'px';
}
function end(){active=false;x=0;y=0;knob.style.left='85px';knob.style.top='85px';send();}
pad.addEventListener('pointerdown',e=>{active=true;pad.setPointerCapture(e.pointerId);move(e);});
pad.addEventListener('pointermove',e=>{if(active)move(e);});
pad.addEventListener('pointerup',end);
pad.addEventListener('pointercancel',end);
function send(){fetch('/d?x='+x.toFixed(2)+'&y='+y.toFixed(2)).catch(()=>{});}
setInterval(()=>{if(active)send();},100);
function snd(i){fetch('/s?id='+i).catch(()=>{});}
</script></body></html>
)HTML";

void handleRoot() { server.send_P(200, "text/html", PAGE); }

void handleDrive() {
  float x = server.arg("x").toFloat();
  float y = server.arg("y").toFloat();
  x = constrain(x, -1.0f, 1.0f);
  y = constrain(y, -1.0f, 1.0f);
  // simple tank mixing
  float l = y + x, r = y - x;
  float m = max(1.0f, max(fabsf(l), fabsf(r)));
  l /= m; r /= m;
  if (fabsf(l) < 0.12f) l = 0;      // small deadzone
  if (fabsf(r) < 0.12f) r = 0;
  leftCmd = (int)(l * 255);
  rightCmd = (int)(r * 255);
  lastDriveMsg = millis();
  sendDrive();
  server.send(200, "text/plain", "ok");
}

void handleSound() {
  int id = server.arg("id").toInt();
  if (id >= 0 && id < NUM_SOUNDS) {
    startMelody(SOUNDS[id]);
    happyUntil = millis() + 1500;
    lastActivity = millis();
  }
  server.send(200, "text/plain", "ok");
}

// ---------- face logic ----------
void updateFace() {
  bool moving = (leftCmd != 0 || rightCmd != 0);
  if (moving && !wasMoving) startMelody(M_GO);   // little chirp when starting to move
  if (moving) lastActivity = millis();
  wasMoving = moving;

  Expr e;
  int look = 0;
  if (moving) {
    e = HAPPY;
    int diff = rightCmd - leftCmd;               // positive = turning left, negative = turning right
    if (diff > 120) look = -25;
    else if (diff < -120) look = 25;
  } else if (millis() < happyUntil) {
    e = HAPPY;
  } else if (millis() - lastActivity > 20000) {
    e = SLEEPY;
  } else {
    e = NEUTRAL;
  }

  if (e != curExpr || look != curLook) {
    curExpr = e;
    curLook = look;
    faceDirty = true;
  }

  // blinking
  if (!blinking && millis() > nextBlink && (e == NEUTRAL || e == HAPPY)) {
    blinking = true;
    blinkEnd = millis() + 130;
    faceDirty = true;
  } else if (blinking && millis() > blinkEnd) {
    blinking = false;
    nextBlink = millis() + random(2500, 6000);
    faceDirty = true;
  }

  if (faceDirty) {
    drawFace(curExpr, curLook, blinking);
    faceDirty = false;
  }
}

void setup() {
  Serial.begin(115200);
  Serial2.begin(9600, SERIAL_8N1, -1, LINK_TX);   // TX only

  pinMode(BL_PIN, OUTPUT);
  digitalWrite(BL_PIN, HIGH);
  TONE_INIT();

  tft.init();
  tft.setRotation(1);   // landscape 480x320. Try 3 if the image is upside down.
  tft.fillScreen(BG);

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  Serial.print("AP IP: ");
  Serial.println(WiFi.softAPIP());

  server.on("/", handleRoot);
  server.on("/d", handleDrive);
  server.on("/s", handleSound);
  server.begin();

  lastActivity = millis();
  nextBlink = millis() + 3000;
  happyUntil = millis() + 2500;
  startMelody(M_STARTUP);
}

void loop() {
  server.handleClient();
  updateSound();
  updateFace();

  // failsafe: no drive messages from the phone -> stop
  if ((leftCmd != 0 || rightCmd != 0) && millis() - lastDriveMsg > 400) {
    leftCmd = rightCmd = 0;
    sendDrive();
  }
  // keep the Nano's watchdog fed while stopped
  if (millis() - lastSend > 200) sendDrive();

  // TODO: touchscreen buttons (pick sound / song) go here once the touch controller is confirmed.
  // On a capacitive panel this is usually an I2C chip (FT6336 etc.); on resistive it is an XPT2046.
}
