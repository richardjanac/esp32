# ProgressCube

Firmvér pre **Waveshare ESP32-S3-LCD-1.3-C** (kocka s hranolom). Pri štarte si
stiahne 2 obrázky postavičky (oči otvorené / zatvorené), žmurkanie animuje
lokálne a každých 10 sekúnd si stiahne hodnotu progresu z JSON endpointu.
Progress bar kreslí cez spodok obrazovky. Obraz je zrkadlený pre hranol.

## Čo musí byť na webe

1. `progress.json` — JSON `{"progress": 0-100}`, Content-Type `application/json`
2. `character_open.jpg` + `character_blink.jpg` — postavička, presne
   **240 × 240 px**, **JPEG baseline** (nie progressive), spodných ~50 px
   voľných pre progress bar, nezrkadlené

## Konfigurácia

Všetko je na začiatku súboru `ProgressCube/ProgressCube.ino`:

| Konštanta | Význam |
|---|---|
| `WIFI_SSID`, `WIFI_PASS` | prihlasovacie údaje na 2.4GHz WiFi |
| `PROGRESS_URL` | URL JSON endpointu s progresom |
| `CHAR_OPEN_URL`, `CHAR_BLINK_URL` | URL obrázkov postavičky |
| `REFRESH_MS` | ako často sa číta progress (ms) |
| `BLINK_MIN_GAP_MS`, `BLINK_MAX_GAP_MS`, `BLINK_LEN_MS` | rytmus žmurkania |
| `DEFAULT_ROTATION` | orientácia displeja: 0–3 normálne, 4–7 zrkadlené (hranol) |
| `BRIGHTNESS` | jas podsvietenia 0–255 |

## Tlačidlo BOOT

Krátke stlačenie tlačidla BOOT cykluje orientáciu displeja (0–7) a uloží ju
do pamäte. Ak je obraz cez hranol otočený alebo zrkadlený zle, stláčaj BOOT,
kým nebude správny.

## Kompilácia a nahratie (macOS, arduino-cli)

```bash
# kompilácia
arduino-cli compile --fqbn "esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB" ProgressCube

# nahratie (port over cez: ls /dev/cu.usbmodem*)
arduino-cli upload -p /dev/cu.usbmodem595B0605801 --fqbn "esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB" ProgressCube

# sledovanie výpisu zo zariadenia
arduino-cli monitor -p /dev/cu.usbmodem595B0605801 -c baudrate=115200
```

Potrebné knižnice (inštalujú sa raz): `arduino-cli lib install LovyanGFX JPEGDEC`

## Hardvér (pre referenciu)

- ESP32-S3R8, 16 MB flash, 8 MB PSRAM, WiFi 2.4 GHz
- displej 1.3" IPS 240×240, radič ST7789V2 cez SPI
- piny displeja: DC=38, CS=39, SCK=40, MOSI=41, RST=42, podsvietenie=20
- sériový port cez CH343 (na Macu `/dev/cu.usbmodem…`)
