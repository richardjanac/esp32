// ============================================================================
// ProgressCube — Waveshare ESP32-S3-LCD-1.3-C (kocka s hranolom)
//
// Pri starte si stiahne 2 obrazky postavicky (oci otvorene / zatvorene),
// ulozi ich do PSRAM a zmurkanie animuje lokalne. Kazdych REFRESH_MS
// si stiahne progress z JSON endpointu a kresli progress bar
// cez spodok obrazovky.
//
// Tlacidlo BOOT (kratke stlacenie) cykluje orientaciu displeja (0-7)
// a ulozi ju do pamate — pre hranol su spravne zrkadlene polohy (4-7).
// ============================================================================

#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <JPEGDEC.h>

// ----------------------------- KONFIGURACIA --------------------------------
const char* WIFI_SSID = "vParku_extrarouter_VDSL_IoT";
const char* WIFI_PASS = "Fleck.300.Paddock";

const char* PROGRESS_URL = "https://heypaddock.com/cube/progress.json?token=gxmusxefwbmqani70fo1eaoohzzvl";
const char* CHAR_OPEN_URL  = "https://heypaddock.com/cube/character_open.jpg";
const char* CHAR_BLINK_URL = "https://heypaddock.com/cube/character_blink.jpg";

const uint32_t REFRESH_MS       = 10000;  // ako casto citat progress
const uint8_t  DEFAULT_ROTATION = 4;      // 0-3 normalne, 4-7 zrkadlene (hranol)
const uint8_t  BRIGHTNESS       = 200;    // podsvietenie 0-255

// Zmurkanie
const uint32_t BLINK_MIN_GAP_MS = 2000;
const uint32_t BLINK_MAX_GAP_MS = 5500;
const uint32_t BLINK_LEN_MS     = 160;
// ----------------------------------------------------------------------------

// Piny displeja podla oficialnej schemy Waveshare ESP32-S3-LCD-1.3:
// DC=38, CS=39, SCK=40, MOSI=41, RST=42, podsvietenie BL=20
class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789 _panel;
  lgfx::Bus_SPI      _bus;
  lgfx::Light_PWM    _light;
public:
  LGFX() {
    {
      auto cfg = _bus.config();
      cfg.spi_host    = SPI2_HOST;
      cfg.spi_mode    = 0;
      cfg.freq_write  = 80000000;
      cfg.freq_read   = 16000000;
      cfg.use_lock    = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk    = 40;
      cfg.pin_mosi    = 41;
      cfg.pin_miso    = -1;
      cfg.pin_dc      = 38;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs        = 39;
      cfg.pin_rst       = 42;
      cfg.pin_busy      = -1;
      cfg.panel_width   = 240;
      cfg.panel_height  = 240;
      cfg.memory_width  = 240;
      cfg.memory_height = 320;
      cfg.offset_x      = 0;
      cfg.offset_y      = 0;
      cfg.invert        = true;   // IPS panel
      cfg.rgb_order     = false;
      cfg.bus_shared    = false;
      _panel.config(cfg);
    }
    {
      auto cfg = _light.config();
      cfg.pin_bl      = 20;
      cfg.invert      = false;
      cfg.freq        = 12000;
      cfg.pwm_channel = 7;
      _light.config(cfg);
      _panel.setLight(&_light);
    }
    setPanel(&_panel);
  }
};

LGFX        lcd;
LGFX_Sprite frame(&lcd);      // kompozitny buffer, posiela sa na displej
LGFX_Sprite charOpen(&lcd);   // postavicka - oci otvorene
LGFX_Sprite charBlink(&lcd);  // postavicka - oci zatvorene
JPEGDEC     jpeg;
Preferences prefs;

constexpr int    BOOT_BTN     = 0;
constexpr size_t MAX_DL_SIZE  = 300 * 1024;
uint8_t* dlBuf    = nullptr;
uint8_t  rotation = DEFAULT_ROTATION;

float    progressPct   = -1;   // -1 = este nenacitane
bool     charsLoaded   = false;
uint8_t  fetchFailures = 0;

// ---------------------------------------------------------------------------
// JPEG dekoder kresli do prave aktivneho ciela
LGFX_Sprite* jpegTarget = nullptr;

int jpegDrawCb(JPEGDRAW* d) {
  jpegTarget->pushImage(d->x, d->y, d->iWidth, d->iHeight, (uint16_t*)d->pPixels);
  return 1;
}

bool decodeJpegTo(LGFX_Sprite& dst, uint8_t* data, size_t len) {
  jpegTarget = &dst;
  if (!jpeg.openRAM(data, len, jpegDrawCb)) return false;
  jpeg.setPixelType(RGB565_BIG_ENDIAN);
  bool ok = jpeg.decode(0, 0, 0);
  jpeg.close();
  return ok;
}

// ---------------------------------------------------------------------------
// HTTP GET do dlBuf, vrati pocet bajtov alebo 0 pri chybe
size_t httpDownload(const char* url) {
  HTTPClient http;
  WiFiClientSecure secureClient;
  WiFiClient plainClient;
  bool isHttps = strncmp(url, "https", 5) == 0;

  if (isHttps) {
    secureClient.setInsecure();
    if (!http.begin(secureClient, url)) return 0;
  } else {
    if (!http.begin(plainClient, url)) return 0;
  }

  http.setTimeout(8000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    Serial.printf("HTTP %d pre %s\n", code, url);
    http.end();
    return 0;
  }

  int len = http.getSize();
  size_t got = 0;
  WiFiClient* stream = http.getStreamPtr();
  uint32_t t0 = millis();

  if (len > 0 && (size_t)len <= MAX_DL_SIZE) {
    while (got < (size_t)len && millis() - t0 < 10000) {
      size_t avail = stream->available();
      if (avail) got += stream->readBytes(dlBuf + got, min(avail, (size_t)len - got));
      else delay(5);
    }
    if (got != (size_t)len) got = 0;
  } else if (len == -1) {
    // chunked / nezname Content-Length — citaj kym spojenie zije
    while (http.connected() && millis() - t0 < 10000 && got < MAX_DL_SIZE) {
      size_t avail = stream->available();
      if (avail) got += stream->readBytes(dlBuf + got, min(avail, MAX_DL_SIZE - got));
      else delay(5);
    }
  }

  http.end();
  return got;
}

// ---------------------------------------------------------------------------
void showStatus(const char* line1, const char* line2, uint16_t color) {
  frame.fillScreen(frame.color565(13, 17, 23));
  frame.setTextDatum(textdatum_t::middle_center);
  frame.setFont(&fonts::FreeSansBold12pt7b);
  frame.setTextColor(color);
  frame.drawString(line1, 120, 100);
  frame.setFont(&fonts::FreeSans9pt7b);
  frame.setTextColor(TFT_WHITE);
  frame.drawString(line2, 120, 140);
  frame.pushSprite(0, 0);
}

bool loadCharacters() {
  showStatus("Postavicka", "stahujem...", TFT_CYAN);

  size_t n = httpDownload(CHAR_OPEN_URL);
  if (!n || !decodeJpegTo(charOpen, dlBuf, n)) {
    Serial.println("Nepodarilo sa nacitat character_open.jpg");
    return false;
  }
  n = httpDownload(CHAR_BLINK_URL);
  if (!n || !decodeJpegTo(charBlink, dlBuf, n)) {
    Serial.println("Nepodarilo sa nacitat character_blink.jpg");
    return false;
  }
  Serial.println("Postavicka nacitana");
  return true;
}

bool fetchProgress() {
  size_t n = httpDownload(PROGRESS_URL);
  if (!n) return false;
  dlBuf[min(n, MAX_DL_SIZE - 1)] = 0;

  const char* p = strstr((char*)dlBuf, "progress");
  if (!p) return false;
  p = strchr(p, ':');
  if (!p) return false;
  float v = atof(p + 1);
  if (v < 0) v = 0;
  if (v > 100) v = 100;
  progressPct = v;
  Serial.printf("Progress: %.1f%%\n", progressPct);
  return true;
}

// ---------------------------------------------------------------------------
void renderFrame(bool eyesClosed) {
  // postavicka ako podklad
  if (charsLoaded) {
    LGFX_Sprite& src = eyesClosed ? charBlink : charOpen;
    src.pushSprite(&frame, 0, 0);
  } else {
    frame.fillScreen(frame.color565(13, 17, 23));
  }

  // progress bar v spodnych ~40px
  const int x = 24, y = 200, w = 192, h = 24, r = 12;
  frame.fillRoundRect(x, y, w, h, r, frame.color565(30, 38, 48));

  if (progressPct >= 0) {
    int fillW = (int)(w * progressPct / 100.0f);
    uint16_t fillCol = frame.color565(92, 200, 178);   // teal ako postavicka
    if (fillW >= h) {
      frame.fillRoundRect(x, y, fillW, h, r, fillCol);
      frame.fillRoundRect(x + 4, y + 4, fillW - 8, 5, 2, frame.color565(160, 230, 215));
    } else if (fillW > 0) {
      frame.fillCircle(x + r, y + r, r - 2, fillCol);
    }

    // percenta v strede baru
    char txt[8];
    snprintf(txt, sizeof(txt), "%d%%", (int)(progressPct + 0.5f));
    // text s jemnym svetlym tienom, aby bol citatelny na vyplnenej aj prazdnej casti
    frame.setTextDatum(textdatum_t::middle_center);
    frame.setFont(&fonts::FreeSansBold9pt7b);
    frame.setTextColor(TFT_WHITE);
    frame.drawString(txt, x + w / 2 + 1, y + h / 2 + 1);
    frame.setTextColor(frame.color565(13, 17, 23));
    frame.drawString(txt, x + w / 2, y + h / 2);
  } else {
    frame.setTextDatum(textdatum_t::middle_center);
    frame.setFont(&fonts::FreeSans9pt7b);
    frame.setTextColor(frame.color565(120, 130, 140));
    frame.drawString("...", x + w / 2, y + h / 2);
  }

  frame.drawRoundRect(x, y, w, h, r, frame.color565(60, 70, 85));
  frame.pushSprite(0, 0);
}

// ---------------------------------------------------------------------------
void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.printf("Pripajam sa na WiFi: %s\n", WIFI_SSID);

  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
    showStatus("WiFi", "pripajam sa...", TFT_CYAN);
    delay(400);
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("Pripojene, IP: %s\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("WiFi sa nepodarilo pripojit");
    showStatus("WiFi zlyhalo", "skontroluj router", TFT_ORANGE);
  }
}

void handleButton(bool& needRedraw) {
  static bool wasDown = false;
  bool down = digitalRead(BOOT_BTN) == LOW;
  if (down && !wasDown) {
    rotation = (rotation + 1) % 8;
    lcd.setRotation(rotation);
    prefs.putUChar("rot", rotation);
    Serial.printf("Rotacia: %u\n", rotation);
    needRedraw = true;
  }
  wasDown = down;
}

// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  pinMode(BOOT_BTN, INPUT_PULLUP);

  prefs.begin("cube", false);
  rotation = prefs.getUChar("rot", DEFAULT_ROTATION);

  lcd.init();
  lcd.setRotation(rotation);
  lcd.setBrightness(BRIGHTNESS);

  frame.setColorDepth(16);
  frame.setPsram(true);
  frame.createSprite(240, 240);
  charOpen.setColorDepth(16);
  charOpen.setPsram(true);
  charOpen.createSprite(240, 240);
  charBlink.setColorDepth(16);
  charBlink.setPsram(true);
  charBlink.createSprite(240, 240);

  dlBuf = (uint8_t*)ps_malloc(MAX_DL_SIZE);

  showStatus("ProgressCube", "startujem...", TFT_WHITE);
  connectWiFi();

  if (WiFi.status() == WL_CONNECTED) {
    charsLoaded = loadCharacters();
    fetchProgress();
  }
  renderFrame(false);
}

void loop() {
  static uint32_t lastFetch     = 0;
  static uint32_t nextBlinkAt   = millis() + BLINK_MIN_GAP_MS;
  static uint32_t blinkUntil    = 0;
  static bool     eyesClosed    = false;
  static uint32_t lastCharRetry = 0;

  bool needRedraw = false;
  handleButton(needRedraw);
  uint32_t now = millis();

  // zmurkanie
  if (!eyesClosed && now >= nextBlinkAt) {
    eyesClosed = true;
    blinkUntil = now + BLINK_LEN_MS;
    needRedraw = true;
  } else if (eyesClosed && now >= blinkUntil) {
    eyesClosed = false;
    nextBlinkAt = now + random(BLINK_MIN_GAP_MS, BLINK_MAX_GAP_MS);
    needRedraw = true;
  }

  // obnova progresu
  if (now - lastFetch >= REFRESH_MS || lastFetch == 0) {
    lastFetch = now;
    if (WiFi.status() == WL_CONNECTED) {
      float prev = progressPct;
      if (fetchProgress()) {
        fetchFailures = 0;
        if (progressPct != prev) needRedraw = true;
      } else if (++fetchFailures >= 5) {
        progressPct = -1;  // po 5 zlyhaniach ukaz "..."
        needRedraw = true;
      }
    } else {
      WiFi.reconnect();
    }
  }

  // ak sa postavicku nepodarilo stiahnut, skus znova kazdu minutu
  if (!charsLoaded && WiFi.status() == WL_CONNECTED && now - lastCharRetry > 60000) {
    lastCharRetry = now;
    charsLoaded = loadCharacters();
    needRedraw = true;
  }

  if (needRedraw) renderFrame(eyesClosed);
  delay(15);
}
