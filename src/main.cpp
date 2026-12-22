#include <Arduino.h>
#include <Preferences.h>
#include <math.h>

#include "arcade_hw.h"
#include "arcade_ranking.h"
#include "game_snake.h"
#include "game_pac.h"
#include "game_genius.h"
#include "game_chess.h"
#include "game_checkers.h"
#include "game_rpg.h"

// ===== Buddy Color Themes =====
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

// ===== Buddy State, Accessories & Unified App Modes =====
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
    MOOD_BATH,
};

enum BuddyStyle : uint8_t {
    STYLE_KAWAII = 0,
    STYLE_GATINHA,
    STYLE_ESTRELA,
    STYLE_FOFINHA,
    STYLE_COUNT,
};

static constexpr const char* STYLE_NAMES[] = {
    "Kawaii", "Gatinha", "Estrela", "Fofinha"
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
    MODE_CARE,
    MODE_MENU,
    MODE_SNAKE,
    MODE_PAC,
    MODE_GENIUS,
    MODE_RPG,
    MODE_STARS,
    MODE_CHESS,
    MODE_CHECKERS,
    MODE_VELHA,
    MODE_ORACLE,
    MODE_ABAJUR,
    MODE_GAMEOVER,
    MODE_RANKING,
};

static Preferences prefs;
static AppMode appMode = MODE_BUDDY;
static Mood mood = MOOD_WELCOME;
static unsigned long moodStartMs = 0;
static unsigned long moodUntilMs = 0;
static unsigned long lastInteractionMs = 0;

static uint8_t  themeIdx = 0;
static uint8_t  accIdx = ACC_CAT_EARS;
static uint8_t  buddyStyle = STYLE_KAWAII;
static uint8_t  foodIdx = 0;
static uint32_t lovePoints = 1;
static uint32_t bestStarScore = 0;
static uint32_t bestMemScore = 0;
static int      hunger = 85;
static bool     winkRightEye = true;

// Arcade, Board & RPG games
static SnakeGame    snakeGame;
static PacGame      pacGame;
static GeniusGame   geniusGame;
static ChessGame    chessGame;
static CheckersGame checkersGame;
static RpgGame      rpgGame;

// Scrollable Vertical Games Menu (11 items) & 2x3 Care Menu selection (0..5)
static constexpr int NUM_MENU_ITEMS  = 11;
static constexpr int MENU_VIEW_Y     = 44;
static constexpr int MENU_ITEM_H     = 46;
static constexpr int MENU_ITEM_PITCH = 52;
static constexpr int MENU_VIEW_H     = DOCK_Y - MENU_VIEW_Y;
static constexpr int MENU_MAX_SCROLL = NUM_MENU_ITEMS * MENU_ITEM_PITCH - MENU_VIEW_H + 6;
static int   menuSel = 0;
static float menuScrollY = 0.0f;
static float menuTargetScrollY = 0.0f;
static bool  menuDragging = false;
static int   menuDragStartY = 0;
static int   menuDragLastY = 0;
static int   menuDragDist = 0;
static unsigned long menuDragLastMs = 0;
static int   careSel = 0;

// Game Over & 3-Letter Initials Picker
static GameId   lastGame = GAME_SNAKE;
static uint32_t lastScore = 0;
static uint16_t lastMeta = 0;
static bool     isNewRecord = false;
static bool     recordSaved = false;
static int      savedRankPos = -1;
static char     editInitials[4] = "MCR";
static int      editCursor = 0;

// Ranking screen
static GameId   rankTab = GAME_SNAKE;
static bool     confirmReset = false;

// Menu starfield background
struct BgStar { float x, y, spd; uint16_t col; };
static constexpr int NUM_BG_STARS = 22;
static BgStar bgStars[NUM_BG_STARS];

// Toast caption & Manga Speech Bubble
static char toastText[32] = "";
static unsigned long toastUntilMs = 0;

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

// Eye & Eating animation
static float eyeX = 0.0f, eyeY = 0.0f;
static float targetEyeX = 0.0f, targetEyeY = 0.0f;
static float blinkAmount = 0.0f;
static unsigned long nextBlinkMs = 2000;
static unsigned long nextGazeMs = 2500;
static bool blinkingClosing = false;
static bool isBlinking = false;
static float foodY = 0.0f;
static int eatStep = 0;

// Buddy Particles (hearts, stars, Zzz, big kiss heart)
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

// ===== Activity 4: Pegue as Estrelas (Upgraded: 3 lives + keyboard basket + touch + ranking!) =====
struct StarItem {
    bool active;
    uint8_t kind; // 0=mint(+1), 1=pink heart(+2), 2=gold star(+3)
    float x, y, vy, wobblePhase;
    uint16_t color;
    int radius;
};
static constexpr int MAX_STAR_ITEMS = 8;
static StarItem starItems[MAX_STAR_ITEMS];
static uint32_t starScore = 0;
static uint16_t starCaught = 0;
static int      starLives = 3;
static float    starBasketX = 120.0f;
static bool     starPaused = false;
static int      starPauseSel = 0;
static unsigned long nextStarSpawnMs = 0;

// ===== Activity 5: Jogo da Velha (Upgraded: Score + Keyboard Cursor + Touch + SFX!) =====
static uint8_t tttBoard[9];
static uint8_t tttWinner = 0; // 0=playing, 1=Maria Clara, 2=Buddy, 3=Empate
static bool    tttBuddyTurn = false;
static unsigned long tttBuddyThinkMs = 0;
static int     tttCursor = 4;
static int     tttWinsUser = 0;
static int     tttWinsBuddy = 0;

// ===== Activity 6: Cristal das Respostas Magicas (Oraculo) =====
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
static int oracleState = 0;
static int oracleAnsIdx = 0;
static unsigned long oracleUntilMs = 0;

// ===== Activity 7: Abajur / Ceu Estrelado =====
static uint8_t nightPalette = 0;
static constexpr const char* NIGHT_NAMES[] = {"Rosa Suave", "Verde Menta", "Lilas Sonho", "Arco-Iris"};
struct NightStar { float x, y; uint8_t phase; uint8_t size; };
static NightStar nightStars[24];
static float shootX = -50, shootY = 0, shootVx = 0, shootVy = 0;
static bool shootActive = false;
static unsigned long nextShootMs = 2000;

// Buddy Face Touch Gesture State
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

static bool prefsDirty = false;
static unsigned long lastPrefsSaveMs = 0;

// ===== Helpers =====
static void initBgStars() {
    const uint16_t cols[4] = { C_CYAN, C_PINK, C_GOLD, C_WHITE };
    for (int i = 0; i < NUM_BG_STARS; ++i) {
        bgStars[i] = { (float)random(0, SCREEN_W), (float)random(0, SCREEN_H),
                       0.35f + random(0, 12) * 0.11f, cols[i % 4] };
    }
}

static void drawBgStarfield(GFXcanvas16& c, int y0 = 0, int h = SCREEN_H) {
    c.fillRect(0, y0, SCREEN_W, h, C_BG);
    for (int i = 0; i < NUM_BG_STARS; ++i) {
        bgStars[i].y += bgStars[i].spd;
        if (bgStars[i].y >= SCREEN_H) {
            bgStars[i].y = 0;
            bgStars[i].x = random(0, SCREEN_W);
        }
        if ((int)bgStars[i].y >= y0 && (int)bgStars[i].y < y0 + h - 2) {
            c.fillRect((int)bgStars[i].x, (int)bgStars[i].y, 2, 2, bgStars[i].col);
        }
    }
}

static const char* modeNameStr(AppMode m) {
    switch (m) {
        case MODE_BUDDY:    return "BUDDY";
        case MODE_CARE:     return "CARE";
        case MODE_MENU:     return "MENU";
        case MODE_SNAKE:    return snakeGame.paused ? "PAUSE" : "SNAKE";
        case MODE_PAC:      return pacGame.paused ? "PAUSE" : "PAC";
        case MODE_GENIUS:   return geniusGame.paused ? "PAUSE" : "GENIUS";
        case MODE_RPG:      return (rpgGame.phase == 3) ? "PAUSE" : "RPG";
        case MODE_STARS:    return starPaused ? "PAUSE" : "STARS";
        case MODE_CHESS:    return (chessGame.phase == 3) ? "PAUSE" : "CHESS";
        case MODE_CHECKERS: return (checkersGame.phase == 3) ? "PAUSE" : "CHECKERS";
        case MODE_VELHA:    return "VELHA";
        case MODE_ORACLE:   return "ORACLE";
        case MODE_ABAJUR:   return "ABAJUR";
        case MODE_GAMEOVER: return "GAMEOVER";
        case MODE_RANKING:  return "RANKING";
    }
    return "BUDDY";
}

static void broadcastCurrentState() {
    if (appMode == MODE_SNAKE)       sendStateTelemetry(snakeGame.paused ? "PAUSE" : "SNAKE", snakeGame.score, (uint16_t)snakeGame.len);
    else if (appMode == MODE_PAC)    sendStateTelemetry(pacGame.paused ? "PAUSE" : "PAC", pacGame.score, (uint16_t)pacGame.stage);
    else if (appMode == MODE_GENIUS) sendStateTelemetry(geniusGame.paused ? "PAUSE" : "GENIUS", geniusGame.score, (uint16_t)geniusGame.seqLen);
    else if (appMode == MODE_RPG)    sendStateTelemetry((rpgGame.phase == 3) ? "PAUSE" : "RPG", (uint32_t)rpgGame.level, rpgGame.gold);
    else if (appMode == MODE_STARS)    sendStateTelemetry(starPaused ? "PAUSE" : "STARS", starScore, (uint16_t)starLives);
    else if (appMode == MODE_CHESS)    sendStateTelemetry((chessGame.phase == 3) ? "PAUSE" : "CHESS", (uint32_t)chessGame.moveNumber, chessGame.vsAi ? 1 : 2);
    else if (appMode == MODE_CHECKERS) sendStateTelemetry((checkersGame.phase == 3) ? "PAUSE" : "CHECKERS", (uint32_t)checkersGame.whiteLeft, (uint16_t)checkersGame.darkLeft);
    else if (appMode == MODE_GAMEOVER) sendStateTelemetry("GAMEOVER", lastScore, lastMeta);
    else if (appMode == MODE_VELHA)  sendStateTelemetry("VELHA", (uint32_t)tttWinsUser, (uint16_t)tttWinsBuddy);
    else if (appMode == MODE_BUDDY)  sendStateTelemetry("BUDDY", lovePoints, (uint16_t)themeIdx);
    else                             sendStateTelemetry(modeNameStr(appMode), 0, 0);
}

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
                case 0xA1: mapped = (char)0xA0; break;
                case 0xA0: mapped = (char)0x85; break;
                case 0xA2: mapped = (char)0x83; break;
                case 0xA3: mapped = 'a';        break;
                case 0xA9: mapped = (char)0x82; break;
                case 0xAA: mapped = (char)0x88; break;
                case 0xAD: mapped = (char)0xA1; break;
                case 0xB3: mapped = (char)0xA2; break;
                case 0xB4: mapped = (char)0x93; break;
                case 0xB5: mapped = 'o';        break;
                case 0xBA: mapped = (char)0xA3; break;
                case 0xA7: mapped = (char)0x87; break;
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

static void showToast(const char* msg, unsigned long durationMs = 1500) {
    snprintf(toastText, sizeof(toastText), "%s", msg);
    toastUntilMs = millis() + durationMs;
}

static void addLove(int amount) {
    lovePoints += amount;
    prefsDirty = true;
}

static void setMood(Mood m, unsigned long durationMs) {
    mood = m;
    moodStartMs = millis();
    moodUntilMs = (durationMs > 0) ? (moodStartMs + durationMs) : 0;
}

// ===== Utility Shapes =====
static void drawHeart(GFXcanvas16& c, int cx, int cy, int r, uint16_t col) {
    if (r < 2) r = 2;
    c.fillCircle(cx - r / 2, cy - r / 3, r / 2 + 1, col);
    c.fillCircle(cx + r / 2, cy - r / 3, r / 2 + 1, col);
    c.fillTriangle(cx - r - 1, cy - r / 6, cx + r + 1, cy - r / 6, cx, cy + r + 1, col);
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

static void drawFood(GFXcanvas16& c, int cx, int cy, uint8_t kind) {
    if (kind == FOOD_STRAWBERRY) {
        int s = 13;
        c.fillCircle(cx - s / 3, cy - s / 4, s / 2 + 1, C_RED);
        c.fillCircle(cx + s / 3, cy - s / 4, s / 2 + 1, C_RED);
        c.fillTriangle(cx - s + 1, cy - s / 6, cx + s - 1, cy - s / 6, cx, cy + s, C_RED);
        c.fillTriangle(cx - s / 2, cy - s / 2 - 2, cx + s / 2, cy - s / 2 - 2, cx, cy - s - 3, C_MINT);
        c.drawPixel(cx - 3, cy, C_GOLD); c.drawPixel(cx + 3, cy, C_GOLD); c.drawPixel(cx, cy + 4, C_GOLD);
    } else if (kind == FOOD_CUPCAKE) {
        c.fillTriangle(cx - 12, cy + 2, cx + 12, cy + 2, cx + 8, cy + 15, C_BROWN);
        c.fillTriangle(cx - 12, cy + 2, cx - 8, cy + 15, cx + 8, cy + 15, C_BROWN);
        c.fillCircle(cx - 6, cy - 1, 7, C_PINK);
        c.fillCircle(cx + 6, cy - 1, 7, C_PINK);
        c.fillCircle(cx, cy - 6, 8, C_HOTPINK);
        c.fillCircle(cx, cy - 14, 4, C_RED);
        c.drawPixel(cx - 1, cy - 15, C_WHITE);
    } else if (kind == FOOD_ICECREAM) {
        c.fillTriangle(cx - 10, cy + 1, cx + 10, cy + 1, cx, cy + 18, C_GOLD);
        c.fillCircle(cx, cy - 3, 10, C_MINT);
        c.fillCircle(cx - 6, cy - 1, 6, C_MINT);
        c.fillCircle(cx + 6, cy - 1, 6, C_MINT);
        c.fillCircle(cx - 3, cy - 7, 2, C_WHITE);
        c.fillCircle(cx + 3, cy - 4, 2, C_PINK);
    } else {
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

// ===== 7 Manga Accessories =====
static void drawAccessory(GFXcanvas16& c, int offsetX, int offsetY, const Theme& th, bool compact) {
    int y = CANVAS_Y + (compact ? 26 : 44) + offsetY;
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
        int bh = compact ? 18 : 28;
        drawFilledEllipse(c, 74 + offsetX, y - bh / 2, 11, bh, C_WHITE);
        drawFilledEllipse(c, 74 + offsetX, y - bh / 2 + 2, 5, bh - 7, C_PINK);
        drawFilledEllipse(c, 166 + offsetX, y - bh / 2, 11, bh, C_WHITE);
        drawFilledEllipse(c, 166 + offsetX, y - bh / 2 + 2, 5, bh - 7, C_PINK);
    } else if (accIdx == ACC_SAKURA) {
        int fx = 52 + offsetX, fy = y - 6;
        drawFilledEllipse(c, fx + 15, fy + 8, 9, 4, C_MINT);
        drawFilledEllipse(c, fx - 14, fy + 9, 8, 4, C_MINT);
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
    for (int t = 0; t < 3; t++) {
        c.drawCircle(lx, cy, r - t, C_GOLD);
        c.drawCircle(rx, cy, r - t, C_GOLD);
    }
    c.fillRect(lx + r - 2, cy - 2, (rx - lx) - 2 * r + 4, 4, C_GOLD);
    c.fillRect(lx - r - 12, cy - 2, 14, 4, C_GOLD);
    c.fillRect(rx + r - 2, cy - 2, 14, 4, C_GOLD);
    drawSparkleStar(c, lx - r + 5, cy - r + 8, 6, C_PINK);
    drawSparkleStar(c, rx + r - 5, cy - r + 8, 6, C_MINT);
}

// ===== Buddy Top Bar & Bottom Touch Dock (drawn directly into fb!) =====
static void drawBuddyTopBar(GFXcanvas16& c, unsigned long now) {
    const Theme& th = THEMES[themeIdx];
    c.fillRect(0, 0, SCREEN_W, TOP_H, th.topBg);
    c.drawFastHLine(0, TOP_H - 1, SCREEN_W, th.eyeDark);

    drawHeart(c, 13, 13, 5, C_PINK);
    c.setTextSize(1);
    c.setTextColor(C_WHITE);
    c.setCursor(24, 9);
    c.print("Maria Clara");

    int level = 1 + (int)(lovePoints / 15);
    c.setTextColor(C_GOLD);
    c.setCursor(100, 9);
    c.printf("Nv.%d", level);

    drawHeart(c, 138, 13, 4, th.accent);
    c.setTextColor(C_WHITE);
    c.setCursor(146, 9);
    c.printf("%lu", (unsigned long)lovePoints);

    if (isPcConnected(now)) {
        c.fillRoundRect(178, 6, 18, 14, 3, C_DARKGREEN);
        c.setTextColor(C_LIME);
        c.setCursor(181, 9);
        c.print("PC");
    }

    int bx = 200, by = 8, bw = 34, bh = 10;
    c.drawRoundRect(bx, by, bw, bh, 3, C_WHITE);
    int fillW = constrain((hunger * (bw - 4)) / 100, 0, bw - 4);
    uint16_t barCol = (hunger > 45) ? C_MINT : (hunger > 20 ? C_GOLD : C_RED);
    if (fillW > 0) c.fillRoundRect(bx + 2, by + 2, fillW, bh - 4, 2, barCol);
}

static void drawBigDockButton(GFXcanvas16& c, int slot, const char* label, uint8_t iconKind, uint16_t borderCol, bool highlighted) {
    int bx = (slot == 0) ? 6 : 122;
    int bw = 112;
    int by = DOCK_Y + 4;
    int bh = DOCK_H - 8;

    uint16_t bg = highlighted ? borderCol : C_BTN_BG;
    uint16_t fg = highlighted ? C_BLACK : C_WHITE;

    c.fillRoundRect(bx, by, bw, bh, 12, bg);
    c.drawRoundRect(bx, by, bw, bh, 12, borderCol);
    c.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 11, borderCol);

    int ix = bx + 18;
    int iy = by + bh / 2;

    if (iconKind == 0) {
        // CUIDAR: cute glowing heart + water sparkle
        drawHeart(c, ix, iy, 7, highlighted ? C_WHITE : C_PINK);
        c.fillCircle(ix - 2, iy - 2, 2, C_WHITE);
        c.drawCircle(ix + 8, iy - 7, 2, highlighted ? C_BLACK : C_CYAN);
    } else if (iconKind == 1) {
        // JOGOS: retro arcade gamepad icon
        uint16_t padCol = highlighted ? C_BG_DARK : C_MINT;
        c.fillRoundRect(ix - 10, iy - 6, 20, 12, 5, padCol);
        c.fillRect(ix - 7, iy - 1, 5, 2, highlighted ? C_MINT : C_BG_DARK);
        c.fillRect(ix - 5, iy - 3, 2, 6, highlighted ? C_MINT : C_BG_DARK);
        c.fillCircle(ix + 4, iy - 2, 2, C_HOTPINK);
        c.fillCircle(ix + 7, iy + 2, 2, C_GOLD);
    } else {
        // ROSTO: cute smiling Buddy icon
        uint16_t fc = highlighted ? C_BG_DARK : THEMES[themeIdx].eyeMain;
        c.fillCircle(ix, iy, 8, fc);
        c.fillCircle(ix - 3, iy - 2, 2, highlighted ? C_WHITE : C_BG_DARK);
        c.fillCircle(ix + 3, iy - 2, 2, highlighted ? C_WHITE : C_BG_DARK);
        c.drawFastHLine(ix - 3, iy + 3, 7, highlighted ? C_WHITE : C_BG_DARK);
    }

    c.setTextSize(2);
    c.setTextColor(fg);
    int len = strlen(label);
    int tx = (len >= 6) ? (bx + 34) : (bx + 38);
    c.setCursor(tx, iy - 7);
    c.print(label);
}

static void drawBuddyDock(GFXcanvas16& c) {
    c.fillRect(0, DOCK_Y - 2, SCREEN_W, DOCK_H + 4, C_DOCKBG);
    c.drawFastHLine(0, DOCK_Y - 2, SCREEN_W, THEMES[themeIdx].eyeDark);

    if (appMode == MODE_BUDDY) {
        drawBigDockButton(c, 0, "CUIDAR", 0, C_PINK, pressedBtn == 0);
        drawBigDockButton(c, 1, "JOGOS",  1, C_MINT, pressedBtn == 1);
    } else if (appMode == MODE_CARE) {
        drawBigDockButton(c, 0, "ROSTO",  2, C_PINK, pressedBtn == 0);
        drawBigDockButton(c, 1, "JOGOS",  1, C_MINT, pressedBtn == 1);
    } else if (appMode == MODE_MENU) {
        drawBigDockButton(c, 0, "CUIDAR", 0, C_PINK, pressedBtn == 0);
        drawBigDockButton(c, 1, "ROSTO",  2, C_MINT, pressedBtn == 1);
    } else {
        drawBigDockButton(c, 0, "JOGOS",  1, C_CYAN, pressedBtn == 0);
        drawBigDockButton(c, 1, "ROSTO",  2, C_PINK, pressedBtn == 1);
    }
}

// ===== Manga Eye Renderers =====
static void drawMangaEyeNormal(GFXcanvas16& c, int cx, int cy, bool isLeft, float openFrac, float gx, float gy, const Theme& th, bool compact) {
    int rx = compact ? 23 : (buddyStyle == STYLE_FOFINHA ? 30 : 28);
    int ry = (int)((compact ? 25 : (buddyStyle == STYLE_FOFINHA ? 35 : 33)) * openFrac);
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
        if (buddyStyle == STYLE_ESTRELA) {
            drawSparkleStar(c, px, py, compact ? 6 : 8, C_GOLD);
        }
        c.fillCircle(px - (compact ? 6 : 8), py - (compact ? 6 : 8), compact ? 5 : 7, C_WHITE);
        c.fillCircle(px + (compact ? 7 : 9), py + (compact ? 5 : 7), 3, C_WHITE);
        c.fillCircle(px - 1, py - (compact ? 10 : 14), buddyStyle == STYLE_FOFINHA ? 3 : 2, C_WHITE);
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
    if (m == MOOD_HAPPY || m == MOOD_WELCOME || m == MOOD_STARRY || m == MOOD_JUMP || m == MOOD_BATH) {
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
    int bx = 8, by = CANVAS_Y + 148, bw = 224, bh = 74;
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

static void updateAndDrawParticles(GFXcanvas16& c) {
    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (!particles[i].active) continue;
        Particle& p = particles[i];
        p.x += p.vx;
        p.y += p.vy;
        if (p.life > 0) p.life--;
        if (p.life == 0 || p.y < CANVAS_Y - 12 || p.y > DOCK_Y + 8) {
            p.active = false;
            continue;
        }
        if (p.kind == 0) drawHeart(c, (int)p.x, (int)p.y, p.size, p.color);
        else if (p.kind == 3) {
            int grow = p.size + (p.maxLife - p.life) / 3;
            drawHeart(c, (int)p.x, (int)p.y, grow, p.color);
            c.fillCircle((int)p.x - grow / 3, (int)p.y - grow / 3, 2, C_WHITE);
        } else if (p.kind == 1) drawSparkleStar(c, (int)p.x, (int)p.y, p.size, p.color);
        else if (p.kind == 2) {
            c.setTextSize(p.size > 5 ? 2 : 1);
            c.setTextColor(p.color);
            c.setCursor((int)p.x, (int)p.y);
            c.print("Z");
        } else if (p.kind == 4) {
            // Translucent soap bubble!
            c.drawCircle((int)p.x, (int)p.y, p.size, p.color);
            if (p.size >= 4) c.drawCircle((int)p.x, (int)p.y, p.size - 1, C_CYAN);
            c.fillCircle((int)p.x - p.size / 3, (int)p.y - p.size / 3, max(1, (int)p.size / 4), C_WHITE);
        }
    }
}

// ===== Forward declarations for game & care launchers =====
static void enterBuddyFace();
static void enterCareMenu();
static void enterMenu();
static void startStarsGame();
static void startVelhaGame();
static void startOracleMode();
static void startAbajurMode();
static void enterRanking(GameId tab);
static void enterGameOver(GameId g, uint32_t score, uint16_t meta);

static void launchMenuIndex(int idx) {
    if (idx < 0 || idx >= NUM_MENU_ITEMS) return;
    menuSel = idx;
    menuDragging = false;
    speechActive = false;
    switch (idx) {
        case 0:  snakeGame.start(true);         appMode = MODE_SNAKE;    break;
        case 1:  pacGame.start();               appMode = MODE_PAC;      break;
        case 2:  geniusGame.start();            appMode = MODE_GENIUS;   break;
        case 3:  rpgGame.start();               appMode = MODE_RPG;      break;
        case 4:  chessGame.openModeSelect();    appMode = MODE_CHESS;    break;
        case 5:  checkersGame.openModeSelect(); appMode = MODE_CHECKERS; break;
        case 6:  startStarsGame();              break;
        case 7:  startVelhaGame();              break;
        case 8:  startOracleMode();             break;
        case 9:  startAbajurMode();             break;
        case 10: enterRanking(GAME_SNAKE);      break;
    }
}

static void enterBuddyFace() {
    appMode = MODE_BUDDY;
    if (mood != MOOD_BATH && mood != MOOD_EATING && mood != MOOD_SLEEP) {
        setMood(MOOD_HAPPY, 1400);
    }
    broadcastCurrentState();
}

static void enterCareMenu() {
    appMode = MODE_CARE;
    speechActive = false;
    sendSfx("CLICK");
    broadcastCurrentState();
}

static void triggerCareBath() {
    speechActive = false;
    appMode = MODE_BUDDY;
    addLove(3);
    setMood(MOOD_BATH, 3600);
    showToast("Banho cheiroso! :3", 3200);
    for (int i = 0; i < 12; ++i) {
        spawnParticle(4, random(24, 216), CANVAS_Y + random(120, 215),
                      (float)random(-6, 7) * 0.1f, -1.2f - (float)random(0, 12) * 0.1f,
                      (i % 2 == 0) ? C_CYAN : C_WHITE, random(5, 11), random(28, 48));
    }
    sendSfx("POWER");
    broadcastCurrentState();
}

static void triggerCareFeed() {
    speechActive = false;
    appMode = MODE_BUDDY;
    hunger = min(100, hunger + 28);
    addLove(2);
    foodIdx = (foodIdx + 1) % FOOD_COUNT;
    foodY = 18.0f;
    eatStep = 0;
    setMood(MOOD_EATING, 2500);
    showToast(FOOD_NAMES[foodIdx], 2000);
    spawnSparkleBurst(120, CANVAS_Y + 140, 6, C_GOLD);
    sendSfx("EAT");
    broadcastCurrentState();
}

static void triggerCareTheme() {
    themeIdx = (themeIdx + 1) % NUM_THEMES;
    prefsDirty = true;
    sendSfx("CLICK");
    if (appMode == MODE_BUDDY && mood != MOOD_SLEEP) {
        setMood(MOOD_STARRY, 1400);
        showToast(THEMES[themeIdx].name, 1200);
        spawnSparkleBurst(120, CANVAS_Y + 105, 8, THEMES[themeIdx].eyeMain);
    }
}

static void triggerCareStyle() {
    buddyStyle = (buddyStyle + 1) % STYLE_COUNT;
    prefsDirty = true;
    addLove(1);
    sendSfx("BONUS");
    if (appMode == MODE_BUDDY && mood != MOOD_SLEEP) {
        setMood(MOOD_STARRY, 1500);
        showToast(STYLE_NAMES[buddyStyle], 1400);
        spawnSparkleBurst(120, CANVAS_Y + 95, 8, C_GOLD);
    }
}

static void triggerCareAcc() {
    accIdx = (accIdx + 1) % ACC_COUNT;
    prefsDirty = true;
    addLove(1);
    sendSfx("CLICK");
    if (appMode == MODE_BUDDY && mood != MOOD_SLEEP) {
        setMood(MOOD_WINK, 1500);
        showToast(ACC_NAMES[accIdx], 1400);
        spawnSparkleBurst(120, CANVAS_Y + 52, 8, THEMES[themeIdx].accent);
    }
}

static void triggerCareSleep() {
    speechActive = false;
    appMode = MODE_BUDDY;
    if (mood == MOOD_SLEEP) {
        setMood(MOOD_HAPPY, 1800);
        showToast("Bom dia!", 1200);
        spawnSparkleBurst(120, CANVAS_Y + 100, 6, C_MINT);
        sendSfx("CLICK");
    } else {
        setMood(MOOD_SLEEP, 0);
        sendSfx("PAUSE");
    }
    broadcastCurrentState();
}

static void launchCareIndex(int idx) {
    careSel = idx;
    switch (idx) {
        case 0: triggerCareBath();  break;
        case 1: triggerCareFeed();  break;
        case 2: triggerCareTheme(); break;
        case 3: triggerCareStyle(); break;
        case 4: triggerCareAcc();   break;
        case 5: triggerCareSleep(); break;
    }
}

static void enterMenu() {
    appMode = MODE_MENU;
    speechActive = false;
    menuDragging = false;
    sendSfx("CLICK");
    broadcastCurrentState();
}

static void enterRanking(GameId tab) {
    rankTab = tab;
    confirmReset = false;
    appMode = MODE_RANKING;
    sendSfx("CLICK");
    ledFx.flash(36, 26, 4, 180);
    broadcastCurrentState();
}

static void enterGameOver(GameId g, uint32_t score, uint16_t meta) {
    lastGame = g;
    lastScore = score;
    lastMeta = meta;
    isNewRecord = ranking.qualifies(g, score);
    recordSaved = false;
    savedRankPos = -1;
    editCursor = 0;
    memcpy(editInitials, ranking.lastInitials, 4);
    appMode = MODE_GAMEOVER;
    addLove(max(1, (int)min(10UL, score / 30UL + 1UL)));
    if (g == GAME_STARS && score > bestStarScore) { bestStarScore = score; prefsDirty = true; }
    if (g == GAME_GENIUS && meta > bestMemScore)  { bestMemScore = meta;   prefsDirty = true; }
    if (isNewRecord) sendSfx("RECORD");
    broadcastCurrentState();
}

// ===== Screen 0: Buddy Face =====
static void renderBuddyFrame(GFXcanvas16& c, unsigned long now) {
    const Theme& th = THEMES[themeIdx];
    float t = now * 0.001f;
    bool compact = speechActive;

    c.fillScreen(C_BLACK);
    drawBuddyTopBar(c, now);

    for (int i = 0; i < 6; i++) {
        int sx = (int)(24 + ((i * 41) % 195));
        int sy = CANVAS_Y + (int)(18 + ((i * 53) % (compact ? 120 : 190)));
        if (((now / 350 + i) % 3) == 0) {
            c.drawPixel(sx, sy, th.eyeDark);
            c.drawPixel(sx + 1, sy, th.eyeMain);
            c.drawPixel(sx, sy + 1, th.eyeMain);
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

    drawAccessory(c, offX, offY, th, compact);

    int eyeCenterY = CANVAS_Y + (compact ? 74 : 112) + offY;
    int lx = (compact ? 74 : 68) + offX;
    int rx = (compact ? 166 : 172) + offX;
    int blushY = eyeCenterY + (compact ? 24 : 34);

    if (mood == MOOD_HAPPY || mood == MOOD_WELCOME || mood == MOOD_BATH) {
        drawHappyArchEye(c, lx, eyeCenterY, th, compact);
        drawHappyArchEye(c, rx, eyeCenterY, th, compact);
        drawMangaBlush(c, lx - 20, rx + 20, blushY, (mood == MOOD_BATH) ? C_HOTPINK : th.blush, true);
        if (mood == MOOD_BATH) {
            // Foam bubbles on top of head!
            c.fillCircle(96 + offX,  CANVAS_Y + 38 + offY, 10, C_WHITE);
            c.fillCircle(112 + offX, CANVAS_Y + 32 + offY, 13, C_WHITE);
            c.fillCircle(130 + offX, CANVAS_Y + 34 + offY, 11, C_WHITE);
            c.fillCircle(144 + offX, CANVAS_Y + 40 + offY, 9,  C_CYAN);
            c.drawCircle(112 + offX, CANVAS_Y + 32 + offY, 13, C_CYAN);
        }
    } else if (mood == MOOD_STARRY || mood == MOOD_JUMP) {
        drawStarryEye(c, lx, eyeCenterY, t * 8.0f, th, compact);
        drawStarryEye(c, rx, eyeCenterY, t * 8.0f + 1.5f, th, compact);
        drawMangaBlush(c, lx - 22, rx + 22, blushY, th.blush, true);
    } else if (mood == MOOD_WINK) {
        if (winkRightEye) {
            drawMangaEyeNormal(c, lx, eyeCenterY, true, 1.0f, 3.0f, -2.0f, th, compact);
            drawHappyArchEye(c, rx, eyeCenterY + 2, th, compact);
        } else {
            drawHappyArchEye(c, lx, eyeCenterY + 2, th, compact);
            drawMangaEyeNormal(c, rx, eyeCenterY, false, 1.0f, -3.0f, -2.0f, th, compact);
        }
        drawMangaBlush(c, lx - 20, rx + 20, blushY, th.blush, true);
    } else if (mood == MOOD_KISS) {
        drawHappyArchEye(c, lx, eyeCenterY + 2, th, compact);
        drawMangaEyeNormal(c, rx, eyeCenterY, false, 1.0f, -4.0f, 2.0f, th, compact);
        drawMangaBlush(c, lx - 20, rx + 20, blushY, C_HOTPINK, true);
    } else if (mood == MOOD_SHY) {
        drawGiggleEye(c, lx, eyeCenterY, true, th, compact);
        drawGiggleEye(c, rx, eyeCenterY, false, th, compact);
        drawMangaBlush(c, lx - 16, rx + 16, blushY, C_HOTPINK, true, true);
    } else if (mood == MOOD_BATH) {
        uint8_t phase = (now / 110) % 2;
        if (phase == 0) ledFx.solid(6, 32, 42);
        else ledFx.solid(16, 42, 42);
    } else if (mood == MOOD_THINKING) {
        float gx = 6.0f * sinf(t * 2.0f);
        drawMangaEyeNormal(c, lx, eyeCenterY, true, 0.9f, gx, -8.0f, th, compact);
        drawMangaEyeNormal(c, rx, eyeCenterY, false, 0.9f, gx, -8.0f, th, compact);
        drawMangaBlush(c, lx - 20, rx + 20, blushY, th.blush, false);
        int dotY = CANVAS_Y + 186;
        c.fillRoundRect(58, dotY - 12, 124, 24, 10, th.topBg);
        c.drawRoundRect(58, dotY - 12, 124, 24, 10, th.accent);
        c.setTextSize(1);
        c.setTextColor(C_WHITE);
        c.setCursor(70, dotY - 4);
        c.print("Pensando");
        int dots = ((now / 300) % 4);
        for (int d = 0; d < dots; d++) {
            c.fillCircle(128 + d * 10, dotY - 1 - ((d == dots - 1) ? 3 : 0), 3, th.accent);
        }
    } else if (mood == MOOD_DIZZY) {
        drawSpiralEye(c, lx, eyeCenterY, t * 9.0f, th);
        drawSpiralEye(c, rx, eyeCenterY, -t * 9.0f, th);
        drawSparkleStar(c, 120 + (int)(cosf(t * 6.0f) * 52.0f), CANVAS_Y + 36 + (int)(sinf(t * 6.0f) * 10.0f), 8, C_GOLD);
        drawSparkleStar(c, 120 + (int)(cosf(t * 6.0f + 3.14f) * 52.0f), CANVAS_Y + 36 + (int)(sinf(t * 6.0f + 3.14f) * 10.0f), 7, C_MINT);
    } else if (mood == MOOD_GIGGLE) {
        drawGiggleEye(c, lx, eyeCenterY, true, th, compact);
        drawGiggleEye(c, rx, eyeCenterY, false, th, compact);
        drawMangaBlush(c, lx - 20, rx + 20, blushY, th.blush, true);
        c.setTextSize(2);
        c.setTextColor(th.accent);
        c.setCursor(206, CANVAS_Y + 36 + (int)(sinf(t * 10.0f) * 4));
        c.print("!");
    } else if (mood == MOOD_SURPRISED) {
        drawMangaEyeNormal(c, lx, eyeCenterY, true, 1.05f, 0, 0, th, compact);
        drawMangaEyeNormal(c, rx, eyeCenterY, false, 1.05f, 0, 0, th, compact);
        c.fillCircle(206, CANVAS_Y + 54, 7, C_CYAN);
        c.fillTriangle(199, CANVAS_Y + 52, 213, CANVAS_Y + 52, 206, CANVAS_Y + 37, C_CYAN);
        c.fillCircle(204, CANVAS_Y + 53, 2, C_WHITE);
    } else if (mood == MOOD_SLEEP) {
        drawSleepEye(c, lx, eyeCenterY + 6, th);
        drawSleepEye(c, rx, eyeCenterY + 6, th);
        drawMangaBlush(c, lx - 20, rx + 20, eyeCenterY + 26, th.eyeDark, false);
    } else if (mood == MOOD_EATING) {
        if (eatStep == 0) {
            float gy = constrain((foodY - (eyeCenterY - CANVAS_Y)) * 0.12f, -10.0f, 12.0f);
            drawMangaEyeNormal(c, lx, eyeCenterY, true, 1.0f, 5.0f, gy, th, false);
            drawMangaEyeNormal(c, rx, eyeCenterY, false, 1.0f, -5.0f, gy, th, false);
            drawFood(c, 120, CANVAS_Y + (int)foodY, foodIdx);
        } else {
            drawHappyArchEye(c, lx, eyeCenterY, th, false);
            drawHappyArchEye(c, rx, eyeCenterY, th, false);
        }
        drawMangaBlush(c, lx - 22, rx + 22, eyeCenterY + 34, th.blush, true);
    } else {
        float openFrac = 1.0f - blinkAmount;
        float gy = (mood == MOOD_HUNGRY) ? 9.0f : eyeY;
        drawMangaEyeNormal(c, lx, eyeCenterY, true, openFrac, eyeX, gy, th, compact);
        drawMangaEyeNormal(c, rx, eyeCenterY, false, openFrac, eyeX, gy, th, compact);
        drawMangaBlush(c, lx - 20, rx + 20, blushY, th.blush, false);
    }

    if (accIdx == ACC_GLASSES) {
        drawStarGlasses(c, lx, rx, eyeCenterY, compact);
    }

    if (buddyStyle == STYLE_GATINHA && !compact) {
        // Cute manga cat whiskers on both cheeks!
        for (int w = -1; w <= 1; ++w) {
            int wy = blushY + w * 6;
            c.drawLine(lx - 42, wy + w * 2, lx - 20, wy, th.eyeInner);
            c.drawLine(rx + 20, wy, rx + 42, wy + w * 2, th.eyeInner);
        }
    }

    bool talkingAnim = speechActive && (now - moodStartMs < 3500);
    drawCuteMouth(c, 120 + offX, eyeCenterY + (compact ? 26 : 38), mood, th, t, talkingAnim);

    if (speechActive) {
        drawSpeechBubble(c, th, now);
    } else if (mood == MOOD_WELCOME) {
        c.fillRoundRect(18, CANVAS_Y + 186, 204, 32, 10, th.topBg);
        c.drawRoundRect(18, CANVAS_Y + 186, 204, 32, 10, th.accent);
        c.setTextSize(2);
        c.setTextColor(C_WHITE);
        c.setCursor(28, CANVAS_Y + 195);
        c.print("Oi,Maria Clara!");
    } else if (now < toastUntilMs && toastText[0] != '\0') {
        int len = strlen(toastText);
        int bw = len * 6 + 18;
        int bx = (SCREEN_W - bw) / 2;
        c.fillRoundRect(bx, CANVAS_Y + 196, bw, 20, 8, th.topBg);
        c.drawRoundRect(bx, CANVAS_Y + 196, bw, 20, 8, th.accent);
        c.setTextSize(1);
        c.setTextColor(C_WHITE);
        c.setCursor(bx + 9, CANVAS_Y + 202);
        c.print(toastText);
    } else if (mood == MOOD_HUNGRY) {
        c.setTextSize(1);
        c.setTextColor(C_GOLD);
        c.setCursor(52, CANVAS_Y + 204);
        c.print("Estou com fominha! :3");
    } else if (mood == MOOD_SLEEP) {
        c.setTextSize(1);
        c.setTextColor(th.eyeInner);
        c.setCursor(56, CANVAS_Y + 204);
        c.print("Toque para acordar...");
    }

    updateAndDrawParticles(c);
    drawBuddyDock(c);
}

// ===== Screen: 2x3 Buddy Care Menu (Banho, Comida, Cor, Tipo, Acessorios, Sono) =====
static void renderCareFrame(GFXcanvas16& c, unsigned long now) {
    drawBgStarfield(c, CANVAS_Y, DOCK_Y - CANVAS_Y);
    drawBuddyTopBar(c, now);

    drawCenteredText(c, "CUIDADOS DA BUDDY", 120, 29, 1, C_PINK);

    const Theme& th = THEMES[themeIdx];
    const char* titles[6] = { "BANHO", "COMIDA", "COR", "TIPO", "ACESSORIO", (mood == MOOD_SLEEP) ? "ACORDAR" : "SONO" };
    const char* subs[6]   = { "Bolhas :3", FOOD_NAMES[foodIdx], th.name, STYLE_NAMES[buddyStyle], ACC_NAMES[accIdx], (mood == MOOD_SLEEP) ? "Bom dia!" : "Sonequinha" };
    uint16_t cols[6]      = { C_CYAN, C_RED, th.eyeMain, C_GOLD, C_LILAC, C_MINT };

    bool pcOn = isPcConnected(now);
    for (int i = 0; i < 6; ++i) {
        int col = i % 2;
        int row = i / 2;
        int x = 6 + col * 116;
        int y = 42 + row * 71;
        int w = 112, h = 65;
        bool sel = (pcOn && careSel == i);

        c.fillRoundRect(x, y, w, h, 10, sel ? C_PANEL_HI : C_PANEL);
        c.drawRoundRect(x, y, w, h, 10, sel ? C_WHITE : cols[i]);
        c.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 9, sel ? C_WHITE : cols[i]);

        int cx = x + w / 2;
        int iy = y + 22;

        if (i == 0) {
            // Soap bubbles + sponge sparkle
            c.drawCircle(cx - 10, iy + 2, 8, C_CYAN);
            c.fillCircle(cx - 12, iy - 1, 2, C_WHITE);
            c.drawCircle(cx + 6, iy - 3, 10, C_WHITE);
            c.drawCircle(cx + 6, iy - 3, 9, C_CYAN);
            c.fillCircle(cx + 3, iy - 6, 2, C_WHITE);
            c.drawCircle(cx + 18, iy + 6, 5, C_CYAN);
        } else if (i == 1) {
            // Strawberry treat icon
            c.fillCircle(cx - 5, iy - 2, 6, C_RED);
            c.fillCircle(cx + 5, iy - 2, 6, C_RED);
            c.fillTriangle(cx - 11, iy, cx + 11, iy, cx, iy + 13, C_RED);
            c.fillTriangle(cx - 6, iy - 8, cx + 6, iy - 8, cx, iy - 13, C_MINT);
            c.drawPixel(cx - 3, iy + 1, C_GOLD);
            c.drawPixel(cx + 3, iy + 3, C_GOLD);
        } else if (i == 2) {
            // Theme color heart icon
            drawHeart(c, cx, iy, 11, th.eyeMain);
            c.fillCircle(cx - 4, iy - 4, 3, C_WHITE);
        } else if (i == 3) {
            // Buddy Style (Tipo) sparkling face icon
            c.fillCircle(cx, iy, 12, C_GOLD);
            c.fillCircle(cx - 4, iy - 2, 2, C_BG_DARK);
            c.fillCircle(cx + 4, iy - 2, 2, C_BG_DARK);
            c.drawFastHLine(cx - 4, iy + 4, 9, C_BG_DARK);
            drawSparkleStar(c, cx + 15, iy - 8, 5, C_PINK);
        } else if (i == 4) {
            // Accessory bow/crown icon
            c.fillTriangle(cx, iy, cx - 14, iy - 8, cx - 12, iy + 8, C_HOTPINK);
            c.fillTriangle(cx, iy, cx + 14, iy - 8, cx + 12, iy + 8, C_HOTPINK);
            c.fillCircle(cx, iy, 4, C_GOLD);
        } else {
            // Sleep moon icon
            c.fillCircle(cx - 2, iy, 11, C_GOLD);
            c.fillCircle(cx + 4, iy - 3, 9, sel ? C_PANEL_HI : C_PANEL);
            c.setTextSize(1);
            c.setTextColor(C_CYAN);
            c.setCursor(cx + 10, iy - 10);
            c.print("Zz");
        }

        drawCenteredText(c, titles[i], cx, y + 39, 1, cols[i]);
        // Truncate subtitle cleanly to 16 chars
        char sbuf[17];
        snprintf(sbuf, sizeof(sbuf), "%.16s", subs[i]);
        drawCenteredText(c, sbuf, cx, y + 51, 1, C_SILVER);
    }

    drawBuddyDock(c);
}

// ===== Screen 1: Scrollable 1-Column Vertical Games Menu (11 activities!) =====
static void renderMenuFrame(GFXcanvas16& c, unsigned long now) {
    drawBgStarfield(c, CANVAS_Y, DOCK_Y - CANVAS_Y);

    if (!menuDragging) {
        menuScrollY += (menuTargetScrollY - menuScrollY) * 0.30f;
        if (fabsf(menuTargetScrollY - menuScrollY) < 0.4f) menuScrollY = menuTargetScrollY;
    }
    menuScrollY = constrain(menuScrollY, 0.0f, (float)MENU_MAX_SCROLL);

    struct MenuItem { const char* title; const char* sub; uint16_t col; };
    static constexpr MenuItem items[NUM_MENU_ITEMS] = {
        { "SNAKE",     "Cobrinha Neon",      C_GREEN   },
        { "PAC-NEON",  "Labirinto Arcade",   C_YELLOW  },
        { "GENIUS",    "Sequencia Musical",  C_MAGENTA },
        { "REINO RPG", "Aventura 16-Bit!",   C_MINT    },
        { "XADREZ",    "Medieval 1P / 2P",   C_IVORY   },
        { "DAMA",      "Brasileira 1P / 2P", C_RED     },
        { "ESTRELAS",  "Pegue no Ar",        C_GOLD    },
        { "VELHA",     "Coracao x Estrela",  C_PINK    },
        { "ORACULO",   "Cristal Sim / Nao",  C_LILAC   },
        { "ABAJUR",    "Luz Noturna RGB",    C_CYAN    },
        { "RANKING",   "Hall da Fama Top 5", C_GOLD    },
    };

    bool pcOn = isPcConnected(now);
    int scrollPx = (int)menuScrollY;

    for (int i = 0; i < NUM_MENU_ITEMS; ++i) {
        int x = 8;
        int y = MENU_VIEW_Y + i * MENU_ITEM_PITCH - scrollPx;
        int w = 216, h = MENU_ITEM_H;

        if (y + h < 26 || y > DOCK_Y + 2) continue;

        bool sel = (pcOn && menuSel == i);
        c.fillRoundRect(x, y, w, h, 10, sel ? C_PANEL_HI : C_PANEL);
        c.drawRoundRect(x, y, w, h, 10, sel ? C_WHITE : items[i].col);
        if (sel) c.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 9, C_WHITE);

        int ix = x + 23;
        int iy = y + h / 2;

        if (i == 0) {
            // Neon Snake icon
            for (int s = 0; s < 3; ++s) c.fillRoundRect(ix - 12 + s * 6, iy - 4 + (s % 2) * 3, 7, 7, 2, (s == 2) ? C_LIME : C_GREEN);
            c.fillCircle(ix + 12, iy, 3, C_RED);
        } else if (i == 1) {
            // Pac-Neon icon
            c.fillCircle(ix - 2, iy, 10, C_YELLOW);
            c.fillTriangle(ix - 2, iy, ix + 10, iy - 5, ix + 10, iy + 5, sel ? C_PANEL_HI : C_PANEL);
            c.fillCircle(ix + 11, iy, 2, C_GOLD);
        } else if (i == 2) {
            // Genius 4 pads icon
            c.fillRoundRect(ix - 11, iy - 11, 10, 10, 2, C_HOTPINK);
            c.fillRoundRect(ix + 1,  iy - 11, 10, 10, 2, C_GREEN);
            c.fillRoundRect(ix - 11, iy + 1,  10, 10, 2, C_CYAN);
            c.fillRoundRect(ix + 1,  iy + 1,  10, 10, 2, C_GOLD);
        } else if (i == 3) {
            // RPG Shield + Sword icon
            c.fillRoundRect(ix - 9, iy - 9, 14, 14, 3, rgb565(25, 110, 75));
            c.drawRoundRect(ix - 9, iy - 9, 14, 14, 3, C_MINT);
            c.fillTriangle(ix - 9, iy + 3, ix + 5, iy + 3, ix - 2, iy + 12, C_MINT);
            c.drawLine(ix - 10, iy + 10, ix + 11, iy - 11, C_WHITE);
            c.drawLine(ix - 9,  iy + 10, ix + 12, iy - 11, C_CYAN);
            c.drawLine(ix - 11, iy + 5,  ix - 4,  iy + 12, C_GOLD);
        } else if (i == 4) {
            // Medieval Chess King icon
            c.fillRect(ix - 1, iy - 13, 3, 5, C_GOLD);
            c.fillRect(ix - 3, iy - 11, 7, 2, C_GOLD);
            c.fillRoundRect(ix - 7, iy - 7, 15, 5, 2, C_IVORY);
            c.fillTriangle(ix, iy - 4, ix - 9, iy + 9, ix + 9, iy + 9, C_IVORY);
            c.fillRect(ix - 10, iy + 8, 21, 3, C_GOLD);
        } else if (i == 5) {
            // Checkers Crowned Disc icon
            c.fillCircle(ix, iy + 2, 10, rgb565(90, 14, 28));
            c.fillCircle(ix, iy - 1, 10, C_RED);
            c.drawCircle(ix, iy - 1, 10, C_GOLD);
            c.fillRect(ix - 5, iy, 11, 2, C_GOLD);
            c.fillTriangle(ix - 5, iy, ix - 5, iy - 5, ix - 1, iy, C_GOLD);
            c.fillTriangle(ix - 2, iy, ix,     iy - 6, ix + 2, iy, C_GOLD);
            c.fillTriangle(ix + 1, iy, ix + 5, iy - 5, ix + 5, iy, C_GOLD);
        } else if (i == 6) {
            // Catch the Stars icon
            drawSparkleStar(c, ix, iy, 12, C_GOLD);
        } else if (i == 7) {
            // Tic-Tac-Toe icon
            c.drawFastVLine(ix - 4, iy - 10, 20, C_MINT);
            c.drawFastVLine(ix + 4, iy - 10, 20, C_MINT);
            c.drawFastHLine(ix - 10, iy - 4, 20, C_MINT);
            c.drawFastHLine(ix - 10, iy + 4, 20, C_MINT);
            drawHeart(c, ix - 8, iy - 8, 3, C_PINK);
        } else if (i == 8) {
            // Crystal Ball Oracle icon
            c.fillCircle(ix, iy - 2, 10, C_LILAC);
            c.fillCircle(ix - 3, iy - 5, 2, C_WHITE);
            c.fillRoundRect(ix - 8, iy + 7, 16, 4, 2, C_GOLD);
        } else if (i == 9) {
            // Nightlight Moon icon
            c.fillCircle(ix - 2, iy, 10, C_GOLD);
            c.fillCircle(ix + 4, iy - 3, 8, sel ? C_PANEL_HI : C_PANEL);
            c.fillCircle(ix + 9, iy - 6, 2, C_CYAN);
        } else {
            // Ranking Trophy icon
            c.fillRoundRect(ix - 8, iy - 9, 16, 11, 3, C_GOLD);
            c.fillRect(ix - 2, iy + 2, 4, 5, C_GOLD);
            c.fillRect(ix - 7, iy + 7, 14, 3, C_GOLD);
        }

        c.setTextSize(2);
        c.setTextColor(items[i].col);
        c.setCursor(x + 44, y + 7);
        c.print(items[i].title);

        c.setTextSize(1);
        c.setTextColor(C_SILVER);
        c.setCursor(x + 44, y + 29);
        char subBuf[26];
        if (i == 0 && ranking.bestScore(GAME_SNAKE) > 0) {
            snprintf(subBuf, sizeof(subBuf), "Recorde #1: %lu pts", (unsigned long)ranking.bestScore(GAME_SNAKE));
            c.print(subBuf);
        } else if (i == 1 && ranking.bestScore(GAME_PAC) > 0) {
            snprintf(subBuf, sizeof(subBuf), "Recorde #1: %lu pts", (unsigned long)ranking.bestScore(GAME_PAC));
            c.print(subBuf);
        } else if (i == 2 && ranking.bestScore(GAME_GENIUS) > 0) {
            snprintf(subBuf, sizeof(subBuf), "Recorde #1: %lu pts", (unsigned long)ranking.bestScore(GAME_GENIUS));
            c.print(subBuf);
        } else if (i == 3 && rpgGame.prefsLoaded) {
            snprintf(subBuf, sizeof(subBuf), "Nv.%u | %u Ouro%s", rpgGame.level, rpgGame.gold, rpgGame.bossDefeated ? " *" : "");
            c.print(subBuf);
        } else if (i == 6 && ranking.bestScore(GAME_STARS) > 0) {
            snprintf(subBuf, sizeof(subBuf), "Recorde #1: %lu pts", (unsigned long)ranking.bestScore(GAME_STARS));
            c.print(subBuf);
        } else {
            c.print(items[i].sub);
        }

        // Right arrow chevron
        c.setTextSize(2);
        c.setTextColor(sel ? C_WHITE : items[i].col);
        c.setCursor(x + w - 18, y + 15);
        c.print(">");
    }

    // Right-side vertical Scrollbar
    int sbX = 229, sbY = MENU_VIEW_Y, sbW = 6, sbH = MENU_VIEW_H - 4;
    c.fillRoundRect(sbX, sbY, sbW, sbH, 3, C_BG_DARK);
    c.drawRoundRect(sbX, sbY, sbW, sbH, 3, C_PANEL_HI);
    int thumbH = max(28, (sbH * MENU_VIEW_H) / (NUM_MENU_ITEMS * MENU_ITEM_PITCH));
    int thumbY = sbY + (int)((sbH - thumbH) * (menuScrollY / (float)max(1, MENU_MAX_SCROLL)));
    c.fillRoundRect(sbX + 1, thumbY, sbW - 2, thumbH, 2, menuDragging ? C_WHITE : C_CYAN);

    // Draw top bar, header strip, and bottom dock LAST to cleanly clip scrolling cards!
    c.fillRect(0, 0, SCREEN_W, 42, C_BG_DARK);
    drawBuddyTopBar(c, now);
    c.drawFastHLine(0, 41, SCREEN_W, C_CYAN);
    drawCenteredText(c, "JOGOS (arraste p/ rolar)", 120, 29, 1, C_CYAN);
    drawBuddyDock(c);
}

// ===== Activity 4: Pegue as Estrelas (Upgraded: 3 Lives + Basket + Touch + Ranking!) =====
static void startStarsGame() {
    appMode = MODE_STARS;
    speechActive = false;
    starScore = 0;
    starCaught = 0;
    starLives = 3;
    starBasketX = 120.0f;
    starPaused = false;
    starPauseSel = 0;
    for (int i = 0; i < MAX_STAR_ITEMS; i++) starItems[i].active = false;
    nextStarSpawnMs = millis() + 300;
    clearEffects();
    sendSfx("START");
    broadcastCurrentState();
}

static void updateStarsGame(const TouchEvent& ev, const PcInput& pc, bool bootPressed, unsigned long now) {
    if (bootPressed || pc.cmd == KEY_PAUSE || pc.cmd == KEY_ESC) {
        if (starPaused && pc.cmd == KEY_ESC) { enterMenu(); return; }
        starPaused = !starPaused;
        starPauseSel = 0;
        sendSfx(starPaused ? "PAUSE" : "CLICK");
        broadcastCurrentState();
        return;
    }

    if (starPaused) {
        if (pc.cmd == KEY_UP || pc.cmd == KEY_DOWN) { starPauseSel = (starPauseSel + 1) % 2; sendSfx("CLICK"); }
        else if (pc.cmd == KEY_OK) {
            if (starPauseSel == 0) { starPaused = false; sendSfx("CLICK"); broadcastCurrentState(); }
            else enterMenu();
        }
        if (ev.tapped) {
            if (ev.tapX >= 45 && ev.tapX <= 195 && ev.tapY >= 132 && ev.tapY <= 168) {
                starPaused = false; sendSfx("CLICK"); broadcastCurrentState();
            } else if (ev.tapX >= 45 && ev.tapX <= 195 && ev.tapY >= 180 && ev.tapY <= 216) {
                enterMenu();
            }
        }
        return;
    }

    // Pause / Menu tap
    if (ev.tapped && ((ev.tapY < HUD_H + 4 && ev.tapX >= 200) || (ev.tapY >= BAR_Y && ev.tapX >= 180))) {
        starPaused = true;
        starPauseSel = 0;
        sendSfx("PAUSE");
        broadcastCurrentState();
        return;
    }

    // Keyboard basket movement
    if (pc.cmd == KEY_LEFT)  starBasketX = constrain(starBasketX - 28.0f, 24.0f, 216.0f);
    if (pc.cmd == KEY_RIGHT) starBasketX = constrain(starBasketX + 28.0f, 24.0f, 216.0f);

    // Direct touch catch OR drag basket
    if (ev.touching && ev.y >= ARENA_Y && ev.y < BAR_Y) {
        starBasketX = constrain((float)ev.x, 24.0f, 216.0f);
        for (int i = 0; i < MAX_STAR_ITEMS; i++) {
            if (!starItems[i].active) continue;
            float dx = ev.x - starItems[i].x;
            float dy = ev.y - starItems[i].y;
            if (dx * dx + dy * dy <= 34.0f * 34.0f) {
                uint32_t pts = (starItems[i].kind == 2) ? 30 : (starItems[i].kind == 1 ? 20 : 10);
                starScore += pts;
                starCaught++;
                spawnSparks(starItems[i].x, starItems[i].y, starItems[i].color, 10, 2.8f);
                char buf[10];
                snprintf(buf, sizeof(buf), "+%lu", (unsigned long)pts);
                spawnPopup(starItems[i].x - 10, starItems[i].y - 6, buf, starItems[i].color);
                sendSfx(starItems[i].kind == 2 ? "BONUS" : "EAT");
                ledFx.flash(40, 28, 4, 140);
                starItems[i].active = false;
                broadcastCurrentState();
                break;
            }
        }
    }

    // Spawn stars
    unsigned long spawnDelay = max(380UL, 880UL - (unsigned long)min((int)starCaught * 12, 460));
    if (now >= nextStarSpawnMs) {
        nextStarSpawnMs = now + spawnDelay;
        for (int i = 0; i < MAX_STAR_ITEMS; i++) {
            if (!starItems[i].active) {
                uint8_t r = random(0, 10);
                uint8_t kind = (r == 9) ? 2 : (r >= 6 ? 1 : 0);
                uint16_t col = (kind == 2) ? C_GOLD : (kind == 1 ? C_PINK : C_MINT);
                float spd = (1.6f + min(2.2f, starCaught * 0.05f)) + (float)random(0, 8) * 0.12f;
                starItems[i] = { true, kind, (float)random(22, SCREEN_W - 22), (float)(ARENA_Y + 8),
                                 spd, (float)random(0, 628) / 100.0f, col, (kind == 2) ? 14 : 12 };
                break;
            }
        }
    }

    // Move stars & check basket catch / floor miss
    float t = now * 0.004f;
    for (int i = 0; i < MAX_STAR_ITEMS; i++) {
        if (!starItems[i].active) continue;
        StarItem& s = starItems[i];
        s.y += s.vy;
        s.x = constrain(s.x + sinf(t + s.wobblePhase) * 0.85f, 16.0f, (float)(SCREEN_W - 16));

        // Basket catch check (y around 262)
        if (s.y >= 250.0f && s.y <= 274.0f && fabsf(s.x - starBasketX) <= 30.0f) {
            uint32_t pts = (s.kind == 2) ? 30 : (s.kind == 1 ? 20 : 10);
            starScore += pts;
            starCaught++;
            spawnSparks(s.x, s.y, s.color, 10, 2.8f);
            char buf[10];
            snprintf(buf, sizeof(buf), "+%lu", (unsigned long)pts);
            spawnPopup(s.x - 10, s.y - 10, buf, s.color);
            sendSfx(s.kind == 2 ? "BONUS" : "EAT");
            ledFx.flash(40, 28, 4, 140);
            s.active = false;
            broadcastCurrentState();
            continue;
        }

        if (s.y > BAR_Y - 2) {
            s.active = false;
            starLives--;
            shakeFrames = 8;
            ledFx.flash(45, 0, 0, 300);
            sendSfx("DIE");
            broadcastCurrentState();
            if (starLives <= 0) {
                enterGameOver(GAME_STARS, starScore, starCaught);
                return;
            }
        }
    }
}

static void renderStarsFrame(GFXcanvas16& c, unsigned long now) {
    drawBgStarfield(c, ARENA_Y, ARENA_H);

    // Top HUD
    c.fillRect(0, 0, SCREEN_W, HUD_H, C_BG_DARK);
    c.setTextSize(1);
    c.setTextColor(C_GOLD);
    c.setCursor(6, 5);
    c.printf("PTS %lu", (unsigned long)starScore);

    for (int i = 0; i < starLives; ++i) {
        drawHeart(c, 104 + i * 16, 11, 5, C_HOTPINK);
    }

    if (isPcConnected(now)) {
        c.fillRoundRect(186, 4, 20, 14, 3, C_DARKGREEN);
        c.setTextColor(C_LIME);
        c.setCursor(190, 7);
        c.print("PC");
    }
    c.fillRoundRect(212, 3, 24, 18, 4, C_PANEL);
    c.drawRoundRect(212, 3, 24, 18, 4, C_GOLD);
    c.fillRect(219, 7, 3, 10, C_WHITE);
    c.fillRect(225, 7, 3, 10, C_WHITE);
    c.drawFastHLine(0, HUD_H - 1, SCREEN_W, C_GOLD);

    int ox = 0, oy = 0;
    if (shakeFrames > 0) { ox = random(-3, 4); oy = random(-3, 4); shakeFrames--; }

    for (int i = 0; i < MAX_STAR_ITEMS; i++) {
        if (!starItems[i].active) continue;
        StarItem& s = starItems[i];
        if (s.kind == 1) drawHeart(c, (int)s.x + ox, (int)s.y + oy, s.radius - 2, s.color);
        else drawSparkleStar(c, (int)s.x + ox, (int)s.y + oy, s.radius, s.color);
    }

    // Star Catcher Basket (for keyboard / drag play!)
    int bx = (int)starBasketX + ox;
    c.fillRoundRect(bx - 24, 260 + oy, 48, 12, 5, C_PINK);
    c.drawRoundRect(bx - 24, 260 + oy, 48, 12, 5, C_WHITE);
    drawSparkleStar(c, bx, 266 + oy, 5, C_GOLD);

    updateAndDrawEffects(c);

    // Bottom bar
    c.fillRect(0, BAR_Y, SCREEN_W, BAR_H, C_BG_DARK);
    c.drawFastHLine(0, BAR_Y, SCREEN_W, C_GOLD);
    c.setTextSize(1);
    c.setTextColor(C_GOLD);
    c.setCursor(8, BAR_Y + 8);
    c.printf("REC: %lu pts", (unsigned long)max(starScore, ranking.bestScore(GAME_STARS)));
    c.setTextColor(C_SILVER);
    c.setCursor(8, BAR_Y + 22);
    c.print("Toque ou Setas <- ->");
    drawNeonButton(c, 178, BAR_Y + 5, 56, 30, "MENU", C_PINK, C_PANEL, C_WHITE, 1);

    if (starPaused) {
        c.fillRoundRect(30, 96, 180, 138, 12, C_PANEL);
        c.drawRoundRect(30, 96, 180, 138, 12, C_GOLD);
        drawCenteredText(c, "PAUSADO", 120, 108, 2, C_GOLD);
        drawNeonButton(c, 45, 132, 150, 36, "CONTINUAR", C_GREEN, starPauseSel == 0 ? C_PANEL_HI : C_BG, C_WHITE, 1);
        drawNeonButton(c, 45, 180, 150, 36, "VOLTAR AO MENU", C_PINK, starPauseSel == 1 ? C_PANEL_HI : C_BG, C_WHITE, 1);
    }

    ledFx.update(now, 32, 22, 6, false);
}

// ===== Activity 5: Jogo da Velha (Upgraded: Score + Keyboard Cursor + SFX!) =====
static void startVelhaGame() {
    appMode = MODE_VELHA;
    speechActive = false;
    memset(tttBoard, 0, sizeof(tttBoard));
    tttWinner = 0;
    tttBuddyTurn = false;
    tttCursor = 4;
    sendSfx("CLICK");
    broadcastCurrentState();
}

static uint8_t checkTttWinner() {
    static constexpr uint8_t lines[8][3] = {
        {0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6}
    };
    for (int i = 0; i < 8; i++) {
        uint8_t a = tttBoard[lines[i][0]];
        if (a && a == tttBoard[lines[i][1]] && a == tttBoard[lines[i][2]]) return a;
    }
    for (int i = 0; i < 9; i++) if (!tttBoard[i]) return 0;
    return 3;
}

static void makeBuddyTttMove() {
    for (int i = 0; i < 9; i++) {
        if (!tttBoard[i]) {
            tttBoard[i] = 2;
            if (checkTttWinner() == 2) return;
            tttBoard[i] = 0;
        }
    }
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
    int freeCells[9], n = 0;
    for (int i = 0; i < 9; i++) if (!tttBoard[i]) freeCells[n++] = i;
    if (n > 0) tttBoard[freeCells[random(0, n)]] = 2;
}

static void placeVelhaMove(int idx, unsigned long now) {
    if (idx < 0 || idx >= 9 || tttBoard[idx] != 0 || tttBuddyTurn || tttWinner != 0) return;
    tttBoard[idx] = 1;
    sendSfx("CLICK");
    tttWinner = checkTttWinner();
    if (tttWinner == 1) {
        tttWinsUser++;
        addLove(3);
        spawnHeartBurst(120, CANVAS_Y + 110, 10);
        ledFx.flash(40, 28, 4, 350);
        sendSfx("CLEAR");
        broadcastCurrentState();
    } else if (tttWinner == 3) {
        sendSfx("PAUSE");
    } else {
        tttBuddyTurn = true;
        tttBuddyThinkMs = now + 420;
    }
}

static void renderVelhaFrame(GFXcanvas16& c, unsigned long now) {
    c.fillScreen(C_BG);
    drawBuddyTopBar(c, now);

    c.setTextSize(1);
    c.setTextColor(C_GOLD);
    c.setCursor(10, CANVAS_Y + 4);
    c.printf("VOCE %d x %d BUDDY", tttWinsUser, tttWinsBuddy);

    if (tttWinner == 0) {
        c.setTextColor(tttBuddyTurn ? C_MINT : C_PINK);
        c.setCursor(132, CANVAS_Y + 4);
        c.print(tttBuddyTurn ? "Buddy pensando..." : "Sua vez!");
    } else if (tttWinner == 1) {
        drawCenteredText(c, "VOCE GANHOU! Toque/Enter", 120, CANVAS_Y + 17, 1, C_GOLD);
    } else if (tttWinner == 2) {
        drawCenteredText(c, "Buddy venceu! Toque/Enter", 120, CANVAS_Y + 17, 1, C_MINT);
    } else {
        drawCenteredText(c, "Empate! Toque/Enter", 120, CANVAS_Y + 17, 1, C_CYAN);
    }

    int gx = 30, gy = CANVAS_Y + 34, cell = 60;
    for (int i = 1; i <= 2; i++) {
        c.fillRect(gx + i * cell - 2, gy, 4, cell * 3, THEMES[themeIdx].eyeDark);
        c.fillRect(gx, gy + i * cell - 2, cell * 3, 4, THEMES[themeIdx].eyeDark);
    }

    bool pcOn = isPcConnected(now);
    for (int i = 0; i < 9; i++) {
        int r = i / 3, col = i % 3;
        int cx = gx + col * cell + cell / 2;
        int cy = gy + r * cell + cell / 2;
        if (pcOn && tttWinner == 0 && i == tttCursor) {
            c.drawRoundRect(gx + col * cell + 3, gy + r * cell + 3, cell - 6, cell - 6, 6, C_WHITE);
        }
        if (tttBoard[i] == 1) drawHeart(c, cx, cy, 18, C_PINK);
        else if (tttBoard[i] == 2) drawSparkleStar(c, cx, cy, 20, C_MINT);
    }

    updateAndDrawParticles(c);
    drawBuddyDock(c);
    ledFx.update(now, THEMES[themeIdx].ledR, THEMES[themeIdx].ledG, THEMES[themeIdx].ledB, tttWinner == 1);
}

// ===== Activity 6: Cristal das Respostas Magicas =====
static void startOracleMode() {
    appMode = MODE_ORACLE;
    speechActive = false;
    oracleState = 0;
    sendSfx("CLICK");
    broadcastCurrentState();
}

static void triggerOracleConsult(unsigned long now) {
    if (oracleState == 1) return;
    oracleState = 1;
    oracleUntilMs = now + 1000;
    spawnSparkleBurst(120, CANVAS_Y + 96, 8, C_LILAC);
    sendSfx("POWER");
}

static void renderOracleFrame(GFXcanvas16& c, unsigned long now) {
    float t = now * 0.001f;
    c.fillScreen(C_BLACK);
    drawBuddyTopBar(c, now);

    if (oracleState == 1 && now >= oracleUntilMs) {
        oracleState = 2;
        oracleAnsIdx = random(0, NUM_ORACLE);
        addLove(1);
        spawnSparkleBurst(120, CANVAS_Y + 102, 12, C_GOLD);
        sendSfx("BONUS");
    }

    int shakeX = (oracleState == 1) ? (int)(sinf(t * 36.0f) * 8.0f) : 0;
    int shakeY = (oracleState == 1) ? (int)(cosf(t * 30.0f) * 5.0f) : (int)(sinf(t * 2.5f) * 3.0f);
    int cx = 120 + shakeX, cy = CANVAS_Y + 94 + shakeY;

    c.drawCircle(cx, cy, 60 + (int)(sinf(t * 4.0f) * 3.0f), rgb565(65, 25, 95));
    c.fillCircle(cx, cy, 54, C_LILAC);
    c.fillCircle(cx, cy, 46, rgb565(85, 25, 145));
    c.fillCircle(cx - 17, cy - 20, 10, rgb565(225, 185, 255));
    c.fillCircle(cx - 20, cy - 23, 5, C_WHITE);

    c.fillRoundRect(74, CANVAS_Y + 150, 92, 14, 6, C_GOLD);
    c.fillRoundRect(88, CANVAS_Y + 142, 64, 10, 4, rgb565(220, 170, 40));

    c.setTextSize(1);
    if (oracleState == 0) {
        drawSparkleStar(c, cx, cy, 16, C_GOLD);
        drawCenteredText(c, "Faca uma pergunta de SIM/NAO", 120, CANVAS_Y + 178, 1, C_MINT);
        drawCenteredText(c, "e toque no Cristal ou Enter!", 120, CANVAS_Y + 194, 1, C_PINK);
    } else if (oracleState == 1) {
        drawSparkleStar(c, cx, cy, 20 + (int)(sinf(t * 20.0f) * 4), C_CYAN);
        drawCenteredText(c, "Consultando as estrelas...", 120, CANVAS_Y + 186, 1, C_GOLD);
    } else {
        drawSparkleStar(c, cx, cy - 16, 10, C_GOLD);
        const char* ans = ORACLE_ANSWERS[oracleAnsIdx];
        int len = strlen(ans);
        int bw = max(140, len * 6 + 24);
        int bx = (SCREEN_W - bw) / 2;
        c.fillRoundRect(bx, CANVAS_Y + 174, bw, 28, 10, rgb565(45, 16, 65));
        c.drawRoundRect(bx, CANVAS_Y + 174, bw, 28, 10, C_MINT);
        drawCenteredText(c, ans, 120, CANVAS_Y + 184, 1, C_WHITE);
        drawCenteredText(c, "Toque/Enter p/ outra!", 120, CANVAS_Y + 208, 1, C_PINK);
    }

    updateAndDrawParticles(c);
    drawBuddyDock(c);
    ledFx.update(now, 24, 8, 36, oracleState == 1);
}

// ===== Activity 7: Abajur Ceu Estrelado =====
static void startAbajurMode() {
    appMode = MODE_ABAJUR;
    speechActive = false;
    for (int i = 0; i < 24; i++) {
        nightStars[i] = {(float)random(8, SCREEN_W - 8), (float)random(CANVAS_Y + 12, DOCK_Y - 32), (uint8_t)random(0, 60), (uint8_t)random(1, 4)};
    }
    shootActive = false;
    nextShootMs = millis() + 1200;
    sendSfx("CLICK");
    broadcastCurrentState();
}

static void renderAbajurFrame(GFXcanvas16& c, unsigned long now) {
    float t = now * 0.001f;
    uint16_t bg = (nightPalette == 0) ? rgb565(22, 6, 18)
                : (nightPalette == 1) ? rgb565(6, 22, 18)
                : (nightPalette == 2) ? rgb565(14, 8, 28)
                : rgb565((uint8_t)(12 + 10 * sinf(t)), (uint8_t)(10 + 10 * sinf(t + 2.0f)), (uint8_t)(16 + 10 * sinf(t + 4.0f)));
    c.fillScreen(bg);
    drawBuddyTopBar(c, now);

    uint16_t starCol = (nightPalette == 0) ? C_PINK : (nightPalette == 1 ? C_MINT : (nightPalette == 2 ? C_LILAC : C_GOLD));
    for (int i = 0; i < 24; i++) {
        float tw = 0.5f + 0.5f * sinf(t * 2.5f + nightStars[i].phase);
        if (tw > 0.35f) {
            int sx = (int)nightStars[i].x, sy = (int)nightStars[i].y;
            if (nightStars[i].size >= 3 && tw > 0.7f) drawSparkleStar(c, sx, sy, 5, starCol);
            else c.fillCircle(sx, sy, nightStars[i].size / 2, (tw > 0.7f) ? C_WHITE : starCol);
        }
    }

    if (!shootActive && now >= nextShootMs) {
        shootActive = true;
        shootX = (float)random(10, 120);
        shootY = (float)random(CANVAS_Y + 14, CANVAS_Y + 70);
        shootVx = 5.5f; shootVy = 2.6f;
    }
    if (shootActive) {
        c.drawLine((int)shootX, (int)shootY, (int)(shootX - shootVx * 4), (int)(shootY - shootVy * 4), starCol);
        c.fillCircle((int)shootX, (int)shootY, 2, C_WHITE);
        shootX += shootVx; shootY += shootVy;
        if (shootX > SCREEN_W + 25 || shootY > DOCK_Y) {
            shootActive = false;
            nextShootMs = now + random(2500, 5500);
        }
    }

    int mx = 120, my = CANVAS_Y + 104 + (int)(sinf(t * 1.4f) * 4.0f);
    c.fillCircle(mx, my, 36, C_GOLD);
    c.fillCircle(mx + 14, my - 10, 30, bg);
    c.drawFastHLine(mx - 20, my + 2, 8, rgb565(120, 75, 10));
    c.fillCircle(mx - 22, my + 8, 3, C_PINK);

    char abBuf[40];
    snprintf(abBuf, sizeof(abBuf), "Abajur: %s (toque/Enter)", NIGHT_NAMES[nightPalette]);
    drawCenteredText(c, abBuf, 120, CANVAS_Y + 200, 1, C_WHITE);
    drawBuddyDock(c);

    float b = 0.55f + 0.45f * sinf(now * 0.0018f);
    if (nightPalette == 0) ledFx.solid((uint8_t)(42 * b), (uint8_t)(8 * b), (uint8_t)(24 * b));
    else if (nightPalette == 1) ledFx.solid((uint8_t)(8 * b), (uint8_t)(42 * b), (uint8_t)(20 * b));
    else if (nightPalette == 2) ledFx.solid((uint8_t)(26 * b), (uint8_t)(8 * b), (uint8_t)(42 * b));
    else ledFx.update(now, 0, 0, 0, true);
}

// ===== Screen: Unified Game Over + 3-Letter Initials Picker =====
static void handleGameOver(const TouchEvent& ev, const PcInput& pc, bool bootPressed) {
    if (bootPressed || pc.cmd == KEY_ESC) {
        enterMenu();
        return;
    }

    if (isNewRecord && !recordSaved) {
        if (pc.cmd == KEY_LEFT)  { editCursor = (editCursor + 2) % 3; sendSfx("CLICK"); }
        else if (pc.cmd == KEY_RIGHT) { editCursor = (editCursor + 1) % 3; sendSfx("CLICK"); }
        else if (pc.cmd == KEY_UP) {
            editInitials[editCursor] = (editInitials[editCursor] == 'Z') ? 'A' : (char)(editInitials[editCursor] + 1);
            sendSfx("CLICK");
        } else if (pc.cmd == KEY_DOWN) {
            editInitials[editCursor] = (editInitials[editCursor] == 'A') ? 'Z' : (char)(editInitials[editCursor] - 1);
            sendSfx("CLICK");
        } else if (pc.cmd == KEY_CHAR) {
            editInitials[editCursor] = pc.ch;
            editCursor = min(2, editCursor + 1);
            sendSfx("CLICK");
        } else if (pc.cmd == KEY_BS) {
            editCursor = max(0, editCursor - 1);
            sendSfx("CLICK");
        } else if (pc.cmd == KEY_OK) {
            savedRankPos = ranking.insertScore(lastGame, lastScore, lastMeta, editInitials);
            recordSaved = true;
            ledFx.flash(40, 30, 0, 350);
            sendSfx("BONUS");
            return;
        }
    } else {
        if (pc.cmd == KEY_OK) {
            if (lastGame == GAME_SNAKE)      { snakeGame.start(snakeGame.portalMode); appMode = MODE_SNAKE; }
            else if (lastGame == GAME_PAC)   { pacGame.start(); appMode = MODE_PAC; }
            else if (lastGame == GAME_GENIUS){ geniusGame.start(); appMode = MODE_GENIUS; }
            else                             { startStarsGame(); }
            return;
        } else if (pc.cmd == KEY_3) {
            enterRanking(lastGame);
            return;
        }
    }

    if (!ev.tapped) return;
    int x = ev.tapX, y = ev.tapY;

    if (isNewRecord && !recordSaved) {
        const int colX[3] = { 36, 98, 160 };
        for (int i = 0; i < 3; ++i) {
            if (x >= colX[i] && x <= colX[i] + 44) {
                editCursor = i;
                if (y >= 126 && y <= 156) {
                    editInitials[i] = (editInitials[i] == 'Z') ? 'A' : (char)(editInitials[i] + 1);
                    sendSfx("CLICK"); return;
                }
                if (y >= 192 && y <= 224) {
                    editInitials[i] = (editInitials[i] == 'A') ? 'Z' : (char)(editInitials[i] - 1);
                    sendSfx("CLICK"); return;
                }
            }
        }
        if (x >= 36 && x <= 204 && y >= 236 && y <= 274) {
            savedRankPos = ranking.insertScore(lastGame, lastScore, lastMeta, editInitials);
            recordSaved = true;
            ledFx.flash(40, 30, 0, 350);
            sendSfx("BONUS");
            return;
        }
        return;
    }

    if (x >= 28 && x <= 212 && y >= 196 && y <= 232) {
        if (lastGame == GAME_SNAKE)      { snakeGame.start(snakeGame.portalMode); appMode = MODE_SNAKE; }
        else if (lastGame == GAME_PAC)   { pacGame.start(); appMode = MODE_PAC; }
        else if (lastGame == GAME_GENIUS){ geniusGame.start(); appMode = MODE_GENIUS; }
        else                             { startStarsGame(); }
    } else if (x >= 28 && x <= 116 && y >= 242 && y <= 278) {
        enterRanking(lastGame);
    } else if (x >= 124 && x <= 212 && y >= 242 && y <= 278) {
        enterMenu();
    }
}

static void renderGameOver(GFXcanvas16& c, unsigned long now) {
    drawBgStarfield(c);
    c.fillRoundRect(16, 16, 208, 288, 12, C_PANEL);
    c.drawRoundRect(16, 16, 208, 288, 12, isNewRecord ? C_GOLD : C_RED);

    drawCenteredText(c, isNewRecord ? "NOVO RECORDE!" : "GAME OVER", 120, 30, 2, isNewRecord ? C_GOLD : C_RED);
    const char* gName = (lastGame == GAME_SNAKE) ? "NEON SNAKE"
                      : (lastGame == GAME_PAC) ? "PAC-NEON"
                      : (lastGame == GAME_GENIUS) ? "GENIUS" : "PEGUE ESTRELAS";
    drawCenteredText(c, gName, 120, 56, 1, C_CYAN);

    char scoreBuf[24];
    snprintf(scoreBuf, sizeof(scoreBuf), "%lu PTS", (unsigned long)lastScore);
    drawCenteredText(c, scoreBuf, 120, 74, 2, C_WHITE);

    char metaBuf[28];
    if (lastGame == GAME_SNAKE)       snprintf(metaBuf, sizeof(metaBuf), "Tamanho: %u segmentos", lastMeta);
    else if (lastGame == GAME_PAC)    snprintf(metaBuf, sizeof(metaBuf), "Fase alcancada: %u", lastMeta);
    else if (lastGame == GAME_GENIUS) snprintf(metaBuf, sizeof(metaBuf), "Nivel alcancado: %u", lastMeta);
    else                              snprintf(metaBuf, sizeof(metaBuf), "Estrelas pegas: %u", lastMeta);
    drawCenteredText(c, metaBuf, 120, 98, 1, C_SILVER);

    if (isNewRecord && !recordSaved) {
        drawCenteredText(c, "ESCOLHA SUAS INICIAIS:", 120, 114, 1, C_GOLD);
        const int colX[3] = { 36, 98, 160 };
        for (int i = 0; i < 3; ++i) {
            int cx = colX[i] + 22;
            c.fillRoundRect(colX[i], 128, 44, 26, 5, C_BG);
            c.drawRoundRect(colX[i], 128, 44, 26, 5, C_CYAN);
            c.fillTriangle(cx, 134, cx - 7, 146, cx + 7, 146, C_CYAN);

            bool sel = (i == editCursor);
            c.fillRoundRect(colX[i], 158, 44, 32, 6, sel ? C_PANEL_HI : C_BG_DARK);
            c.drawRoundRect(colX[i], 158, 44, 32, 6, sel ? C_WHITE : C_GOLD);
            char chStr[2] = { editInitials[i], '\0' };
            drawCenteredText(c, chStr, cx, 167, 2, C_WHITE);

            c.fillRoundRect(colX[i], 194, 44, 26, 5, C_BG);
            c.drawRoundRect(colX[i], 194, 44, 26, 5, C_CYAN);
            c.fillTriangle(cx, 214, cx - 7, 202, cx + 7, 202, C_CYAN);
        }
        drawNeonButton(c, 36, 236, 168, 38, "SALVAR NO RANKING", C_GREEN, C_BG, C_GREEN, 1);
    } else {
        if (recordSaved && savedRankPos >= 0) {
            char rankMsg[28];
            snprintf(rankMsg, sizeof(rankMsg), "SALVO EM #%d (%s)!", savedRankPos + 1, editInitials);
            drawCenteredText(c, rankMsg, 120, 134, 1, C_GREEN);
        } else {
            char hiMsg[28];
            snprintf(hiMsg, sizeof(hiMsg), "Recorde atual: %lu", (unsigned long)ranking.bestScore(lastGame));
            drawCenteredText(c, hiMsg, 120, 134, 1, C_GOLD);
        }
        drawNeonButton(c, 28, 196, 184, 38, "JOGAR DE NOVO", C_GREEN, C_BG, C_WHITE, 2);
        drawNeonButton(c, 28, 244, 88, 34, "RANKING", C_GOLD, C_BG, C_GOLD, 1);
        drawNeonButton(c, 124, 244, 88, 34, "MENU", C_PINK, C_BG, C_WHITE, 1);
    }
    ledFx.update(now, isNewRecord ? 32 : 28, isNewRecord ? 24 : 2, isNewRecord ? 4 : 6, isNewRecord);
}

// ===== Screen: Unified 4-Tab Hall da Fama Top 5 =====
static void handleRanking(const TouchEvent& ev, const PcInput& pc, bool bootPressed) {
    if (bootPressed || pc.cmd == KEY_ESC || pc.cmd == KEY_OK) {
        enterMenu();
        return;
    }
    if (pc.cmd == KEY_LEFT)  { rankTab = (GameId)((rankTab + GAME_COUNT - 1) % GAME_COUNT); confirmReset = false; sendSfx("CLICK"); }
    if (pc.cmd == KEY_RIGHT) { rankTab = (GameId)((rankTab + 1) % GAME_COUNT); confirmReset = false; sendSfx("CLICK"); }

    if (!ev.tapped) return;
    int x = ev.tapX, y = ev.tapY;

    if (y >= 40 && y <= 74) {
        int t = constrain((x - 8) / 56, 0, GAME_COUNT - 1);
        rankTab = (GameId)t;
        confirmReset = false;
        sendSfx("CLICK");
        return;
    }
    if (x >= 14 && x <= 136 && y >= 268 && y <= 310) {
        enterMenu();
        return;
    }
    if (x >= 142 && x <= 226 && y >= 268 && y <= 310) {
        if (!confirmReset) {
            confirmReset = true;
            sendSfx("CLICK");
        } else {
            ranking.resetAll();
            confirmReset = false;
            sendSfx("DIE");
            ledFx.flash(36, 4, 4, 260);
        }
    }
}

static void renderRanking(GFXcanvas16& c, unsigned long now) {
    drawBgStarfield(c);
    drawCenteredText(c, "HALL DA FAMA", 120, 12, 2, C_GOLD);

    static constexpr const char* TAB_LBL[4] = { "SNAKE", "PAC", "GENIUS", "ESTREL" };
    static constexpr uint16_t    TAB_COL[4] = { C_GREEN, C_YELLOW, C_MAGENTA, C_GOLD };

    for (int i = 0; i < 4; ++i) {
        bool act = (rankTab == i);
        drawNeonButton(c, 8 + i * 57, 42, 54, 28, TAB_LBL[i],
                       act ? TAB_COL[i] : C_GRAY, act ? C_PANEL_HI : C_PANEL,
                       act ? TAB_COL[i] : C_SILVER, 1);
    }

    c.fillRoundRect(14, 78, 212, 182, 10, C_PANEL);
    c.drawRoundRect(14, 78, 212, 182, 10, TAB_COL[rankTab]);

    const uint16_t rankCols[5] = { C_GOLD, C_SILVER, C_BRONZE, C_CYAN, C_GRAY };
    for (int i = 0; i < ArcadeRanking::TOP_N; ++i) {
        const ScoreEntry& e = ranking.boards[rankTab][i];
        int ry = 90 + i * 33;
        c.fillRoundRect(22, ry, 196, 26, 5, (i == 0) ? C_PANEL_HI : C_BG);
        c.drawRoundRect(22, ry, 196, 26, 5, rankCols[i]);

        c.setTextSize(1);
        c.setTextColor(rankCols[i]);
        c.setCursor(30, ry + 9);
        c.printf("#%d", i + 1);

        c.setTextColor(C_WHITE);
        c.setCursor(54, ry + 9);
        c.print(e.name);

        if (e.score > 0) {
            c.setTextColor(C_SILVER);
            c.setCursor(92, ry + 9);
            if (rankTab == GAME_SNAKE)       c.printf("L%u", e.meta);
            else if (rankTab == GAME_PAC)    c.printf("F%u", e.meta);
            else if (rankTab == GAME_GENIUS) c.printf("N%u", e.meta);
            else                             c.printf("E%u", e.meta);

            c.setTextColor(rankCols[i]);
            char sb[16];
            snprintf(sb, sizeof(sb), "%lu", (unsigned long)e.score);
            c.setCursor(208 - (int)strlen(sb) * 6, ry + 9);
            c.print(sb);
        } else {
            c.setTextColor(C_GRAY);
            c.setCursor(132, ry + 9);
            c.print("---");
        }
    }

    drawNeonButton(c, 14, 270, 120, 36, "VOLTAR", C_CYAN, C_PANEL, C_WHITE, 1);
    drawNeonButton(c, 144, 270, 82, 36, confirmReset ? "CONFIRMA?" : "ZERAR",
                   C_RED, confirmReset ? C_RED : C_PANEL, C_WHITE, 1);

    ledFx.update(now, 32, 22, 4, false);
}

// ===== Buddy LED Controller (when in Buddy Face / Menu) =====
static void updateBuddyRgbLed(unsigned long now) {
    const Theme& th = THEMES[themeIdx];
    float s = 0.55f + 0.45f * sinf(now * 0.003f);
    if (mood == MOOD_SLEEP) {
        uint8_t b = (uint8_t)(4 + 8 * (0.5f + 0.5f * sinf(now * 0.0015f)));
        ledFx.solid(b / 2, 0, b);
    } else if (mood == MOOD_BATH) {
        uint8_t phase = (now / 110) % 2;
        if (phase == 0) ledFx.solid(6, 32, 42);
        else ledFx.solid(16, 42, 42);
    } else if (mood == MOOD_THINKING) {
        float p = 0.35f + 0.65f * (0.5f + 0.5f * sinf(now * 0.009f));
        ledFx.solid((uint8_t)(10 * p), (uint8_t)(24 * p), (uint8_t)(34 * p));
    } else if (mood == MOOD_HAPPY || mood == MOOD_WELCOME || mood == MOOD_KISS || mood == MOOD_SHY) {
        ledFx.solid((uint8_t)(38 * s), (uint8_t)(6 * s), (uint8_t)(22 * s));
    } else if (mood == MOOD_STARRY || mood == MOOD_EATING || mood == MOOD_JUMP) {
        uint8_t phase = (now / 130) % 3;
        if (phase == 0) ledFx.solid(34, 8, 22);
        else if (phase == 1) ledFx.solid(8, 34, 18);
        else ledFx.solid(32, 24, 4);
    } else if (mood == MOOD_DIZZY) {
        uint8_t phase = (now / 100) % 3;
        if (phase == 0) ledFx.solid(24, 6, 32);
        else if (phase == 1) ledFx.solid(6, 28, 30);
        else ledFx.solid(30, 22, 4);
    } else if (mood == MOOD_GIGGLE || mood == MOOD_WINK) {
        uint8_t phase = (now / 120) % 2;
        if (phase == 0) ledFx.solid(32, 6, 20);
        else ledFx.solid(6, 28, 20);
    } else if (mood == MOOD_HUNGRY) {
        ledFx.solid((uint8_t)(26 * s), (uint8_t)(10 * s), 0);
    } else {
        ledFx.solid((uint8_t)(th.ledR * s), (uint8_t)(th.ledG * s), (uint8_t)(th.ledB * s));
    }
}

// ===== Buddy 2-Button Dock Handler =====
static void handleDockButton(int btn, unsigned long now) {
    if (now - lastBtnMs < 240) return;
    lastBtnMs = now;
    lastInteractionMs = now;
    pressedBtn = btn;
    pressedBtnUntilMs = now + 180;
    sendSfx("CLICK");

    if (appMode == MODE_BUDDY) {
        if (btn == 0) enterCareMenu();
        else          enterMenu();
    } else if (appMode == MODE_CARE) {
        if (btn == 0) enterBuddyFace();
        else          enterMenu();
    } else if (appMode == MODE_MENU) {
        if (btn == 0) enterCareMenu();
        else          enterBuddyFace();
    } else {
        if (btn == 0) enterMenu();
        else          enterBuddyFace();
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
        showToast("Acordei!", 1000);
        spawnSparkleBurst(strokeLastX, CANVAS_Y + strokeLastY, 5, C_CYAN);
        sendSfx("CLICK");
        return;
    }

    if (netDy < -40 && abs(netDy) > abs(netDx)) {
        speechActive = false;
        addLove(2);
        setMood(MOOD_JUMP, 1500);
        showToast("Uhuuu!", 1400);
        spawnSparkleBurst(120, CANVAS_Y + 100, 10, C_GOLD);
        sendSfx("POWER");
        return;
    }

    if (netDy > 40 && abs(netDy) > abs(netDx)) {
        speechActive = false;
        addLove(2);
        setMood(MOOD_HAPPY, 2200);
        showToast("Amei o carinho!", 1600);
        spawnHeartBurst(120, CANVAS_Y + 95, 9);
        sendSfx("BONUS");
        return;
    }

    if (abs(netDx) > 42 && abs(netDx) > abs(netDy)) {
        if (netDx > 0) { accIdx = (accIdx + 1) % ACC_COUNT; winkRightEye = true; }
        else           { accIdx = (accIdx + ACC_COUNT - 1) % ACC_COUNT; winkRightEye = false; }
        prefsDirty = true;
        addLove(1);
        setMood(MOOD_WINK, 1800);
        showToast(ACC_NAMES[accIdx], 1600);
        spawnSparkleBurst(120, CANVAS_Y + 52, 8, THEMES[themeIdx].accent);
        sendSfx("CLICK");
        return;
    }

    if (strokeDist < 32 && dur < 420) {
        if (now - lastTapMs <= 480) {
            lastTapMs = 0;
            speechActive = false;
            addLove(3);
            setMood(MOOD_KISS, 2000);
            showToast("Beijinho! <3", 1700);
            spawnParticle(3, 132, CANVAS_Y + 138, 0.5f, -1.6f, C_HOTPINK, 9, 36);
            spawnHeartBurst(132, CANVAS_Y + 130, 5);
            sendSfx("BONUS");
        } else {
            lastTapMs = now;
            addLove(1);
            if (strokeStartY >= 60 && strokeStartY <= 145) {
                setMood(MOOD_GIGGLE, 1400);
                showToast("Hihihi!", 1100);
                spawnSparkleBurst(strokeStartX, CANVAS_Y + strokeStartY, 6, THEMES[themeIdx].accent);
            } else {
                setMood(MOOD_HAPPY, 1700);
                spawnHeartBurst(strokeStartX, CANVAS_Y + strokeStartY, 5);
            }
            sendSfx("CLICK");
        }
    }
}

// ===== Unified Serial Protocol (Buddy Chat + Arcade Controls!) =====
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

static PcInput handleSerialLine(String cmd, unsigned long now) {
    PcInput out;
    cmd.trim();
    if (cmd.length() == 0) return out;

    markPcAlive(now);
    lastInteractionMs = now;

    if (cmd == "PING") {
        Serial.printf("PONG|THEME=%u|ACC=%u|LOVE=%lu|BEST=%lu|MODE=%s\n",
                      themeIdx, accIdx, (unsigned long)lovePoints,
                      (unsigned long)bestStarScore, modeNameStr(appMode));
        return out;
    }
    if (cmd == "SYNC") {
        broadcastCurrentState();
        return out;
    }
    if (cmd == "THINK") {
        appMode = MODE_BUDDY;
        speechActive = false;
        setMood(MOOD_THINKING, 30000);
        Serial.println("ACK:THINK");
        broadcastCurrentState();
        return out;
    }
    if (cmd.startsWith("SAY:")) {
        appMode = MODE_BUDDY;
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
        if (m == MOOD_KISS) spawnParticle(3, 132, CANVAS_Y + 100, 0.5f, -1.5f, C_HOTPINK, 8, 32);
        else if (m == MOOD_STARRY || m == MOOD_JUMP) spawnSparkleBurst(120, CANVAS_Y + 74, 8, C_GOLD);
        else spawnHeartBurst(120, CANVAS_Y + 74, 6);
        Serial.println("ACK:SAY");
        broadcastCurrentState();
        return out;
    }
    if (cmd.startsWith("THEME:")) {
        int idx = cmd.substring(6).toInt();
        if (idx >= 0 && idx < NUM_THEMES) {
            themeIdx = idx;
            prefsDirty = true;
            if (appMode == MODE_BUDDY) {
                setMood(MOOD_STARRY, 1400);
                showToast(THEMES[themeIdx].name, 1200);
                spawnSparkleBurst(120, CANVAS_Y + 95, 8, THEMES[themeIdx].eyeMain);
            }
        }
        Serial.printf("ACK:THEME=%u\n", themeIdx);
        return out;
    }
    if (cmd.startsWith("ACC:")) {
        int idx = cmd.substring(4).toInt();
        if (idx >= 0 && idx < ACC_COUNT) {
            accIdx = idx;
            prefsDirty = true;
            appMode = MODE_BUDDY;
            setMood(MOOD_WINK, 1600);
            showToast(ACC_NAMES[accIdx], 1400);
            spawnSparkleBurst(120, CANVAS_Y + 48, 8, THEMES[themeIdx].accent);
        }
        Serial.printf("ACK:ACC=%u\n", accIdx);
        return out;
    }
    if (cmd.startsWith("STYLE:")) {
        int idx = cmd.substring(6).toInt();
        if (idx >= 0 && idx < STYLE_COUNT) {
            buddyStyle = idx;
            prefsDirty = true;
            appMode = MODE_BUDDY;
            setMood(MOOD_STARRY, 1500);
            showToast(STYLE_NAMES[buddyStyle], 1400);
            spawnSparkleBurst(120, CANVAS_Y + 95, 8, C_GOLD);
        }
        Serial.printf("ACK:STYLE=%u\n", buddyStyle);
        return out;
    }
    if (cmd.startsWith("CARE:")) {
        String c = cmd.substring(5);
        c.toUpperCase();
        if (c == "BATH" || c == "BANHO")      triggerCareBath();
        else if (c == "FEED" || c == "COMIDA") triggerCareFeed();
        else if (c == "THEME" || c == "COR")   triggerCareTheme();
        else if (c == "STYLE" || c == "TIPO")  triggerCareStyle();
        else if (c == "ACC")                   triggerCareAcc();
        else if (c == "SLEEP" || c == "SONO")  triggerCareSleep();
        else                                   enterCareMenu();
        Serial.printf("ACK:CARE=%s\n", c.c_str());
        return out;
    }
    if (cmd.startsWith("GAME:")) {
        String g = cmd.substring(5);
        g.toUpperCase();
        if (g == "BUDDY" || g == "ROSTO")          enterBuddyFace();
        else if (g == "CARE" || g == "CUIDAR")     enterCareMenu();
        else if (g == "MENU")                      enterMenu();
        else if (g == "SNAKE")                     launchMenuIndex(0);
        else if (g == "PAC")                       launchMenuIndex(1);
        else if (g == "GENIUS")                    launchMenuIndex(2);
        else if (g == "RPG" || g == "AVENTURA")    launchMenuIndex(3);
        else if (g == "CHESS" || g == "XADREZ")    launchMenuIndex(4);
        else if (g == "CHECKERS" || g == "DAMA")   launchMenuIndex(5);
        else if (g == "STARS" || g == "ESTRELAS")  launchMenuIndex(6);
        else if (g == "VELHA")                     launchMenuIndex(7);
        else if (g == "ORACLE" || g == "ORACULO")  launchMenuIndex(8);
        else if (g == "ABAJUR")                    launchMenuIndex(9);
        else if (g == "RANKING")                   launchMenuIndex(10);
        Serial.printf("ACK:GAME=%s\n", g.c_str());
        return out;
    }

    // Keyboard commands
    if (cmd == "K:U")        out.cmd = KEY_UP;
    else if (cmd == "K:D")   out.cmd = KEY_DOWN;
    else if (cmd == "K:L")   out.cmd = KEY_LEFT;
    else if (cmd == "K:R")   out.cmd = KEY_RIGHT;
    else if (cmd == "K:OK")  out.cmd = KEY_OK;
    else if (cmd == "K:P")   out.cmd = KEY_PAUSE;
    else if (cmd == "K:ESC") out.cmd = KEY_ESC;
    else if (cmd == "K:1")   out.cmd = KEY_1;
    else if (cmd == "K:2")   out.cmd = KEY_2;
    else if (cmd == "K:3")   out.cmd = KEY_3;
    else if (cmd == "K:4")   out.cmd = KEY_4;
    else if (cmd == "K:M")   out.cmd = KEY_MODE;
    else if (cmd == "K:BS")  out.cmd = KEY_BS;
    else if (cmd.startsWith("K:C:") && cmd.length() >= 5) {
        char ch = cmd[4];
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
        if (ch >= 'A' && ch <= 'Z') { out.cmd = KEY_CHAR; out.ch = ch; }
    }
    return out;
}

static PcInput pollUnifiedSerial(unsigned long now) {
    PcInput out;
    while (Serial.available() > 0) {
        char ch = (char)Serial.read();
        if (ch == '\n' || ch == '\r') {
            if (serialLineBuf.length() > 0) {
                String line = serialLineBuf;
                serialLineBuf = "";
                PcInput parsed = handleSerialLine(line, now);
                if (parsed.cmd != KEY_NONE) return parsed;
            }
        } else if (serialLineBuf.length() < 600) {
            serialLineBuf += ch;
        }
    }
    return out;
}

// ===== Arduino Setup & Main Loop =====
void setup() {
    Serial.begin(115200);
    delay(350);
    Serial.println("\n=== BUDDY DA MARIA CLARA v5.0 ARCADE EDITION ===");

    if (!initHardware()) {
        Serial.println("ERRO: falha ao alocar framebuffer PSRAM 240x320!");
        while (1) delay(200);
    }

    randomSeed((uint32_t)esp_random());
    initBgStars();

    prefs.begin("buddy_mc", false);
    themeIdx      = prefs.getUChar("theme", 0) % NUM_THEMES;
    accIdx        = prefs.getUChar("acc", ACC_CAT_EARS) % ACC_COUNT;
    buddyStyle    = prefs.getUChar("style", STYLE_KAWAII) % STYLE_COUNT;
    lovePoints    = prefs.getUInt("love", 1);
    bestStarScore = prefs.getUInt("best", 0);
    bestMemScore  = prefs.getUInt("bestMem", 0);

    ranking.begin();

    Serial.printf("READY|V=5.0|PSRAM=%u|THEME=%u|ACC=%u|LOVE=%lu\n",
                  (unsigned)(ESP.getFreePsram() / 1024), themeIdx, accIdx, (unsigned long)lovePoints);

    lastInteractionMs = millis();
    setMood(MOOD_WELCOME, 3400);
    spawnHeartBurst(120, CANVAS_Y + 95, 10);
    broadcastCurrentState();
}

void loop() {
    static unsigned long lastFrameMs = 0;
    static unsigned long lastHungerMs = 0;
    static unsigned long lastZzzMs = 0;
    static bool lastBootLow = false;

    unsigned long now = millis();

    // 1. Poll unified serial (Chat IA + Arcade Keyboard)
    PcInput pc = pollUnifiedSerial(now);

    // 2. Physical BOOT button (falling edge)
    bool bootLow = (digitalRead(PIN_BOOT) == LOW);
    bool bootPressed = (bootLow && !lastBootLow);
    lastBootLow = bootLow;

    // 3. Poll touch engine
    TouchEvent ev = touch.poll(now);
    if (ev.touching || ev.tapped || pc.cmd != KEY_NONE || bootPressed) {
        lastInteractionMs = now;
    }

    // 4. Mode-specific update logic
    if (appMode == MODE_SNAKE) {
        GameResult res = snakeGame.update(ev, pc, bootPressed, now);
        if (res == RES_GAME_OVER) enterGameOver(GAME_SNAKE, snakeGame.score, (uint16_t)snakeGame.len);
        else if (res == RES_EXIT_MENU) enterMenu();
    } else if (appMode == MODE_PAC) {
        GameResult res = pacGame.update(ev, pc, bootPressed, now);
        if (res == RES_GAME_OVER) enterGameOver(GAME_PAC, pacGame.score, (uint16_t)pacGame.stage);
        else if (res == RES_EXIT_MENU) enterMenu();
    } else if (appMode == MODE_GENIUS) {
        GameResult res = geniusGame.update(ev, pc, bootPressed, now);
        if (res == RES_GAME_OVER) enterGameOver(GAME_GENIUS, geniusGame.score, (uint16_t)geniusGame.maxLevelReached);
        else if (res == RES_EXIT_MENU) enterMenu();
    } else if (appMode == MODE_RPG) {
        GameResult res = rpgGame.update(ev, pc, bootPressed, now);
        if (res == RES_EXIT_MENU) enterMenu();
    } else if (appMode == MODE_STARS) {
        updateStarsGame(ev, pc, bootPressed, now);
    } else if (appMode == MODE_CHESS) {
        GameResult res = chessGame.update(ev, pc, bootPressed, now);
        if (res == RES_EXIT_MENU) enterMenu();
    } else if (appMode == MODE_CHECKERS) {
        GameResult res = checkersGame.update(ev, pc, bootPressed, now);
        if (res == RES_EXIT_MENU) enterMenu();
    } else if (appMode == MODE_GAMEOVER) {
        handleGameOver(ev, pc, bootPressed);
    } else if (appMode == MODE_RANKING) {
        handleRanking(ev, pc, bootPressed);
    } else {
        // Modes with Buddy Top Bar & Bottom Dock (BUDDY, MENU, VELHA, ORACLE, ABAJUR)
        if (bootPressed) {
            speechActive = false;
            if (appMode != MODE_BUDDY) enterBuddyFace();
            else {
                addLove(2);
                setMood(MOOD_JUMP, 1500);
                showToast("Uhuuu!", 1300);
                spawnHeartBurst(120, CANVAS_Y + 95, 8);
                sendSfx("POWER");
            }
        }

        // 2-Button Dock tap check
        if (ev.tapped && ev.tapY >= DOCK_Y - 4) {
            int btn = (ev.tapX < 120) ? 0 : 1;
            handleDockButton(btn, now);
        } else if (appMode == MODE_CARE) {
            if (pc.cmd == KEY_ESC) { enterBuddyFace(); }
            else if (pc.cmd == KEY_LEFT || pc.cmd == KEY_RIGHT) { careSel = (careSel % 2 == 0) ? careSel + 1 : careSel - 1; sendSfx("CLICK"); }
            else if (pc.cmd == KEY_UP)   { careSel = (careSel + 4) % 6; sendSfx("CLICK"); }
            else if (pc.cmd == KEY_DOWN) { careSel = (careSel + 2) % 6; sendSfx("CLICK"); }
            else if (pc.cmd == KEY_OK)   { launchCareIndex(careSel); }
            else if (pc.cmd == KEY_1)    { launchCareIndex(0); }
            else if (pc.cmd == KEY_2)    { launchCareIndex(1); }
            else if (pc.cmd == KEY_3)    { launchCareIndex(2); }
            else if (pc.cmd == KEY_4)    { launchCareIndex(3); }

            if (ev.tapped && ev.tapY >= 40 && ev.tapY < DOCK_Y - 2) {
                int col = constrain((ev.tapX - 6) / 116, 0, 1);
                int row = constrain((ev.tapY - 42) / 71, 0, 2);
                launchCareIndex(row * 2 + col);
            }
        } else if (appMode == MODE_MENU) {
            if (pc.cmd == KEY_ESC) { enterBuddyFace(); }
            else if (pc.cmd == KEY_1) { launchMenuIndex(0); }
            else if (pc.cmd == KEY_2) { launchMenuIndex(1); }
            else if (pc.cmd == KEY_3) { launchMenuIndex(2); }
            else if (pc.cmd == KEY_4) { launchMenuIndex(3); }
            else if (pc.cmd == KEY_UP || pc.cmd == KEY_LEFT) {
                menuSel = (menuSel + NUM_MENU_ITEMS - 1) % NUM_MENU_ITEMS;
                menuTargetScrollY = constrain((float)(menuSel * MENU_ITEM_PITCH - 78), 0.0f, (float)MENU_MAX_SCROLL);
                sendSfx("CLICK");
            } else if (pc.cmd == KEY_DOWN || pc.cmd == KEY_RIGHT) {
                menuSel = (menuSel + 1) % NUM_MENU_ITEMS;
                menuTargetScrollY = constrain((float)(menuSel * MENU_ITEM_PITCH - 78), 0.0f, (float)MENU_MAX_SCROLL);
                sendSfx("CLICK");
            } else if (pc.cmd == KEY_OK) {
                launchMenuIndex(menuSel);
            }

            // Touch vertical drag scrolling + tap-to-open!
            if (ev.touching && ev.y >= 42 && ev.y < DOCK_Y - 2) {
                menuDragLastMs = now;
                if (!menuDragging) {
                    menuDragging = true;
                    menuDragStartY = menuDragLastY = ev.y;
                    menuDragDist = 0;
                } else {
                    int dy = ev.y - menuDragLastY;
                    if (abs(dy) >= 2 && abs(dy) <= 48) {
                        menuDragDist += abs(dy);
                        menuScrollY = constrain(menuScrollY - (float)dy, 0.0f, (float)MENU_MAX_SCROLL);
                        menuTargetScrollY = menuScrollY;
                        menuDragLastY = ev.y;
                    }
                }
            } else if (menuDragging && (now - menuDragLastMs >= 70)) {
                if (menuDragDist < 14) {
                    int contentY = (menuDragStartY - MENU_VIEW_Y) + (int)menuScrollY;
                    int idx = contentY / MENU_ITEM_PITCH;
                    if (contentY >= 0 && idx >= 0 && idx < NUM_MENU_ITEMS) {
                        launchMenuIndex(idx);
                    }
                }
                menuDragging = false;
            }
        } else if (appMode == MODE_VELHA) {
            if (tttBuddyTurn && tttWinner == 0 && now >= tttBuddyThinkMs) {
                makeBuddyTttMove();
                tttBuddyTurn = false;
                tttWinner = checkTttWinner();
                if (tttWinner == 2) {
                    tttWinsBuddy++;
                    spawnSparkleBurst(120, CANVAS_Y + 110, 8, C_MINT);
                    sendSfx("DIE");
                    broadcastCurrentState();
                } else if (tttWinner == 3) {
                    sendSfx("PAUSE");
                } else {
                    sendSfx("CLICK");
                }
            }
            if (pc.cmd == KEY_ESC) enterMenu();
            else if (tttWinner != 0 && pc.cmd == KEY_OK) startVelhaGame();
            else if (tttWinner == 0) {
                if (pc.cmd == KEY_LEFT)  { tttCursor = (tttCursor / 3) * 3 + ((tttCursor % 3 + 2) % 3); sendSfx("CLICK"); }
                if (pc.cmd == KEY_RIGHT) { tttCursor = (tttCursor / 3) * 3 + ((tttCursor % 3 + 1) % 3); sendSfx("CLICK"); }
                if (pc.cmd == KEY_UP)    { tttCursor = (tttCursor + 6) % 9; sendSfx("CLICK"); }
                if (pc.cmd == KEY_DOWN)  { tttCursor = (tttCursor + 3) % 9; sendSfx("CLICK"); }
                if (pc.cmd == KEY_OK)    { placeVelhaMove(tttCursor, now); }
            }
            if (ev.tapped && ev.tapY >= CANVAS_Y && ev.tapY < DOCK_Y) {
                if (tttWinner != 0) startVelhaGame();
                else if (ev.tapX >= 30 && ev.tapX < 210 && ev.tapY >= CANVAS_Y + 34 && ev.tapY < CANVAS_Y + 214) {
                    int col = (ev.tapX - 30) / 60;
                    int row = (ev.tapY - (CANVAS_Y + 34)) / 60;
                    tttCursor = row * 3 + col;
                    placeVelhaMove(tttCursor, now);
                }
            }
        } else if (appMode == MODE_ORACLE) {
            if (pc.cmd == KEY_ESC) enterMenu();
            else if (pc.cmd == KEY_OK) triggerOracleConsult(now);
            if (ev.tapped && ev.tapY >= CANVAS_Y && ev.tapY < DOCK_Y) triggerOracleConsult(now);
        } else if (appMode == MODE_ABAJUR) {
            if (pc.cmd == KEY_ESC) enterMenu();
            else if (pc.cmd == KEY_OK || pc.cmd == KEY_RIGHT) { nightPalette = (nightPalette + 1) % 4; sendSfx("CLICK"); }
            else if (pc.cmd == KEY_LEFT) { nightPalette = (nightPalette + 3) % 4; sendSfx("CLICK"); }
            if (ev.tapped && ev.tapY >= CANVAS_Y && ev.tapY < DOCK_Y) { nightPalette = (nightPalette + 1) % 4; sendSfx("CLICK"); }
        } else if (appMode == MODE_BUDDY) {
            // Keyboard shortcuts from Buddy Face!
            if (pc.cmd == KEY_OK)    enterMenu();
            else if (pc.cmd == KEY_1) launchMenuIndex(0);
            else if (pc.cmd == KEY_2) launchMenuIndex(1);
            else if (pc.cmd == KEY_3) launchMenuIndex(2);
            else if (pc.cmd == KEY_4) launchMenuIndex(3);

            // Buddy Face rich gesture recognizer
            if (ev.touching && ev.y >= CANVAS_Y && ev.y < DOCK_Y - 4) {
                int tx = ev.x;
                int cy = ev.y - CANVAS_Y;
                lastRawTouchMs = now;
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
                        showToast("Fiquei tontinha!", 2000);
                        spawnSparkleBurst(120, CANVAS_Y + 70, 8, C_GOLD);
                        sendSfx("SHRINK");
                    } else if (!strokeConsumed && mood != MOOD_SLEEP && !speechActive &&
                               (now - strokeStartMs) >= 460 && strokeDist < 28) {
                        strokeConsumed = true;
                        addLove(2);
                        setMood(MOOD_SHY, 2200);
                        showToast("Que vergonha! >///<", 1800);
                        spawnHeartBurst(tx, CANVAS_Y + cy, 5);
                        sendSfx("CLICK");
                    }
                }
            } else if (strokeActive && (now - lastRawTouchMs >= 65)) {
                finishFaceStroke(now);
                strokeActive = false;
                strokeConsumed = false;
            }
        }
    }

    // 5. Buddy Background Timers & Persistence
    if (speechActive && now >= speechUntilMs) speechActive = false;
    if (pressedBtn >= 0 && now >= pressedBtnUntilMs) pressedBtn = -1;

    if (moodUntilMs > 0 && now >= moodUntilMs) {
        moodUntilMs = 0;
        if (mood == MOOD_EATING) { setMood(MOOD_STARRY, 1600); spawnHeartBurst(120, CANVAS_Y + 100, 6); }
        else if (mood == MOOD_DIZZY) setMood(MOOD_GIGGLE, 1100);
        else mood = (hunger <= 20) ? MOOD_HUNGRY : MOOD_IDLE;
    }

    if (mood == MOOD_EATING && eatStep == 0) {
        foodY += 3.2f;
        if (foodY >= 146.0f) { eatStep = 1; spawnSparkleBurst(120, CANVAS_Y + 146, 8, C_PINK); }
    }

    if (appMode == MODE_BUDDY && mood == MOOD_IDLE && !speechActive && (now - lastInteractionMs > 90000)) {
        setMood(MOOD_SLEEP, 0);
    }

    if (now - lastHungerMs >= 35000) {
        lastHungerMs = now;
        if (hunger > 10 && mood != MOOD_SLEEP) {
            hunger -= 2;
            if (hunger <= 20 && mood == MOOD_IDLE) mood = MOOD_HUNGRY;
        }
    }

    if (appMode == MODE_BUDDY && mood == MOOD_SLEEP && (now - lastZzzMs >= 1100)) {
        lastZzzMs = now;
        spawnParticle(2, 185, CANVAS_Y + 78, 0.35f, -1.1f, THEMES[themeIdx].eyeInner, random(4, 8), 42);
    }

    if (appMode == MODE_BUDDY && mood == MOOD_BATH && (now - lastZzzMs >= 260)) {
        lastZzzMs = now;
        spawnParticle(4, random(24, 216), CANVAS_Y + 210, (float)random(-5, 6) * 0.1f, -1.5f - (float)random(0, 10) * 0.1f,
                      (random(0, 2) == 0) ? C_CYAN : C_WHITE, random(4, 10), random(30, 48));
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
        if (!ev.touching && now >= nextGazeMs) {
            nextGazeMs = now + random(1800, 3800);
            int r = random(0, 5);
            if (r == 0)      { targetEyeX = 0; targetEyeY = 0; }
            else if (r == 1) { targetEyeX = -9; targetEyeY = -2; }
            else if (r == 2) { targetEyeX = 9; targetEyeY = -2; }
            else if (r == 3) { targetEyeX = 0; targetEyeY = -7; }
            else             { targetEyeX = random(-7, 8); targetEyeY = 5; }
        }
    }

    eyeX += (targetEyeX - eyeX) * 0.22f;
    eyeY += (targetEyeY - eyeY) * 0.22f;

    if (prefsDirty && (now - lastPrefsSaveMs >= 2500)) {
        prefsDirty = false;
        lastPrefsSaveMs = now;
        prefs.putUChar("theme", themeIdx);
        prefs.putUChar("acc", accIdx);
        prefs.putUChar("style", buddyStyle);
        prefs.putUInt("love", lovePoints);
        prefs.putUInt("best", bestStarScore);
        prefs.putUInt("bestMem", bestMemScore);
    }

    // 6. Render Smooth ~33 FPS Full-Screen PSRAM Framebuffer
    if (now - lastFrameMs >= 30) {
        lastFrameMs = now;
        if (appMode == MODE_BUDDY)         { renderBuddyFrame(*fb, now); updateBuddyRgbLed(now); }
        else if (appMode == MODE_CARE)     { renderCareFrame(*fb, now);  updateBuddyRgbLed(now); }
        else if (appMode == MODE_MENU)     { renderMenuFrame(*fb, now);  updateBuddyRgbLed(now); }
        else if (appMode == MODE_SNAKE)    { snakeGame.render(*fb, now); }
        else if (appMode == MODE_PAC)      { pacGame.render(*fb, now); }
        else if (appMode == MODE_GENIUS)   { geniusGame.render(*fb, now); }
        else if (appMode == MODE_RPG)      { rpgGame.render(*fb, now); }
        else if (appMode == MODE_STARS)    { renderStarsFrame(*fb, now); }
        else if (appMode == MODE_CHESS)    { chessGame.render(*fb, now); }
        else if (appMode == MODE_CHECKERS) { checkersGame.render(*fb, now); }
        else if (appMode == MODE_VELHA)    { renderVelhaFrame(*fb, now); }
        else if (appMode == MODE_ORACLE)   { renderOracleFrame(*fb, now); }
        else if (appMode == MODE_ABAJUR)   { renderAbajurFrame(*fb, now); }
        else if (appMode == MODE_GAMEOVER) { renderGameOver(*fb, now); }
        else if (appMode == MODE_RANKING)  { renderRanking(*fb, now); }
        presentFull();
    }
}
