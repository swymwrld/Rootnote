// Plant_Stream: Standalone Rootnote Wi-Fi + WebSocket + QR OLED + USB Serial Bio-Signal Instrument
//
// Features:
//   - Strict 25 Hz (40 ms) plant bio-potential + charge-balanced AC conductance sensing on Core 1
//   - Connects to Wi-Fi (and advertises http://rootnote.local via mDNS)
//   - Serves the offline-ready Rootnote web app (gzipped in flash) + direct site SVG QR + 25 Hz WebSockets
//   - Guests on local Wi-Fi scan the single QR -> tap Listen -> hear on phone/headphones/BT speaker
//   - Enclosure push button (D27 <-> GND) or built-in BOOT button toggles OLED between: [Live Wave] <-> [Site QR]
//
// Wiring:
//   Plant Leaf Clip -> D32 (ADC1_CH4, Wi-Fi compatible)
//   Reference Clip  -> D25 (DAC1 ~1.1 V bias + balanced AC probe)
//   OLED VCC        -> 3V3
//   OLED GND        -> GND
//   OLED SDA        -> D21
//   OLED SCK/SCL    -> D22

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WebSocketsServer.h>
#include <qrcode.h>
#include "web_app.h"

#define PIN1         32      // ADC1 (Wi-Fi compatible, permanently ADC)
#define BIAS1        25      // DAC1 (permanently DAC)
#define BIAS_LEVEL   85      // ~1.1 V
#define BIAS_HI      110     // +0.32 V balanced AC probe high
#define BIAS_LO      60      // -0.32 V balanced AC probe low (zero net DC polarization)
#define READS        40      // 40 * 500 us = EXACTLY 20,000 us (one full 50 Hz mains cycle)
#define SUB          3       // 120 ADC samples averaged per 20 ms cycle
#define BOOT_BTN     0       // Built-in ESP32 DevKit BOOT button toggles OLED QR view
#define DISP_BTN     27      // External enclosure push button (wire D27 <-> GND) toggles OLED view

#define OLED_SDA     21
#define OLED_SCL     22
#define OLED_W       128
#define OLED_H       64

// Default Wi-Fi credentials (set yours before flashing, or change live from the QR/Wi-Fi modal)
static const char *DEFAULT_WIFI_SSID = "YOUR_WIFI_SSID";
static const char *DEFAULT_WIFI_PASS = "YOUR_WIFI_PASSWORD";

static inline void waitUntil(unsigned long t) { while ((long)(micros() - t) < 0) { } }

// ---------------- Shared live telemetry between Core 1 (ADC) and Core 0 (OLED + Wi-Fi/WS)
portMUX_TYPE dataMux = portMUX_INITIALIZER_UNLOCKED;
float    sharedRawMv = 0.0f;
float    sharedWaveMv = 0.0f;
float    sharedCond = 0.0f;
bool     sharedConnected = false;
float    waveRing[OLED_W];
uint8_t  waveIdx = 0;
bool     waveReady = false;
char     sharedLine[72] = "";
uint32_t sharedSeq = 0;

volatile uint8_t  sharedClients = 0;
volatile bool     sharedStaOk = false;
char              sharedStaIp[24] = "";
char              sharedStaSsid[36] = "";

// ---------------- Compact 5x7 font (ASCII 32..95)
static const uint8_t FONT5X7[][5] = {
  {0x00,0x00,0x00,0x00,0x00}, // ' ' 32
  {0x00,0x00,0x5F,0x00,0x00}, // '!' 33
  {0x00,0x07,0x00,0x07,0x00}, // '"' 34
  {0x14,0x7F,0x14,0x7F,0x14}, // '#' 35
  {0x24,0x2A,0x7F,0x2A,0x12}, // '$' 36
  {0x23,0x13,0x08,0x64,0x62}, // '%' 37
  {0x36,0x49,0x55,0x22,0x50}, // '&' 38
  {0x00,0x05,0x03,0x00,0x00}, // ''' 39
  {0x00,0x1C,0x22,0x41,0x00}, // '(' 40
  {0x00,0x41,0x22,0x1C,0x00}, // ')' 41
  {0x14,0x08,0x3E,0x08,0x14}, // '*' 42
  {0x08,0x08,0x3E,0x08,0x08}, // '+' 43
  {0x00,0x50,0x30,0x00,0x00}, // ',' 44
  {0x08,0x08,0x08,0x08,0x08}, // '-' 45
  {0x00,0x60,0x60,0x00,0x00}, // '.' 46
  {0x20,0x10,0x08,0x04,0x02}, // '/' 47
  {0x3E,0x51,0x49,0x45,0x3E}, // '0' 48
  {0x00,0x42,0x7F,0x40,0x00}, // '1' 49
  {0x42,0x61,0x51,0x49,0x46}, // '2' 50
  {0x21,0x41,0x45,0x4B,0x31}, // '3' 51
  {0x18,0x14,0x12,0x7F,0x10}, // '4' 52
  {0x27,0x45,0x45,0x45,0x39}, // '5' 53
  {0x3C,0x4A,0x49,0x49,0x30}, // '6' 54
  {0x01,0x71,0x09,0x05,0x03}, // '7' 55
  {0x36,0x49,0x49,0x49,0x36}, // '8' 56
  {0x06,0x49,0x49,0x29,0x1E}, // '9' 57
  {0x00,0x36,0x36,0x00,0x00}, // ':' 58
  {0x00,0x56,0x36,0x00,0x00}, // ';' 59
  {0x08,0x14,0x22,0x41,0x00}, // '<' 60
  {0x14,0x14,0x14,0x14,0x14}, // '=' 61
  {0x00,0x41,0x22,0x14,0x08}, // '>' 62
  {0x02,0x01,0x51,0x09,0x06}, // '?' 63
  {0x32,0x49,0x79,0x41,0x3E}, // '@' 64
  {0x7E,0x11,0x11,0x11,0x7E}, // 'A' 65
  {0x7F,0x49,0x49,0x49,0x36}, // 'B' 66
  {0x3E,0x41,0x41,0x41,0x22}, // 'C' 67
  {0x7F,0x41,0x41,0x22,0x1C}, // 'D' 68
  {0x7F,0x49,0x49,0x49,0x41}, // 'E' 69
  {0x7F,0x09,0x09,0x09,0x01}, // 'F' 70
  {0x3E,0x41,0x49,0x49,0x7A}, // 'G' 71
  {0x7F,0x08,0x08,0x08,0x7F}, // 'H' 72
  {0x00,0x41,0x7F,0x41,0x00}, // 'I' 73
  {0x20,0x40,0x41,0x3F,0x01}, // 'J' 74
  {0x7F,0x08,0x14,0x22,0x41}, // 'K' 75
  {0x7F,0x40,0x40,0x40,0x40}, // 'L' 76
  {0x7F,0x02,0x0C,0x02,0x7F}, // 'M' 77
  {0x7F,0x04,0x08,0x10,0x7F}, // 'N' 78
  {0x3E,0x41,0x41,0x41,0x3E}, // 'O' 79
  {0x7F,0x09,0x09,0x09,0x06}, // 'P' 80
  {0x3E,0x41,0x51,0x21,0x5E}, // 'Q' 81
  {0x7F,0x09,0x19,0x29,0x46}, // 'R' 82
  {0x46,0x49,0x49,0x49,0x31}, // 'S' 83
  {0x01,0x01,0x7F,0x01,0x01}, // 'T' 84
  {0x3F,0x40,0x40,0x40,0x3F}, // 'U' 85
  {0x1F,0x20,0x40,0x20,0x1F}, // 'V' 86
  {0x3F,0x40,0x38,0x40,0x3F}, // 'W' 87
  {0x63,0x14,0x08,0x14,0x63}, // 'X' 88
  {0x07,0x08,0x70,0x08,0x07}, // 'Y' 89
  {0x61,0x51,0x49,0x45,0x43}, // 'Z' 90
  {0x00,0x7F,0x41,0x41,0x00}, // '[' 91
  {0x02,0x04,0x08,0x10,0x20}, // '\' 92
  {0x00,0x41,0x41,0x7F,0x00}, // ']' 93
  {0x04,0x02,0x01,0x02,0x04}, // '^' 94
  {0x40,0x40,0x40,0x40,0x40}  // '_' 95
};

static uint8_t oledBuf[OLED_W * (OLED_H / 8)];
static uint8_t oledAddr = 0;

static void oledCmd(uint8_t cmd) {
  Wire.beginTransmission(oledAddr);
  Wire.write(0x00);
  Wire.write(cmd);
  Wire.endTransmission();
}

static bool oledProbeAndInit() {
  uint8_t addrs[2] = { 0x3C, 0x3D };
  for (int i = 0; i < 2; i++) {
    Wire.beginTransmission(addrs[i]);
    if (Wire.endTransmission() == 0) {
      oledAddr = addrs[i];
      static const uint8_t initSeq[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40,
        0x8D, 0x14, 0x20, 0x02, 0xA1, 0xC8, 0xDA, 0x12,
        0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0x2E, 0xAF
      };
      for (uint8_t c : initSeq) oledCmd(c);
      return true;
    }
  }
  return false;
}

static inline void fbSetPixel(int x, int y, bool on = true) {
  if (x < 0 || x >= OLED_W || y < 0 || y >= OLED_H) return;
  uint16_t idx = x + (y >> 3) * OLED_W;
  uint8_t mask = 1 << (y & 7);
  if (on) oledBuf[idx] |= mask; else oledBuf[idx] &= ~mask;
}

static void fbFillRect(int x, int y, int w, int h, bool on = true) {
  for (int yy = y; yy < y + h; yy++)
    for (int xx = x; xx < x + w; xx++) fbSetPixel(xx, yy, on);
}

static void fbDrawChar(int x, int y, char ch, bool on = true) {
  if (ch >= 'a' && ch <= 'z') ch -= 32;
  if (ch < 32 || ch > 95) ch = ' ';
  const uint8_t *col = FONT5X7[ch - 32];
  for (int c = 0; c < 5; c++) {
    uint8_t bits = col[c];
    for (int r = 0; r < 7; r++) {
      if (bits & (1 << r)) fbSetPixel(x + c, y + r, on);
    }
  }
}

static void fbDrawText(int x, int y, const char *s, bool on = true) {
  while (*s && x < OLED_W) {
    fbDrawChar(x, y, *s++, on);
    x += 6;
  }
}

static int qrOledX = 2, qrOledY = 2;
static void onQrOled(esp_qrcode_handle_t qr) {
  int sz = esp_qrcode_get_size(qr);
  int scale = sz <= 25 ? 2 : 1;
  int box = sz * scale + 8;
  fbFillRect(qrOledX, qrOledY, box, box, true);
  for (int y = 0; y < sz; y++) {
    for (int x = 0; x < sz; x++) {
      if (esp_qrcode_get_module(qr, x, y)) {
        fbFillRect(qrOledX + 4 + x * scale, qrOledY + 4 + y * scale, scale, scale, false);
      }
    }
  }
}

static void fbDrawQR(int x0, int y0, const char *payload) {
  qrOledX = x0; qrOledY = y0;
  esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
  cfg.display_func = onQrOled;
  cfg.max_qrcode_version = 4;
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_LOW;
  esp_qrcode_generate(&cfg, payload);
}

static bool oledFlush() {
  for (uint8_t p = 0; p < 8; p++) {
    Wire.beginTransmission(oledAddr);
    Wire.write(0x00);
    Wire.write(0xB0 + p);
    Wire.write(0x00);
    Wire.write(0x10);
    if (Wire.endTransmission() != 0) return false;

    for (uint8_t off = 0; off < OLED_W; off += 32) {
      Wire.beginTransmission(oledAddr);
      Wire.write(0x40);
      Wire.write(&oledBuf[p * OLED_W + off], 32);
      if (Wire.endTransmission() != 0) return false;
    }
  }
  return true;
}

// ---------------- Networking (MakersAsylum Wi-Fi STA + mDNS + WebServer + WebSocket)
WebServer        server(80);
WebSocketsServer webSocket(81);
Preferences      prefs;

static String getAppUrl() {
  if (sharedStaOk && sharedStaIp[0]) {
    return String("http://") + sharedStaIp;
  }
  return "http://rootnote.local";
}

static String qrSvgOut;
static void onQrSvg(esp_qrcode_handle_t qr) {
  int sz = esp_qrcode_get_size(qr), margin = 2, total = sz + margin * 2;
  qrSvgOut = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 " + String(total) + " " + String(total) + "\" shape-rendering=\"crispEdges\">";
  qrSvgOut += "<rect width=\"100%\" height=\"100%\" fill=\"#ffffff\"/><path fill=\"#080a09\" d=\"";
  for (int y = 0; y < sz; y++) {
    for (int x = 0; x < sz; x++) {
      if (esp_qrcode_get_module(qr, x, y)) {
        qrSvgOut += "M" + String(x + margin) + "," + String(y + margin) + "h1v1h-1z";
      }
    }
  }
  qrSvgOut += "\"/></svg>";
}

static String buildQrSvg(const char *payload) {
  qrSvgOut = "";
  esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
  cfg.display_func = onQrSvg;
  cfg.max_qrcode_version = 6;
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_LOW;
  esp_qrcode_generate(&cfg, payload);
  return qrSvgOut;
}

static void sendCors() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET,POST,OPTIONS");
}

static void handleRoot() {
  sendCors();
  server.sendHeader("Content-Encoding", "gzip");
  server.sendHeader("Cache-Control", "no-cache");
  server.send_P(200, "text/html; charset=utf-8", (const char *)INDEX_HTML_GZ, INDEX_HTML_GZ_LEN);
}

void netTask(void *param) {
  (void)param;

  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.setHostname("rootnote");

  prefs.begin("rootnote", true);
  String savedSsid = prefs.getString("ssid", "");
  String savedPass = prefs.getString("pass", "");
  prefs.end();

  if (savedSsid.length() == 0) {
    savedSsid = DEFAULT_WIFI_SSID;
    savedPass = DEFAULT_WIFI_PASS;
  }

  savedSsid.toCharArray(sharedStaSsid, sizeof(sharedStaSsid));
  WiFi.begin(savedSsid.c_str(), savedPass.c_str());

  bool mdnsStarted = false;

  server.on("/", HTTP_GET, handleRoot);

  server.on("/qr", HTTP_GET, []() {
    sendCors();
    String url = getAppUrl();
    server.send(200, "image/svg+xml", buildQrSvg(url.c_str()));
  });

  server.on("/status", HTTP_GET, []() {
    sendCors();
    String json = "{";
    json += "\"staSsid\":\"" + String(sharedStaSsid) + "\",";
    json += "\"staIp\":\"" + String(sharedStaOk ? sharedStaIp : "") + "\",";
    json += "\"appUrl\":\"" + getAppUrl() + "\",";
    json += "\"clients\":" + String((int)sharedClients);
    json += "}";
    server.send(200, "application/json", json);
  });

  server.on("/wifi", HTTP_POST, []() {
    sendCors();
    String s = server.arg("ssid");
    String p = server.arg("pass");
    String sCheck = s; sCheck.trim();
    if (sCheck.length() == 0) { server.send(400, "text/plain", "missing ssid"); return; }
    prefs.begin("rootnote", false);
    prefs.putString("ssid", s);
    prefs.putString("pass", p);
    prefs.end();
    s.toCharArray(sharedStaSsid, sizeof(sharedStaSsid));
    WiFi.disconnect();
    WiFi.begin(s.c_str(), p.c_str());
    server.send(200, "text/plain", "connecting");
  });

  server.on("/live", HTTP_GET, []() {
    sendCors();
    server.sendHeader("Cache-Control", "no-store, no-cache");
    char lineCopy[88];
    uint32_t seqNow = 0;
    portENTER_CRITICAL(&dataMux);
    seqNow = sharedSeq;
    snprintf(lineCopy, sizeof(lineCopy), "Seq:%lu,%s", (unsigned long)seqNow, sharedLine);
    portEXIT_CRITICAL(&dataMux);
    server.send(200, "text/plain", lineCopy);
  });

  server.onNotFound(handleRoot);
  server.begin();
  webSocket.begin();
  webSocket.enableHeartbeat(10000, 4000, 3);

  uint32_t lastSeq = 0;
  unsigned long lastRetryMs = millis();
  char lineCopy[72];

  for (;;) {
    server.handleClient();
    webSocket.loop();

    bool staNow = WiFi.status() == WL_CONNECTED;
    sharedStaOk = staNow;
    if (staNow) {
      String ip = WiFi.localIP().toString();
      ip.toCharArray(sharedStaIp, sizeof(sharedStaIp));
      if (!mdnsStarted) {
        mdnsStarted = MDNS.begin("rootnote");
        if (mdnsStarted) {
          MDNS.addService("http", "tcp", 80);
          MDNS.addService("ws", "tcp", 81);
        }
      }
    } else {
      sharedStaIp[0] = '\0';
      if (millis() - lastRetryMs > 12000) {
        lastRetryMs = millis();
        WiFi.reconnect();
      }
    }

    int clients = webSocket.connectedClients();
    sharedClients = clients > 255 ? 255 : (uint8_t)clients;

    uint32_t seqNow = 0;
    portENTER_CRITICAL(&dataMux);
    seqNow = sharedSeq;
    if (seqNow != lastSeq) {
      memcpy(lineCopy, sharedLine, sizeof(lineCopy));
    }
    portEXIT_CRITICAL(&dataMux);

    if (seqNow != lastSeq) {
      lastSeq = seqNow;
      if (clients > 0) {
        webSocket.broadcastTXT(lineCopy);
      }
    }

    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

void oledTask(void *param) {
  (void)param;
  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.setClock(400000);
  pinMode(BOOT_BTN, INPUT_PULLUP);
  pinMode(DISP_BTN, INPUT_PULLUP);

  uint8_t page = 0; // 0 = Live Bio-Wave, 1 = Direct Site QR
  bool prevBoot = true, prevExt = true;
  unsigned long bootMs = millis(), lastToggleMs = 0;

  for (;;) {
    // Poll built-in BOOT (GPIO 0) and external enclosure push button (D27 -> GND) after 3 s grace
    bool bootNow = digitalRead(BOOT_BTN);
    bool extNow = digitalRead(DISP_BTN);
    unsigned long nowMs = millis();
    if (nowMs - bootMs > 3000 && nowMs - lastToggleMs > 250 && ((prevBoot && !bootNow) || (prevExt && !extNow))) {
      page = (page + 1) % 2;
      lastToggleMs = nowMs;
    }
    prevBoot = bootNow;
    prevExt = extNow;

    if (oledAddr == 0 && !oledProbeAndInit()) {
      vTaskDelay(pdMS_TO_TICKS(1500));
      continue;
    }

    float rawMv = 0.0f, waveMv = 0.0f, condMv = 0.0f;
    float waveCopy[OLED_W];
    uint8_t wIdx = 0;
    bool ready = false, plantOk = false;

    portENTER_CRITICAL(&dataMux);
    rawMv = sharedRawMv;
    waveMv = sharedWaveMv;
    condMv = sharedCond;
    plantOk = sharedConnected;
    wIdx = waveIdx;
    ready = waveReady;
    memcpy(waveCopy, waveRing, sizeof(waveCopy));
    portEXIT_CRITICAL(&dataMux);

    memset(oledBuf, 0, sizeof(oledBuf));

    if (page == 1) {
      // Page 1: Single Direct Site QR Code (for anyone on MakersAsylum Wi-Fi)
      if (sharedStaOk && sharedStaIp[0]) {
        String url = getAppUrl();
        fbDrawQR(2, 2, url.c_str());
        fbDrawText(68, 4,  "SCAN SITE", true);
        fbFillRect(68, 13, 58, 1, true);
        // Split IP across 2 lines cleanly so it fits inside x=68..127 (9 chars wide)
        char ip1[12] = "", ip2[12] = "";
        const char *dot2 = strchr(sharedStaIp, '.');
        if (dot2) dot2 = strchr(dot2 + 1, '.');
        if (dot2) {
          size_t n1 = (size_t)(dot2 - sharedStaIp + 1);
          if (n1 >= sizeof(ip1)) n1 = sizeof(ip1) - 1;
          memcpy(ip1, sharedStaIp, n1); ip1[n1] = '\0';
          strncpy(ip2, dot2 + 1, sizeof(ip2) - 1);
        } else {
          strncpy(ip1, sharedStaIp, sizeof(ip1) - 1);
        }
        fbDrawText(68, 20, ip1, true);
        fbDrawText(68, 30, ip2, true);
        fbDrawText(68, 42, "TAP PLAY", true);
        fbDrawText(68, 53, "BTN:WAVE", true);
      } else {
        fbDrawText(16, 18, "CONNECTING WIFI", true);
        fbDrawText(22, 32, "CHECK CREDENTS", true);
        fbDrawText(28, 48, "BTN:WAVE", true);
      }
    } else if (ready) {
      // Page 0: Live Bio-Wave Oscilloscope + Wi-Fi/guest badge
      char hdr[24];
      if (!sharedStaOk) snprintf(hdr, sizeof(hdr), "ROOT  WIFI");
      else if (sharedClients > 0) snprintf(hdr, sizeof(hdr), "ROOT  G:%d", (int)sharedClients);
      else snprintf(hdr, sizeof(hdr), "ROOTNOTE");
      fbDrawText(0, 4, hdr, true);

      if (!plantOk) {
        fbFillRect(76, 1, 51, 12, true);
        fbDrawText(79, 4, "NOPLANT", false);
      } else if (fabsf(waveMv) > 1.0f) {
        fbFillRect(82, 1, 45, 12, true);
        fbDrawText(86, 4, "ACTIVE", false);
      } else if (fabsf(waveMv) > 0.25f) {
        fbDrawText(82, 4, "FLOWING", true);
      } else {
        fbDrawText(94, 4, "CALM", true);
      }
      fbFillRect(0, 15, OLED_W, 1, true);

      char line[24];
      snprintf(line, sizeof(line), "W:%+4.1f", waveMv);
      fbDrawText(0, 18, line, true);
      snprintf(line, sizeof(line), "C:%3d", (int)lroundf(condMv));
      fbDrawText(50, 18, line, true);
      snprintf(line, sizeof(line), "R:%4d", (int)lroundf(rawMv));
      fbDrawText(88, 18, line, true);

      float lo = waveCopy[0], hi = waveCopy[0];
      for (int i = 1; i < OLED_W; i++) {
        if (waveCopy[i] < lo) lo = waveCopy[i];
        if (waveCopy[i] > hi) hi = waveCopy[i];
      }
      float span = hi - lo;
      if (span < 0.8f) {
        float mid = 0.5f * (lo + hi);
        lo = mid - 0.4f;
        hi = mid + 0.4f;
        span = 0.8f;
      }
      if (lo < 0.0f && hi > 0.0f) {
        int zy = 61 - (int)lroundf(((0.0f - lo) / span) * 31.0f);
        if (zy >= 29 && zy <= 62) {
          for (int x = 0; x < OLED_W; x += 4) fbSetPixel(x, zy, true);
        }
      }
      int prevY = -1;
      for (int x = 0; x < OLED_W; x++) {
        float v = waveCopy[(wIdx + x) % OLED_W];
        float norm = (v - lo) / span;
        int y = 61 - (int)lroundf(norm * 31.0f);
        if (y < 29) y = 29;
        if (y > 62) y = 62;
        if (prevY < 0) fbSetPixel(x, y, true);
        else {
          int y0 = prevY < y ? prevY : y;
          int y1 = prevY > y ? prevY : y;
          for (int yy = y0; yy <= y1; yy++) fbSetPixel(x, yy, true);
        }
        prevY = y;
      }
    }

    if (!oledFlush()) oledAddr = 0;
    vTaskDelay(pdMS_TO_TICKS(80));
  }
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN1, ADC_11db);
  dacWrite(BIAS1, BIAS_LEVEL);
  xTaskCreatePinnedToCore(oledTask, "oled", 4096, nullptr, 1, nullptr, 0);
  xTaskCreatePinnedToCore(netTask,  "net",  8192, nullptr, 1, nullptr, 0);
}

void loop() {
  static float fastMv = 0.0f, slowMv = 0.0f, condSmooth = 0.0f;
  static bool filterInit = false, wasConnected = false;
  static uint8_t disconnectStreak = 0;

  unsigned long start = micros();

  // 1) Settle 12 ms at constant 1.1 V bias, then integrate across EXACTLY 20 ms (1 full 50 Hz mains cycle)
  dacWrite(BIAS1, BIAS_LEVEL);
  waitUntil(start + 12000);
  long s1 = 0;
  unsigned long t = micros();
  for (int i = 0; i < READS; i++) {
    for (int k = 0; k < SUB; k++) { s1 += analogReadMilliVolts(PIN1); }
    t += 500; waitUntil(t);
  }

  // 2) Charge-balanced bidirectional AC conductance probe (4x +/-0.32 V cycles -> zero net DC polarization)
  long sumHi = 0, sumLo = 0;
  for (int c = 0; c < 4; c++) {
    dacWrite(BIAS1, BIAS_HI);
    delayMicroseconds(120);
    sumHi += analogReadMilliVolts(PIN1);
    dacWrite(BIAS1, BIAS_LO);
    delayMicroseconds(120);
    sumLo += analogReadMilliVolts(PIN1);
  }
  dacWrite(BIAS1, BIAS_LEVEL);

  const float n = READS * SUB;
  const float rawMv = s1 / n;
  const float condRaw = (sumHi - sumLo) / 4.0f;

  if (!filterInit) {
    fastMv = rawMv;
    slowMv = rawMv;
    condSmooth = condRaw;
    filterInit = true;
  } else {
    condSmooth += 0.25f * (condRaw - condSmooth);
  }

  // Voltage-window hysteresis + debounce: works cleanly with direct clips AND 10k bias dividers
  // (floating unplugged pin reads ~140-185 mV < 220 mV; connected plant reads ~300-2800 mV even when Cond < 4)
  const bool rawOk = wasConnected
    ? (rawMv >= 220.0f && rawMv <= 2900.0f)
    : (rawMv >= 260.0f && rawMv <= 2800.0f);

  if (rawOk) {
    disconnectStreak = 0;
  } else if (disconnectStreak < 25) {
    disconnectStreak++;
  }

  const bool plantOk = rawOk || (wasConnected && disconnectStreak < 10);

  float waveMv = 0.0f;
  if (plantOk) {
    if (!wasConnected) {
      fastMv = rawMv;
      slowMv = rawMv;
    } else if (rawOk) {
      const float alphaFast = fabsf(rawMv - fastMv) > 40.0f ? 0.45f : 0.25f;
      fastMv += alphaFast * (rawMv - fastMv);
      slowMv += 0.015f * (fastMv - slowMv);
    }
    waveMv = fastMv - slowMv;
  } else {
    fastMv = rawMv;
    slowMv = rawMv;
    waveMv = 0.0f;
  }
  wasConnected = plantOk;

  char outLine[72];
  snprintf(outLine, sizeof(outLine), "Raw_mV:%.1f,Wave_mV:%.2f,Cond:%.1f", rawMv, waveMv, condSmooth);

  portENTER_CRITICAL(&dataMux);
  sharedRawMv = rawMv;
  sharedWaveMv = waveMv;
  sharedCond = condSmooth;
  sharedConnected = plantOk;
  memcpy(sharedLine, outLine, sizeof(outLine));
  sharedSeq++;
  if (!waveReady) {
    for (int i = 0; i < OLED_W; i++) waveRing[i] = waveMv;
    waveReady = true;
  } else {
    waveRing[waveIdx] = waveMv;
    waveIdx = (waveIdx + 1) % OLED_W;
  }
  portEXIT_CRITICAL(&dataMux);

  Serial.println(outLine);

  waitUntil(start + 40000);
}
