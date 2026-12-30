/**
 * PocketCam S3 — Retro Y2K Digicam Firmware for LilyGO T-Camera S3 (ESP32-S3)
 *
 * Features:
 *   - AXP2101 PMU power rail startup (ALDO1=1.5V, ALDO2=3.0V, ALDO4=3.0V)
 *   - OV2640 camera with real-time hardware effect filters (PSRAM enabled)
 *   - 128x64 SSD1306 OLED status, countdown, battery & Wi-Fi AP screen
 *   - Dual buttons: PWR (AXP2101) Shutter/Burst, BOOT (GPIO0) Filter/Wi-Fi info
 *   - LittleFS internal flash camera roll with automatic ring-buffer pruning
 *   - Standalone SoftAP Wi-Fi web server (192.168.4.1) with MJPEG stream & REST API
 *   - Live USB WebSerial JSON configuration console (update SSID/filter w/o reflash)
 */

#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#define XPOWERS_CHIP_AXP2101
#include "XPowersLib.h"
#include "esp_camera.h"
#include "camera_config.h"
#include "web_ui.h"

XPowersAXP2101 pmu;
Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
WebServer server(80);
Preferences prefs;

struct RuntimeSettings {
  String apSsid;
  String apPassword;
  uint8_t filterIdx;
  bool dateStamp;
  uint8_t jpegQuality;
  uint8_t burstCount;
  uint8_t timerSeconds;
  uint16_t maxPhotos;
  int8_t exposureEv;
  bool vflip;
  bool hmirror;
};

RuntimeSettings settings;

const char* FILTER_NAMES[] = {"CCD", "VVD", "VHS", "B&W", "NGT"};
const char* FILTER_SUBS[] = {"COOL!", "VIVID!", "WARM!", "MONO!", "NIGHT!"};
const int NUM_FILTERS = 5;

bool showWifiScreen = false;
volatile bool pmuIrqFlag = false;
bool cameraReady = false;
uint32_t nextPhotoSeq = 1;
unsigned long bootDownAt = 0;
unsigned long bootLastEdge = 0;
bool bootWasDown = false;
bool bootLongFired = false;
unsigned long lastOledRefresh = 0;
String oledToastTitle = "";
String oledToastSub = "";
unsigned long oledToastUntil = 0;

void IRAM_ATTR onPmuIrq() {
  pmuIrqFlag = true;
}

void setCorsHeaders() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET,POST,DELETE,OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

void showToast(const String& title, const String& sub = "", uint32_t ms = 1100) {
  oledToastTitle = title;
  oledToastSub = sub;
  oledToastUntil = millis() + ms;
}

void loadSettings() {
  prefs.begin("pocketcam", true);
  settings.apSsid = prefs.getString("ssid", DEFAULT_AP_SSID);
  settings.apPassword = prefs.getString("pass", DEFAULT_AP_PASSWORD);
  settings.filterIdx = prefs.getUChar("filter", DEFAULT_FILTER_IDX) % NUM_FILTERS;
  settings.dateStamp = prefs.getBool("stamp", DEFAULT_DATE_STAMP);
  settings.jpegQuality = prefs.getUChar("qual", DEFAULT_JPEG_QUALITY);
  settings.burstCount = prefs.getUChar("burst", DEFAULT_BURST_COUNT);
  settings.timerSeconds = prefs.getUChar("timer", DEFAULT_TIMER_SECONDS);
  settings.maxPhotos = prefs.getUShort("maxp", DEFAULT_MAX_PHOTOS);
  settings.exposureEv = constrain((int)prefs.getChar("ev", DEFAULT_EXPOSURE_EV), -2, 2);
  settings.vflip = prefs.getBool("vflip", DEFAULT_VFLIP != 0);
  settings.hmirror = prefs.getBool("hmirror", DEFAULT_HMIRROR != 0);
  prefs.end();
}

void saveSettings() {
  prefs.begin("pocketcam", false);
  prefs.putString("ssid", settings.apSsid);
  prefs.putString("pass", settings.apPassword);
  prefs.putUChar("filter", settings.filterIdx);
  prefs.putBool("stamp", settings.dateStamp);
  prefs.putUChar("qual", settings.jpegQuality);
  prefs.putUChar("burst", settings.burstCount);
  prefs.putUChar("timer", settings.timerSeconds);
  prefs.putUShort("maxp", settings.maxPhotos);
  prefs.putChar("ev", settings.exposureEv);
  prefs.putBool("vflip", settings.vflip);
  prefs.putBool("hmirror", settings.hmirror);
  prefs.end();
}

framesize_t getStillFrameSize() {
  return psramFound() ? DEFAULT_FRAMESIZE : FRAMESIZE_VGA;
}

void flushCameraFrames(uint8_t count) {
  for (uint8_t i = 0; i < count; i++) {
    camera_fb_t* tmp = esp_camera_fb_get();
    if (tmp) esp_camera_fb_return(tmp);
    delay(25);
  }
}

void applySensorFilter(uint8_t idx) {
  sensor_t* s = esp_camera_sensor_get();
  if (!s) return;

  // Enable full OV2640 auto-exposure, gain, white balance & lens/gamma correction
  s->set_exposure_ctrl(s, 1);
  s->set_aec2(s, 1);
  s->set_ae_level(s, constrain((int)settings.exposureEv, -2, 2));
  s->set_gain_ctrl(s, 1);
  s->set_gainceiling(s, (gainceiling_t)6); // up to 128x for indoor / low-light shots
  s->set_whitebal(s, 1);
  s->set_awb_gain(s, 1);
  s->set_wb_mode(s, 0);
  s->set_bpc(s, 1);
  s->set_wpc(s, 1);
  s->set_raw_gma(s, 1);
  s->set_lenc(s, 1);
  s->set_brightness(s, 1);

  switch (idx) {
    case 0: // CCD Cool
      s->set_special_effect(s, 0);
      s->set_saturation(s, 0);
      s->set_contrast(s, 1);
      break;
    case 1: // Y2K Vivid
      s->set_special_effect(s, 0);
      s->set_saturation(s, 2);
      s->set_contrast(s, 1);
      break;
    case 2: // VHS Warm / Sepia
      s->set_special_effect(s, 3);
      s->set_saturation(s, -1);
      s->set_contrast(s, 0);
      break;
    case 3: // Hi-Con B&W
      s->set_special_effect(s, 2);
      s->set_contrast(s, 2);
      break;
    case 4: // Night Green
      s->set_special_effect(s, 4);
      s->set_brightness(s, 2);
      s->set_contrast(s, 1);
      break;
  }
  s->set_quality(s, settings.jpegQuality);
  s->set_vflip(s, settings.vflip ? 1 : 0);
  s->set_hmirror(s, settings.hmirror ? 1 : 0);
}

bool initPMU() {
  if (!pmu.begin(Wire, AXP2101_SLAVE_ADDRESS, I2C_SDA_PIN, I2C_SCL_PIN)) {
    Serial.println("{\"err\":\"AXP2101 not found\"}");
    return false;
  }
  pmu.setSysPowerDownVoltage(2600);
  // Official LilyGO T-Camera S3 v1.6 rails (do NOT touch DC1 — ESP32-S3 core VDD)
  pmu.setALDO1Voltage(1500); // CAM DVDD
  pmu.enableALDO1();
  pmu.setALDO2Voltage(3000); // CAM DOVDD
  pmu.enableALDO2();
  pmu.setALDO4Voltage(3000); // CAM AVDD
  pmu.enableALDO4();
  pmu.setALDO3Voltage(3300); // PIR VDD
  pmu.enableALDO3();
  pmu.setBLDO1Voltage(3300); // MIC VDD
  pmu.enableBLDO1();
  pmu.setDC3Voltage(3100);   // Extern 3.3V header
  pmu.enableDC3();

  pmu.enableVbusVoltageMeasure();
  pmu.enableBattVoltageMeasure();
  pmu.enableSystemVoltageMeasure();
  pmu.disableTemperatureMeasure();
  pmu.disableTSPinMeasure();
  pmu.disableIRQ(XPOWERS_AXP2101_ALL_IRQ);
  pmu.clearIrqStatus();
  pmu.enableIRQ(XPOWERS_AXP2101_PKEY_SHORT_IRQ | XPOWERS_AXP2101_PKEY_LONG_IRQ);
  pinMode(PMU_IRQ_PIN, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PMU_IRQ_PIN), onPmuIrq, FALLING);
  return true;
}

bool initCamera() {
  camera_config_t c;
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer = LEDC_TIMER_0;
  c.pin_d0 = Y2_GPIO_NUM;
  c.pin_d1 = Y3_GPIO_NUM;
  c.pin_d2 = Y4_GPIO_NUM;
  c.pin_d3 = Y5_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM;
  c.pin_d5 = Y7_GPIO_NUM;
  c.pin_d6 = Y8_GPIO_NUM;
  c.pin_d7 = Y9_GPIO_NUM;
  c.pin_xclk = XCLK_GPIO_NUM;
  c.pin_pclk = PCLK_GPIO_NUM;
  c.pin_vsync = VSYNC_GPIO_NUM;
  c.pin_href = HREF_GPIO_NUM;
  c.pin_sccb_sda = SIOD_GPIO_NUM;
  c.pin_sccb_scl = SIOC_GPIO_NUM;
  c.pin_pwdn = PWDN_GPIO_NUM;
  c.pin_reset = RESET_GPIO_NUM;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = psramFound() ? DEFAULT_FRAMESIZE : FRAMESIZE_VGA;
  c.jpeg_quality = settings.jpegQuality;
  c.fb_count = psramFound() ? 2 : 1;
  c.fb_location = psramFound() ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;

  esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) {
    Serial.printf("{\"err\":\"camera_init_failed\",\"code\":%d}\n", err);
    return false;
  }
  applySensorFilter(settings.filterIdx);
  // Warm up OV2640 AE/AWB so the first captured frame isn't dark
  flushCameraFrames(5);
  return true;
}

uint16_t countPhotos() {
  uint16_t count = 0;
  File dir = LittleFS.open(PHOTO_DIR);
  if (!dir || !dir.isDirectory()) return 0;
  File f = dir.openNextFile();
  while (f) {
    if (!f.isDirectory() && String(f.name()).endsWith(".jpg")) count++;
    f = dir.openNextFile();
  }
  return count;
}

void scanNextPhotoSeq() {
  File dir = LittleFS.open(PHOTO_DIR);
  if (!dir || !dir.isDirectory()) return;
  File f = dir.openNextFile();
  while (f) {
    String n = String(f.name());
    int idx = n.indexOf("IMG_");
    if (idx >= 0) {
      uint32_t seq = n.substring(idx + 4, idx + 8).toInt();
      if (seq >= nextPhotoSeq) nextPhotoSeq = seq + 1;
    }
    f = dir.openNextFile();
  }
}

void pruneOldestIfNeeded() {
  while (countPhotos() >= settings.maxPhotos || (LittleFS.totalBytes() - LittleFS.usedBytes()) < 180000) {
    String oldest = "";
    File dir = LittleFS.open(PHOTO_DIR);
    if (!dir) break;
    File f = dir.openNextFile();
    while (f) {
      String n = String(f.name());
      if (n.endsWith(".jpg") && (oldest.isEmpty() || n < oldest)) oldest = n;
      f = dir.openNextFile();
    }
    if (oldest.isEmpty()) break;
    if (!oldest.startsWith("/")) oldest = String(PHOTO_DIR) + "/" + oldest;
    LittleFS.remove(oldest);
  }
}

String capturePhotoToFlash(uint16_t* outW = nullptr, uint16_t* outH = nullptr) {
  if (!cameraReady) return "";
  pruneOldestIfNeeded();

  // Always enforce the exact same 4:3 still resolution & quality for PWR and web captures
  sensor_t* s = esp_camera_sensor_get();
  if (s) {
    framesize_t target = getStillFrameSize();
    bool resized = (s->status.framesize != target);
    s->set_framesize(s, target);
    s->set_quality(s, settings.jpegQuality);
    flushCameraFrames(resized ? 2 : 1);
  }

  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) {
    delay(35);
    fb = esp_camera_fb_get();
  }
  if (!fb) return "";
  if (outW) *outW = fb->width;
  if (outH) *outH = fb->height;

  char fname[32];
  snprintf(fname, sizeof(fname), "IMG_%04lu.jpg", (unsigned long)nextPhotoSeq++);
  String fullPath = String(PHOTO_DIR) + "/" + fname;

  File out = LittleFS.open(fullPath, FILE_WRITE);
  if (!out) {
    esp_camera_fb_return(fb);
    return "";
  }
  out.write(fb->buf, fb->len);
  out.close();
  uint16_t w = fb->width;
  uint16_t h = fb->height;
  esp_camera_fb_return(fb);
  String shortName = String(fname);
  shortName.replace(".jpg", "");
  showToast("SNAP!", shortName, 1100);
  Serial.printf("{\"event\":\"snap\",\"name\":\"%s\",\"w\":%u,\"h\":%u}\n", fname, w, h);
  return String(fname);
}

void drawCenteredText(const String& txt, int y, uint8_t size) {
  display.setTextSize(size);
  int charW = 6 * size;
  int x = (OLED_WIDTH - (int)txt.length() * charW) / 2;
  if (x < 0) x = 0;
  display.setCursor(x, y);
  display.print(txt);
}

void drawOledBrackets() {
  display.drawLine(6, 16, 16, 16, SSD1306_WHITE);
  display.drawLine(6, 16, 6, 26, SSD1306_WHITE);
  display.drawLine(112, 16, 122, 16, SSD1306_WHITE);
  display.drawLine(122, 16, 122, 26, SSD1306_WHITE);
  display.drawLine(6, 48, 16, 48, SSD1306_WHITE);
  display.drawLine(6, 38, 6, 48, SSD1306_WHITE);
  display.drawLine(112, 48, 122, 48, SSD1306_WHITE);
  display.drawLine(122, 38, 122, 48, SSD1306_WHITE);
}

void drawOled() {
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  int batt = pmu.getBatteryPercent();
  if (batt < 0 || batt > 100) batt = 100;

  // Shared top bar (identical on standby & feedback/filter screens)
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(showWifiScreen ? "WIFI AP" : FILTER_NAMES[settings.filterIdx]);
  display.setCursor(52, 0);
  display.print("Q");
  display.print(settings.jpegQuality);
  display.setCursor(98, 0);
  display.print(batt);
  display.print("%");
  display.drawLine(0, 10, 128, 10, SSD1306_WHITE);

  if (millis() < oledToastUntil && !oledToastTitle.isEmpty()) {
    // Match standby screen style with big bold centered label inside corner brackets
    drawOledBrackets();
    drawCenteredText(oledToastTitle, oledToastSub.isEmpty() ? 25 : 20, 2);
    if (!oledToastSub.isEmpty()) {
      drawCenteredText(oledToastSub, 39, 1);
    }
    display.setTextSize(1);
    display.setCursor(0, 56);
    display.print("PWR:SNAP  BOOT:FLTR");
    display.display();
    return;
  }

  if (showWifiScreen) {
    display.setCursor(0, 16);
    display.print("SSID: ");
    display.println(settings.apSsid);
    display.setCursor(0, 28);
    display.print("PASS: ");
    display.println(settings.apPassword);
    display.setCursor(0, 42);
    display.print("URL : 192.168.4.1");
    display.setCursor(0, 54);
    display.print("CLNT: ");
    display.print(WiFi.softAPgetStationNum());
  } else {
    drawOledBrackets();

    display.setTextSize(2);
    display.setCursor(28, 24);
    uint16_t n = countPhotos();
    if (n < 10) display.print("00");
    else if (n < 100) display.print("0");
    display.print(n);
    display.setTextSize(1);
    display.setCursor(74, 31);
    display.print("SHOT");

    display.setCursor(0, 56);
    display.print("PWR:SNAP  BOOT:FLTR");
  }
  display.display();
}

bool serviceHardwareButtons() {
  bool snapped = false;
  unsigned long now = millis();

  // Button 1: AXP2101 PWR — Short press = Snap photo, Long press = Burst
  if (pmuIrqFlag || digitalRead(PMU_IRQ_PIN) == LOW) {
    pmuIrqFlag = false;
    pmu.getIrqStatus();
    if (pmu.isPekeyShortPressIrq()) {
      Serial.println("{\"event\":\"btn\",\"id\":\"pwr_short\"}");
      capturePhotoToFlash();
      snapped = true;
    }
    if (pmu.isPekeyLongPressIrq()) {
      Serial.println("{\"event\":\"btn\",\"id\":\"pwr_long\"}");
      for (uint8_t i = 0; i < settings.burstCount; i++) {
        capturePhotoToFlash();
        showToast("BURST", String(i + 1) + " OF " + String(settings.burstCount), 900);
        drawOled();
        delay(160);
      }
      snapped = true;
    }
    pmu.clearIrqStatus();
  }

  // Button 2: BOOT (GPIO 0) — Short press = Cycle Filter, Long press = Toggle Wi-Fi Info
  bool down = (digitalRead(BTN_FILTER_PIN) == LOW);
  if (down != bootWasDown && (now - bootLastEdge) >= BTN_DEBOUNCE_MS) {
    bootLastEdge = now;
    if (down) {
      bootDownAt = now;
      bootLongFired = false;
    } else if (!bootLongFired) {
      Serial.println("{\"event\":\"btn\",\"id\":\"boot_short\"}");
      settings.filterIdx = (settings.filterIdx + 1) % NUM_FILTERS;
      applySensorFilter(settings.filterIdx);
      saveSettings();
      showToast(FILTER_NAMES[settings.filterIdx], FILTER_SUBS[settings.filterIdx], 1000);
    }
    bootWasDown = down;
  } else if (down && !bootLongFired && (now - bootDownAt >= BTN_LONG_PRESS_MS)) {
    bootLongFired = true;
    Serial.println("{\"event\":\"btn\",\"id\":\"boot_long\"}");
    showWifiScreen = !showWifiScreen;
    showToast(showWifiScreen ? "WI-FI" : "CAM", showWifiScreen ? "HOTSPOT" : "READY!", 900);
  }

  return snapped;
}

void handleSerialCommands();

void handleStream() {
  setCorsHeaders();
  WiFiClient client = server.client();
  client.setNoDelay(true);

  // Default stream is fast 240p (QVGA 320x240, exact 4:3); optional ?res=vga gives 480p
  bool highRes = (server.arg("res") == "vga");
  framesize_t streamSize = highRes ? FRAMESIZE_VGA : FRAMESIZE_QVGA;
  int streamQual = highRes ? 14 : 18;

  sensor_t* s = esp_camera_sensor_get();
  if (s) {
    s->set_framesize(s, streamSize);
    s->set_quality(s, streamQual);
    flushCameraFrames(1);
  }

  String hdr = "HTTP/1.1 200 OK\r\nContent-Type: multipart/x-mixed-replace; boundary=frame\r\nCache-Control: no-store\r\nAccess-Control-Allow-Origin: *\r\n\r\n";
  client.print(hdr);

  while (client.connected()) {
    handleSerialCommands();
    bool didSnap = serviceHardwareButtons();
    if (didSnap && s) {
      s->set_framesize(s, streamSize);
      s->set_quality(s, streamQual);
      flushCameraFrames(1);
    }
    if (millis() - lastOledRefresh >= 250) {
      lastOledRefresh = millis();
      drawOled();
    }

    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) break;
    size_t hdrWritten = client.printf("--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n", fb->len);
    size_t bodyWritten = client.write(fb->buf, fb->len);
    size_t tailWritten = client.print("\r\n");
    esp_camera_fb_return(fb);
    if (hdrWritten == 0 || bodyWritten != fb->len || tailWritten == 0) break;
    delay(25);
  }

  // Restore full still resolution when the viewer disconnects
  if (s) {
    s->set_framesize(s, getStillFrameSize());
    s->set_quality(s, settings.jpegQuality);
  }
}

void handleStatus() {
  setCorsHeaders();
  JsonDocument doc;
  doc["ok"] = true;
  doc["ssid"] = settings.apSsid;
  doc["ip"] = WiFi.softAPIP().toString();
  doc["photos"] = countPhotos();
  doc["freeBytes"] = LittleFS.totalBytes() - LittleFS.usedBytes();
  doc["totalBytes"] = LittleFS.totalBytes();
  doc["batteryPct"] = pmu.getBatteryPercent();
  doc["filter"] = FILTER_NAMES[settings.filterIdx];
  doc["filterIdx"] = settings.filterIdx;
  doc["exposureEv"] = settings.exposureEv;
  doc["vflip"] = settings.vflip;
  doc["hmirror"] = settings.hmirror;
  doc["uptimeSec"] = millis() / 1000;
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleListPhotos() {
  setCorsHeaders();
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  File dir = LittleFS.open(PHOTO_DIR);
  if (dir && dir.isDirectory()) {
    File f = dir.openNextFile();
    while (f) {
      String name = String(f.name());
      int slash = name.lastIndexOf('/');
      if (slash >= 0) name = name.substring(slash + 1);
      if (name.endsWith(".jpg")) {
        JsonObject o = arr.add<JsonObject>();
        o["name"] = name;
        o["size"] = f.size();
      }
      f = dir.openNextFile();
    }
  }
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleGetPhoto() {
  setCorsHeaders();
  String name = server.arg("name");
  if (name.isEmpty() || name.indexOf("..") >= 0) {
    server.send(400, "application/json", "{\"err\":\"bad name\"}");
    return;
  }
  String path = String(PHOTO_DIR) + "/" + name;
  if (!LittleFS.exists(path)) {
    server.send(404, "application/json", "{\"err\":\"not found\"}");
    return;
  }
  File f = LittleFS.open(path, FILE_READ);
  server.streamFile(f, "image/jpeg");
  f.close();
}

void handleDeletePhoto() {
  setCorsHeaders();
  String name = server.arg("name");
  if (name.isEmpty() || name.indexOf("..") >= 0) {
    server.send(400, "application/json", "{\"ok\":false}");
    return;
  }
  String path = String(PHOTO_DIR) + "/" + name;
  bool removed = LittleFS.remove(path);
  server.send(200, "application/json", removed ? "{\"ok\":true}" : "{\"ok\":false}");
}

void handleCapture() {
  setCorsHeaders();
  uint16_t w = 0, h = 0;
  String name = capturePhotoToFlash(&w, &h);
  if (name.isEmpty()) {
    server.send(500, "application/json", "{\"ok\":false}");
    return;
  }
  char buf[96];
  snprintf(buf, sizeof(buf), "{\"ok\":true,\"name\":\"%s\",\"w\":%u,\"h\":%u}", name.c_str(), w, h);
  server.send(200, "application/json", buf);
}

void handleBurst() {
  setCorsHeaders();
  JsonDocument doc;
  JsonArray saved = doc["files"].to<JsonArray>();
  for (uint8_t i = 0; i < settings.burstCount; i++) {
    String n = capturePhotoToFlash();
    if (!n.isEmpty()) saved.add(n);
    delay(180);
  }
  doc["ok"] = true;
  doc["count"] = saved.size();
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleFilter() {
  setCorsHeaders();
  if (server.hasArg("id")) {
    settings.filterIdx = server.arg("id").toInt() % NUM_FILTERS;
    applySensorFilter(settings.filterIdx);
    saveSettings();
    showToast(FILTER_NAMES[settings.filterIdx], FILTER_SUBS[settings.filterIdx], 950);
  }
  server.send(200, "application/json", String("{\"ok\":true,\"filter\":\"") + FILTER_NAMES[settings.filterIdx] + "\"}");
}

void handleExposure() {
  setCorsHeaders();
  if (server.hasArg("ev")) {
    settings.exposureEv = constrain(server.arg("ev").toInt(), -2, 2);
    applySensorFilter(settings.filterIdx);
    saveSettings();
    String evTitle = String("EV ") + (settings.exposureEv > 0 ? "+" : "") + String(settings.exposureEv);
    String evSub = settings.exposureEv > 0 ? "BRIGHTER" : (settings.exposureEv < 0 ? "DARKER" : "BALANCED");
    showToast(evTitle, evSub, 900);
  }
  char buf[48];
  snprintf(buf, sizeof(buf), "{\"ok\":true,\"exposureEv\":%d}", settings.exposureEv);
  server.send(200, "application/json", buf);
}

void handleOrient() {
  setCorsHeaders();
  if (server.hasArg("vflip")) settings.vflip = (server.arg("vflip").toInt() != 0);
  if (server.hasArg("hmirror")) settings.hmirror = (server.arg("hmirror").toInt() != 0);
  applySensorFilter(settings.filterIdx);
  saveSettings();
  showToast("FLIP!", settings.vflip ? "180 DEG" : "0 DEG", 900);
  char buf[64];
  snprintf(buf, sizeof(buf), "{\"ok\":true,\"vflip\":%s,\"hmirror\":%s}",
           settings.vflip ? "true" : "false",
           settings.hmirror ? "true" : "false");
  server.send(200, "application/json", buf);
}

void handleSerialCommands() {
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  if (!line.startsWith("{")) return;

  JsonDocument req;
  if (deserializeJson(req, line) != DeserializationError::Ok) {
    Serial.println("{\"err\":\"invalid_json\"}");
    return;
  }

  String cmd = req["cmd"] | "";
  if (cmd == "get_config" || cmd == "status") {
    JsonDocument res;
    res["ok"] = true;
    res["apSsid"] = settings.apSsid;
    res["apPassword"] = settings.apPassword;
    res["filterIdx"] = settings.filterIdx;
    res["filter"] = FILTER_NAMES[settings.filterIdx];
    res["jpegQuality"] = settings.jpegQuality;
    res["burstCount"] = settings.burstCount;
    res["timerSeconds"] = settings.timerSeconds;
    res["maxPhotos"] = settings.maxPhotos;
    res["exposureEv"] = settings.exposureEv;
    res["vflip"] = settings.vflip;
    res["hmirror"] = settings.hmirror;
    res["photos"] = countPhotos();
    res["freeBytes"] = LittleFS.totalBytes() - LittleFS.usedBytes();
    res["batteryPct"] = pmu.getBatteryPercent();
    serializeJson(res, Serial);
    Serial.println();
  } else if (cmd == "set_config") {
    if (req["apSsid"].is<const char*>()) settings.apSsid = req["apSsid"].as<String>();
    if (req["apPassword"].is<const char*>()) settings.apPassword = req["apPassword"].as<String>();
    if (req["filterIdx"].is<int>()) settings.filterIdx = req["filterIdx"].as<int>() % NUM_FILTERS;
    if (req["jpegQuality"].is<int>()) settings.jpegQuality = constrain(req["jpegQuality"].as<int>(), 4, 63);
    if (req["burstCount"].is<int>()) settings.burstCount = constrain(req["burstCount"].as<int>(), 2, 8);
    if (req["timerSeconds"].is<int>()) settings.timerSeconds = req["timerSeconds"].as<int>();
    if (req["maxPhotos"].is<int>()) settings.maxPhotos = constrain(req["maxPhotos"].as<int>(), 10, 400);
    if (req["ev"].is<int>()) settings.exposureEv = constrain(req["ev"].as<int>(), -2, 2);
    if (req["exposureEv"].is<int>()) settings.exposureEv = constrain(req["exposureEv"].as<int>(), -2, 2);
    if (req["vflip"].is<bool>()) settings.vflip = req["vflip"].as<bool>();
    if (req["hmirror"].is<bool>()) settings.hmirror = req["hmirror"].as<bool>();
    applySensorFilter(settings.filterIdx);
    saveSettings();
    showToast("SAVED!", "CONFIG", 1000);
    Serial.println("{\"ok\":true,\"event\":\"config_saved\"}");
  } else if (cmd == "snap") {
    String n = capturePhotoToFlash();
    Serial.printf("{\"ok\":%s,\"name\":\"%s\"}\n", n.isEmpty() ? "false" : "true", n.c_str());
  } else if (cmd == "format_fs") {
    LittleFS.format();
    LittleFS.mkdir(PHOTO_DIR);
    nextPhotoSeq = 1;
    showToast("WIPED!", "EMPTY", 1000);
    Serial.println("{\"ok\":true,\"event\":\"fs_formatted\"}");
  } else if (cmd == "reboot") {
    Serial.println("{\"ok\":true,\"event\":\"rebooting\"}");
    delay(100);
    ESP.restart();
  }
}

void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);
  delay(800);
  Serial.println("{\"boot\":\"start\"}");

  pinMode(BTN_FILTER_PIN, INPUT_PULLUP);
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);

  loadSettings();
  bool pmuOk = initPMU();
  Serial.printf("{\"boot\":\"pmu\",\"ok\":%s}\n", pmuOk ? "true" : "false");

  bool oledOk = display.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDR);
  if (oledOk) {
    display.setRotation(2); // Match LilyGO T-Camera S3 v1.6 physical orientation (U8G2_R2)
    display.ssd1306_command(SSD1306_DISPLAYON);
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(16, 20);
    display.println("POCKETCAM S3");
    display.setCursor(22, 34);
    display.println("BOOTING...");
    display.display();
  }
  Serial.printf("{\"boot\":\"oled\",\"ok\":%s}\n", oledOk ? "true" : "false");

  bool fsOk = LittleFS.begin(true);
  if (!fsOk) {
    Serial.println("{\"err\":\"littlefs_mount_failed\"}");
  } else if (!LittleFS.exists(PHOTO_DIR)) {
    LittleFS.mkdir(PHOTO_DIR);
  }
  scanNextPhotoSeq();

  // Bring up SoftAP Wi-Fi and web server BEFORE camera init so hotspot always appears
  WiFi.mode(WIFI_AP);
  WiFi.softAP(settings.apSsid.c_str(), settings.apPassword.c_str(), AP_CHANNEL, 0, AP_MAX_CLIENTS);

  server.on("/", HTTP_GET, []() { server.send_P(200, "text/html", POCKETCAM_INDEX_HTML); });
  server.on("/stream", HTTP_GET, handleStream);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/photos", HTTP_GET, handleListPhotos);
  server.on("/api/photo", HTTP_GET, handleGetPhoto);
  server.on("/api/delete", HTTP_DELETE, handleDeletePhoto);
  server.on("/api/capture", HTTP_POST, handleCapture);
  server.on("/api/burst", HTTP_POST, handleBurst);
  server.on("/api/filter", HTTP_GET, handleFilter);
  server.on("/api/exposure", HTTP_GET, handleExposure);
  server.on("/api/orient", HTTP_GET, handleOrient);
  server.onNotFound([]() {
    if (server.method() == HTTP_OPTIONS) {
      setCorsHeaders();
      server.send(204);
      return;
    }
    server.send(404, "text/plain", "Not found");
  });
  server.begin();
  Serial.printf("{\"boot\":\"wifi_ap\",\"ssid\":\"%s\",\"ip\":\"%s\"}\n",
                settings.apSsid.c_str(),
                WiFi.softAPIP().toString().c_str());

  cameraReady = initCamera();

  Serial.printf("{\"ready\":true,\"ssid\":\"%s\",\"ip\":\"%s\",\"camera\":%s,\"oled\":%s,\"pmu\":%s}\n",
                settings.apSsid.c_str(),
                WiFi.softAPIP().toString().c_str(),
                cameraReady ? "true" : "false",
                oledOk ? "true" : "false",
                pmuOk ? "true" : "false");
  showToast("READY!", settings.apSsid.substring(0, 14), 1400);
}

void loop() {
  server.handleClient();
  handleSerialCommands();

  serviceHardwareButtons();

  if (millis() - lastOledRefresh >= 250) {
    lastOledRefresh = millis();
    drawOled();
  }
}
