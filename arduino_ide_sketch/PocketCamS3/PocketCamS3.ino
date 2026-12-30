/**
 * PocketCam S3 — Retro Y2K Digicam Firmware for LilyGO T-Camera S3 (ESP32-S3)
 *
 * Features:
 *   - AXP2101 PMU power rail startup (ALDO1=1.5V, ALDO2=3.0V, ALDO4=3.0V)
 *   - OV2640 camera with real-time hardware effect filters (PSRAM enabled)
 *   - 128x64 SSD1306 OLED status, countdown, battery & Wi-Fi AP screen
 *   - Dual buttons: PWR (AXP2101) Shutter Snap, BOOT (GPIO0) Filter/Wi-Fi info
 *   - LittleFS internal flash camera roll with automatic ring-buffer pruning
 *   - Standalone SoftAP Wi-Fi web server (192.168.4.1) with non-blocking 240p preview & REST API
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
#include <time.h>
#include <sys/time.h>
#include "esp_camera.h"
#include "img_converters.h"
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

const char* FILTER_NAMES[] = {"CCD", "VVD", "VHS", "B&W", "NGT", "KDK", "POL", "NEG"};
const char* FILTER_SUBS[] = {"COOL!", "SUNNY!", "TAPE!", "MONO!", "NIGHT!", "GOLD!", "INSTA!", "FILM!"};
const int NUM_FILTERS = 8;

bool showWifiScreen = false;
bool livePreviewActive = false;
unsigned long lastPreviewReqMs = 0;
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

  // When PSRAM is present, keep OV2640 output clean so Live View CSS preview and
  // PSRAM baked-in retro filters never double-invert or double-tint.
  // Hardware SDE acts as fallback only when PSRAM is unavailable.
  // Always set saturation & contrast FIRST, then set_special_effect() LAST (BPADDR 0x00).
  if (psramFound()) {
    s->set_saturation(s, 0);
    s->set_contrast(s, 0);
    s->set_special_effect(s, 0);
  } else {
    switch (idx) {
      case 0: // CCD Cool
        s->set_saturation(s, 0);
        s->set_contrast(s, 1);
        s->set_special_effect(s, 0);
        break;
      case 1: // Toy Vivid
        s->set_saturation(s, 2);
        s->set_contrast(s, 1);
        s->set_special_effect(s, 0);
        break;
      case 2: // VHS '94 / Sepia
        s->set_saturation(s, -1);
        s->set_contrast(s, 0);
        s->set_special_effect(s, 3);
        break;
      case 3: // Ilford B&W
        s->set_saturation(s, -2);
        s->set_contrast(s, 0);
        s->set_special_effect(s, 2);
        break;
      case 4: // Night IR Green
        s->set_brightness(s, 2);
        s->set_contrast(s, 0);
        s->set_special_effect(s, 4);
        break;
      case 5: // Gold 200
        s->set_saturation(s, 1);
        s->set_contrast(s, 0);
        s->set_special_effect(s, 0);
        break;
      case 6: // Instant '79
        s->set_saturation(s, -1);
        s->set_contrast(s, -1);
        s->set_special_effect(s, 3);
        break;
      case 7: // Film Neg
        s->set_saturation(s, 0);
        s->set_contrast(s, 1);
        s->set_special_effect(s, 1);
        break;
    }
  }
  s->set_quality(s, settings.jpegQuality);
  s->set_vflip(s, settings.vflip ? 1 : 0);
  s->set_hmirror(s, settings.hmirror ? 1 : 0);
}

// Compact 3x5 quartz LCD bitmap font: indices 0..9 = digits, 10 = apostrophe, 11 = space
const uint8_t QUARTZ_3X5[12][5] = {
  {0b111, 0b101, 0b101, 0b101, 0b111}, // 0
  {0b010, 0b110, 0b010, 0b010, 0b111}, // 1
  {0b111, 0b001, 0b111, 0b100, 0b111}, // 2
  {0b111, 0b001, 0b111, 0b001, 0b111}, // 3
  {0b101, 0b101, 0b111, 0b001, 0b001}, // 4
  {0b111, 0b100, 0b111, 0b001, 0b111}, // 5
  {0b111, 0b100, 0b111, 0b101, 0b111}, // 6
  {0b111, 0b001, 0b010, 0b010, 0b010}, // 7
  {0b111, 0b101, 0b111, 0b101, 0b111}, // 8
  {0b111, 0b101, 0b111, 0b001, 0b111}, // 9
  {0b010, 0b010, 0b000, 0b000, 0b000}, // '
  {0b000, 0b000, 0b000, 0b000, 0b000}  // space
};

void initBuildTime() {
  const char* d = __DATE__; // e.g. "Dec 30 2026"
  const char* months = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char monStr[4] = {d[0], d[1], d[2], 0};
  const char* found = strstr(months, monStr);
  int mon = found ? ((found - months) / 3) : 0;
  int day = atoi(d + 4);
  int year = atoi(d + 7);
  struct tm t = {};
  t.tm_year = year - 1900;
  t.tm_mon = mon;
  t.tm_mday = day;
  t.tm_hour = 12;
  time_t epoch = mktime(&t);
  struct timeval tv = { .tv_sec = epoch, .tv_usec = 0 };
  settimeofday(&tv, nullptr);
}

String getStampText() {
  time_t now = time(nullptr);
  struct tm* t = localtime(&now);
  char buf[16];
  snprintf(buf, sizeof(buf), "'%02d %02d %02d", (t->tm_year + 1900) % 100, t->tm_mon + 1, t->tm_mday);
  return String(buf);
}

// Note: esp32-camera fmt2rgb888/fmt2jpg uses BGR byte order ([0]=B, [1]=G, [2]=R)
void setPixelBgr(uint8_t* rgb, int w, int h, int x, int y, uint8_t r, uint8_t g, uint8_t b) {
  if (x < 0 || y < 0 || x >= w || y >= h) return;
  size_t off = ((size_t)y * w + x) * 3;
  rgb[off] = b;
  rgb[off + 1] = g;
  rgb[off + 2] = r;
}

void drawDateStampBgr(uint8_t* rgb, int w, int h, const String& stamp, bool irGreen) {
  int scale = max(2, w / 160);
  int charStep = 4 * scale;
  int textW = (int)stamp.length() * charStep;
  int startX = w - textW - scale * 4;
  int startY = h - 5 * scale - scale * 4;
  if (startX < 4) startX = 4;
  if (startY < 4) startY = 4;
  int sh = max(1, scale / 2);
  uint8_t cr = irGreen ? 141 : 255;
  uint8_t cg = irGreen ? 255 : 157;
  uint8_t cb = irGreen ? 170 : 28;

  for (int i = 0; i < (int)stamp.length(); i++) {
    char c = stamp[i];
    int glyph = 11;
    if (c >= '0' && c <= '9') glyph = c - '0';
    else if (c == '\'') glyph = 10;
    int gx = startX + i * charStep;
    for (int row = 0; row < 5; row++) {
      uint8_t bits = QUARTZ_3X5[glyph][row];
      for (int col = 0; col < 3; col++) {
        if ((bits >> (2 - col)) & 1) {
          // Subtle dark drop shadow
          for (int dy = 0; dy < scale; dy++) {
            for (int dx = 0; dx < scale; dx++) {
              setPixelBgr(rgb, w, h, gx + col * scale + dx + sh, startY + row * scale + dy + sh, 12, 8, 6);
            }
          }
          // Glowing quartz amber (#ff9d1c) or phosphor green (#8dffaa) for Night IR
          for (int dy = 0; dy < scale; dy++) {
            for (int dx = 0; dx < scale; dx++) {
              setPixelBgr(rgb, w, h, gx + col * scale + dx, startY + row * scale + dy, cr, cg, cb);
            }
          }
        }
      }
    }
  }
}

// Fast integer PSRAM retro color grader + subtle film grain & corner vignette
// Operates on esp32-camera BGR888 buffer ([0]=B, [1]=G, [2]=R)
void applyRetroFilterBgr(uint8_t* rgb, int w, int h, uint8_t idx) {
  int cx = w / 2;
  int cy = h / 2;
  int maxDistSq = (cx * cx + cy * cy);
  if (maxDistSq < 1) maxDistSq = 1;

  int vigAmt = 0;   // 0..256 darkness at extreme corners
  int grainAmt = 0; // +/- noise amplitude
  switch (idx) {
    case 0: vigAmt = 96;  grainAmt = 8;  break; // CCD Cool
    case 1: vigAmt = 72;  grainAmt = 6;  break; // Toy Vivid
    case 2: vigAmt = 135; grainAmt = 16; break; // VHS '94
    case 3: vigAmt = 115; grainAmt = 16; break; // Ilford B&W
    case 4: vigAmt = 155; grainAmt = 18; break; // Night IR
    case 5: vigAmt = 95;  grainAmt = 11; break; // Gold 200
    case 6: vigAmt = 175; grainAmt = 10; break; // Instant '79
    case 7: vigAmt = 72;  grainAmt = 9;  break; // Film Neg
  }

  uint32_t rng = (uint32_t)millis() ^ 0xA53C9E17u;
  size_t off = 0;

  for (int y = 0; y < h; y++) {
    int dy = y - cy;
    int dySq = dy * dy;
    bool scanDim = ((idx == 2 && (y & 3) == 0) || (idx == 4 && (y % 3) == 0));
    for (int x = 0; x < w; x++, off += 3) {
      int b = rgb[off];
      int g = rgb[off + 1];
      int r = rgb[off + 2];
      int luma = (r * 77 + g * 150 + b * 29) >> 8;

      switch (idx) {
        case 0: { // CCD Cool: unmistakable icy-cyan 2002 compact digicam
          r = ((r - 128) * 122) / 100 + 112;
          g = ((g - 128) * 122) / 100 + 128;
          b = ((b - 128) * 126) / 100 + 150;
          if (luma < 140) {
            r -= (140 - luma) / 7;
            b += (140 - luma) / 5;
          }
          break;
        }
        case 1: { // Toy Vivid: bold sunny disposable-camera pop
          r = luma + ((r - luma) * 185) / 100;
          g = luma + ((g - luma) * 175) / 100;
          b = luma + ((b - luma) * 168) / 100;
          r = ((r - 128) * 128) / 100 + 140;
          g = ((g - 128) * 128) / 100 + 135;
          b = ((b - 128) * 128) / 100 + 126;
          break;
        }
        case 2: { // VHS '94: heavy faded amber-magenta camcorder tape + scanlines
          int sr = (r * 116 + g * 122 + b * 48) >> 8;
          int sg = (r * 78  + g * 136 + b * 36) >> 8;
          int sb = (r * 38  + g * 68  + b * 82) >> 8;
          r = (sr * 212) / 256 + 44;
          g = (sg * 204) / 256 + 26;
          b = (sb * 192) / 256 + 22;
          break;
        }
        case 3: { // Ilford B&W: dramatic high-contrast monochrome zine
          int m = ((luma - 124) * 162) / 100 + 124;
          r = g = b = m;
          break;
        }
        case 4: { // Night IR: intense camcorder phosphor green + scanlines
          int m = ((luma - 108) * 165) / 100 + 136;
          if (m < 0) m = 0;
          if (m > 255) m = 255;
          r = (m * 28) >> 8;
          g = (m * 255) >> 8;
          b = (m * 96) >> 8;
          break;
        }
        case 5: { // Gold 200: rich golden-hour 35mm film
          r = luma + ((r - luma) * 145) / 100;
          g = luma + ((g - luma) * 130) / 100;
          b = luma + ((b - luma) * 88) / 100;
          r = ((r - 128) * 116) / 100 + 154;
          g = ((g - 128) * 112) / 100 + 136;
          b = ((b - 128) * 106) / 100 + 98;
          if (luma < 96) {
            g += (96 - luma) / 7;
            b += (96 - luma) / 6;
          }
          break;
        }
        case 6: { // Instant '79: dreamy milky faded Polaroid print
          r = luma + ((r - luma) * 68) / 100;
          g = luma + ((g - luma) * 68) / 100;
          b = luma + ((b - luma) * 58) / 100;
          r = (r * 176) / 256 + 64;
          g = (g * 180) / 256 + 60;
          b = (b * 158) / 256 + 52;
          break;
        }
        case 7: { // Film Neg: bold inverted analog film strip w/ cool cyan tint
          r = 255 - r;
          g = 255 - g;
          b = 255 - b;
          r = ((r - 128) * 124) / 100 + 110;
          g = ((g - 128) * 124) / 100 + 134;
          b = ((b - 128) * 128) / 100 + 152;
          break;
        }
      }

      if (scanDim) {
        r = (r * 218) >> 8;
        g = (g * 218) >> 8;
        b = (b * 218) >> 8;
      }

      if (grainAmt > 0) {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        int n = (int)(rng % (uint32_t)(grainAmt * 2 + 1)) - grainAmt;
        r += n;
        g += n;
        b += n;
      }

      if (vigAmt > 0) {
        int dx = x - cx;
        int d2 = dx * dx + dySq;
        int t = (d2 << 8) / maxDistSq; // 0 center .. 256 corner
        if (t > 44) {
          int v = ((t - 44) * vigAmt) / 212;
          int gain = 256 - v;
          r = (r * gain) >> 8;
          g = (g * gain) >> 8;
          b = (b * gain) >> 8;
        }
      }

      rgb[off]     = (uint8_t)(b < 0 ? 0 : (b > 255 ? 255 : b));
      rgb[off + 1] = (uint8_t)(g < 0 ? 0 : (g > 255 ? 255 : g));
      rgb[off + 2] = (uint8_t)(r < 0 ? 0 : (r > 255 ? 255 : r));
    }
  }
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

  uint16_t w = fb->width;
  uint16_t h = fb->height;
  bool needStamp = settings.dateStamp;
  bool wroteProcessed = false;

  // Bake authentic retro film grade, subtle grain, vignette, and quartz date stamp in PSRAM
  if (psramFound()) {
    size_t rgbLen = (size_t)w * h * 3;
    uint8_t* rgb = (uint8_t*)ps_malloc(rgbLen);
    if (rgb) {
      if (fmt2rgb888(fb->buf, fb->len, PIXFORMAT_JPEG, rgb)) {
        applyRetroFilterBgr(rgb, w, h, settings.filterIdx);
        if (needStamp) {
          drawDateStampBgr(rgb, w, h, getStampText(), settings.filterIdx == 4);
        }
        uint8_t* jpgOut = nullptr;
        size_t jpgLen = 0;
        int jpgQ = constrain(90 - (int)settings.jpegQuality * 2, 45, 82);
        if (fmt2jpg(rgb, rgbLen, w, h, PIXFORMAT_RGB888, jpgQ, &jpgOut, &jpgLen) && jpgOut && jpgLen > 0) {
          out.write(jpgOut, jpgLen);
          free(jpgOut);
          wroteProcessed = true;
        }
      }
      free(rgb);
    }
  }

  if (!wroteProcessed) {
    out.write(fb->buf, fb->len);
  }
  out.close();
  esp_camera_fb_return(fb);

  // If Live View (240p) is active, smoothly return sensor to QVGA
  if (livePreviewActive && s) {
    s->set_framesize(s, FRAMESIZE_QVGA);
    s->set_quality(s, 18);
  }

  String shortName = String(fname);
  shortName.replace(".jpg", "");
  showToast("SNAP!", shortName, 1100);
  Serial.printf("{\"event\":\"snap\",\"name\":\"%s\",\"w\":%u,\"h\":%u,\"stamped\":%s}\n",
                fname, w, h, (wroteProcessed && needStamp) ? "true" : "false");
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
  bool hasBatt = (batt >= 0 && batt <= 100);

  // Shared top bar (identical on standby & feedback/filter screens)
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print(showWifiScreen ? "WIFI AP" : FILTER_NAMES[settings.filterIdx]);
  display.setCursor(52, 0);
  display.print("Q");
  display.print(settings.jpegQuality);
  display.setCursor(hasBatt ? 98 : 108, 0);
  if (hasBatt) {
    display.print(batt);
    display.print("%");
  } else {
    display.print("USB");
  }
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

  // Button 1: AXP2101 PWR — Short press = Snap photo
  if (pmuIrqFlag || digitalRead(PMU_IRQ_PIN) == LOW) {
    pmuIrqFlag = false;
    pmu.getIrqStatus();
    if (pmu.isPekeyShortPressIrq()) {
      Serial.println("{\"event\":\"btn\",\"id\":\"pwr_short\"}");
      capturePhotoToFlash();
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

void handleLiveToggle() {
  setCorsHeaders();
  bool enable = (server.arg("on") == "1");
  livePreviewActive = enable;
  lastPreviewReqMs = millis();
  sensor_t* s = esp_camera_sensor_get();
  if (s) {
    if (enable) {
      // Always 240p (QVGA 320x240, exact 4:3) for lightweight non-blocking preview
      s->set_framesize(s, FRAMESIZE_QVGA);
      s->set_quality(s, 18);
    } else {
      s->set_framesize(s, getStillFrameSize());
      s->set_quality(s, settings.jpegQuality);
    }
    flushCameraFrames(1);
  }
  server.send(200, "application/json", enable ? "{\"ok\":true,\"live\":true}" : "{\"ok\":true,\"live\":false}");
}

// Non-blocking single-frame 240p JPEG endpoint (replaces infinite MJPEG loop so board never freezes)
void handlePreviewFrame() {
  setCorsHeaders();
  if (!cameraReady) {
    server.send(503, "application/json", "{\"err\":\"camera_not_ready\"}");
    return;
  }
  lastPreviewReqMs = millis();
  sensor_t* s = esp_camera_sensor_get();
  if (s && s->status.framesize != FRAMESIZE_QVGA) {
    livePreviewActive = true;
    s->set_framesize(s, FRAMESIZE_QVGA);
    s->set_quality(s, 18);
    flushCameraFrames(1);
  }
  camera_fb_t* fb = esp_camera_fb_get();
  if (!fb) {
    server.send(500, "application/json", "{\"err\":\"capture_failed\"}");
    return;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("Connection", "close");
  server.setContentLength(fb->len);
  server.send(200, "image/jpeg", "");
  server.client().write(fb->buf, fb->len);
  esp_camera_fb_return(fb);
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
  doc["dateStamp"] = settings.dateStamp;
  doc["vflip"] = settings.vflip;
  doc["hmirror"] = settings.hmirror;
  doc["live"] = livePreviewActive;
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

void handleStamp() {
  setCorsHeaders();
  if (server.hasArg("on")) {
    settings.dateStamp = (server.arg("on").toInt() != 0);
    saveSettings();
    showToast("STAMP", settings.dateStamp ? "ON!" : "OFF", 850);
  }
  server.send(200, "application/json", settings.dateStamp ? "{\"ok\":true,\"dateStamp\":true}" : "{\"ok\":true,\"dateStamp\":false}");
}

void handleSetTime() {
  setCorsHeaders();
  if (server.hasArg("y") && server.hasArg("m") && server.hasArg("d")) {
    struct tm t = {};
    t.tm_year = constrain(server.arg("y").toInt() - 1900, 100, 200);
    t.tm_mon = constrain(server.arg("m").toInt() - 1, 0, 11);
    t.tm_mday = constrain(server.arg("d").toInt(), 1, 31);
    t.tm_hour = constrain(server.arg("h").toInt(), 0, 23);
    t.tm_min = constrain(server.arg("min").toInt(), 0, 59);
    t.tm_sec = constrain(server.arg("s").toInt(), 0, 59);
    time_t epoch = mktime(&t);
    struct timeval tv = { .tv_sec = epoch, .tv_usec = 0 };
    settimeofday(&tv, nullptr);
  }
  server.send(200, "application/json", String("{\"ok\":true,\"stamp\":\"") + getStampText() + "\"}");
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

  initBuildTime();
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
  server.on("/stream", HTTP_GET, handlePreviewFrame);
  server.on("/api/preview", HTTP_GET, handlePreviewFrame);
  server.on("/api/live", HTTP_GET, handleLiveToggle);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/photos", HTTP_GET, handleListPhotos);
  server.on("/api/photo", HTTP_GET, handleGetPhoto);
  server.on("/api/delete", HTTP_DELETE, handleDeletePhoto);
  server.on("/api/capture", HTTP_POST, handleCapture);
  server.on("/api/filter", HTTP_GET, handleFilter);
  server.on("/api/exposure", HTTP_GET, handleExposure);
  server.on("/api/orient", HTTP_GET, handleOrient);
  server.on("/api/stamp", HTTP_GET, handleStamp);
  server.on("/api/time", HTTP_GET, handleSetTime);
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

  // Auto-release 240p live preview back to still resolution after 12s idle
  if (livePreviewActive && (millis() - lastPreviewReqMs > 12000)) {
    livePreviewActive = false;
    sensor_t* s = esp_camera_sensor_get();
    if (s) {
      s->set_framesize(s, getStillFrameSize());
      s->set_quality(s, settings.jpegQuality);
    }
  }

  if (millis() - lastOledRefresh >= 250) {
    lastOledRefresh = millis();
    drawOled();
  }
}
