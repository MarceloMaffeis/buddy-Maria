#include <Arduino.h>
#include <SPI.h>
#include <Preferences.h>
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
static constexpr int TOP_H    = 26;
static constexpr int CANVAS_Y = 26;
static constexpr int CANVAS_H = 228;
static constexpr int DOCK_Y   = 256;
static constexpr int DOCK_H   = 62;

SPIClass tftSPI(HSPI);
Adafruit_ILI9341 tft(&tftSPI, PIN_TFT_DC, PIN_TFT_CS, PIN_TFT_RST);
XPT2046_Touchscreen ts(PIN_T_CS);
GFXcanvas16* canvas = nullptr;      // Main 240x228 zero-flicker framebuffer (PSRAM)
GFXcanvas16* drawCanvas = nullptr;  // Persistent 240x196 drawing pad (PSRAM)
Preferences prefs;

// ===== RGB565 Helper =====
static constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return ((uint16_t)(r & 0xF8) << 8) | ((uint16_t)(g & 0xFC) << 3) | (b >> 3);
}

// ===== Color Themes =====
struct Theme {
    const char* name;
    uint16_t eyeMain;
    uint16_t eyeInner;
    uint16_t eyeDark;
    uint16_t blush;
    uint16_t accent;
    uint16_t topBg;
    uint8_t  ledR, ledG, ledB;
};

static constexpr Theme THEMES[] = {
    {"ROSA",  rgb565(255, 110, 185), rgb565(255, 195, 230), rgb565(175,  30, 105),
              rgb565(255,  75, 145), rgb565( 85, 245, 175), rgb565( 48,  12,  32), 28,  6, 16},
    {"VERDE", rgb565( 75, 250, 175), rgb565(190, 255, 225), rgb565( 15, 130,  85),
              rgb565(255, 115, 175), rgb565(255, 120, 190), rgb565( 10,  44,  30),  6, 28, 14},
    {"CIANO", rgb565(105, 235, 255), rgb565(205, 250, 255), rgb565( 20, 115, 165),
              rgb565(255, 110, 175), rgb565(255, 220,  95), rgb565( 10,  34,  48),  6, 22, 28},
    {"LILAS", rgb565(200, 125, 255), rgb565(235, 200, 255), rgb565(105,  35, 165),
              rgb565(255, 110, 170), rgb565( 90, 245, 190), rgb565( 34,  14,  48), 20,  8, 28},
    {"SOL",   rgb565(255, 210,  90), rgb565(255, 242, 185), rgb565(175, 105,  15),
              rgb565(255, 115, 145), rgb565(255, 115, 190), rgb565( 48,  32,   8), 28, 18,  4},
};
static constexpr uint8_t NUM_THEMES = sizeof(THEMES) / sizeof(THEMES[0]);

static constexpr uint16_t C_BLACK   = 0x0000;
static constexpr uint16_t C_WHITE   = 0xFFFF;
static constexpr uint16_t C_PINK    = rgb565(255, 105, 180);
static constexpr uint16_t C_HOTPINK = rgb565(255,  55, 140);
static constexpr uint16_t C_MINT    = rgb565( 85, 245, 170);
static constexpr uint16_t C_GOLD    = rgb565(255, 215,  70);
static constexpr uint16_t C_CYAN    = rgb565(100, 235, 255);
static constexpr uint16_t C_LILAC   = rgb565(200, 125, 255);
static constexpr uint16_t C_RED     = rgb565(255,  70,  95);
static constexpr uint16_t C_BROWN   = rgb565(180, 115,  65);
static constexpr uint16_t C_DOCKBG  = rgb565( 16,  14,  22);
static constexpr uint16_t C_BTN_BG  = rgb565( 30,  26,  42);
static constexpr uint16_t C_BUBBLE  = rgb565( 22,  16,  34);

// ===== Buddy State, Accessories & App Modes =====
enum Mood : uint8_t {
    MOOD_WELCOME = 0,
    MOOD_IDLE,
    MOOD_HAPPY,
    MOOD_STARRY,
    MOOD_GIGGLE,
    MOOD_SURPRISED,
    MOOD_EATING,
    MOOD_SLEEP,
    MOOD_HUNGRY,
    MOOD_JUMP,
    MOOD_WINK,
    MOOD_KISS,
    MOOD_SHY,
    MOOD_DIZZY,
    MOOD_THINKING,
};

enum Accessory : uint8_t {
    ACC_NONE = 0,
    ACC_CAT_EARS,
    ACC_BOW,
    ACC_CROWN,
    ACC_BUNNY,
    ACC_GLASSES,
    ACC_SAKURA,
    ACC_COUNT,
};

static constexpr const char* ACC_NAMES[] = {
    "Classico", "Gatinho!", "Lacinho!", "Coroinha!",
    "Coelhinho!", "Oculos Star!", "Flor Sakura!"
};

enum FoodKind : uint8_t {
    FOOD_STRAWBERRY = 0,
    FOOD_CUPCAKE,
    FOOD_ICECREAM,
    FOOD_STARCAKE,
    FOOD_COUNT,
};

static constexpr const char* FOOD_NAMES[] = {
    "Moranguinho! Nham!", "Cupcake Rosa!", "Sorvete de Menta!", "Bolinho Estrela!"
};

enum AppMode : uint8_t {
    MODE_BUDDY = 0,
    MODE_MENU,
    MODE_GAME_STARS,
    MODE_DRAW,
    MODE_TICTACTOE,
    MODE_MEMORY,
    MODE_ORACLE,
    MODE_NIGHTLIGHT,
};

static AppMode appMode = MODE_BUDDY;
static Mood mood = MOOD_WELCOME;
static unsigned long moodStartMs = 0;
static unsigned long moodUntilMs = 0;
static unsigned long lastInteractionMs = 0;

static uint8_t themeIdx = 0;
static uint8_t accIdx = ACC_CAT_EARS;
static uint8_t foodIdx = 0;
static uint32_t lovePoints = 1;
static uint32_t bestStarScore = 0;
static uint32_t bestMemScore = 0;
static int hunger = 85;
static bool winkRightEye = true;

// Short toast caption
static char toastText[28] = "";
static unsigned long toastUntilMs = 0;

// ===== Manga Speech Bubble (USB AI Chat & Dad Messages) =====
static constexpr int MAX_SPEECH_LINES = 24;
static constexpr int MAX_CHARS_PER_LINE = 34;
static constexpr int LINES_PER_PAGE = 4;
static char speechLines[MAX_SPEECH_LINES][MAX_CHARS_PER_LINE + 1];
static int speechLineCount = 0;
static int speechPage = 0;
static int speechTotalPages = 0;
static bool speechActive = false;
static unsigned long speechUntilMs = 0;
static String serialLineBuf;

// Eye animation state
static float eyeX = 0.0f, eyeY = 0.0f;
static float targetEyeX = 0.0f, targetEyeY = 0.0f;
static float blinkAmount = 0.0f;
static unsigned long nextBlinkMs = 2000;
static unsigned long nextGazeMs = 2500;
static bool blinkingClosing = false;
static bool isBlinking = false;

// Eating animation
static float foodY = 0.0f;
static int eatStep = 0;

// Particles
struct Particle {
    bool active;
    uint8_t kind; // 0=heart, 1=star, 2=Zzz, 3=big_kiss_heart
    float x, y, vx, vy;
    uint16_t color;
    uint8_t life;
    uint8_t maxLife;
    uint8_t size;
};
static constexpr int MAX_PARTICLES = 28;
static Particle particles[MAX_PARTICLES];

// ===== Activity 1: Pegue as Estrelas =====
struct GameItem {
    bool active;
    uint8_t kind;
    float x, y, vy, wobblePhase;
    uint16_t color;
    int radius;
};
static constexpr int MAX_GAME_ITEMS = 7;
static GameItem gameItems[MAX_GAME_ITEMS];
static int starScore = 0;
static unsigned long nextSpawnMs = 0;

// ===== Activity 2: Lousinha Mágica de Desenho =====
static constexpr int DRAW_BAR_H = 32;
static constexpr int DRAW_H = CANVAS_H - DRAW_BAR_H; // 196
static constexpr uint16_t DRAW_COLORS[] = {C_PINK, C_MINT, C_CYAN, C_GOLD, C_LILAC, C_WHITE};
static uint8_t drawTool = 0; // 0..5 = brush colors, 6 = heart stamp, 7 = star stamp
static uint8_t drawColorIdx = 0;
static bool drawPrevValid = false;
static int drawPrevX = 0, drawPrevY = 0;
static bool drewAnything = false;

// ===== Activity 3: Jogo da Velha (Maria Clara = 1 Heart, Buddy = 2 Star) =====
static uint8_t tttBoard[9];
static uint8_t tttWinner = 0; // 0=playing, 1=Maria Clara, 2=Buddy, 3=Empate
static bool tttBuddyTurn = false;
static unsigned long tttBuddyThinkMs = 0;

// ===== Activity 4: Memória das Cores (Simon + RGB LED!) =====
static constexpr int MAX_MEM_SEQ = 32;
static uint8_t memSeq[MAX_MEM_SEQ];
static int memLen = 0;
static int memShowIdx = 0;
static int memInputIdx = 0;
static uint8_t memPhase = 0; // 0=show_on, 1=show_off, 2=player_input, 3=success_pause, 4=fail
static int memLitPad = -1;
static unsigned long memTimerMs = 0;
static constexpr uint16_t MEM_COLS[4] = {C_PINK, C_MINT, C_CYAN, C_GOLD};
static constexpr uint8_t  MEM_LED[4][3] = {{36, 6, 20}, {6, 36, 16}, {6, 26, 36}, {36, 26, 4}};

// ===== Activity 5: Cristal das Respostas Mágicas (Oráculo) =====
static constexpr const char* ORACLE_ANSWERS[] = {
    "Com certeza! :3",
    "Siiim! Muito! <3",
    "Pode apostar!",
    "Tudo indica que sim!",
    "A estrela disse SIM!",
    "Talvez mais tarde!",
    "Hmm... tenta de novo!",
    "Pergunta pro papai!",
    "Melhor pensar bem!",
    "Hoje e seu dia!",
    "Vai dar super certo!",
    "So com um abracinho!"
};
static constexpr int NUM_ORACLE = sizeof(ORACLE_ANSWERS) / sizeof(ORACLE_ANSWERS[0]);
static int oracleState = 0; // 0=ready, 1=shaking, 2=revealed
static int oracleAnsIdx = 0;
static unsigned long oracleUntilMs = 0;

// ===== Activity 6: Modo Abajur / Céu Estrelado =====
static uint8_t nightPalette = 0; // 0=Rosa, 1=Verde Menta, 2=Lilas, 3=Arco-iris
static constexpr const char* NIGHT_NAMES[] = {"Rosa Suave", "Verde Menta", "Lilas Sonho", "Arco-Iris"};
struct NightStar { float x, y; uint8_t phase; uint8_t size; };
static NightStar nightStars[24];
static float shootX = -50, shootY = 0, shootVx = 0, shootVy = 0;
static bool shootActive = false;
static unsigned long nextShootMs = 2000;

// Touch & Gesture recognizer state
static bool strokeActive = false;
static bool strokeConsumed = false;
static unsigned long strokeStartMs = 0;
static unsigned long lastRawTouchMs = 0;
static int strokeStartX = 0, strokeStartY = 0;
static int strokeLastX = 0, strokeLastY = 0;
static int strokeMinX = 0, strokeMaxX = 0, strokeMinY = 0, strokeMaxY = 0;
static int strokeDist = 0;
static int prevDxSign = 0, prevDySign = 0;
static int strokeDirChanges = 0;
static unsigned long lastTapMs = 0;
static unsigned long lastBtnMs = 0;
static int pressedBtn = -1;
static unsigned long pressedBtnUntilMs = 0;

static bool topBarDirty = true;
static bool dockDirty = true;
static bool prefsDirty = false;
static unsigned long lastPrefsSaveMs = 0;

// ===== UTF-8 Portuguese -> CP437 =====
static String utf8ToCp437(const String& in) {
    String out;
    out.reserve(in.length());
    size_t i = 0;
    while (i < in.length()) {
        uint8_t c = (uint8_t)in[i];
        if (c < 0x80) {
            if (c >= 0x20 && c <= 0x7E) out += (char)c;
            else if (c == '\t' || c == '\n') out += ' ';
            i++;
        } else if (c == 0xC3 && i + 1 < in.length()) {
            uint8_t n = (uint8_t)in[i + 1];
            char mapped = ' ';
            switch (n) {
                case 0xA1: mapped = (char)0xA0; break; // á
                case 0xA0: mapped = (char)0x85; break; // à
                case 0xA2: mapped = (char)0x83; break; // â
                case 0xA3: mapped = 'a';        break; // ã
                case 0xA9: mapped = (char)0x82; break; // é
                case 0xAA: mapped = (char)0x88; break; // ê
                case 0xAD: mapped = (char)0xA1; break; // í
                case 0xB3: mapped = (char)0xA2; break; // ó
                case 0xB4: mapped = (char)0x93; break; // ô
                case 0xB5: mapped = 'o';        break; // õ
                case 0xBA: mapped = (char)0xA3; break; // ú
                case 0xA7: mapped = (char)0x87; break; // ç
                case 0x81: case 0x80: case 0x82: case 0x83: mapped = 'A'; break;
                case 0x89: mapped = (char)0x90; break;
                case 0x8A: mapped = 'E'; break;
                case 0x8D: mapped = 'I'; break;
                case 0x93: case 0x94: case 0x95: mapped = 'O'; break;
                case 0x9A: mapped = 'U'; break;
                case 0x87: mapped = (char)0x80; break;
            }
            out += mapped;
            i += 2;
        } else if ((c & 0xE0) == 0xC0) i += 2;
        else if ((c & 0xF0) == 0xE0) i += 3;
        else if ((c & 0xF8) == 0xF0) i += 4;
        else i++;
    }
    return out;
}

static void setSpeechText(const String& rawUtf8) {
    String clean = utf8ToCp437(rawUtf8);
    clean.trim();
    speechLineCount = 0;

    int pos = 0;
    int len = clean.length();
    while (pos < len && speechLineCount < MAX_SPEECH_LINES) {
        while (pos < len && clean[pos] == ' ') pos++;
        if (pos >= len) break;
        int rem = len - pos;
        int take = min(rem, MAX_CHARS_PER_LINE);
        if (take < rem) {
            int sp = clean.lastIndexOf(' ', pos + take);
            if (sp > pos) take = sp - pos;
        }
        String line = clean.substring(pos, pos + take);
        line.trim();
        line.toCharArray(speechLines[speechLineCount], MAX_CHARS_PER_LINE + 1);
        speechLineCount++;
        pos += take;
    }

    if (speechLineCount > 0) {
        speechPage = 0;
        speechTotalPages = (speechLineCount + LINES_PER_PAGE - 1) / LINES_PER_PAGE;
        speechActive = true;
        speechUntilMs = millis() + 22000;
    } else {
        speechActive = false;
    }
}

// ===== Utility Drawing =====
static void showToast(const char* msg, unsigned long durationMs = 1500) {
    snprintf(toastText, sizeof(toastText), "%s", msg);
    toastUntilMs = millis() + durationMs;
}

static void drawHeart(GFXcanvas16& c, int cx, int cy, int r, uint16_t col) {
    if (r < 2) r = 2;
    c.fillCircle(cx - r / 2, cy - r / 3, r / 2 + 1, col);
    c.fillCircle(cx + r / 2, cy - r / 3, r / 2 + 1, col);
    c.fillTriangle(cx - r - 1, cy - r / 6, cx + r + 1, cy - r / 6, cx, cy + r + 1, col);
}

static void drawHeartTFT(int cx, int cy, int r, uint16_t col) {
    tft.fillCircle(cx - r / 2, cy - r / 3, r / 2 + 1, col);
    tft.fillCircle(cx + r / 2, cy - r / 3, r / 2 + 1, col);
    tft.fillTriangle(cx - r - 1, cy - r / 6, cx + r + 1, cy - r / 6, cx, cy + r + 1, col);
}

static void drawSparkleStar(GFXcanvas16& c, int cx, int cy, int r, uint16_t col) {
    int inner = max(2, r / 3);
    c.fillTriangle(cx, cy - r, cx - inner, cy, cx + inner, cy, col);
    c.fillTriangle(cx, cy + r, cx - inner, cy, cx + inner, cy, col);
    c.fillTriangle(cx - r, cy, cx, cy - inner, cx, cy + inner, col);
    c.fillTriangle(cx + r, cy, cx, cy - inner, cx, cy + inner, col);
    c.fillCircle(cx, cy, inner, C_WHITE);
}

static void drawFilledEllipse(GFXcanvas16& c, int cx, int cy, int rx, int ry, uint16_t col) {
    if (rx <= 0 || ry <= 0) return;
    int ry2 = ry * ry;
    for (int dy = -ry; dy <= ry; dy++) {
        float t = 1.0f - (float)(dy * dy) / (float)ry2;
        if (t < 0.0f) continue;
        int dx = (int)(rx * sqrtf(t) + 0.5f);
        c.drawFastHLine(cx - dx, cy + dy, dx * 2 + 1, col);
    }
}

static void drawThickLine(GFXcanvas16& c, int x0, int y0, int x1, int y1, int radius, uint16_t col) {
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int steps = max(1, max(dx, dy) / 2);
    for (int i = 0; i <= steps; i++) {
        int x = x0 + (x1 - x0) * i / steps;
        int y = y0 + (y1 - y0) * i / steps;
        c.fillCircle(x, y, radius, col);
    }
}

// ===== 4 Cute Treats! =====
static void drawFood(GFXcanvas16& c, int cx, int cy, uint8_t kind) {
    if (kind == FOOD_STRAWBERRY) {
        int s = 13;
        c.fillCircle(cx - s / 3, cy - s / 4, s / 2 + 1, C_RED);
        c.fillCircle(cx + s / 3, cy - s / 4, s / 2 + 1, C_RED);
        c.fillTriangle(cx - s + 1, cy - s / 6, cx + s - 1, cy - s / 6, cx, cy + s, C_RED);
        c.fillTriangle(cx - s / 2, cy - s / 2 - 2, cx + s / 2, cy - s / 2 - 2, cx, cy - s - 3, C_MINT);
        c.drawPixel(cx - 3, cy, C_GOLD); c.drawPixel(cx + 3, cy, C_GOLD); c.drawPixel(cx, cy + 4, C_GOLD);
    } else if (kind == FOOD_CUPCAKE) {
        // Pink frosting + wrapper + cherry!
        c.fillTriangle(cx - 12, cy + 2, cx + 12, cy + 2, cx + 8, cy + 15, C_BROWN);
        c.fillTriangle(cx - 12, cy + 2, cx - 8, cy + 15, cx + 8, cy + 15, C_BROWN);
        c.fillCircle(cx - 6, cy - 1, 7, C_PINK);
        c.fillCircle(cx + 6, cy - 1, 7, C_PINK);
        c.fillCircle(cx, cy - 6, 8, C_HOTPINK);
        c.fillCircle(cx, cy - 14, 4, C_RED);
        c.drawPixel(cx - 1, cy - 15, C_WHITE);
    } else if (kind == FOOD_ICECREAM) {
        // Mint ice cream cone!
        c.fillTriangle(cx - 10, cy + 1, cx + 10, cy + 1, cx, cy + 18, C_GOLD);
        c.fillCircle(cx, cy - 3, 10, C_MINT);
        c.fillCircle(cx - 6, cy - 1, 6, C_MINT);
        c.fillCircle(cx + 6, cy - 1, 6, C_MINT);
        c.fillCircle(cx - 3, cy - 7, 2, C_WHITE);
        c.fillCircle(cx + 3, cy - 4, 2, C_PINK);
    } else {
        // Golden Star Cake!
        c.fillRoundRect(cx - 13, cy - 4, 26, 16, 5, C_GOLD);
        c.fillRoundRect(cx - 13, cy - 6, 26, 7, 4, C_PINK);
        drawSparkleStar(c, cx, cy - 11, 6, C_GOLD);
    }
}

static void spawnParticle(uint8_t kind, float x, float y, float vx, float vy, uint16_t col, uint8_t size, uint8_t maxLife) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (!particles[i].active) {
            particles[i] = {true, kind, x, y, vx, vy, col, maxLife, maxLife, size};
            return;
        }
    }
}

static void spawnHeartBurst(float cx, float cy, int count) {
    const Theme& th = THEMES[themeIdx];
    for (int i = 0; i < count; i++) {
        float ang = (float)random(0, 360) * 0.01745f;
        float spd = (float)random(8, 24) / 10.0f;
        uint16_t col = (i % 2 == 0) ? C_PINK : th.accent;
        spawnParticle(0, cx + random(-18, 19), cy + random(-12, 13),
                      cosf(ang) * spd * 0.6f, -fabsf(sinf(ang) * spd) - 0.8f,
                      col, random(4, 8), random(22, 38));
    }
}

static void spawnSparkleBurst(float cx, float cy, int count, uint16_t col) {
    for (int i = 0; i < count; i++) {
        float ang = (float)random(0, 360) * 0.01745f;
        float spd = (float)random(12, 35) / 10.0f;
        spawnParticle(1, cx, cy, cosf(ang) * spd, sinf(ang) * spd,
                      (i % 2 == 0) ? col : C_WHITE, random(4, 8), random(14, 26));
    }
}

static void addLove(int amount) {
    lovePoints += amount;
    topBarDirty = true;
    prefsDirty = true;
}

static void setMood(Mood m, unsigned long durationMs) {
    mood = m;
    moodStartMs = millis();
    moodUntilMs = (durationMs > 0) ? (moodStartMs + durationMs) : 0;
    if (m == MOOD_SLEEP) dockDirty = true;
}

// ===== 7 Manga Head Accessories! =====
static void drawAccessory(GFXcanvas16& c, int offsetX, int offsetY, const Theme& th, bool compact) {
    int y = (compact ? 26 : 44) + offsetY;
    if (accIdx == ACC_CAT_EARS) {
        int h = compact ? 18 : 28;
        c.fillTriangle(34 + offsetX, y + 4, 52 + offsetX, y - h, 78 + offsetX, y + 1, th.eyeMain);
        c.fillTriangle(44 + offsetX, y + 1, 54 + offsetX, y - h + 8, 69 + offsetX, y, C_PINK);
        c.fillTriangle(206 + offsetX, y + 4, 188 + offsetX, y - h, 162 + offsetX, y + 1, th.eyeMain);
        c.fillTriangle(196 + offsetX, y + 1, 186 + offsetX, y - h + 8, 171 + offsetX, y, C_PINK);
    } else if (accIdx == ACC_BOW) {
        int bx = 178 + offsetX, by = y - 6;
        c.fillTriangle(bx, by, bx - 22, by - 12, bx - 18, by + 10, C_HOTPINK);
        c.fillTriangle(bx, by, bx + 22, by - 12, bx + 18, by + 10, C_HOTPINK);
        c.fillCircle(bx - 14, by - 1, 6, C_PINK);
        c.fillCircle(bx + 14, by - 1, 6, C_PINK);
        c.fillCircle(bx, by, 6, C_WHITE);
        c.fillCircle(bx, by, 4, C_HOTPINK);
        if (!compact) {
            c.fillTriangle(bx - 2, by + 4, bx - 14, by + 18, bx - 5, by + 18, C_PINK);
            c.fillTriangle(bx + 2, by + 4, bx + 14, by + 18, bx + 5, by + 18, C_PINK);
        }
    } else if (accIdx == ACC_CROWN) {
        int cx = 120 + offsetX, cy = y - 2;
        int ch = compact ? 16 : 24;
        c.fillRect(cx - 24, cy - 3, 48, 8, C_GOLD);
        c.fillTriangle(cx - 24, cy - 3, cx - 20, cy - ch + 4, cx - 8, cy - 3, C_GOLD);
        c.fillTriangle(cx - 10, cy - 3, cx,      cy - ch,     cx + 10, cy - 3, C_GOLD);
        c.fillTriangle(cx + 8,  cy - 3, cx + 20, cy - ch + 4, cx + 24, cy - 3, C_GOLD);
        c.fillCircle(cx, cy - ch, 3, C_PINK);
        c.fillCircle(cx - 20, cy - ch + 4, 2, C_MINT);
        c.fillCircle(cx + 20, cy - ch + 4, 2, C_MINT);
        c.fillCircle(cx, cy + 1, 2, C_HOTPINK);
    } else if (accIdx == ACC_BUNNY) {
        // Tall cute manga bunny ears!
        int bh = compact ? 18 : 28;
        drawFilledEllipse(c, 74 + offsetX, y - bh / 2, 11, bh, C_WHITE);
        drawFilledEllipse(c, 74 + offsetX, y - bh / 2 + 2, 5, bh - 7, C_PINK);
        drawFilledEllipse(c, 166 + offsetX, y - bh / 2, 11, bh, C_WHITE);
        drawFilledEllipse(c, 166 + offsetX, y - bh / 2 + 2, 5, bh - 7, C_PINK);
    } else if (accIdx == ACC_SAKURA) {
        // Cute 5-petal Sakura blossom + mint leaves on top-left!
        int fx = 52 + offsetX, fy = y - 6;
        // Mint leaves
        drawFilledEllipse(c, fx + 15, fy + 8, 9, 4, C_MINT);
        drawFilledEllipse(c, fx - 14, fy + 9, 8, 4, C_MINT);
        // 5 pink petals
        for (int p = 0; p < 5; p++) {
            float a = p * 1.2566f - 0.3f;
            int px = fx + (int)(cosf(a) * 10.0f);
            int py = fy + (int)(sinf(a) * 10.0f);
            c.fillCircle(px, py, 7, C_PINK);
            c.fillCircle(px, py, 4, rgb565(255, 185, 220));
        }
        c.fillCircle(fx, fy, 4, C_GOLD);
    }
}

static void drawStarGlasses(GFXcanvas16& c, int lx, int rx, int cy, bool compact) {
    int r = compact ? 27 : 33;
    // Stylish anime rim glasses with star corners!
    for (int t = 0; t < 3; t++) {
        c.drawCircle(lx, cy, r - t, C_GOLD);
        c.drawCircle(rx, cy, r - t, C_GOLD);
    }
    // Bridge & temples
    c.fillRect(lx + r - 2, cy - 2, (rx - lx) - 2 * r + 4, 4, C_GOLD);
    c.fillRect(lx - r - 12, cy - 2, 14, 4, C_GOLD);
    c.fillRect(rx + r - 2, cy - 2, 14, 4, C_GOLD);
    drawSparkleStar(c, lx - r + 5, cy - r + 8, 6, C_PINK);
    drawSparkleStar(c, rx + r - 5, cy - r + 8, 6, C_MINT);
}

// ===== Draw Top Bar & Bottom Touch Dock =====
static void drawTopBar() {
    const Theme& th = THEMES[themeIdx];
    tft.fillRect(0, 0, SCREEN_W, TOP_H, th.topBg);
    tft.drawFastHLine(0, TOP_H - 1, SCREEN_W, th.eyeDark);

    drawHeartTFT(13, 13, 5, C_PINK);
    tft.setTextSize(1);
    tft.setTextColor(C_WHITE);
    tft.setCursor(24, 9);
    tft.print("Maria Clara");

    int level = 1 + (int)(lovePoints / 15);
    tft.setTextColor(C_GOLD);
    tft.setCursor(104, 9);
    tft.printf("Nv.%d", level);

    drawHeartTFT(144, 13, 4, th.accent);
    tft.setTextColor(C_WHITE);
    tft.setCursor(152, 9);
    tft.printf("%lu", (unsigned long)lovePoints);

    int bx = 192, by = 8, bw = 40, bh = 10;
    tft.drawRoundRect(bx, by, bw, bh, 3, C_WHITE);
    int fillW = constrain((hunger * (bw - 4)) / 100, 0, bw - 4);
    uint16_t barCol = (hunger > 45) ? C_MINT : (hunger > 20 ? C_GOLD : C_RED);
    if (fillW > 0) tft.fillRoundRect(bx + 2, by + 2, fillW, bh - 4, 2, barCol);

    topBarDirty = false;
}

static void drawDockButton(int idx, const char* label, uint16_t borderCol, bool highlighted) {
    int bx = 4 + idx * 59;
    int bw = 55;
    int by = DOCK_Y + 3;
    int bh = DOCK_H - 6;

    uint16_t bg = highlighted ? borderCol : C_BTN_BG;
    uint16_t fg = highlighted ? C_BLACK : C_WHITE;

    tft.fillRoundRect(bx, by, bw, bh, 10, bg);
    tft.drawRoundRect(bx, by, bw, bh, 10, borderCol);
    tft.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 9, borderCol);

    int cx = bx + bw / 2;
    int iy = by + 21;

    if (idx == 0) {
        tft.fillCircle(cx - 4, iy - 2, 5, C_RED);
        tft.fillCircle(cx + 4, iy - 2, 5, C_RED);
        tft.fillTriangle(cx - 9, iy, cx + 9, iy, cx, iy + 11, C_RED);
        tft.fillTriangle(cx - 5, iy - 7, cx + 5, iy - 7, cx, iy - 12, C_MINT);
        tft.drawPixel(cx - 2, iy + 1, C_GOLD);
        tft.drawPixel(cx + 2, iy + 2, C_GOLD);
    } else if (idx == 1) {
        drawHeartTFT(cx, iy, 8, THEMES[themeIdx].eyeMain);
        tft.fillCircle(cx - 3, iy - 3, 2, C_WHITE);
    } else if (idx == 2) {
        uint16_t sc = (appMode != MODE_BUDDY) ? C_MINT : C_GOLD;
        tft.fillTriangle(cx, iy - 10, cx - 4, iy, cx + 4, iy, sc);
        tft.fillTriangle(cx, iy + 10, cx - 4, iy, cx + 4, iy, sc);
        tft.fillTriangle(cx - 10, iy, cx, iy - 4, cx, iy + 4, sc);
        tft.fillTriangle(cx + 10, iy, cx, iy - 4, cx, iy + 4, sc);
        tft.fillCircle(cx, iy, 3, C_WHITE);
    } else if (idx == 3) {
        uint16_t mc = (mood == MOOD_SLEEP) ? C_GOLD : C_CYAN;
        tft.fillCircle(cx, iy, 9, mc);
        tft.fillCircle(cx + 4, iy - 3, 7, bg);
    }

    tft.setTextSize(1);
    tft.setTextColor(fg);
    int len = strlen(label);
    int tx = cx - (len * 6) / 2;
    tft.setCursor(tx, by + bh - 14);
    tft.print(label);
}

static void drawDock() {
    tft.fillRect(0, DOCK_Y - 2, SCREEN_W, DOCK_H + 4, C_DOCKBG);
    tft.drawFastHLine(0, DOCK_Y - 2, SCREEN_W, THEMES[themeIdx].eyeDark);

    const Theme& th = THEMES[themeIdx];
    drawDockButton(0, "COMER", C_PINK, pressedBtn == 0);
    drawDockButton(1, th.name, th.eyeMain, pressedBtn == 1);
    drawDockButton(2, (appMode == MODE_BUDDY) ? "MENU" : "ROSTO", C_MINT, pressedBtn == 2);
    drawDockButton(3, (mood == MOOD_SLEEP) ? "ACORD" : "SONO", C_CYAN, pressedBtn == 3);
    dockDirty = false;
}

// ===== Manga Eye Renderers =====
static void drawMangaEyeNormal(GFXcanvas16& c, int cx, int cy, bool isLeft, float openFrac, float gx, float gy, const Theme& th, bool compact) {
    int rx = compact ? 23 : 28;
    int ry = (int)((compact ? 25 : 33) * openFrac);
    if (ry < 5) {
        for (int t = -2; t <= 2; t++) c.drawFastHLine(cx - rx + 2, cy + t, rx * 2 - 4, th.eyeMain);
        c.fillCircle(cx - rx + 2, cy, 2, th.eyeMain);
        c.fillCircle(cx + rx - 2, cy, 2, th.eyeMain);
        return;
    }
    drawFilledEllipse(c, cx, cy, rx, ry, th.eyeMain);
    if (ry >= 15) {
        drawFilledEllipse(c, cx + (int)(gx * 0.4f), cy + ry / 5 + (int)(gy * 0.3f), rx - 5, ry / 2, th.eyeInner);
        int px = cx + (int)gx;
        int py = cy - ry / 8 + (int)gy;
        drawFilledEllipse(c, px, py, rx / 2 + 2, ry / 2, th.eyeDark);
        c.fillCircle(px - (compact ? 6 : 8), py - (compact ? 6 : 8), compact ? 5 : 7, C_WHITE);
        c.fillCircle(px + (compact ? 7 : 9), py + (compact ? 5 : 7), 3, C_WHITE);
        c.fillCircle(px - 1, py - (compact ? 10 : 14), 2, C_WHITE);
    }
    int wx = isLeft ? (cx - rx + 2) : (cx + rx - 2);
    int dir = isLeft ? -1 : 1;
    c.drawLine(wx, cy - ry / 2, wx + dir * 6, cy - ry / 2 - 4, th.eyeInner);
    c.drawLine(wx, cy - ry / 2 + 1, wx + dir * 5, cy - ry / 2 - 3, th.eyeMain);
}

static void drawHappyArchEye(GFXcanvas16& c, int cx, int cy, const Theme& th, bool compact) {
    int rx = compact ? 25 : 30;
    int ry = compact ? 18 : 23;
    drawFilledEllipse(c, cx, cy + 4, rx, ry, th.eyeMain);
    drawFilledEllipse(c, cx, cy + (compact ? 13 : 16), rx + 2, ry - 3, C_BLACK);
    c.drawFastHLine(cx - 12, cy - ry + 8, 24, th.eyeInner);
    c.drawFastHLine(cx - 8, cy - ry + 9, 16, C_WHITE);
}

static void drawGiggleEye(GFXcanvas16& c, int cx, int cy, bool isLeft, const Theme& th, bool compact) {
    int dir = isLeft ? 1 : -1;
    int s = compact ? 14 : 18;
    for (int t = -3; t <= 3; t++) {
        c.drawLine(cx - dir * s, cy - s + 2 + t, cx + dir * (s - 4), cy + t, th.eyeMain);
        c.drawLine(cx - dir * s, cy + s - 2 + t, cx + dir * (s - 4), cy + t, th.eyeMain);
    }
    c.fillCircle(cx + dir * (s - 4), cy, 3, th.eyeInner);
}

static void drawStarryEye(GFXcanvas16& c, int cx, int cy, float pulse, const Theme& th, bool compact) {
    int rx = compact ? 23 : 29;
    int ry = compact ? 25 : 33;
    drawFilledEllipse(c, cx, cy, rx, ry, th.eyeMain);
    drawFilledEllipse(c, cx, cy, rx - 7, ry - 7, th.eyeDark);
    int sr = (int)((compact ? 12 : 16) + 3 * sinf(pulse));
    drawSparkleStar(c, cx, cy, sr, C_GOLD);
    c.fillCircle(cx - (compact ? 8 : 11), cy - (compact ? 9 : 12), compact ? 4 : 5, C_WHITE);
    c.fillCircle(cx + (compact ? 8 : 11), cy + (compact ? 8 : 11), 3, C_WHITE);
}

static void drawSpiralEye(GFXcanvas16& c, int cx, int cy, float angleOffset, const Theme& th) {
    float prevX = cx, prevY = cy;
    for (int i = 1; i <= 42; i++) {
        float theta = angleOffset + i * 0.42f;
        float r = i * 0.64f;
        float x = cx + cosf(theta) * r;
        float y = cy + sinf(theta) * r;
        uint16_t col = (i > 26) ? th.eyeInner : th.eyeMain;
        c.drawLine((int)prevX, (int)prevY, (int)x, (int)y, col);
        c.drawLine((int)prevX + 1, (int)prevY, (int)x + 1, (int)y, col);
        c.drawLine((int)prevX, (int)prevY + 1, (int)x, (int)y + 1, col);
        prevX = x; prevY = y;
    }
}

static void drawSleepEye(GFXcanvas16& c, int cx, int cy, const Theme& th) {
    drawFilledEllipse(c, cx, cy - 2, 25, 14, th.eyeMain);
    drawFilledEllipse(c, cx, cy - 10, 27, 14, C_BLACK);
}

static void drawMangaBlush(GFXcanvas16& c, int lx, int rx, int y, uint16_t col, bool intense, bool superShy = false) {
    int w = superShy ? 25 : (intense ? 19 : 13);
    int h = superShy ? 11 : (intense ? 8 : 5);
    drawFilledEllipse(c, lx, y, w, h, col);
    drawFilledEllipse(c, rx, y, w, h, col);
    uint16_t lineCol = (intense || superShy) ? C_WHITE : rgb565(255, 190, 220);
    int halfLines = superShy ? 2 : 1;
    for (int i = -halfLines; i <= halfLines; i++) {
        int ox = i * 6;
        c.drawLine(lx + ox - 3, y + 3, lx + ox + 3, y - 3, lineCol);
        c.drawLine(rx + ox - 3, y + 3, rx + ox + 3, y - 3, lineCol);
    }
}

static void drawCuteMouth(GFXcanvas16& c, int cx, int cy, Mood m, const Theme& th, float t, bool talking) {
    if (talking && ((int)(t * 8.0f) % 2 == 0)) {
        drawFilledEllipse(c, cx, cy + 3, 9, 6, C_PINK);
        c.drawCircle(cx, cy + 3, 6, th.eyeInner);
        return;
    }
    if (m == MOOD_HAPPY || m == MOOD_WELCOME || m == MOOD_STARRY || m == MOOD_JUMP) {
        drawFilledEllipse(c, cx, cy + 4, 14, 10, C_PINK);
        c.fillRect(cx - 15, cy - 7, 31, 11, C_BLACK);
        c.drawCircle(cx - 7, cy, 7, th.eyeInner);
        c.drawCircle(cx + 7, cy, 7, th.eyeInner);
        c.fillRect(cx - 15, cy - 8, 31, 8, C_BLACK);
    } else if (m == MOOD_GIGGLE || m == MOOD_WINK) {
        c.drawCircle(cx - 7, cy + 1, 7, th.eyeMain);
        c.drawCircle(cx + 7, cy + 1, 7, th.eyeMain);
        c.fillRect(cx - 16, cy - 8, 33, 9, C_BLACK);
    } else if (m == MOOD_KISS) {
        c.drawCircle(cx + 2, cy - 1, 5, C_HOTPINK);
        c.drawCircle(cx + 2, cy + 7, 5, C_HOTPINK);
        c.fillRect(cx - 6, cy - 7, 9, 20, C_BLACK);
    } else if (m == MOOD_SHY) {
        c.drawLine(cx - 8, cy + 3, cx - 3, cy + 6, C_PINK);
        c.drawLine(cx - 3, cy + 6, cx + 3, cy + 3, C_PINK);
        c.drawLine(cx + 3, cy + 3, cx + 8, cy + 6, C_PINK);
    } else if (m == MOOD_THINKING) {
        c.drawFastHLine(cx - 7, cy + 4, 14, th.eyeInner);
        c.fillCircle(cx + 7, cy + 3, 2, th.eyeMain);
    } else if (m == MOOD_DIZZY) {
        c.drawCircle(cx + (int)(sinf(t * 14.0f) * 2.0f), cy + 5, 6, th.eyeInner);
    } else if (m == MOOD_SURPRISED || m == MOOD_EATING) {
        int r = (m == MOOD_EATING) ? (7 + (int)(3 * sinf(t * 14.0f))) : 7;
        c.fillCircle(cx, cy + 4, r, C_PINK);
        c.drawCircle(cx, cy + 4, r, th.eyeInner);
    } else if (m == MOOD_SLEEP) {
        c.fillCircle(cx, cy + 3, 4, th.eyeDark);
        c.drawCircle(cx, cy + 3, 4, th.eyeMain);
    } else if (m == MOOD_HUNGRY) {
        c.drawLine(cx - 10, cy + 5, cx - 3, cy + 1, th.eyeMain);
        c.drawLine(cx - 3, cy + 1, cx + 3, cy + 5, th.eyeMain);
        c.drawLine(cx + 3, cy + 5, cx + 10, cy + 1, th.eyeMain);
    } else {
        c.drawCircle(cx - 6, cy, 6, th.eyeMain);
        c.drawCircle(cx + 6, cy, 6, th.eyeMain);
        c.fillRect(cx - 14, cy - 8, 29, 8, C_BLACK);
    }
}

static void drawSpeechBubble(GFXcanvas16& c, const Theme& th, unsigned long now) {
    int bx = 8, by = 148, bw = 224, bh = 74;
    c.fillTriangle(110, by, 130, by, 120, by - 10, C_BUBBLE);
    c.drawLine(110, by, 120, by - 10, th.accent);
    c.drawLine(130, by, 120, by - 10, th.accent);

    c.fillRoundRect(bx, by, bw, bh, 10, C_BUBBLE);
    c.drawRoundRect(bx, by, bw, bh, 10, th.accent);
    c.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 9, th.eyeMain);
    c.drawFastHLine(112, by, 17, C_BUBBLE);
    c.drawFastHLine(112, by + 1, 17, C_BUBBLE);

    c.setTextSize(1);
    c.setTextColor(C_WHITE);
    int startLine = speechPage * LINES_PER_PAGE;
    for (int i = 0; i < LINES_PER_PAGE; i++) {
        int idx = startLine + i;
        if (idx >= speechLineCount) break;
        c.setCursor(bx + 9, by + 10 + i * 13);
        c.print(speechLines[idx]);
    }

    c.setTextColor(th.accent);
    if (speechTotalPages > 1) {
        c.setCursor(bx + 9, by + bh - 12);
        c.printf("%d/%d", speechPage + 1, speechTotalPages);
        if ((now / 450) % 2 == 0) {
            c.setCursor(bx + bw - 82, by + bh - 12);
            c.print("Toque p/ ler >");
        }
    } else {
        c.setCursor(bx + bw - 86, by + bh - 12);
        c.print("Toque p/ fechar");
    }
}

static void updateAndDrawParticles() {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (!particles[i].active) continue;
        Particle& p = particles[i];
        p.x += p.vx;
        p.y += p.vy;
        if (p.life > 0) p.life--;
        if (p.life == 0 || p.y < -20 || p.y > CANVAS_H + 20) {
            p.active = false;
            continue;
        }
        if (p.kind == 0) drawHeart(*canvas, (int)p.x, (int)p.y, p.size, p.color);
        else if (p.kind == 3) {
            int grow = p.size + (p.maxLife - p.life) / 3;
            drawHeart(*canvas, (int)p.x, (int)p.y, grow, p.color);
            canvas->fillCircle((int)p.x - grow / 3, (int)p.y - grow / 3, 2, C_WHITE);
        } else if (p.kind == 1) drawSparkleStar(*canvas, (int)p.x, (int)p.y, p.size, p.color);
        else if (p.kind == 2) {
            canvas->setTextSize(p.size > 5 ? 2 : 1);
            canvas->setTextColor(p.color);
            canvas->setCursor((int)p.x, (int)p.y);
            canvas->print("Z");
        }
    }
}

// ===== Screen 0: Buddy Face =====
static void renderBuddyFrame(unsigned long now) {
    const Theme& th = THEMES[themeIdx];
    float t = now * 0.001f;
    bool compact = speechActive;

    canvas->fillScreen(C_BLACK);

    for (int i = 0; i < 6; i++) {
        int sx = (int)(24 + ((i * 41) % 195));
        int sy = (int)(18 + ((i * 53) % (compact ? 120 : 190)));
        if (((now / 350 + i) % 3) == 0) {
            canvas->drawPixel(sx, sy, th.eyeDark);
            canvas->drawPixel(sx + 1, sy, th.eyeMain);
            canvas->drawPixel(sx, sy + 1, th.eyeMain);
        }
    }

    int offX = 0;
    int offY = (int)(sinf(t * (mood == MOOD_SLEEP ? 1.4f : 2.8f)) * (mood == MOOD_GIGGLE ? 5.0f : 2.5f));
    if (mood == MOOD_JUMP) {
        float prog = constrain((float)(now - moodStartMs) / 700.0f, 0.0f, 1.0f);
        offY = -(int)(sinf(prog * 3.14159f) * (compact ? 14.0f : 32.0f));
    } else if (mood == MOOD_DIZZY) {
        offX = (int)(sinf(t * 13.0f) * 6.0f);
        offY = (int)(cosf(t * 13.0f) * 4.0f);
    }

    drawAccessory(*canvas, offX, offY, th, compact);

    int eyeCenterY = (compact ? 74 : 112) + offY;
    int lx = (compact ? 74 : 68) + offX;
    int rx = (compact ? 166 : 172) + offX;
    int blushY = eyeCenterY + (compact ? 24 : 34);

    if (mood == MOOD_HAPPY || mood == MOOD_WELCOME) {
        drawHappyArchEye(*canvas, lx, eyeCenterY, th, compact);
        drawHappyArchEye(*canvas, rx, eyeCenterY, th, compact);
        drawMangaBlush(*canvas, lx - 20, rx + 20, blushY, th.blush, true);
    } else if (mood == MOOD_STARRY || mood == MOOD_JUMP) {
        drawStarryEye(*canvas, lx, eyeCenterY, t * 8.0f, th, compact);
        drawStarryEye(*canvas, rx, eyeCenterY, t * 8.0f + 1.5f, th, compact);
        drawMangaBlush(*canvas, lx - 22, rx + 22, blushY, th.blush, true);
    } else if (mood == MOOD_WINK) {
        if (winkRightEye) {
            drawMangaEyeNormal(*canvas, lx, eyeCenterY, true, 1.0f, 3.0f, -2.0f, th, compact);
            drawHappyArchEye(*canvas, rx, eyeCenterY + 2, th, compact);
        } else {
            drawHappyArchEye(*canvas, lx, eyeCenterY + 2, th, compact);
            drawMangaEyeNormal(*canvas, rx, eyeCenterY, false, 1.0f, -3.0f, -2.0f, th, compact);
        }
        drawMangaBlush(*canvas, lx - 20, rx + 20, blushY, th.blush, true);
    } else if (mood == MOOD_KISS) {
        drawHappyArchEye(*canvas, lx, eyeCenterY + 2, th, compact);
        drawMangaEyeNormal(*canvas, rx, eyeCenterY, false, 1.0f, -4.0f, 2.0f, th, compact);
        drawMangaBlush(*canvas, lx - 20, rx + 20, blushY, C_HOTPINK, true);
    } else if (mood == MOOD_SHY) {
        drawGiggleEye(*canvas, lx, eyeCenterY, true, th, compact);
        drawGiggleEye(*canvas, rx, eyeCenterY, false, th, compact);
        drawMangaBlush(*canvas, lx - 16, rx + 16, blushY, C_HOTPINK, true, true);
    } else if (mood == MOOD_THINKING) {
        float gx = 6.0f * sinf(t * 2.0f);
        drawMangaEyeNormal(*canvas, lx, eyeCenterY, true, 0.9f, gx, -8.0f, th, compact);
        drawMangaEyeNormal(*canvas, rx, eyeCenterY, false, 0.9f, gx, -8.0f, th, compact);
        drawMangaBlush(*canvas, lx - 20, rx + 20, blushY, th.blush, false);
        int dotY = 186;
        canvas->fillRoundRect(58, dotY - 12, 124, 24, 10, th.topBg);
        canvas->drawRoundRect(58, dotY - 12, 124, 24, 10, th.accent);
        canvas->setTextSize(1);
        canvas->setTextColor(C_WHITE);
        canvas->setCursor(70, dotY - 4);
        canvas->print("Pensando");
        int dots = ((now / 300) % 4);
        for (int d = 0; d < dots; d++) {
            canvas->fillCircle(128 + d * 10, dotY - 1 - ((d == dots - 1) ? 3 : 0), 3, th.accent);
        }
    } else if (mood == MOOD_DIZZY) {
        drawSpiralEye(*canvas, lx, eyeCenterY, t * 9.0f, th);
        drawSpiralEye(*canvas, rx, eyeCenterY, -t * 9.0f, th);
        drawSparkleStar(*canvas, 120 + (int)(cosf(t * 6.0f) * 52.0f), 36 + (int)(sinf(t * 6.0f) * 10.0f), 8, C_GOLD);
        drawSparkleStar(*canvas, 120 + (int)(cosf(t * 6.0f + 3.14f) * 52.0f), 36 + (int)(sinf(t * 6.0f + 3.14f) * 10.0f), 7, C_MINT);
    } else if (mood == MOOD_GIGGLE) {
        drawGiggleEye(*canvas, lx, eyeCenterY, true, th, compact);
        drawGiggleEye(*canvas, rx, eyeCenterY, false, th, compact);
        drawMangaBlush(*canvas, lx - 20, rx + 20, blushY, th.blush, true);
        canvas->setTextSize(2);
        canvas->setTextColor(th.accent);
        canvas->setCursor(206, 36 + (int)(sinf(t * 10.0f) * 4));
        canvas->print("!");
    } else if (mood == MOOD_SURPRISED) {
        drawMangaEyeNormal(*canvas, lx, eyeCenterY, true, 1.05f, 0, 0, th, compact);
        drawMangaEyeNormal(*canvas, rx, eyeCenterY, false, 1.05f, 0, 0, th, compact);
        canvas->fillCircle(206, 54, 7, C_CYAN);
        canvas->fillTriangle(199, 52, 213, 52, 206, 37, C_CYAN);
        canvas->fillCircle(204, 53, 2, C_WHITE);
    } else if (mood == MOOD_SLEEP) {
        drawSleepEye(*canvas, lx, eyeCenterY + 6, th);
        drawSleepEye(*canvas, rx, eyeCenterY + 6, th);
        drawMangaBlush(*canvas, lx - 20, rx + 20, eyeCenterY + 26, th.eyeDark, false);
    } else if (mood == MOOD_EATING) {
        if (eatStep == 0) {
            float gy = constrain((foodY - eyeCenterY) * 0.12f, -10.0f, 12.0f);
            drawMangaEyeNormal(*canvas, lx, eyeCenterY, true, 1.0f, 5.0f, gy, th, false);
            drawMangaEyeNormal(*canvas, rx, eyeCenterY, false, 1.0f, -5.0f, gy, th, false);
            drawFood(*canvas, 120, (int)foodY, foodIdx);
        } else {
            drawHappyArchEye(*canvas, lx, eyeCenterY, th, false);
            drawHappyArchEye(*canvas, rx, eyeCenterY, th, false);
        }
        drawMangaBlush(*canvas, lx - 22, rx + 22, eyeCenterY + 34, th.blush, true);
    } else {
        float openFrac = 1.0f - blinkAmount;
        float gy = (mood == MOOD_HUNGRY) ? 9.0f : eyeY;
        drawMangaEyeNormal(*canvas, lx, eyeCenterY, true, openFrac, eyeX, gy, th, compact);
        drawMangaEyeNormal(*canvas, rx, eyeCenterY, false, openFrac, eyeX, gy, th, compact);
        drawMangaBlush(*canvas, lx - 20, rx + 20, blushY, th.blush, false);
    }

    // Star Glasses overlay (drawn cleanly over eyes!)
    if (accIdx == ACC_GLASSES) {
        drawStarGlasses(*canvas, lx, rx, eyeCenterY, compact);
    }

    bool talkingAnim = speechActive && (now - moodStartMs < 3500);
    drawCuteMouth(*canvas, 120 + offX, eyeCenterY + (compact ? 26 : 38), mood, th, t, talkingAnim);

    if (speechActive) {
        drawSpeechBubble(*canvas, th, now);
    } else if (mood == MOOD_WELCOME) {
        canvas->fillRoundRect(18, 186, 204, 32, 10, th.topBg);
        canvas->drawRoundRect(18, 186, 204, 32, 10, th.accent);
        canvas->setTextSize(2);
        canvas->setTextColor(C_WHITE);
        canvas->setCursor(28, 195);
        canvas->print("Oi,Maria Clara!");
    } else if (now < toastUntilMs && toastText[0] != '\0') {
        int len = strlen(toastText);
        int bw = len * 6 + 18;
        int bx = (SCREEN_W - bw) / 2;
        canvas->fillRoundRect(bx, 196, bw, 20, 8, th.topBg);
        canvas->drawRoundRect(bx, 196, bw, 20, 8, th.accent);
        canvas->setTextSize(1);
        canvas->setTextColor(C_WHITE);
        canvas->setCursor(bx + 9, 202);
        canvas->print(toastText);
    } else if (mood == MOOD_HUNGRY) {
        canvas->setTextSize(1);
        canvas->setTextColor(C_GOLD);
        canvas->setCursor(52, 204);
        canvas->print("Estou com fominha! :3");
    } else if (mood == MOOD_SLEEP) {
        canvas->setTextSize(1);
        canvas->setTextColor(th.eyeInner);
        canvas->setCursor(56, 204);
        canvas->print("Toque para acordar...");
    }

    updateAndDrawParticles();
    tft.drawRGBBitmap(0, CANVAS_Y, canvas->getBuffer(), SCREEN_W, CANVAS_H);
}

// ===== Screen 1: 6-Tile Visual Menu ("ESCOLHA!") =====
static void renderMenuFrame() {
    const Theme& th = THEMES[themeIdx];
    canvas->fillScreen(C_BLACK);

    canvas->setTextSize(1);
    canvas->setTextColor(th.accent);
    canvas->setCursor(54, 6);
    canvas->print("ESCOLHA UMA ATIVIDADE!");

    struct Tile { const char* name; uint16_t col; };
    static constexpr Tile tiles[6] = {
        {"ESTRELAS", C_GOLD},
        {"DESENHAR", C_PINK},
        {"VELHA",    C_MINT},
        {"MEMORIA",  C_CYAN},
        {"ORACULO",  C_LILAC},
        {"ABAJUR",   C_GOLD},
    };

    for (int i = 0; i < 6; i++) {
        int col = i % 3;
        int row = i / 3;
        int x = 6 + col * 78;
        int y = 22 + row * 100;
        int w = 72, h = 92;

        canvas->fillRoundRect(x, y, w, h, 10, C_BTN_BG);
        canvas->drawRoundRect(x, y, w, h, 10, tiles[i].col);
        canvas->drawRoundRect(x + 1, y + 1, w - 2, h - 2, 9, tiles[i].col);

        int cx = x + w / 2;
        int cy = y + 36;

        if (i == 0) {
            drawSparkleStar(*canvas, cx, cy, 18, C_GOLD);
        } else if (i == 1) {
            // Paint palette + brush!
            canvas->fillCircle(cx, cy, 16, C_PINK);
            canvas->fillCircle(cx - 6, cy - 5, 4, C_MINT);
            canvas->fillCircle(cx + 6, cy - 5, 4, C_GOLD);
            canvas->fillCircle(cx, cy + 7, 4, C_CYAN);
            canvas->fillCircle(cx + 6, cy + 5, 3, C_BLACK);
        } else if (i == 2) {
            // Tic-tac-toe grid!
            canvas->drawFastVLine(cx - 6, cy - 16, 32, C_MINT);
            canvas->drawFastVLine(cx + 6, cy - 16, 32, C_MINT);
            canvas->drawFastHLine(cx - 16, cy - 6, 32, C_MINT);
            canvas->drawFastHLine(cx - 16, cy + 6, 32, C_MINT);
            drawHeart(*canvas, cx - 12, cy - 12, 4, C_PINK);
            drawSparkleStar(*canvas, cx + 12, cy + 12, 5, C_GOLD);
        } else if (i == 3) {
            // 4 glowing Simon crystals!
            canvas->fillRoundRect(cx - 16, cy - 16, 14, 14, 4, C_PINK);
            canvas->fillRoundRect(cx + 2,  cy - 16, 14, 14, 4, C_MINT);
            canvas->fillRoundRect(cx - 16, cy + 2,  14, 14, 4, C_CYAN);
            canvas->fillRoundRect(cx + 2,  cy + 2,  14, 14, 4, C_GOLD);
        } else if (i == 4) {
            // Magic crystal ball!
            canvas->fillCircle(cx, cy - 2, 16, C_LILAC);
            canvas->fillCircle(cx, cy - 2, 11, rgb565(120, 45, 195));
            canvas->fillCircle(cx - 5, cy - 7, 4, C_WHITE);
            canvas->fillRoundRect(cx - 12, cy + 12, 24, 6, 3, C_GOLD);
        } else {
            // Moon & stars nightlight!
            canvas->fillCircle(cx - 2, cy, 14, C_GOLD);
            canvas->fillCircle(cx + 5, cy - 4, 11, C_BTN_BG);
            drawSparkleStar(*canvas, cx + 11, cy - 11, 5, C_MINT);
            drawSparkleStar(*canvas, cx - 14, cy + 10, 4, C_PINK);
        }

        canvas->setTextSize(1);
        canvas->setTextColor(C_WHITE);
        int len = strlen(tiles[i].name);
        canvas->setCursor(cx - (len * 6) / 2, y + h - 18);
        canvas->print(tiles[i].name);
    }

    tft.drawRGBBitmap(0, CANVAS_Y, canvas->getBuffer(), SCREEN_W, CANVAS_H);
}

// ===== Activity 1: Pegue as Estrelas! =====
static void startStarGame() {
    appMode = MODE_GAME_STARS;
    speechActive = false;
    starScore = 0;
    for (int i = 0; i < MAX_GAME_ITEMS; i++) gameItems[i].active = false;
    nextSpawnMs = millis() + 200;
    dockDirty = true;
}

static void renderStarGameFrame(unsigned long now) {
    const Theme& th = THEMES[themeIdx];
    canvas->fillScreen(C_BLACK);
    for (int i = 0; i < 12; i++) canvas->drawPixel((i * 59 + 13) % 236, (i * 43 + 27) % 220, th.eyeDark);

    canvas->fillRect(0, 0, SCREEN_W, 22, rgb565(20, 12, 34));
    canvas->setTextSize(1);
    canvas->setTextColor(C_MINT);
    canvas->setCursor(8, 7);
    canvas->printf("PEGUE AS ESTRELAS!  Pts:%d", starScore);
    canvas->setTextColor(C_GOLD);
    canvas->setCursor(184, 7);
    canvas->printf("Rec:%lu", (unsigned long)bestStarScore);

    if (now >= nextSpawnMs) {
        nextSpawnMs = now + random(450, 920);
        for (int i = 0; i < MAX_GAME_ITEMS; i++) {
            if (!gameItems[i].active) {
                uint8_t r = random(0, 10);
                uint8_t kind = (r == 9) ? 2 : (r % 2);
                uint16_t col = (kind == 2) ? C_GOLD : (kind == 1 ? C_PINK : C_MINT);
                gameItems[i] = {
                    true, kind, (float)random(26, SCREEN_W - 26), 28.0f,
                    (float)random(14, 28) / 10.0f, (float)random(0, 628) / 100.0f,
                    col, (kind == 2) ? 16 : 14
                };
                break;
            }
        }
    }

    float t = now * 0.004f;
    for (int i = 0; i < MAX_GAME_ITEMS; i++) {
        if (!gameItems[i].active) continue;
        GameItem& g = gameItems[i];
        g.y += g.vy;
        g.x += sinf(t + g.wobblePhase) * 0.9f;
        if (g.y > CANVAS_H + 16) { g.active = false; continue; }
        if (g.kind == 1) drawHeart(*canvas, (int)g.x, (int)g.y, g.radius - 3, g.color);
        else drawSparkleStar(*canvas, (int)g.x, (int)g.y, g.radius, g.color);
    }

    updateAndDrawParticles();
    tft.drawRGBBitmap(0, CANVAS_Y, canvas->getBuffer(), SCREEN_W, CANVAS_H);
}

// ===== Activity 2: Lousinha Mágica de Desenho =====
static void startDrawingPad() {
    appMode = MODE_DRAW;
    speechActive = false;
    drawPrevValid = false;
    drewAnything = false;
    dockDirty = true;
}

static void renderDrawFrame() {
    // Top palette toolbar (9 slots across 240px -> ~26px each)
    canvas->fillRect(0, 0, SCREEN_W, DRAW_BAR_H, rgb565(24, 18, 36));
    canvas->drawFastHLine(0, DRAW_BAR_H - 1, SCREEN_W, C_PINK);

    for (int i = 0; i < 6; i++) {
        int x = 4 + i * 26;
        canvas->fillCircle(x + 11, 15, 10, DRAW_COLORS[i]);
        if (drawTool == i) {
            canvas->drawCircle(x + 11, 15, 12, C_WHITE);
            canvas->drawCircle(x + 11, 15, 11, C_BLACK);
        }
    }
    // Slot 6: Heart stamp
    int hx = 4 + 6 * 26;
    if (drawTool == 6) canvas->fillRoundRect(hx, 3, 24, 24, 5, rgb565(65, 25, 65));
    drawHeart(*canvas, hx + 12, 15, 7, C_PINK);

    // Slot 7: Star stamp
    int sx = 4 + 7 * 26;
    if (drawTool == 7) canvas->fillRoundRect(sx, 3, 24, 24, 5, rgb565(65, 55, 20));
    drawSparkleStar(*canvas, sx + 12, 15, 9, C_GOLD);

    // Slot 8: Clear button
    int cx = 4 + 8 * 26;
    canvas->fillRoundRect(cx, 4, 24, 22, 5, C_RED);
    canvas->setTextSize(1);
    canvas->setTextColor(C_WHITE);
    canvas->setCursor(cx + 9, 11);
    canvas->print("X");

    // Copy persistent drawing buffer below toolbar
    memcpy(canvas->getBuffer() + DRAW_BAR_H * SCREEN_W,
           drawCanvas->getBuffer(),
           SCREEN_W * DRAW_H * sizeof(uint16_t));

    tft.drawRGBBitmap(0, CANVAS_Y, canvas->getBuffer(), SCREEN_W, CANVAS_H);
}

// ===== Activity 3: Jogo da Velha (♥ vs ★) =====
static void startTicTacToe() {
    appMode = MODE_TICTACTOE;
    speechActive = false;
    memset(tttBoard, 0, sizeof(tttBoard));
    tttWinner = 0;
    tttBuddyTurn = false;
    dockDirty = true;
}

static uint8_t checkTttWinner() {
    static constexpr uint8_t lines[8][3] = {
        {0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6}
    };
    for (int i = 0; i < 8; i++) {
        uint8_t a = tttBoard[lines[i][0]];
        if (a && a == tttBoard[lines[i][1]] && a == tttBoard[lines[i][2]]) return a;
    }
    bool full = true;
    for (int i = 0; i < 9; i++) if (!tttBoard[i]) full = false;
    return full ? 3 : 0;
}

static void makeBuddyTttMove() {
    // Try winning move first
    for (int i = 0; i < 9; i++) {
        if (!tttBoard[i]) {
            tttBoard[i] = 2;
            if (checkTttWinner() == 2) return;
            tttBoard[i] = 0;
        }
    }
    // Block Maria Clara 70% of the time so she can win and have fun!
    if (random(0, 10) < 7) {
        for (int i = 0; i < 9; i++) {
            if (!tttBoard[i]) {
                tttBoard[i] = 1;
                bool blocks = (checkTttWinner() == 1);
                tttBoard[i] = 0;
                if (blocks) { tttBoard[i] = 2; return; }
            }
        }
    }
    // Otherwise pick random free cell
    int freeCells[9], n = 0;
    for (int i = 0; i < 9; i++) if (!tttBoard[i]) freeCells[n++] = i;
    if (n > 0) tttBoard[freeCells[random(0, n)]] = 2;
}

static void renderTttFrame() {
    canvas->fillScreen(C_BLACK);
    canvas->setTextSize(1);
    if (tttWinner == 0) {
        canvas->setTextColor(tttBuddyTurn ? C_MINT : C_PINK);
        canvas->setCursor(tttBuddyTurn ? 62 : 42, 6);
        canvas->print(tttBuddyTurn ? "Vez do Buddy..." : "Sua vez, Maria Clara!");
    } else if (tttWinner == 1) {
        canvas->setTextColor(C_GOLD);
        canvas->setCursor(32, 6);
        canvas->print("VOCE GANHOU! Toque p/ jogar");
    } else if (tttWinner == 2) {
        canvas->setTextColor(C_MINT);
        canvas->setCursor(30, 6);
        canvas->print("Buddy venceu! Toque p/ jogar");
    } else {
        canvas->setTextColor(C_CYAN);
        canvas->setCursor(44, 6);
        canvas->print("Empate! Toque p/ jogar");
    }

    int gx = 30, gy = 26, cell = 60;
    // Grid lines
    for (int i = 1; i <= 2; i++) {
        canvas->fillRect(gx + i * cell - 2, gy, 4, cell * 3, THEMES[themeIdx].eyeDark);
        canvas->fillRect(gx, gy + i * cell - 2, cell * 3, 4, THEMES[themeIdx].eyeDark);
    }

    for (int i = 0; i < 9; i++) {
        int r = i / 3, c = i % 3;
        int cx = gx + c * cell + cell / 2;
        int cy = gy + r * cell + cell / 2;
        if (tttBoard[i] == 1) drawHeart(*canvas, cx, cy, 18, C_PINK);
        else if (tttBoard[i] == 2) drawSparkleStar(*canvas, cx, cy, 20, C_MINT);
    }

    updateAndDrawParticles();
    tft.drawRGBBitmap(0, CANVAS_Y, canvas->getBuffer(), SCREEN_W, CANVAS_H);
}

// ===== Activity 4: Memória das Cores (Simon + LED RGB) =====
static void startMemoryGame() {
    appMode = MODE_MEMORY;
    speechActive = false;
    memLen = 1;
    memSeq[0] = random(0, 4);
    memShowIdx = 0;
    memInputIdx = 0;
    memPhase = 0;
    memLitPad = memSeq[0];
    memTimerMs = millis() + 550;
    dockDirty = true;
}

static void renderMemoryFrame(unsigned long now) {
    // Advance Simon state machine
    if (memPhase == 0 && now >= memTimerMs) {
        memLitPad = -1;
        memPhase = 1;
        memTimerMs = now + 220;
    } else if (memPhase == 1 && now >= memTimerMs) {
        memShowIdx++;
        if (memShowIdx < memLen) {
            memLitPad = memSeq[memShowIdx];
            memPhase = 0;
            memTimerMs = now + 500;
        } else {
            memLitPad = -1;
            memInputIdx = 0;
            memPhase = 2;
        }
    } else if (memPhase == 2 && memLitPad >= 0 && now >= memTimerMs) {
        memLitPad = -1;
    } else if (memPhase == 3 && now >= memTimerMs) {
        if (memLen < MAX_MEM_SEQ) {
            memSeq[memLen++] = random(0, 4);
        }
        memShowIdx = 0;
        memLitPad = memSeq[0];
        memPhase = 0;
        memTimerMs = now + 520;
    }

    canvas->fillScreen(C_BLACK);
    canvas->setTextSize(1);
    canvas->setTextColor(C_WHITE);
    canvas->setCursor(10, 6);
    if (memPhase <= 1) canvas->printf("OBSERVE!  Nivel:%d", memLen);
    else if (memPhase == 2) canvas->printf("SUA VEZ!  Nivel:%d", memLen);
    else if (memPhase == 3) canvas->print("ACERTOU!! Proximo...");
    else canvas->print("Ops! Toque p/ recomecar");
    canvas->setTextColor(C_GOLD);
    canvas->setCursor(184, 6);
    canvas->printf("Rec:%lu", (unsigned long)bestMemScore);

    // 2x2 glowing crystals
    for (int i = 0; i < 4; i++) {
        int col = i % 2, row = i / 2;
        int x = 14 + col * 110;
        int y = 26 + row * 98;
        int w = 102, h = 88;
        bool lit = (memLitPad == i);
        uint16_t fillCol = lit ? MEM_COLS[i] : rgb565(26, 20, 38);
        canvas->fillRoundRect(x, y, w, h, 14, fillCol);
        canvas->drawRoundRect(x, y, w, h, 14, MEM_COLS[i]);
        canvas->drawRoundRect(x + 1, y + 1, w - 2, h - 2, 13, MEM_COLS[i]);
        if (lit) {
            drawSparkleStar(*canvas, x + w / 2, y + h / 2, 20, C_WHITE);
        } else {
            canvas->fillCircle(x + w / 2, y + h / 2, 12, MEM_COLS[i]);
        }
    }

    updateAndDrawParticles();
    tft.drawRGBBitmap(0, CANVAS_Y, canvas->getBuffer(), SCREEN_W, CANVAS_H);
}

// ===== Activity 5: Cristal das Respostas Mágicas (Oráculo) =====
static void startOracle() {
    appMode = MODE_ORACLE;
    speechActive = false;
    oracleState = 0;
    dockDirty = true;
}

static void renderOracleFrame(unsigned long now) {
    float t = now * 0.001f;
    canvas->fillScreen(C_BLACK);

    if (oracleState == 1 && now >= oracleUntilMs) {
        oracleState = 2;
        oracleAnsIdx = random(0, NUM_ORACLE);
        addLove(1);
        spawnSparkleBurst(120, 102, 10, C_GOLD);
    }

    int shakeX = (oracleState == 1) ? (int)(sinf(t * 36.0f) * 8.0f) : 0;
    int shakeY = (oracleState == 1) ? (int)(cosf(t * 30.0f) * 5.0f) : (int)(sinf(t * 2.5f) * 3.0f);
    int cx = 120 + shakeX, cy = 96 + shakeY;

    // Mystical aura rings
    canvas->drawCircle(cx, cy, 62 + (int)(sinf(t * 4.0f) * 3.0f), rgb565(65, 25, 95));
    canvas->fillCircle(cx, cy, 56, C_LILAC);
    canvas->fillCircle(cx, cy, 48, rgb565(85, 25, 145));
    canvas->fillCircle(cx - 18, cy - 22, 11, rgb565(225, 185, 255));
    canvas->fillCircle(cx - 21, cy - 25, 5, C_WHITE);

    // Golden pedestal
    canvas->fillRoundRect(74, 152, 92, 14, 6, C_GOLD);
    canvas->fillRoundRect(88, 144, 64, 10, 4, rgb565(220, 170, 40));

    canvas->setTextSize(1);
    if (oracleState == 0) {
        drawSparkleStar(*canvas, cx, cy, 16, C_GOLD);
        canvas->setTextColor(C_MINT);
        canvas->setCursor(26, 178);
        canvas->print("Faca uma pergunta de SIM/NAO");
        canvas->setTextColor(C_PINK);
        canvas->setCursor(44, 194);
        canvas->print("e toque no Cristal Magico!");
    } else if (oracleState == 1) {
        drawSparkleStar(*canvas, cx, cy, 20 + (int)(sinf(t * 20.0f) * 4), C_CYAN);
        canvas->setTextColor(C_GOLD);
        canvas->setCursor(54, 186);
        canvas->print("Consultando as estrelas...");
    } else {
        // Revealed answer!
        drawSparkleStar(*canvas, cx, cy - 16, 10, C_GOLD);
        const char* ans = ORACLE_ANSWERS[oracleAnsIdx];
        int len = strlen(ans);
        int bw = max(140, len * 6 + 24);
        int bx = (SCREEN_W - bw) / 2;
        canvas->fillRoundRect(bx, 174, bw, 28, 10, rgb565(45, 16, 65));
        canvas->drawRoundRect(bx, 174, bw, 28, 10, C_MINT);
        canvas->setTextColor(C_WHITE);
        canvas->setCursor(120 - (len * 6) / 2, 184);
        canvas->print(ans);
        canvas->setTextColor(C_PINK);
        canvas->setCursor(50, 208);
        canvas->print("Toque p/ outra pergunta!");
    }

    updateAndDrawParticles();
    tft.drawRGBBitmap(0, CANVAS_Y, canvas->getBuffer(), SCREEN_W, CANVAS_H);
}

// ===== Activity 6: Modo Abajur / Céu Estrelado =====
static void startNightLight() {
    appMode = MODE_NIGHTLIGHT;
    speechActive = false;
    for (int i = 0; i < 24; i++) {
        nightStars[i] = {(float)random(8, SCREEN_W - 8), (float)random(12, CANVAS_H - 32), (uint8_t)random(0, 60), (uint8_t)random(1, 4)};
    }
    shootActive = false;
    nextShootMs = millis() + 1200;
    dockDirty = true;
}

static void renderNightLightFrame(unsigned long now) {
    float t = now * 0.001f;
    // Soft night gradient
    uint16_t bg = (nightPalette == 0) ? rgb565(22, 6, 18)
                : (nightPalette == 1) ? rgb565(6, 22, 18)
                : (nightPalette == 2) ? rgb565(14, 8, 28)
                : rgb565((uint8_t)(12 + 10 * sinf(t)), (uint8_t)(10 + 10 * sinf(t + 2.0f)), (uint8_t)(16 + 10 * sinf(t + 4.0f)));
    canvas->fillScreen(bg);

    uint16_t starCol = (nightPalette == 0) ? C_PINK : (nightPalette == 1 ? C_MINT : (nightPalette == 2 ? C_LILAC : C_GOLD));

    // Twinkling stars
    for (int i = 0; i < 24; i++) {
        float tw = 0.5f + 0.5f * sinf(t * 2.5f + nightStars[i].phase);
        if (tw > 0.35f) {
            int sx = (int)nightStars[i].x, sy = (int)nightStars[i].y;
            if (nightStars[i].size >= 3 && tw > 0.7f) drawSparkleStar(*canvas, sx, sy, 5, starCol);
            else canvas->fillCircle(sx, sy, nightStars[i].size / 2, (tw > 0.7f) ? C_WHITE : starCol);
        }
    }

    // Shooting star!
    if (!shootActive && now >= nextShootMs) {
        shootActive = true;
        shootX = (float)random(10, 120);
        shootY = (float)random(14, 70);
        shootVx = 5.5f;
        shootVy = 2.6f;
    }
    if (shootActive) {
        canvas->drawLine((int)shootX, (int)shootY, (int)(shootX - shootVx * 4), (int)(shootY - shootVy * 4), starCol);
        canvas->fillCircle((int)shootX, (int)shootY, 2, C_WHITE);
        shootX += shootVx;
        shootY += shootVy;
        if (shootX > SCREEN_W + 25 || shootY > CANVAS_H) {
            shootActive = false;
            nextShootMs = now + random(2500, 5500);
        }
    }

    // Glowing cute sleeping crescent moon!
    int mx = 120, my = 104 + (int)(sinf(t * 1.4f) * 4.0f);
    canvas->fillCircle(mx, my, 36, C_GOLD);
    canvas->fillCircle(mx + 14, my - 10, 30, bg);
    // Cute tiny eye & blush on the moon!
    canvas->drawFastHLine(mx - 20, my + 2, 8, rgb565(120, 75, 10));
    canvas->fillCircle(mx - 22, my + 8, 3, C_PINK);

    canvas->setTextSize(1);
    canvas->setTextColor(C_WHITE);
    canvas->setCursor(24, 198);
    canvas->printf("Abajur: %s (toque p/ mudar)", NIGHT_NAMES[nightPalette]);

    tft.drawRGBBitmap(0, CANVAS_Y, canvas->getBuffer(), SCREEN_W, CANVAS_H);
}

// ===== RGB LED Controller =====
static void updateRgbLed(unsigned long now) {
    if (appMode == MODE_MEMORY) {
        if (memLitPad >= 0 && memLitPad < 4) {
            neopixelWrite(PIN_RGB, MEM_LED[memLitPad][0], MEM_LED[memLitPad][1], MEM_LED[memLitPad][2]);
        } else {
            neopixelWrite(PIN_RGB, 2, 2, 4);
        }
        return;
    }
    if (appMode == MODE_NIGHTLIGHT) {
        float b = 0.55f + 0.45f * sinf(now * 0.0018f);
        if (nightPalette == 0) neopixelWrite(PIN_RGB, (uint8_t)(42 * b), (uint8_t)(8 * b), (uint8_t)(24 * b));
        else if (nightPalette == 1) neopixelWrite(PIN_RGB, (uint8_t)(8 * b), (uint8_t)(42 * b), (uint8_t)(20 * b));
        else if (nightPalette == 2) neopixelWrite(PIN_RGB, (uint8_t)(26 * b), (uint8_t)(8 * b), (uint8_t)(42 * b));
        else {
            float t = now * 0.0009f;
            neopixelWrite(PIN_RGB, (uint8_t)(22 + 20 * sinf(t)), (uint8_t)(22 + 20 * sinf(t + 2.09f)), (uint8_t)(22 + 20 * sinf(t + 4.18f)));
        }
        return;
    }

    const Theme& th = THEMES[themeIdx];
    float s = 0.55f + 0.45f * sinf(now * 0.003f);

    if (mood == MOOD_SLEEP) {
        uint8_t b = (uint8_t)(4 + 8 * (0.5f + 0.5f * sinf(now * 0.0015f)));
        neopixelWrite(PIN_RGB, b / 2, 0, b);
    } else if (mood == MOOD_THINKING) {
        float p = 0.35f + 0.65f * (0.5f + 0.5f * sinf(now * 0.009f));
        neopixelWrite(PIN_RGB, (uint8_t)(10 * p), (uint8_t)(24 * p), (uint8_t)(34 * p));
    } else if (mood == MOOD_HAPPY || mood == MOOD_WELCOME || mood == MOOD_KISS || mood == MOOD_SHY) {
        neopixelWrite(PIN_RGB, (uint8_t)(38 * s), (uint8_t)(6 * s), (uint8_t)(22 * s));
    } else if (mood == MOOD_STARRY || mood == MOOD_EATING || mood == MOOD_JUMP) {
        uint8_t phase = (now / 130) % 3;
        if (phase == 0) neopixelWrite(PIN_RGB, 34, 8, 22);
        else if (phase == 1) neopixelWrite(PIN_RGB, 8, 34, 18);
        else neopixelWrite(PIN_RGB, 32, 24, 4);
    } else if (mood == MOOD_DIZZY) {
        uint8_t phase = (now / 100) % 3;
        if (phase == 0) neopixelWrite(PIN_RGB, 24, 6, 32);
        else if (phase == 1) neopixelWrite(PIN_RGB, 6, 28, 30);
        else neopixelWrite(PIN_RGB, 30, 22, 4);
    } else if (mood == MOOD_GIGGLE || mood == MOOD_WINK) {
        uint8_t phase = (now / 120) % 2;
        if (phase == 0) neopixelWrite(PIN_RGB, 32, 6, 20);
        else neopixelWrite(PIN_RGB, 6, 28, 20);
    } else if (mood == MOOD_HUNGRY) {
        neopixelWrite(PIN_RGB, (uint8_t)(26 * s), (uint8_t)(10 * s), 0);
    } else {
        neopixelWrite(PIN_RGB, (uint8_t)(th.ledR * s), (uint8_t)(th.ledG * s), (uint8_t)(th.ledB * s));
    }
}

// ===== Serial Protocol Handler (Ollama AI Chat & Dad Messages — 100% preserved!) =====
static Mood parseMoodName(const String& name) {
    if (name == "HAPPY" || name == "FELIZ" || name == "CARINHO") return MOOD_HAPPY;
    if (name == "STARRY" || name == "ESTRELAS") return MOOD_STARRY;
    if (name == "GIGGLE" || name == "RISADA") return MOOD_GIGGLE;
    if (name == "SURPRISED" || name == "SURPRESO") return MOOD_SURPRISED;
    if (name == "SHY" || name == "VERGONHA") return MOOD_SHY;
    if (name == "KISS" || name == "BEIJO") return MOOD_KISS;
    if (name == "JUMP" || name == "PULO") return MOOD_JUMP;
    if (name == "WINK" || name == "PISCADA") return MOOD_WINK;
    if (name == "SLEEP" || name == "SONO") return MOOD_SLEEP;
    if (name == "DIZZY" || name == "TONTO") return MOOD_DIZZY;
    return MOOD_HAPPY;
}

static void handleSerialCommand(String cmd) {
    cmd.trim();
    if (cmd.length() == 0) return;

    lastInteractionMs = millis();

    if (cmd == "PING") {
        Serial.printf("PONG|THEME=%u|ACC=%u|LOVE=%lu|BEST=%lu\n",
                      themeIdx, accIdx, (unsigned long)lovePoints, (unsigned long)bestStarScore);
        return;
    }

    if (cmd == "THINK") {
        if (appMode != MODE_BUDDY) { appMode = MODE_BUDDY; dockDirty = true; }
        speechActive = false;
        setMood(MOOD_THINKING, 30000);
        Serial.println("ACK:THINK");
        return;
    }

    if (cmd.startsWith("SAY:")) {
        if (appMode != MODE_BUDDY) { appMode = MODE_BUDDY; dockDirty = true; }
        String payload = cmd.substring(4);
        int sep = payload.indexOf('|');
        Mood m = MOOD_HAPPY;
        String text = payload;
        if (sep >= 0) {
            String mStr = payload.substring(0, sep);
            mStr.toUpperCase();
            m = parseMoodName(mStr);
            text = payload.substring(sep + 1);
        }
        setSpeechText(text);
        setMood(m, 9000);
        addLove(2);
        if (m == MOOD_KISS) spawnParticle(3, 132, 100, 0.5f, -1.5f, C_HOTPINK, 8, 32);
        else if (m == MOOD_STARRY || m == MOOD_JUMP) spawnSparkleBurst(120, 74, 8, C_GOLD);
        else spawnHeartBurst(120, 74, 6);
        Serial.println("ACK:SAY");
        return;
    }

    if (cmd.startsWith("THEME:")) {
        int idx = cmd.substring(6).toInt();
        if (idx >= 0 && idx < NUM_THEMES) {
            themeIdx = idx;
            topBarDirty = true;
            dockDirty = true;
            prefsDirty = true;
            if (appMode == MODE_BUDDY) {
                setMood(MOOD_STARRY, 1400);
                showToast(THEMES[themeIdx].name, 1200);
                spawnSparkleBurst(120, 95, 8, THEMES[themeIdx].eyeMain);
            }
        }
        Serial.printf("ACK:THEME=%u\n", themeIdx);
        return;
    }

    if (cmd.startsWith("ACC:")) {
        int idx = cmd.substring(4).toInt();
        if (idx >= 0 && idx < ACC_COUNT) {
            accIdx = idx;
            prefsDirty = true;
            if (appMode != MODE_BUDDY) { appMode = MODE_BUDDY; dockDirty = true; }
            setMood(MOOD_WINK, 1600);
            showToast(ACC_NAMES[accIdx], 1400);
            spawnSparkleBurst(120, 48, 8, THEMES[themeIdx].accent);
        }
        Serial.printf("ACK:ACC=%u\n", accIdx);
        return;
    }
}

static void pollSerial() {
    while (Serial.available() > 0) {
        char ch = (char)Serial.read();
        if (ch == '\n' || ch == '\r') {
            if (serialLineBuf.length() > 0) {
                handleSerialCommand(serialLineBuf);
                serialLineBuf = "";
            }
        } else if (serialLineBuf.length() < 600) {
            serialLineBuf += ch;
        }
    }
}

// ===== Touch & Button Handlers =====
static bool getScreenTouch(int& sx, int& sy) {
    if (!ts.touched()) return false;
    TS_Point p = ts.getPoint();
    if (p.z < 350 || p.z > 3900) return false;
    if (p.x < 100 || p.x > 4000 || p.y < 100 || p.y > 4000) return false;
    sx = constrain(map(p.x, 250, 3850, 0, SCREEN_W - 1), 0, SCREEN_W - 1);
    sy = constrain(map(p.y, 250, 3850, 0, SCREEN_H - 1), 0, SCREEN_H - 1);
    return true;
}

static void handleDockButton(int btn, unsigned long now) {
    if (now - lastBtnMs < 260) return;
    lastBtnMs = now;
    lastInteractionMs = now;
    pressedBtn = btn;
    pressedBtnUntilMs = now + 180;
    dockDirty = true;

    if (btn == 0) {
        speechActive = false;
        appMode = MODE_BUDDY;
        hunger = min(100, hunger + 28);
        addLove(2);
        foodIdx = (foodIdx + 1) % FOOD_COUNT;
        foodY = 18.0f;
        eatStep = 0;
        setMood(MOOD_EATING, 2500);
        showToast(FOOD_NAMES[foodIdx], 2000);
        spawnSparkleBurst(120, 140, 6, C_GOLD);
    } else if (btn == 1) {
        themeIdx = (themeIdx + 1) % NUM_THEMES;
        topBarDirty = true;
        dockDirty = true;
        prefsDirty = true;
        if (appMode == MODE_BUDDY && mood != MOOD_SLEEP) {
            setMood(MOOD_STARRY, 1400);
            showToast(THEMES[themeIdx].name, 1200);
            spawnSparkleBurst(120, 105, 8, THEMES[themeIdx].eyeMain);
        }
    } else if (btn == 2) {
        if (appMode == MODE_BUDDY) {
            appMode = MODE_MENU;
            speechActive = false;
        } else {
            bool praiseDrawing = (appMode == MODE_DRAW && drewAnything);
            appMode = MODE_BUDDY;
            if (praiseDrawing) {
                addLove(3);
                setMood(MOOD_STARRY, 2200);
                showToast("Que desenho lindo! <3", 2000);
                spawnHeartBurst(120, 95, 9);
            } else {
                setMood(MOOD_HAPPY, 1400);
            }
        }
    } else if (btn == 3) {
        speechActive = false;
        appMode = MODE_BUDDY;
        if (mood == MOOD_SLEEP) {
            setMood(MOOD_HAPPY, 1800);
            showToast("Bom dia!", 1200);
            spawnSparkleBurst(120, 100, 6, C_MINT);
        } else {
            setMood(MOOD_SLEEP, 0);
        }
    }
}

static void finishFaceStroke(unsigned long now) {
    if (strokeConsumed) return;

    if (speechActive && strokeDist < 32 && strokeStartY >= 136) {
        if (speechPage + 1 < speechTotalPages) {
            speechPage++;
            speechUntilMs = now + 22000;
        } else {
            speechActive = false;
        }
        return;
    }

    int netDx = strokeLastX - strokeStartX;
    int netDy = strokeLastY - strokeStartY;
    unsigned long dur = now - strokeStartMs;

    if (mood == MOOD_SLEEP) {
        setMood(MOOD_SURPRISED, 900);
        dockDirty = true;
        showToast("Acordei!", 1000);
        spawnSparkleBurst(strokeLastX, strokeLastY, 5, C_CYAN);
        return;
    }

    if (netDy < -40 && abs(netDy) > abs(netDx)) {
        speechActive = false;
        addLove(2);
        setMood(MOOD_JUMP, 1500);
        showToast("Uhuuu!", 1400);
        spawnSparkleBurst(120, 100, 10, C_GOLD);
        return;
    }

    if (netDy > 40 && abs(netDy) > abs(netDx)) {
        speechActive = false;
        addLove(2);
        setMood(MOOD_HAPPY, 2200);
        showToast("Amei o carinho!", 1600);
        spawnHeartBurst(120, 95, 9);
        return;
    }

    if (abs(netDx) > 42 && abs(netDx) > abs(netDy)) {
        if (netDx > 0) {
            accIdx = (accIdx + 1) % ACC_COUNT;
            winkRightEye = true;
        } else {
            accIdx = (accIdx + ACC_COUNT - 1) % ACC_COUNT;
            winkRightEye = false;
        }
        prefsDirty = true;
        addLove(1);
        setMood(MOOD_WINK, 1800);
        showToast(ACC_NAMES[accIdx], 1600);
        spawnSparkleBurst(120, 52, 8, THEMES[themeIdx].accent);
        return;
    }

    if (strokeDist < 32 && dur < 420) {
        if (now - lastTapMs <= 480) {
            lastTapMs = 0;
            speechActive = false;
            addLove(3);
            setMood(MOOD_KISS, 2000);
            showToast("Beijinho! <3", 1700);
            spawnParticle(3, 132, 138, 0.5f, -1.6f, C_HOTPINK, 9, 36);
            spawnHeartBurst(132, 130, 5);
        } else {
            lastTapMs = now;
            addLove(1);
            if (strokeStartY >= 60 && strokeStartY <= 145) {
                setMood(MOOD_GIGGLE, 1400);
                showToast("Hihihi!", 1100);
                spawnSparkleBurst(strokeStartX, strokeStartY, 6, THEMES[themeIdx].accent);
            } else {
                setMood(MOOD_HAPPY, 1700);
                spawnHeartBurst(strokeStartX, strokeStartY, 5);
            }
        }
    }
}

void setup() {
    Serial.begin(115200);
    delay(400);
    Serial.println("\n=== BUDDY DA MARIA CLARA v4.0 DELUXE ===");

    pinMode(PIN_BOOT, INPUT_PULLUP);
    pinMode(PIN_T_CS, OUTPUT);
    digitalWrite(PIN_T_CS, HIGH);

    prefs.begin("buddy_mc", false);
    themeIdx = prefs.getUChar("theme", 0) % NUM_THEMES;
    accIdx = prefs.getUChar("acc", ACC_CAT_EARS) % ACC_COUNT;
    lovePoints = prefs.getUInt("love", 1);
    bestStarScore = prefs.getUInt("best", 0);
    bestMemScore = prefs.getUInt("bestMem", 0);

    tftSPI.begin(PIN_TFT_SCK, PIN_TFT_MISO, PIN_TFT_MOSI, PIN_TFT_CS);
    tft.begin(40000000);
    tft.setRotation(0);
    tft.cp437(true);
    tft.fillScreen(C_BLACK);

    canvas = new GFXcanvas16(SCREEN_W, CANVAS_H);
    drawCanvas = new GFXcanvas16(SCREEN_W, DRAW_H);
    if (!canvas || !canvas->getBuffer() || !drawCanvas || !drawCanvas->getBuffer()) {
        Serial.println("ERRO: falha ao alocar canvas PSRAM!");
        while (1) delay(100);
    }
    canvas->cp437(true);
    drawCanvas->fillScreen(C_BLACK);

    Serial.printf("READY|V=4.0|PSRAM=%u|THEME=%u|ACC=%u|LOVE=%lu\n",
                  ESP.getFreePsram() / 1024, themeIdx, accIdx, (unsigned long)lovePoints);

    SPI.begin(PIN_T_CLK, PIN_T_DO, PIN_T_DIN, PIN_T_CS);
    ts.begin();
    ts.setRotation(0);

    lastInteractionMs = millis();
    setMood(MOOD_WELCOME, 3600);
    spawnHeartBurst(120, 95, 10);

    drawTopBar();
    drawDock();
}

void loop() {
    static unsigned long lastFrameMs = 0;
    static unsigned long lastHungerMs = 0;
    static unsigned long lastZzzMs = 0;
    static bool lastBootLow = false;

    unsigned long now = millis();

    // 0. Always listen to PC AI Chat commands!
    pollSerial();

    // 1. Physical BOOT button -> jump & hearts!
    bool bootLow = (digitalRead(PIN_BOOT) == LOW);
    if (bootLow && !lastBootLow) {
        lastInteractionMs = now;
        speechActive = false;
        if (appMode != MODE_BUDDY) { appMode = MODE_BUDDY; dockDirty = true; }
        addLove(2);
        setMood(MOOD_JUMP, 1500);
        showToast("Uhuuu!", 1300);
        spawnHeartBurst(120, 95, 8);
    }
    lastBootLow = bootLow;

    // 2. Tic-Tac-Toe Buddy AI turn delay
    if (appMode == MODE_TICTACTOE && tttBuddyTurn && tttWinner == 0 && now >= tttBuddyThinkMs) {
        makeBuddyTttMove();
        tttBuddyTurn = false;
        tttWinner = checkTttWinner();
        if (tttWinner == 2) spawnSparkleBurst(120, 110, 8, C_MINT);
    }

    // 3. Touch handling per mode
    int tx = 0, ty = 0;
    bool rawTouch = getScreenTouch(tx, ty);
    if (rawTouch) {
        lastRawTouchMs = now;
        lastInteractionMs = now;

        if (ty >= DOCK_Y - 4) {
            if (!strokeActive) {
                int btn = constrain(tx / 60, 0, 3);
                handleDockButton(btn, now);
                strokeActive = true;
                strokeConsumed = true;
            }
        } else if (ty >= CANVAS_Y && ty < DOCK_Y) {
            int cy = ty - CANVAS_Y;

            if (appMode == MODE_MENU) {
                if (!strokeActive && cy >= 20) {
                    int col = constrain((tx - 4) / 78, 0, 2);
                    int row = constrain((cy - 20) / 100, 0, 1);
                    int idx = row * 3 + col;
                    if (idx == 0) startStarGame();
                    else if (idx == 1) startDrawingPad();
                    else if (idx == 2) startTicTacToe();
                    else if (idx == 3) startMemoryGame();
                    else if (idx == 4) startOracle();
                    else if (idx == 5) startNightLight();
                    strokeActive = true;
                    strokeConsumed = true;
                }
            } else if (appMode == MODE_GAME_STARS) {
                for (int i = 0; i < MAX_GAME_ITEMS; i++) {
                    if (!gameItems[i].active) continue;
                    float dx = tx - gameItems[i].x;
                    float dy = cy - gameItems[i].y;
                    if (dx * dx + dy * dy <= 34.0f * 34.0f) {
                        int pts = (gameItems[i].kind == 2) ? 3 : 1;
                        starScore += pts;
                        if (starScore > (int)bestStarScore) { bestStarScore = starScore; prefsDirty = true; }
                        if (starScore % 5 == 0) addLove(1);
                        spawnSparkleBurst(gameItems[i].x, gameItems[i].y, 7, gameItems[i].color);
                        gameItems[i].active = false;
                        break;
                    }
                }
            } else if (appMode == MODE_DRAW) {
                if (cy < DRAW_BAR_H) {
                    if (!strokeActive) {
                        int slot = constrain((tx - 4) / 26, 0, 8);
                        if (slot < 6) { drawTool = slot; drawColorIdx = slot; }
                        else if (slot == 6) drawTool = 6;
                        else if (slot == 7) drawTool = 7;
                        else if (slot == 8) { drawCanvas->fillScreen(C_BLACK); drewAnything = false; }
                        strokeActive = true;
                        strokeConsumed = true;
                    }
                    drawPrevValid = false;
                } else {
                    int dy = cy - DRAW_BAR_H;
                    drewAnything = true;
                    if (drawTool < 6) {
                        uint16_t col = DRAW_COLORS[drawTool];
                        if (drawPrevValid) drawThickLine(*drawCanvas, drawPrevX, drawPrevY, tx, dy, 3, col);
                        else drawCanvas->fillCircle(tx, dy, 3, col);
                        drawPrevX = tx; drawPrevY = dy; drawPrevValid = true;
                    } else if (!strokeActive) {
                        if (drawTool == 6) drawHeart(*drawCanvas, tx, dy, 10, DRAW_COLORS[drawColorIdx]);
                        else drawSparkleStar(*drawCanvas, tx, dy, 12, DRAW_COLORS[drawColorIdx]);
                        strokeActive = true;
                        strokeConsumed = true;
                    }
                }
            } else if (appMode == MODE_TICTACTOE) {
                if (!strokeActive) {
                    strokeActive = true;
                    strokeConsumed = true;
                    if (tttWinner != 0) {
                        startTicTacToe();
                    } else if (!tttBuddyTurn && tx >= 30 && tx < 210 && cy >= 26 && cy < 206) {
                        int c = (tx - 30) / 60;
                        int r = (cy - 26) / 60;
                        int idx = r * 3 + c;
                        if (idx >= 0 && idx < 9 && tttBoard[idx] == 0) {
                            tttBoard[idx] = 1;
                            tttWinner = checkTttWinner();
                            if (tttWinner == 1) {
                                addLove(3);
                                spawnHeartBurst(120, 110, 10);
                            } else if (tttWinner == 0) {
                                tttBuddyTurn = true;
                                tttBuddyThinkMs = now + 450;
                            }
                        }
                    }
                }
            } else if (appMode == MODE_MEMORY) {
                if (!strokeActive) {
                    strokeActive = true;
                    strokeConsumed = true;
                    if (memPhase == 4) {
                        startMemoryGame();
                    } else if (memPhase == 2 && cy >= 24) {
                        int col = (tx < 120) ? 0 : 1;
                        int row = (cy < 122) ? 0 : 1;
                        int pad = row * 2 + col;
                        memLitPad = pad;
                        memTimerMs = now + 260;
                        if (pad == memSeq[memInputIdx]) {
                            memInputIdx++;
                            spawnSparkleBurst(65 + col * 110, 70 + row * 98, 5, MEM_COLS[pad]);
                            if (memInputIdx >= memLen) {
                                if ((uint32_t)memLen > bestMemScore) { bestMemScore = memLen; prefsDirty = true; }
                                addLove(2);
                                memPhase = 3;
                                memTimerMs = now + 700;
                            }
                        } else {
                            memPhase = 4;
                            memLitPad = -1;
                        }
                    }
                }
            } else if (appMode == MODE_ORACLE) {
                if (!strokeActive && oracleState != 1) {
                    strokeActive = true;
                    strokeConsumed = true;
                    oracleState = 1;
                    oracleUntilMs = now + 1100;
                    spawnSparkleBurst(120, 96, 6, C_LILAC);
                }
            } else if (appMode == MODE_NIGHTLIGHT) {
                if (!strokeActive) {
                    strokeActive = true;
                    strokeConsumed = true;
                    nightPalette = (nightPalette + 1) % 4;
                }
            } else {
                // MODE_BUDDY face gesture recognizer
                if (!strokeActive) {
                    strokeActive = true;
                    strokeConsumed = false;
                    strokeStartMs = now;
                    strokeStartX = strokeLastX = strokeMinX = strokeMaxX = tx;
                    strokeStartY = strokeLastY = strokeMinY = strokeMaxY = cy;
                    strokeDist = 0;
                    prevDxSign = prevDySign = 0;
                    strokeDirChanges = 0;
                } else {
                    int dx = tx - strokeLastX;
                    int dy = cy - strokeLastY;
                    int step = abs(dx) + abs(dy);
                    if (step >= 3) {
                        strokeDist += step;
                        if (tx < strokeMinX) strokeMinX = tx;
                        if (tx > strokeMaxX) strokeMaxX = tx;
                        if (cy < strokeMinY) strokeMinY = cy;
                        if (cy > strokeMaxY) strokeMaxY = cy;
                        int sx = (dx > 4) ? 1 : (dx < -4 ? -1 : 0);
                        int sy = (dy > 4) ? 1 : (dy < -4 ? -1 : 0);
                        if (sx != 0 && prevDxSign != 0 && sx != prevDxSign) strokeDirChanges++;
                        if (sy != 0 && prevDySign != 0 && sy != prevDySign) strokeDirChanges++;
                        if (sx != 0) prevDxSign = sx;
                        if (sy != 0) prevDySign = sy;
                        strokeLastX = tx;
                        strokeLastY = cy;
                    }
                    if (mood != MOOD_SLEEP) {
                        targetEyeX = constrain((tx - 120) * 0.14f, -11.0f, 11.0f);
                        targetEyeY = constrain((cy - (speechActive ? 74 : 112)) * 0.12f, -10.0f, 10.0f);
                    }
                    if (!strokeConsumed && mood != MOOD_SLEEP && !speechActive &&
                        strokeDist >= 165 && (strokeMaxX - strokeMinX) >= 38 &&
                        (strokeMaxY - strokeMinY) >= 38 && strokeDirChanges >= 3) {
                        strokeConsumed = true;
                        addLove(2);
                        setMood(MOOD_DIZZY, 2600);
                        showToast("Fiquei tontinho!", 2000);
                        spawnSparkleBurst(120, 70, 8, C_GOLD);
                    } else if (!strokeConsumed && mood != MOOD_SLEEP && !speechActive &&
                               (now - strokeStartMs) >= 460 && strokeDist < 28) {
                        strokeConsumed = true;
                        addLove(2);
                        setMood(MOOD_SHY, 2200);
                        showToast("Que vergonha! >///<", 1800);
                        spawnHeartBurst(tx, cy, 5);
                    }
                }
            }
        }
    } else {
        drawPrevValid = false;
        if (strokeActive && (now - lastRawTouchMs >= 65)) {
            if (appMode == MODE_BUDDY) finishFaceStroke(now);
            strokeActive = false;
            strokeConsumed = false;
        }
    }

    // 4. Timers
    if (speechActive && now >= speechUntilMs) speechActive = false;
    if (pressedBtn >= 0 && now >= pressedBtnUntilMs) { pressedBtn = -1; dockDirty = true; }

    if (moodUntilMs > 0 && now >= moodUntilMs) {
        moodUntilMs = 0;
        if (mood == MOOD_EATING) { setMood(MOOD_STARRY, 1600); spawnHeartBurst(120, 100, 6); }
        else if (mood == MOOD_DIZZY) setMood(MOOD_GIGGLE, 1100);
        else mood = (hunger <= 20) ? MOOD_HUNGRY : MOOD_IDLE;
    }

    if (mood == MOOD_EATING && eatStep == 0) {
        foodY += 3.2f;
        if (foodY >= 146.0f) { eatStep = 1; spawnSparkleBurst(120, 146, 8, C_PINK); }
    }

    if (appMode == MODE_BUDDY && mood == MOOD_IDLE && !speechActive && (now - lastInteractionMs > 90000)) {
        setMood(MOOD_SLEEP, 0);
    }

    if (now - lastHungerMs >= 35000) {
        lastHungerMs = now;
        if (hunger > 10 && mood != MOOD_SLEEP) {
            hunger -= 2;
            topBarDirty = true;
            if (hunger <= 20 && mood == MOOD_IDLE) mood = MOOD_HUNGRY;
        }
    }

    if (appMode == MODE_BUDDY && mood == MOOD_SLEEP && (now - lastZzzMs >= 1100)) {
        lastZzzMs = now;
        spawnParticle(2, 185, 78, 0.35f, -1.1f, THEMES[themeIdx].eyeInner, random(4, 8), 42);
    }

    if (appMode == MODE_BUDDY && (mood == MOOD_IDLE || mood == MOOD_HUNGRY)) {
        if (!isBlinking && now >= nextBlinkMs) { isBlinking = true; blinkingClosing = true; }
        if (isBlinking) {
            if (blinkingClosing) {
                blinkAmount += 0.28f;
                if (blinkAmount >= 1.0f) { blinkAmount = 1.0f; blinkingClosing = false; }
            } else {
                blinkAmount -= 0.25f;
                if (blinkAmount <= 0.0f) { blinkAmount = 0.0f; isBlinking = false; nextBlinkMs = now + random(2400, 5200); }
            }
        }
        if (!rawTouch && now >= nextGazeMs) {
            nextGazeMs = now + random(1800, 3800);
            int r = random(0, 5);
            if (r == 0) { targetEyeX = 0; targetEyeY = 0; }
            else if (r == 1) { targetEyeX = -9; targetEyeY = -2; }
            else if (r == 2) { targetEyeX = 9; targetEyeY = -2; }
            else if (r == 3) { targetEyeX = 0; targetEyeY = -7; }
            else { targetEyeX = random(-7, 8); targetEyeY = 5; }
        }
    }

    eyeX += (targetEyeX - eyeX) * 0.22f;
    eyeY += (targetEyeY - eyeY) * 0.22f;

    if (prefsDirty && (now - lastPrefsSaveMs >= 2500)) {
        prefsDirty = false;
        lastPrefsSaveMs = now;
        prefs.putUChar("theme", themeIdx);
        prefs.putUChar("acc", accIdx);
        prefs.putUInt("love", lovePoints);
        prefs.putUInt("best", bestStarScore);
        prefs.putUInt("bestMem", bestMemScore);
    }

    // 5. Render Frame (~30 FPS smooth!)
    if (now - lastFrameMs >= 30) {
        lastFrameMs = now;
        if (topBarDirty) drawTopBar();
        if (dockDirty) drawDock();

        if (appMode == MODE_BUDDY) renderBuddyFrame(now);
        else if (appMode == MODE_MENU) renderMenuFrame();
        else if (appMode == MODE_GAME_STARS) renderStarGameFrame(now);
        else if (appMode == MODE_DRAW) renderDrawFrame();
        else if (appMode == MODE_TICTACTOE) renderTttFrame();
        else if (appMode == MODE_MEMORY) renderMemoryFrame(now);
        else if (appMode == MODE_ORACLE) renderOracleFrame(now);
        else if (appMode == MODE_NIGHTLIGHT) renderNightLightFrame(now);

        updateRgbLed(now);
    }
}
