# Konverzácia o vývoji ESP32 ProgressCube

Túto konverzáciu som uložil ako dokumentáciu celého procesu — od vybalenia hardvéru až po finálne funkčné zariadenie.

## Zhrnutie projektu

**Hardvér:** Waveshare ESP32-S3-LCD-1.3-C (ESP32-S3 + 1.3" IPS displej 240×240 + hranol pre 3D efekt)

**Cieľ:** Gadget, ktorý zobrazuje progress bar z webového API, určený pre malé prevádzky na sledovanie checklist úloh zamestnancov.

**Výsledok:** Funkčné zariadenie, ktoré:
- Sa pripojí na WiFi automaticky
- Stiahne si postavičku (2 obrázky - oči otvorené/zatvorené) 
- Animuje žmurkanie lokálne (každé 2-5 sekúnd)
- Každých 10 sekúnd stiahne progress z JSON API
- Zobrazuje progress bar s percentami cez spodok obrazovky
- Obraz je správne zrkadlený pre hranol

## Kľúčové kroky riešenia

### 1. Identifikácia hardvéru
- ESP32-S3-LCD-1.3-C od Waveshare
- Displej: ST7789V2 radič, 240×240 IPS
- Komunikačný čip: CH343P (USB-serial)
- Piny displeja: DC=38, CS=39, SCK=40, MOSI=41, RST=42, BL=20

### 2. Riešenie problému s ovládačom (macOS)
- Vstavaný macOS ovládač pre CH343 mal problémy s flashovaním (chyba 0107)
- Riešenie: oficiálny WCH CH34xVCPDriver z GitHubu
- Po inštalácii sa zariadenie ukázalo ako `/dev/cu.wchusbserial...`

### 3. Vývoj firmvéru
- Arduino IDE s ESP32 platformou
- Knižnice: LovyanGFX (displej), JPEGDEC (obrázky)
- Architektúra: stiahnutie grafiky pri štarte, animácia lokálne, JSON API pre dáta

### 4. Whitelabel potenciál
Diskutovali sme škálovanie pre flotilu zariadení:
- Captive portal párovanie (žiadne manuálne nastavovanie WiFi)
- OTA aktualizácie
- Centrálne API pre všetky zariadenia
- Branding cez server, nie cez firmvér

## Technické detaily implementácie

### WiFi a HTTP
```cpp
WiFi.begin(SSID, PASS);
HTTPClient http;
WiFiClientSecure secureClient; // pre HTTPS
```

### Displej a PSRAM buffery
```cpp
LGFX_Sprite frame(&lcd);      // hlavný kompozitný buffer
LGFX_Sprite charOpen(&lcd);   // postavička - oči otvorené  
LGFX_Sprite charBlink(&lcd);  // postavička - oči zatvorené
```

### JPEG dekódovanie
```cpp
JPEGDEC jpeg;
jpeg.openRAM(data, len, jpegDrawCb);
jpeg.setPixelType(RGB565_BIG_ENDIAN);
```

### Animácia žmurkania
```cpp
if (!eyesClosed && now >= nextBlinkAt) {
    eyesClosed = true;
    blinkUntil = now + BLINK_LEN_MS;
    nextBlinkAt = now + random(BLINK_MIN_GAP_MS, BLINK_MAX_GAP_MS);
}
```

## API špecifikácia pre web

### Progress endpoint
```
GET /cube/progress.json?token=...
Content-Type: application/json

{"progress": 73}  // 0-100
```

### Obrázky postavičky  
```
GET /cube/character_open.jpg   // oči otvorené
GET /cube/character_blink.jpg  // oči zatvorené
```

**Požiadavky:**
- Presne 240×240 px
- JPEG baseline (nie progressive)
- Spodných ~50px voľných pre progress bar
- Do ~100KB každý

## Príkazy na kompiláciu

```bash
# Inštalácia platformy a knižníc (raz)
arduino-cli core install esp32:esp32
arduino-cli lib install LovyanGFX JPEGDEC

# Kompilácia
arduino-cli compile --fqbn "esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB" ProgressCube

# Nahratie (macOS s WCH ovládačom)
arduino-cli upload -p /dev/cu.wchusbserial... --fqbn "esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB" ProgressCube

# Sledovanie výstupu
arduino-cli monitor -p /dev/cu.wchusbserial... -c baudrate=115200
```

## Ovládanie

**Tlačidlo BOOT:** Cykluje orientáciu displeja (0-7), ukladá do EEPROM. Pre hranol sú správne zrkadlené orientácie 4-7.

**Automatické obnovenie:** Po výpadku WiFi/prúdu sa zariadenie samo reštartuje a pokračuje v činnosti.

## Vývojové prostredie

- **Hardware:** Waveshare ESP32-S3-LCD-1.3-C (~25€)
- **Software:** Arduino CLI, platformio alebo Arduino IDE
- **OS:** Testované na macOS s WCH ovládačom
- **Náklady:** ~30€/kus vrátane krabičky, pri väčších sériách menej

Celá konverzácia prebiehala 12. júna 2026, od 9:16 do 13:11 UTC+2.