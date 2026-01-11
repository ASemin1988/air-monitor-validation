#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <DHT.h>
#define RLOAD 10.0
#define RZERO 239.10
#define FW_VERSION "0.1.0"
#include <MQ135.h>

// ----------------- SETTINGS -----------------
#define DEBUG 0              // 1 = печать в Serial, 0 = без Serial (TX/RX не мигают)
const uint8_t ROT = 2;       // 180°
const uint32_t WARMUP_MS = 120000; // 2 минуты прогрева MQ

// Пины
#define DHTPIN 2
#define DHTTYPE DHT22
#define MQ_PIN A0

#define TFT_CS  10
#define TFT_DC   9
#define TFT_RST  8

// ----------------- OBJECTS -----------------
DHT dht(DHTPIN, DHTTYPE);
Adafruit_ST7735 tft = Adafruit_ST7735(TFT_CS, TFT_DC, TFT_RST);
MQ135 mq135(MQ_PIN);

// ----------------- UI -----------------
uint16_t W, H;
const uint16_t DARKGREY = 0x4208;
const int HEADER_H = 18;
const int X_LABEL  = 6;
const int X_VALUE  = 62;

int yTemp, yHum, yCO2, barY;

struct UIState {
  char temp[10] = "";
  char hum[10]  = "";
  char co2[10]  = "";
  char status[6] = "";
  int  barPct = -1;
};

UIState ui;

String cmdLine;

bool readCommand(String &out) {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\n') { out = cmdLine; cmdLine = ""; out.trim(); return out.length() > 0; }
    if (c != '\r') cmdLine += c;
  }
  return false;
}

void handleCommand(const String& line);
void cmdSOAK(uint32_t ms);

float lastT = NAN, lastH = NAN, lastPPM = NAN;
int   lastRaw = -1;
const char* lastStatus = "BOOT"; // "WARM"/"OK"/"WIRE"/"WARN"/"ALRM"

// ----------------- SMOOTHING -----------------
bool ppmInit = false;
float ppmSmooth = 0;
bool pctInit = false;
float pctSmooth = 0;

// ----------------- HELPERS -----------------
void drawHeader(const char* title) {
  tft.fillRect(0, 0, W, HEADER_H, ST77XX_BLUE);
  tft.setTextSize(1);
  tft.setTextColor(ST77XX_WHITE, ST77XX_BLUE);
  tft.setCursor(6, 5);
  tft.print(title);

  tft.fillRect(W - 44, 0, 44, HEADER_H, ST77XX_BLUE); // status area
}

void setStatusIfChanged(const char* txt, uint16_t color) {
  if (strcmp(ui.status, txt) == 0) return;
  strncpy(ui.status, txt, sizeof(ui.status) - 1);
  ui.status[sizeof(ui.status) - 1] = '\0';

  tft.fillRect(W - 44, 0, 44, HEADER_H, ST77XX_BLUE);
  tft.setTextSize(1);
  tft.setTextColor(color, ST77XX_BLUE);
  tft.setCursor(W - 40, 5);
  tft.print(txt);
}

void printValueIfChanged(int x, int y, uint8_t size, uint16_t color,
                         const char* newVal, char* oldBuf, size_t oldBufSize,
                         uint8_t padToLen) {
  if (strcmp(oldBuf, newVal) == 0) return;

  strncpy(oldBuf, newVal, oldBufSize - 1);
  oldBuf[oldBufSize - 1] = '\0';

  tft.setTextSize(size);
  tft.setTextColor(color, ST77XX_BLACK);
  tft.setCursor(x, y);
  tft.print(newVal);

  // добиваем пробелами хвосты
  int curLen = (int)strlen(newVal);
  for (int i = curLen; i < padToLen; i++) tft.print(' ');
}

int ppmToPercent(float ppm) {
  // индикатор по “комнатным” значениям
  // 400..2000 -> 0..100
  if (isnan(ppm) || ppm <= 0) return 0;
  ppm = constrain(ppm, 400.0, 2000.0);
  int p = (int)((ppm - 400.0) * 100.0 / 1600.0 + 0.5);
  return constrain(p, 0, 100);
}

void drawBarIfChanged(int percent, uint16_t color) {
  percent = constrain(percent, 0, 100);
  if (ui.barPct == percent) return;
  ui.barPct = percent;

  int barX = 52;
  int barW = W - 58;
  int innerW = barW - 2;

  tft.fillRect(barX + 1, barY + 1, innerW, 8, ST77XX_BLACK);
  int fillW = (innerW * percent) / 100;
  if (fillW > 0) tft.fillRect(barX + 1, barY + 1, fillW, 8, color);

  // % справа на строке Level
  tft.fillRect(W - 40, barY + 14, 40, 10, ST77XX_BLACK);
  tft.setTextSize(1);
  tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  tft.setCursor(W - 38, barY + 14);
  tft.print(percent);
  tft.print("%");
}

void drawStaticUI() {
  tft.fillScreen(ST77XX_BLACK);
  drawHeader("Air Monitor");

  // FIXED layout for 128x160
  yTemp = 28;
  yHum  = 72;
  yCO2  = 116;
  barY  = 138;

  tft.drawLine(0, HEADER_H, W, HEADER_H, DARKGREY);
  tft.drawLine(0, yHum - 10, W, yHum - 10, DARKGREY);
  tft.drawLine(0, yCO2 - 10, W, yCO2 - 10, DARKGREY);

  tft.setTextSize(1);
  tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  tft.setCursor(X_LABEL, yTemp); tft.print("Temp");
  tft.setCursor(X_LABEL, yHum);  tft.print("Hum");
  tft.setCursor(X_LABEL, yCO2);  tft.print("eCO2");

  tft.setTextColor(DARKGREY, ST77XX_BLACK);
  tft.setCursor(X_LABEL, yTemp + 18); tft.print("C");
  tft.setCursor(X_LABEL, yHum  + 18); tft.print("%");
  tft.setCursor(X_LABEL, yCO2  + 18); tft.print("ppm");

  tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  tft.setCursor(X_LABEL, barY + 14); tft.print("Level");
  tft.drawRect(52, barY, W - 58, 10, ST77XX_WHITE);

  setStatusIfChanged("WARM", ST77XX_CYAN);
  ui.barPct = -1;
}

float smoothExp(float prev, float x, float alpha) {
  return prev + alpha * (x - prev);
}

void cmdSOAK(uint32_t ms) {
  // минимальная защита от дурака
  if (ms < 1000) ms = 1000;
  if (ms > 120000) ms = 120000; // максимум 2 минуты

  uint32_t t0 = millis();
  uint32_t loops = 0;
  uint32_t dht_err = 0;
  uint32_t wire_bad = 0;

  int raw_min = 1023, raw_max = 0;
  long raw_sum = 0;

  while (millis() - t0 < ms) {
    float h = dht.readHumidity();
    float t = dht.readTemperature();

    int raw = analogRead(MQ_PIN);
    bool wb = (raw < 3 || raw > 1020);

    if (wb) wire_bad++;
    raw_min = min(raw_min, raw);
    raw_max = max(raw_max, raw);
    raw_sum += raw;

    if (isnan(t) || isnan(h)) dht_err++;

    loops++;

    // чтобы не забивать Serial, но оставаться отзывчивым:
    String line;
    if (readCommand(line)) handleCommand(line);
  }

  float raw_avg = loops ? (raw_sum / (float)loops) : 0.0;

  Serial.print("OK {\"ms\":");
  Serial.print(ms);
  Serial.print(",\"loops\":");
  Serial.print(loops);
  Serial.print(",\"dht_err\":");
  Serial.print(dht_err);
  Serial.print(",\"wire_bad\":");
  Serial.print(wire_bad);
  Serial.print(",\"raw_min\":");
  Serial.print(raw_min);
  Serial.print(",\"raw_max\":");
  Serial.print(raw_max);
  Serial.print(",\"raw_avg\":");
  Serial.print(raw_avg, 1);
  Serial.println("}");
}


void handleCommand(const String& line) {
  String cmd = line;
  cmd.toUpperCase();

  if (cmd == "PING") {
    Serial.println("OK PONG");
    return;
  }

  if (cmd == "INFO") {
    Serial.print("OK {\"board\":\"uno\",\"fw\":\"");
    Serial.print(FW_VERSION);
    Serial.println("\"}");
    return;
    }

  if (cmd == "READ") {
    Serial.print("OK {\"t\":");
    if (isnan(lastT)) Serial.print("null"); else Serial.print(lastT, 1);

    Serial.print(",\"h\":");
    if (isnan(lastH)) Serial.print("null"); else Serial.print(lastH, 1);

    Serial.print(",\"mq_raw\":");
    Serial.print(lastRaw);

    Serial.print(",\"eco2\":");
    if (isnan(lastPPM)) Serial.print("null"); else Serial.print((int)(lastPPM + 0.5f));

    Serial.print(",\"status\":\"");
    Serial.print(lastStatus);
    Serial.print("\"}");
    Serial.println();
    return;
  }

  if (cmd.startsWith("SOAK")) {
    // формат: "SOAK 60000"
    int sp = cmd.indexOf(' ');
    if (sp < 0) { Serial.println("ERR SOAK_ARG"); return; }
    uint32_t ms = (uint32_t)cmd.substring(sp + 1).toInt();
    cmdSOAK(ms);
    return;
  }

  Serial.println("ERR UNKNOWN");
}

// ----------------- SETUP/LOOP -----------------
uint32_t startMs = 0;

void setup() {
  Serial.begin(115200);
  dht.begin();
  pinMode(MQ_PIN, INPUT);
  delay(1500);

  tft.initR(INITR_BLACKTAB);
  tft.setRotation(ROT);
  W = tft.width();
  H = tft.height();

  startMs = millis();
  drawStaticUI();
}

void loop() {

  float h = dht.readHumidity();
  float t = dht.readTemperature();

  // сырой A0 для детекта обрыва/плохого контакта
  int raw = analogRead(MQ_PIN);
  bool wireBad = (raw < 3 || raw > 1020); // A0 плавает/в край

  float ppm = NAN;
  if (!wireBad) {
    if (!isnan(t) && !isnan(h)) ppm = mq135.getCorrectedPPM(t, h);
    else                        ppm = mq135.getPPM();
  }

  // WARMUP статус
  bool warm = (millis() - startMs) < WARMUP_MS;

  uint16_t stColor = ST77XX_GREEN;
  const char* stText = "OK";

  if (wireBad) {
    stColor = ST77XX_RED;
    stText = "WIRE";
  } else if (warm) {
    stColor = ST77XX_CYAN;
    stText = "WARM";
  } else if (!isnan(ppm)) {
    if (ppm >= 1000) { stColor = ST77XX_YELLOW; stText = "WARN"; }
    if (ppm >= 2000) { stColor = ST77XX_RED;    stText = "ALRM"; }
  }

  setStatusIfChanged(stText, stColor);

  // Сглаживание ppm и процентов (чтобы не прыгало)
  float ppmShow = ppm;
  if (!isnan(ppmShow) && !wireBad) {
    if (!ppmInit) { ppmSmooth = ppmShow; ppmInit = true; }
    else ppmSmooth = smoothExp(ppmSmooth, ppmShow, 0.20f); // alpha=0.20
    ppmShow = ppmSmooth;
  }

  int pct = ppmToPercent(ppmShow);
  if (!pctInit) { pctSmooth = pct; pctInit = true; }
  else pctSmooth = smoothExp(pctSmooth, pct, 0.25f);
  int pctShow = (int)(pctSmooth + 0.5f);

  // строки значений
  char bufT[10], bufH[10], bufC[10];

  if (isnan(t)) strcpy(bufT, "ERR");
  else dtostrf(t, 4, 1, bufT);

  if (isnan(h)) strcpy(bufH, "ERR");
  else dtostrf(h, 4, 1, bufH);

  if (wireBad) {
    strcpy(bufC, "---");
  } else if (isnan(ppmShow) || ppmShow < 0) {
    strcpy(bufC, "ERR");
  } else {
    int ip = (int)(ppmShow + 0.5f);
    snprintf(bufC, sizeof(bufC), "%d", ip);
  }

  // обновляем только если поменялось
  printValueIfChanged(X_VALUE, yTemp - 2, 2, ST77XX_WHITE, bufT, ui.temp, sizeof(ui.temp), 6);
  printValueIfChanged(X_VALUE, yHum  - 2, 2, ST77XX_WHITE, bufH, ui.hum,  sizeof(ui.hum),  6);
  printValueIfChanged(X_VALUE, yCO2  - 2, 2, ST77XX_WHITE, bufC, ui.co2,  sizeof(ui.co2),  6);

  drawBarIfChanged(pctShow, stColor);

  lastT = t;
  lastH = h;
  lastRaw = raw;
  lastPPM = ppmShow;      // то, что ты показываешь на экране
  lastStatus = stText;

#if DEBUG
  Serial.print("raw="); Serial.print(raw);
  Serial.print(" T="); Serial.print(t, 1);
  Serial.print(" H="); Serial.print(h, 1);
  Serial.print(" eCO2~="); Serial.println(ppm);
#endif

  uint32_t t0 = millis();
  String line;
  while (millis() - t0 < 800) {
    if (readCommand(line)) handleCommand(line);
  }
}
