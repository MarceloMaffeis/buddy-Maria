#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <XPT2046_Touchscreen.h>
#include <DHT.h>

// ===== Confirmed Goouuu ESP32-S3 V1.3 Pinout =====
// 2.8" TFT ILI9341 (SPI)
static constexpr int PIN_TFT_CS   = 14;
static constexpr int PIN_TFT_RST  = 21;
static constexpr int PIN_TFT_DC   = 47;
static constexpr int PIN_TFT_MOSI = 45;
static constexpr int PIN_TFT_SCK  = 3;
static constexpr int PIN_TFT_MISO = 46;

// XPT2046 Touch (bit-banged SPI so it can cleanly share GPIO 2 with DHT11)
static constexpr int PIN_T_CS   = 1;
static constexpr int PIN_T_CLK  = 42;
static constexpr int PIN_T_DIN  = 2;
static constexpr int PIN_T_DO   = 41;

// Onboard peripherals
static constexpr int PIN_DHT11  = 2;   // Shared with T_DIN (multiplexed cleanly)
static constexpr int PIN_POT    = 4;   // ADC1 potentiometer pin
static constexpr int PIN_BOOT   = 0;   // BOOT button (active LOW)
static constexpr int PIN_RGB    = 48;  // WS2812B RGB LED

// Extra candidate pins to detect expansion KEY button presses safely
static constexpr int KEY_SCAN_PINS[] = {5, 6, 7, 8, 9, 10, 11, 12, 13, 15, 16, 17, 18, 38, 39, 40};
static int keyBaseline[sizeof(KEY_SCAN_PINS) / sizeof(KEY_SCAN_PINS[0])];

SPIClass tftSPI(HSPI);
Adafruit_ILI9341 tft(&tftSPI, PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_RST);
XPT2046_Touchscreen ts(PIN_T_CS);
DHT dht(PIN_DHT11, DHT11);

// RGB565 colors
static constexpr uint16_t C_BG      = 0x0841; // Dark slate
static constexpr uint16_t C_HEADER  = 0x0255; // Deep blue
static constexpr uint16_t C_CARD    = 0x10A3; // Card dark
static constexpr uint16_t C_BORDER  = 0x39E7; // Subtle gray
static constexpr uint16_t C_WHITE   = 0xFFFF;
static constexpr uint16_t C_GREEN   = 0x07E0;
static constexpr uint16_t C_YELLOW  = 0xFFE0;
static constexpr uint16_t C_CYAN    = 0x07FF;
static constexpr uint16_t C_RED     = 0xF800;
static constexpr uint16_t C_ORANGE  = 0xFD20;
static constexpr uint16_t C_MAGENTA = 0xF81F;

// Shared state
static bool psramTestOk = false;
static volatile int wifiCount = -1;
static char wifiTopSsid[24] = "Escaneando...";
static volatile int wifiTopRssi = 0;
static volatile bool wifiUpdated = false;

static float lastTemp = NAN;
static float lastHum = NAN;
static bool dhtOk = false;

static int lastPot = -1;
static int lastActiveKeyPin = -1;
static bool lastBootPressed = false;
static uint8_t rgbPhase = 0;

// Touch drawing pad bounds (portrait 240x320)
static constexpr int PAD_X = 8;
static constexpr int PAD_Y = 224;
static constexpr int PAD_W = 224;
static constexpr int PAD_H = 88;

// ===== PSRAM 64 KiB read/write test =====
static bool testPsram64K() {
    constexpr size_t N = 65536;
    uint8_t* buf = (uint8_t*)ps_malloc(N);
    if (!buf) return false;
    bool ok = true;
    for (size_t i = 0; i < N; i++) buf[i] = (uint8_t)((i * 37 + 0x5A) & 0xFF);
    for (size_t i = 0; i < N; i++) {
        if (buf[i] != (uint8_t)((i * 37 + 0x5A) & 0xFF)) { ok = false; break; }
    }
    free(buf);
    return ok;
}

// ===== Background Wi-Fi scanner =====
static void wifiScanTask(void*) {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(false, false);
    for (;;) {
        int n = WiFi.scanNetworks(false, false);
        if (n >= 0) {
            wifiCount = n;
            if (n > 0) {
                int best = 0;
                for (int i = 1; i < n; i++) {
                    if (WiFi.RSSI(i) > WiFi.RSSI(best)) best = i;
                }
                String s = WiFi.SSID(best);
                if (s.length() == 0) s = "<Oculta>";
                snprintf(wifiTopSsid, sizeof(wifiTopSsid), "%.17s", s.c_str());
                wifiTopRssi = WiFi.RSSI(best);
            } else {
                snprintf(wifiTopSsid, sizeof(wifiTopSsid), "Nenhuma rede");
                wifiTopRssi = 0;
            }
            WiFi.scanDelete();
            wifiUpdated = true;
            Serial.printf("[WiFi] %d redes | Melhor: %s (%d dBm)\n", n, wifiTopSsid, wifiTopRssi);
        }
        vTaskDelay(pdMS_TO_TICKS(15000));
    }
}

// ===== XPT2046 Hardware SPI Touch Reader (FSPI) =====
static bool readTouchRaw(uint16_t& rawX, uint16_t& rawY, uint16_t& rawZ) {
    if (!ts.touched()) return false;
    TS_Point p = ts.getPoint();
    // Filter out invalid/floating readings (0 or 4095)
    if (p.z < 350 || p.z > 3900) return false;
    if (p.x < 100 || p.x > 4000 || p.y < 100 || p.y > 4000) return false;
    rawX = p.x;
    rawY = p.y;
    rawZ = p.z;
    return true;
}

// ===== UI Drawing Helpers =====
static void drawStaticUI() {
    tft.fillScreen(C_BG);

    // Header
    tft.fillRect(0, 0, 240, 28, C_HEADER);
    tft.setTextColor(C_WHITE);
    tft.setTextSize(2);
    tft.setCursor(8, 6);
    tft.print("TESTE ESP32-S3");

    // Card 1: Memory
    tft.fillRoundRect(6, 34, 228, 36, 5, C_CARD);
    tft.drawRoundRect(6, 34, 228, 36, 5, C_BORDER);
    tft.setTextSize(1);
    tft.setTextColor(C_CYAN);
    tft.setCursor(12, 40);
    tft.printf("FLASH: %u MB [OK]", ESP.getFlashChipSize() / (1024 * 1024));
    tft.setTextColor(psramTestOk ? C_GREEN : C_RED);
    tft.setCursor(12, 54);
    tft.printf("PSRAM: %u KB  Teste 64K: %s",
               ESP.getPsramSize() / 1024,
               psramTestOk ? "OK" : "FALHA");

    // Card 2: Wi-Fi
    tft.fillRoundRect(6, 75, 228, 36, 5, C_CARD);
    tft.drawRoundRect(6, 75, 228, 36, 5, C_BORDER);
    tft.setTextColor(C_YELLOW);
    tft.setCursor(12, 81);
    tft.print("WI-FI 2.4GHz: Escaneando...");

    // Card 3: DHT11 + Potentiometer
    tft.fillRoundRect(6, 116, 228, 48, 5, C_CARD);
    tft.drawRoundRect(6, 116, 228, 48, 5, C_BORDER);
    tft.setTextColor(C_WHITE);
    tft.setCursor(12, 122);
    tft.print("DHT11: lendo...");
    tft.setCursor(12, 140);
    tft.print("POT (G4):");

    // Card 4: RGB LED + Buttons
    tft.fillRoundRect(6, 169, 228, 46, 5, C_CARD);
    tft.drawRoundRect(6, 169, 228, 46, 5, C_BORDER);
    tft.setTextColor(C_WHITE);
    tft.setCursor(12, 176);
    tft.print("LED RGB (G48):");
    tft.setCursor(12, 196);
    tft.print("BOTOES: ");

    // Card 5: Touch Draw Pad
    tft.fillRect(PAD_X, PAD_Y, PAD_W, PAD_H, 0x0000);
    tft.drawRect(PAD_X - 1, PAD_Y - 1, PAD_W + 2, PAD_H + 2, C_CYAN);
    tft.setTextSize(1);
    tft.setTextColor(C_BORDER);
    tft.setCursor(PAD_X + 26, PAD_Y + 38);
    tft.print("TOQUE AQUI PARA TESTAR TOUCH");
    // Clear button inside top-right of pad
    tft.fillRect(PAD_X + PAD_W - 44, PAD_Y + 2, 42, 14, C_HEADER);
    tft.setTextColor(C_WHITE);
    tft.setCursor(PAD_X + PAD_W - 40, PAD_Y + 5);
    tft.print("LIMPAR");
}

static void updateWifiCard() {
    tft.fillRect(10, 79, 220, 28, C_CARD);
    tft.setTextSize(1);
    if (wifiCount > 0) {
        tft.setTextColor(C_GREEN);
        tft.setCursor(12, 81);
        tft.printf("WI-FI [OK]: %d redes achadas", wifiCount);
        tft.setTextColor(C_WHITE);
        tft.setCursor(12, 95);
        tft.printf("Top: %s (%d dBm)", wifiTopSsid, wifiTopRssi);
    } else if (wifiCount == 0) {
        tft.setTextColor(C_ORANGE);
        tft.setCursor(12, 81);
        tft.print("WI-FI: 0 redes encontradas");
    }
}

static void updateDhtCard() {
    tft.fillRect(10, 120, 220, 14, C_CARD);
    tft.setTextSize(1);
    tft.setCursor(12, 122);
    if (dhtOk) {
        tft.setTextColor(C_GREEN);
        tft.printf("DHT11 [OK]: %.1f C  |  %.0f%% Umid", lastTemp, lastHum);
    } else {
        tft.setTextColor(C_ORANGE);
        tft.print("DHT11: sem sinal (ver jumper P8)");
    }
}

static void updatePotCard(int val) {
    tft.fillRect(68, 138, 162, 20, C_CARD);
    int pct = (val * 100) / 4095;
    int barW = (val * 96) / 4095;
    tft.drawRect(70, 140, 100, 12, C_BORDER);
    tft.fillRect(72, 142, barW, 8, C_CYAN);
    tft.setTextSize(1);
    tft.setTextColor(C_WHITE);
    tft.setCursor(176, 142);
    tft.printf("%3d%%", pct);
}

static void updateRgbCard(uint8_t phase) {
    struct RgbSpec { const char* name; uint8_t r, g, b; uint16_t c565; };
    static constexpr RgbSpec colors[] = {
        {"VERMELHO", 32,  0,  0, C_RED},
        {"VERDE",     0, 32,  0, C_GREEN},
        {"AZUL",      0,  0, 32, 0x001F},
        {"AMARELO",  24, 24,  0, C_YELLOW},
        {"CIANO",     0, 24, 24, C_CYAN},
        {"ROXO",     24,  0, 24, C_MAGENTA},
    };
    const auto& c = colors[phase % 6];
    neopixelWrite(PIN_RGB, c.r, c.g, c.b);

    tft.fillRect(104, 173, 124, 16, C_CARD);
    tft.fillRoundRect(106, 174, 16, 12, 3, c.c565);
    tft.setTextSize(1);
    tft.setTextColor(c.c565);
    tft.setCursor(128, 176);
    tft.print(c.name);
}

static void updateButtonCard(bool bootPressed, int keyPin) {
    tft.fillRect(60, 193, 170, 16, C_CARD);
    tft.setTextSize(1);
    tft.setCursor(62, 196);
    if (bootPressed) {
        tft.setTextColor(C_GREEN);
        tft.print("BOOT PRESSIONADO!");
    } else if (keyPin >= 0) {
        tft.setTextColor(C_YELLOW);
        tft.printf("KEY PRESSIONADO (G%d)!", keyPin);
    } else {
        tft.setTextColor(C_BORDER);
        tft.print("Soltos (aperte BOOT/KEY)");
    }
}

void setup() {
    Serial.begin(115200);
    delay(600);
    Serial.println("\n=== DIAGNOSTICO COMPLETO ESP32-S3 + GOOUUU V1.3 ===");

    pinMode(PIN_BOOT, INPUT_PULLUP);
    pinMode(PIN_T_CS, OUTPUT);
    digitalWrite(PIN_T_CS, HIGH);
    pinMode(PIN_T_DIN, INPUT_PULLUP);
    analogReadResolution(12);

    // Record baseline for extra GPIO pins so pressing expansion KEY can be auto-detected
    for (size_t i = 0; i < sizeof(KEY_SCAN_PINS) / sizeof(KEY_SCAN_PINS[0]); i++) {
        pinMode(KEY_SCAN_PINS[i], INPUT_PULLUP);
        delayMicroseconds(10);
        keyBaseline[i] = digitalRead(KEY_SCAN_PINS[i]);
    }

    // Memory test
    psramTestOk = testPsram64K();
    Serial.printf("[MEM] Flash=%u MB | PSRAM=%u KB | 64K Test=%s\n",
                  ESP.getFlashChipSize() / (1024 * 1024),
                  ESP.getPsramSize() / 1024,
                  psramTestOk ? "OK" : "FAIL");

    // TFT init (upright portrait 240x320)
    tftSPI.begin(PIN_TFT_SCK, PIN_TFT_MISO, PIN_TFT_MOSI, PIN_TFT_CS);
    tft.begin(27000000);
    tft.setRotation(0);

    drawStaticUI();
    updateRgbCard(0);
    updateButtonCard(false, -1);

    // Probe DHT11 once before starting Touch FSPI (since GPIO 2 is shared if jumper P8 is closed)
    dht.begin();
    delay(100);
    float h0 = dht.readHumidity();
    float t0 = dht.readTemperature();
    if (!isnan(h0) && !isnan(t0) && h0 > 0 && h0 <= 100) {
        lastTemp = t0;
        lastHum = h0;
        dhtOk = true;
        Serial.printf("[DHT11] Detectado no boot! Temp=%.1f C | Umid=%.0f%%\n", t0, h0);
    } else {
        dhtOk = false;
        Serial.println("[DHT11] Desconectado (jumper P8 aberto) -> GPIO 2 livre para Touch!");
    }
    updateDhtCard();

    // Start Touch XPT2046 on default hardware SPI (FSPI, free because TFT uses HSPI)
    SPI.begin(PIN_T_CLK, PIN_T_DO, PIN_T_DIN, PIN_T_CS);
    ts.begin();
    ts.setRotation(0);

    // Start background Wi-Fi scanner
    xTaskCreate(wifiScanTask, "wifi_scan", 4096, nullptr, 1, nullptr);

    Serial.println("[UI] Painel pronto! Toque na tela, aperte BOOT/KEY ou gire o potenciometro.");
}

void loop() {
    static unsigned long lastRgbMs = 0;
    static unsigned long lastDhtMs = 0;
    static unsigned long lastPotMs = 0;
    static unsigned long lastTouchLogMs = 0;
    static bool padTouchedOnce = false;

    unsigned long now = millis();

    // 1. Update Wi-Fi card when scan completes
    if (wifiUpdated) {
        wifiUpdated = false;
        updateWifiCard();
    }

    // 2. Cycle RGB LED every 1.2s
    if (now - lastRgbMs >= 1200) {
        lastRgbMs = now;
        rgbPhase = (rgbPhase + 1) % 6;
        updateRgbCard(rgbPhase);
    }

    // 3. Re-read DHT11 only if jumper P8 was detected at boot
    if (dhtOk && (now - lastDhtMs >= 3000)) {
        lastDhtMs = now;
        SPI.end();
        digitalWrite(PIN_T_CS, HIGH);
        float h = dht.readHumidity();
        float t = dht.readTemperature();
        if (!isnan(h) && !isnan(t) && h > 0 && h <= 100) {
            lastTemp = t;
            lastHum = h;
            updateDhtCard();
        }
        SPI.begin(PIN_T_CLK, PIN_T_DO, PIN_T_DIN, PIN_T_CS);
    }

    // 4. Read Potentiometer every 200ms
    if (now - lastPotMs >= 200) {
        lastPotMs = now;
        int pot = analogRead(PIN_POT);
        if (lastPot < 0 || abs(pot - lastPot) > 25) {
            lastPot = pot;
            updatePotCard(pot);
        }
    }

    // 5. Check BOOT and any KEY button pin
    bool bootPressed = (digitalRead(PIN_BOOT) == LOW);
    int activeKey = -1;
    for (size_t i = 0; i < sizeof(KEY_SCAN_PINS) / sizeof(KEY_SCAN_PINS[0]); i++) {
        if (keyBaseline[i] == HIGH && digitalRead(KEY_SCAN_PINS[i]) == LOW) {
            activeKey = KEY_SCAN_PINS[i];
            break;
        }
    }
    if (bootPressed != lastBootPressed || activeKey != lastActiveKeyPin) {
        lastBootPressed = bootPressed;
        lastActiveKeyPin = activeKey;
        updateButtonCard(bootPressed, activeKey);
        if (bootPressed) Serial.println("[BTN] BOOT pressionado (GPIO 0)");
        if (activeKey >= 0) Serial.printf("[BTN] KEY detectado no GPIO %d!\n", activeKey);
    }

    // 6. Poll Touch (XPT2046)
    uint16_t rx, ry, rz;
    if (readTouchRaw(rx, ry, rz)) {
        // Map typical XPT2046 raw range (250..3850) to 240x320 portrait
        int tx = map(rx, 250, 3850, 0, 239);
        int ty = map(ry, 250, 3850, 0, 319);
        tx = constrain(tx, 0, 239);
        ty = constrain(ty, 0, 319);

        if (now - lastTouchLogMs >= 250) {
            lastTouchLogMs = now;
            Serial.printf("[TOUCH] raw=(%u,%u,z=%u) -> tela=(%d,%d)\n", rx, ry, rz, tx, ty);
        }

        // Check CLEAR button area
        if (tx >= PAD_X + PAD_W - 48 && ty >= PAD_Y && ty <= PAD_Y + 22) {
            tft.fillRect(PAD_X, PAD_Y, PAD_W, PAD_H, 0x0000);
            tft.fillRect(PAD_X + PAD_W - 44, PAD_Y + 2, 42, 14, C_HEADER);
            tft.setTextSize(1);
            tft.setTextColor(C_WHITE);
            tft.setCursor(PAD_X + PAD_W - 40, PAD_Y + 5);
            tft.print("LIMPAR");
            padTouchedOnce = true;
        } else {
            if (!padTouchedOnce) {
                padTouchedOnce = true;
                tft.fillRect(PAD_X, PAD_Y, PAD_W, PAD_H, 0x0000);
                tft.fillRect(PAD_X + PAD_W - 44, PAD_Y + 2, 42, 14, C_HEADER);
                tft.setTextSize(1);
                tft.setTextColor(C_WHITE);
                tft.setCursor(PAD_X + PAD_W - 40, PAD_Y + 5);
                tft.print("LIMPAR");
            }
            // Draw dot inside pad (clamped into pad so even uncalibrated touch shows visible feedback!)
            int dx = constrain(tx, PAD_X + 4, PAD_X + PAD_W - 4);
            int dy = constrain(ty, PAD_Y + 18, PAD_Y + PAD_H - 4);
            tft.fillCircle(dx, dy, 3, C_GREEN);

            // Show raw touch coordinates at bottom-left of pad
            tft.fillRect(PAD_X + 2, PAD_Y + 2, 160, 12, 0x0000);
            tft.setTextSize(1);
            tft.setTextColor(C_CYAN);
            tft.setCursor(PAD_X + 4, PAD_Y + 4);
            tft.printf("Touch OK! X:%d Y:%d", tx, ty);
        }
    }

    delay(15);
}
