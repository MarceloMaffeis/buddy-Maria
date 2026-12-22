#pragma once

#include <Arduino.h>
#include <SPI.h>
#include <math.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <XPT2046_Touchscreen.h>

// ===== Confirmed Hardware Pins (Goouuu ESP32-S3 V1.3 + UICPAL N16R8) =====
static constexpr int PIN_TFT_CS   = 14;
static constexpr int PIN_TFT_RST  = 21;
static constexpr int PIN_TFT_DC   = 47;
static constexpr int PIN_TFT_MOSI = 45;
static constexpr int PIN_TFT_SCK  = 3;
static constexpr int PIN_TFT_MISO = 46;

static constexpr int PIN_T_CS   = 1;
static constexpr int PIN_T_CLK  = 42;
static constexpr int PIN_T_DIN  = 2;
static constexpr int PIN_T_DO   = 41;

static constexpr int PIN_BOOT   = 0;
static constexpr int PIN_RGB    = 48;

// ===== Screen Layout (Portrait 240x320) =====
static constexpr int SCREEN_W = 240;
static constexpr int SCREEN_H = 320;

// Buddy mode regions
static constexpr int TOP_H    = 26;
static constexpr int CANVAS_Y = 26;
static constexpr int CANVAS_H = 230;
static constexpr int DOCK_Y   = 258;
static constexpr int DOCK_H   = 62;

// Full-screen Arcade regions (Snake / Pac-Neon / Genius)
static constexpr int HUD_H    = 24;
static constexpr int ARENA_Y  = 24;
static constexpr int ARENA_H  = 256; // 15 x 16 tiles of 16x16 px
static constexpr int BAR_Y    = 280;
static constexpr int BAR_H    = 40;

static constexpr int TILE_SZ  = 16;
static constexpr int GRID_W   = 15;
static constexpr int GRID_H   = 16;

// ===== RGB565 Palette =====
static constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return ((uint16_t)(r & 0xF8) << 8) | ((uint16_t)(g & 0xFC) << 3) | (b >> 3);
}

static constexpr uint16_t C_BLACK      = 0x0000;
static constexpr uint16_t C_BG         = rgb565(  7,   9,  20);
static constexpr uint16_t C_BG_DARK    = rgb565(  4,   5,  12);
static constexpr uint16_t C_GRID       = rgb565( 17,  24,  48);
static constexpr uint16_t C_PANEL      = rgb565( 16,  20,  40);
static constexpr uint16_t C_PANEL_HI   = rgb565( 28,  36,  68);
static constexpr uint16_t C_WHITE      = 0xFFFF;
static constexpr uint16_t C_SILVER     = rgb565(180, 192, 215);
static constexpr uint16_t C_GRAY       = rgb565( 92, 102, 128);
static constexpr uint16_t C_CYAN       = rgb565( 45, 240, 255);
static constexpr uint16_t C_BLUE       = rgb565( 32, 110, 255);
static constexpr uint16_t C_MAZE_FILL  = rgb565( 14,  34,  96);
static constexpr uint16_t C_MAZE_EDGE  = rgb565( 65, 160, 255);
static constexpr uint16_t C_GREEN      = rgb565( 50, 255, 130);
static constexpr uint16_t C_MINT       = rgb565( 85, 245, 170);
static constexpr uint16_t C_LIME       = rgb565(140, 255,  70);
static constexpr uint16_t C_DARKGREEN  = rgb565( 14, 120,  64);
static constexpr uint16_t C_YELLOW     = rgb565(255, 224,  40);
static constexpr uint16_t C_GOLD       = rgb565(255, 195,  35);
static constexpr uint16_t C_ORANGE     = rgb565(255, 135,  30);
static constexpr uint16_t C_RED        = rgb565(255,  55,  80);
static constexpr uint16_t C_PINK       = rgb565(255, 105, 185);
static constexpr uint16_t C_HOTPINK    = rgb565(255,  55, 140);
static constexpr uint16_t C_MAGENTA    = rgb565(235,  50, 255);
static constexpr uint16_t C_LILAC      = rgb565(200, 125, 255);
static constexpr uint16_t C_PURPLE     = rgb565(135,  60, 255);
static constexpr uint16_t C_BROWN      = rgb565(180, 115,  65);
static constexpr uint16_t C_BRONZE     = rgb565(215, 135,  75);
static constexpr uint16_t C_DOCKBG     = rgb565( 16,  14,  22);
static constexpr uint16_t C_BTN_BG     = rgb565( 30,  26,  42);
static constexpr uint16_t C_BUBBLE     = rgb565( 22,  16,  34);

// ===== Directions =====
enum Dir : int8_t {
    DIR_NONE  = -1,
    DIR_UP    = 0,
    DIR_RIGHT = 1,
    DIR_DOWN  = 2,
    DIR_LEFT  = 3
};

static constexpr int8_t DIR_DX[4] = { 0,  1,  0, -1 };
static constexpr int8_t DIR_DY[4] = {-1,  0,  1,  0 };

inline Dir oppositeDir(Dir d) {
    if (d == DIR_NONE) return DIR_NONE;
    return (Dir)((d + 2) & 3);
}

// ===== Global Hardware Instances =====
static SPIClass tftSPI(HSPI);
static Adafruit_ILI9341 tft(&tftSPI, PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_RST);
static XPT2046_Touchscreen ts(PIN_T_CS);
static GFXcanvas16* fb = nullptr; // Full 240x320 zero-flicker framebuffer in PSRAM

// ===== Touch & Instant Swipe Engine =====
struct TouchEvent {
    bool touching = false;
    bool tapped   = false;
    int  x = 0, y = 0;
    int  tapX = 0, tapY = 0;
    Dir  swipeDir = DIR_NONE;
};

struct TouchTracker {
    bool active = false;
    bool moved  = false;
    uint16_t validSamples = 0;
    int  startX = 0, startY = 0;
    int  anchorX = 0, anchorY = 0;
    int  lastX = 0, lastY = 0;
    unsigned long lastSeenMs = 0;
    unsigned long lastTapEmitMs = 0;

    bool readRaw(int& sx, int& sy) {
        if (!ts.touched()) return false;
        TS_Point p = ts.getPoint();
        if (p.z < 350 || p.z > 3900) return false;
        if (p.x < 100 || p.x > 4000 || p.y < 100 || p.y > 4000) return false;
        sx = constrain(map(p.x, 250, 3850, 0, SCREEN_W - 1), 0, SCREEN_W - 1);
        sy = constrain(map(p.y, 250, 3850, 0, SCREEN_H - 1), 0, SCREEN_H - 1);
        return true;
    }

    TouchEvent poll(unsigned long now) {
        TouchEvent ev;
        if (now < 500) return ev; // Ignore XPT2046 power-on transient
        int rx = 0, ry = 0;
        bool raw = readRaw(rx, ry);

        if (raw) {
            lastSeenMs = now;
            ev.touching = true;
            ev.x = rx;
            ev.y = ry;

            if (!active) {
                active = true;
                moved = false;
                validSamples = 1;
                startX = anchorX = lastX = rx;
                startY = anchorY = lastY = ry;
            } else {
                if (validSamples < 1000) validSamples++;
                int fx = (lastX * 2 + rx * 3) / 5;
                int fy = (lastY * 2 + ry * 3) / 5;
                lastX = fx;
                lastY = fy;
                ev.x = fx;
                ev.y = fy;

                int dx = fx - anchorX;
                int dy = fy - anchorY;
                int adx = abs(dx);
                int ady = abs(dy);

                static constexpr int SWIPE_THRESH = 17;
                if (adx >= SWIPE_THRESH || ady >= SWIPE_THRESH) {
                    moved = true;
                    if (adx > ady) {
                        ev.swipeDir = (dx > 0) ? DIR_RIGHT : DIR_LEFT;
                    } else {
                        ev.swipeDir = (dy > 0) ? DIR_DOWN : DIR_UP;
                    }
                    anchorX = fx;
                    anchorY = fy;
                }
            }
        } else {
            if (active && (now - lastSeenMs >= 45)) {
                if (!moved && validSamples >= 2 && (now - lastTapEmitMs >= 160)) {
                    ev.tapped = true;
                    ev.tapX = startX;
                    ev.tapY = startY;
                    lastTapEmitMs = now;
                }
                active = false;
                moved = false;
                validSamples = 0;
            }
        }
        return ev;
    }
};

static TouchTracker touch;

// ===== Unified PC / Pi / Mobile Keyboard & Audio Telemetry =====
enum KeyCmd : uint8_t {
    KEY_NONE = 0,
    KEY_UP,
    KEY_DOWN,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_OK,
    KEY_PAUSE,
    KEY_ESC,
    KEY_1,
    KEY_2,
    KEY_3,
    KEY_4,
    KEY_MODE,
    KEY_BS,
    KEY_CHAR,
    KEY_SYNC
};

struct PcInput {
    KeyCmd cmd = KEY_NONE;
    char   ch  = 0;
};

static unsigned long pcLastPingMs = 0;

inline bool isPcConnected(unsigned long now) {
    return (pcLastPingMs > 0 && (now - pcLastPingMs) < 6000UL);
}

inline void markPcAlive(unsigned long now) {
    pcLastPingMs = now;
}

inline void sendSfx(const char* name) {
    Serial.print("SFX:");
    Serial.println(name);
}

inline void sendStateTelemetry(const char* stateName, uint32_t score, uint16_t meta) {
    Serial.printf("STATE:%s|%lu|%u\n", stateName, (unsigned long)score, (unsigned)meta);
}

inline Dir keyToDir(KeyCmd cmd) {
    if (cmd == KEY_UP)    return DIR_UP;
    if (cmd == KEY_DOWN)  return DIR_DOWN;
    if (cmd == KEY_LEFT)  return DIR_LEFT;
    if (cmd == KEY_RIGHT) return DIR_RIGHT;
    return DIR_NONE;
}

// ===== RGB LED Feedback Controller =====
struct LedFX {
    uint8_t flashR = 0, flashG = 0, flashB = 0;
    unsigned long flashUntilMs = 0;
    unsigned long lastUpdateMs = 0;

    void flash(uint8_t r, uint8_t g, uint8_t b, unsigned long durMs = 260) {
        flashR = r; flashG = g; flashB = b;
        flashUntilMs = millis() + durMs;
        neopixelWrite(PIN_RGB, r, g, b);
    }

    void solid(uint8_t r, uint8_t g, uint8_t b) {
        flashUntilMs = 0;
        neopixelWrite(PIN_RGB, r, g, b);
    }

    void update(unsigned long now, uint8_t baseR, uint8_t baseG, uint8_t baseB, bool rainbow = false) {
        if (now - lastUpdateMs < 35) return;
        lastUpdateMs = now;
        if (now < flashUntilMs) {
            neopixelWrite(PIN_RGB, flashR, flashG, flashB);
            return;
        }
        if (rainbow) {
            float t = now * 0.0045f;
            uint8_t r = (uint8_t)(16 + 15 * sinf(t));
            uint8_t g = (uint8_t)(16 + 15 * sinf(t + 2.094f));
            uint8_t b = (uint8_t)(16 + 15 * sinf(t + 4.188f));
            neopixelWrite(PIN_RGB, r, g, b);
        } else {
            float pulse = 0.55f + 0.45f * sinf(now * 0.003f);
            neopixelWrite(PIN_RGB, (uint8_t)(baseR * pulse), (uint8_t)(baseG * pulse), (uint8_t)(baseB * pulse));
        }
    }
};

static LedFX ledFx;

// ===== Particles & Floating Popups =====
struct Spark {
    bool active = false;
    float x = 0, y = 0, vx = 0, vy = 0;
    uint16_t color = C_WHITE;
    uint8_t life = 0, maxLife = 1;
    uint8_t sz = 2;
};

struct PopupText {
    bool active = false;
    float x = 0, y = 0;
    char text[14] = "";
    uint16_t color = C_GOLD;
    uint8_t life = 0;
};

static constexpr int MAX_SPARKS = 36;
static constexpr int MAX_POPUPS = 8;
static Spark sparks[MAX_SPARKS];
static PopupText popups[MAX_POPUPS];
static int shakeFrames = 0;

inline void clearEffects() {
    for (int i = 0; i < MAX_SPARKS; ++i) sparks[i].active = false;
    for (int i = 0; i < MAX_POPUPS; ++i) popups[i].active = false;
    shakeFrames = 0;
}

inline void spawnSparks(float x, float y, uint16_t color, int count = 10, float speed = 2.6f) {
    int spawned = 0;
    for (int i = 0; i < MAX_SPARKS && spawned < count; ++i) {
        if (!sparks[i].active) {
            float ang = (random(0, 360) * 0.0174533f);
            float spd = speed * (0.45f + random(0, 100) / 110.0f);
            sparks[i].active = true;
            sparks[i].x = x;
            sparks[i].y = y;
            sparks[i].vx = cosf(ang) * spd;
            sparks[i].vy = sinf(ang) * spd;
            sparks[i].color = color;
            sparks[i].maxLife = (uint8_t)random(12, 24);
            sparks[i].life = sparks[i].maxLife;
            sparks[i].sz = (uint8_t)random(2, 4);
            spawned++;
        }
    }
}

inline void spawnPopup(float x, float y, const char* txt, uint16_t color) {
    for (int i = 0; i < MAX_POPUPS; ++i) {
        if (!popups[i].active) {
            popups[i].active = true;
            popups[i].x = constrain(x, 12.0f, (float)(SCREEN_W - 56));
            popups[i].y = constrain(y, (float)(ARENA_Y + 12), (float)(BAR_Y - 12));
            strncpy(popups[i].text, txt, sizeof(popups[i].text) - 1);
            popups[i].text[sizeof(popups[i].text) - 1] = '\0';
            popups[i].color = color;
            popups[i].life = 28;
            return;
        }
    }
}

inline void updateAndDrawEffects(GFXcanvas16& c) {
    for (int i = 0; i < MAX_SPARKS; ++i) {
        if (!sparks[i].active) continue;
        sparks[i].x += sparks[i].vx;
        sparks[i].y += sparks[i].vy;
        sparks[i].vx *= 0.92f;
        sparks[i].vy *= 0.92f;
        if (sparks[i].life <= 1) {
            sparks[i].active = false;
            continue;
        }
        sparks[i].life--;
        int sz = (sparks[i].life > sparks[i].maxLife / 2) ? sparks[i].sz : 1;
        c.fillRect((int)sparks[i].x - sz / 2, (int)sparks[i].y - sz / 2, sz, sz, sparks[i].color);
    }

    c.setTextSize(1);
    for (int i = 0; i < MAX_POPUPS; ++i) {
        if (!popups[i].active) continue;
        popups[i].y -= 0.7f;
        if (popups[i].life <= 1) {
            popups[i].active = false;
            continue;
        }
        popups[i].life--;
        c.setTextColor(C_BG_DARK);
        c.setCursor((int)popups[i].x + 1, (int)popups[i].y + 1);
        c.print(popups[i].text);
        c.setTextColor(popups[i].color);
        c.setCursor((int)popups[i].x, (int)popups[i].y);
        c.print(popups[i].text);
    }
}

// ===== UI Drawing Helpers =====
inline void drawCenteredText(GFXcanvas16& c, const char* txt, int cx, int y, uint8_t sz, uint16_t col) {
    int len = (int)strlen(txt);
    int w = len * 6 * sz;
    c.setTextSize(sz);
    c.setTextColor(col);
    c.setCursor(cx - w / 2, y);
    c.print(txt);
}

inline void drawNeonButton(GFXcanvas16& c, int x, int y, int w, int h,
                           const char* label, uint16_t borderCol, uint16_t fillCol,
                           uint16_t textCol = C_WHITE, uint8_t textSz = 1) {
    c.fillRoundRect(x, y, w, h, 6, fillCol);
    c.drawRoundRect(x, y, w, h, 6, borderCol);
    int th = 8 * textSz;
    drawCenteredText(c, label, x + w / 2, y + (h - th) / 2, textSz, textCol);
}

inline void drawBottomDpad(GFXcanvas16& c, Dir highlightDir, const char* rightLabel, uint16_t accentCol) {
    c.fillRect(0, BAR_Y, SCREEN_W, BAR_H, C_BG_DARK);
    c.drawFastHLine(0, BAR_Y, SCREEN_W, accentCol);

    struct Btn { int x, y, w, h; Dir d; };
    const Btn btns[4] = {
        {   6, BAR_Y + 4, 42, 32, DIR_LEFT  },
        {  52, BAR_Y + 4, 42, 32, DIR_UP    },
        {  98, BAR_Y + 4, 42, 32, DIR_DOWN  },
        { 144, BAR_Y + 4, 42, 32, DIR_RIGHT }
    };

    for (int i = 0; i < 4; ++i) {
        bool hi = (btns[i].d == highlightDir);
        uint16_t bg = hi ? C_PANEL_HI : C_PANEL;
        uint16_t bd = hi ? accentCol : C_GRAY;
        c.fillRoundRect(btns[i].x, btns[i].y, btns[i].w, btns[i].h, 6, bg);
        c.drawRoundRect(btns[i].x, btns[i].y, btns[i].w, btns[i].h, 6, bd);
        int cx = btns[i].x + btns[i].w / 2;
        int cy = btns[i].y + btns[i].h / 2;
        uint16_t ac = hi ? C_WHITE : accentCol;
        if (btns[i].d == DIR_LEFT)       c.fillTriangle(cx - 7, cy, cx + 5, cy - 6, cx + 5, cy + 6, ac);
        else if (btns[i].d == DIR_RIGHT) c.fillTriangle(cx + 7, cy, cx - 5, cy - 6, cx - 5, cy + 6, ac);
        else if (btns[i].d == DIR_UP)    c.fillTriangle(cx, cy - 6, cx - 6, cy + 5, cx + 6, cy + 5, ac);
        else                             c.fillTriangle(cx, cy + 6, cx - 6, cy - 5, cx + 6, cy - 5, ac);
    }

    drawNeonButton(c, 192, BAR_Y + 4, 44, 32, rightLabel, C_PINK, C_PANEL, C_WHITE, 1);
}

inline Dir checkBottomDpadHit(int x, int y, bool& outMenu) {
    outMenu = false;
    if (y < BAR_Y - 2) return DIR_NONE;
    if (x >= 190) { outMenu = true; return DIR_NONE; }
    if (x >= 4 && x < 50)   return DIR_LEFT;
    if (x >= 50 && x < 96)  return DIR_UP;
    if (x >= 96 && x < 142) return DIR_DOWN;
    if (x >= 142 && x < 188) return DIR_RIGHT;
    return DIR_NONE;
}

inline void presentFull() {
    tft.drawRGBBitmap(0, 0, fb->getBuffer(), SCREEN_W, SCREEN_H);
}

inline bool initHardware() {
    pinMode(PIN_BOOT, INPUT_PULLUP);
    pinMode(PIN_T_CS, OUTPUT);
    digitalWrite(PIN_T_CS, HIGH);

    tftSPI.begin(PIN_TFT_SCK, PIN_TFT_MISO, PIN_TFT_MOSI, PIN_TFT_CS);
    tft.begin(40000000);
    tft.setRotation(0);
    tft.cp437(true);
    tft.fillScreen(C_BLACK);

    fb = new GFXcanvas16(SCREEN_W, SCREEN_H);
    if (!fb || !fb->getBuffer()) {
        return false;
    }
    fb->cp437(true);
    fb->fillScreen(C_BLACK);

    SPI.begin(PIN_T_CLK, PIN_T_DO, PIN_T_DIN, PIN_T_CS);
    ts.begin();
    ts.setRotation(0);
    return true;
}
