#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include "arcade_hw.h"
#include "game_snake.h" // for GameResult

// =========================================================================
// REINO DA BUDDY — Retro 16-Bit Fantasy RPG for ESP32-S3 (240x320)
// 4 Interconnected Zones, Turn-Based Battles, Level/EXP, Shop, Boss & NVS Save
// =========================================================================

// Tile legend (15 cols x 14 rows = 240 x 224 px, plus 24px HUD + 32px msg + 40px D-Pad = 320px):
// '.' Grass / path    '#' Tree / wall     '~' Water / lava    'F' Healing Fountain
// 'S' Village Shop    'C' Treasure Chest  'B' Boss Dragon     '=' Bridge / Carpet
// 'H' House roof      'D' Door / Portal
static constexpr int RPG_W = 15;
static constexpr int RPG_H = 14;
static constexpr int RPG_MAP_Y = 24;

static constexpr const char* RPG_ZONES[4][RPG_H] = {
    // Zone 0: VILA MAGICA (Safe zone! Right -> Floresta, Down -> Caverna)
    {
        "###############",
        "#HH#.......#HH#",
        "#HH#..===..#HH#",
        "#..#..=F=..#..#",
        "#.....===.....#",
        "#..C.......S..#",
        "#.............=",
        "#.............=",
        "#..~~~...~~~..#",
        "#..~~~...~~~..#",
        "#.............#",
        "#......=......#",
        "#......=......#",
        "#######=#######"
    },
    // Zone 1: FLORESTA ENCANTADA (Left -> Vila, Down -> Castelo)
    {
        "###############",
        "#...#.....#..C#",
        "#.#.#.###.#.#.#",
        "#.#.........#.#",
        "#.##.~~~.##.#.#",
        "#....~~~......#",
        "=....===......#",
        "=.............#",
        "#.##.###.###..#",
        "#..C.......#..#",
        "#.##.###.#.#..#",
        "#........#....#",
        "#......=......#",
        "#######=#######"
    },
    // Zone 2: CAVERNA DE CRISTAL (Up -> Vila, Right -> Castelo)
    {
        "#######=#######",
        "#......=......#",
        "#.##.#####.##.#",
        "#.#C.......#..#",
        "#.#..~~~~~.#..#",
        "#....~~~~~....#",
        "#.##.=====.##.=",
        "#.............=",
        "#.##.##.##.##.#",
        "#....##....#C.#",
        "#.##.##.##.#..#",
        "#.............#",
        "#..~~~...~~~..#",
        "###############"
    },
    // Zone 3: CASTELO DO DRAGAO (Up -> Floresta, Left -> Caverna)
    {
        "#######=#######",
        "#..C...=...C..#",
        "#.##...=...##.#",
        "#......=......#",
        "#.##.=====.##.#",
        "#....==B==....#",
        "=....=====....#",
        "=......=......#",
        "#.##...=...##.#",
        "#......=......#",
        "#..~~~===~~~..#",
        "#..~~~===~~~..#",
        "#.............#",
        "###############"
    }
};

static constexpr const char* RPG_ZONE_NAMES[4] = {
    "Vila Magica", "Floresta", "Caverna", "Castelo"
};

static constexpr const char* RPG_WEAPONS[4] = {
    "Graveto", "Esp.Ferro", "Esp.Cristal", "Esp.Estelar"
};
static constexpr uint8_t RPG_WPN_ATK[4] = { 4, 9, 16, 26 };

static constexpr const char* RPG_ARMORS[3] = {
    "Tunica", "Cota Malha", "Armad.Ouro"
};
static constexpr uint8_t RPG_ARM_DEF[3] = { 2, 6, 13 };

struct RpgMonster {
    const char* name;
    uint16_t maxHp;
    uint8_t atk;
    uint8_t def;
    uint16_t expReward;
    uint16_t goldReward;
    uint16_t col;
    uint8_t spriteId; // 0=Slime, 1=Bat, 2=Goblin, 3=Golem, 4=Dragon Boss
};

static constexpr RpgMonster RPG_MONSTERS[5] = {
    { "Slime Azul",      22,  6, 1, 14, 12, C_CYAN,    0 },
    { "Morcego Sombrio", 30,  9, 2, 22, 18, C_LILAC,   1 },
    { "Goblin Guerreiro",44, 13, 4, 34, 28, C_GREEN,   2 },
    { "Golem de Cristal",62, 17, 7, 52, 42, C_MAGENTA, 3 },
    { "DRAGAO SOMBRIO", 140, 24, 9,180,150, C_RED,     4 }
};

class RpgGame {
public:
    // Phases: 0=explore, 1=battle, 2=shop, 3=pause/status, 4=victory, 5=defeat
    uint8_t phase = 0;

    // Player stats (persisted in NVS "rpg_mc")
    uint8_t  zone = 0;
    int8_t   px = 7, py = 6;
    Dir      facing = DIR_DOWN;
    uint8_t  level = 1;
    uint16_t exp = 0;
    uint16_t hp = 36, maxHp = 36;
    uint16_t mp = 14, maxMp = 14;
    uint16_t gold = 20;
    uint8_t  potions = 2;
    uint8_t  weapon = 0;
    uint8_t  armor = 0;
    uint16_t chestMask = 0; // bitmask of opened chests (up to 8 chests)
    bool     bossDefeated = false;

    // Exploration message & encounter step counter
    char msg[40] = "Bem-vinda ao Reino da Buddy!";
    unsigned long msgUntilMs = 0;
    int stepsSinceBattle = 0;
    unsigned long lastMoveMs = 0;
    Dir lastPressedDir = DIR_NONE;
    unsigned long lastPressedUntilMs = 0;

    // Battle state
    uint8_t enemyId = 0;
    int16_t enemyHp = 20;
    int16_t enemyMaxHp = 20;
    int battleSel = 0; // 0=Atacar, 1=Magia, 2=Pocao, 3=Fugir
    bool enemyTurnPending = false;
    unsigned long enemyActMs = 0;
    int enemyShake = 0;
    char battleLog[40] = "";

    // Shop / Pause cursors
    int shopSel = 0;
    int pauseSel = 0;

    Preferences rpgPrefs;
    bool prefsLoaded = false;

    void start() {
        if (!prefsLoaded) {
            rpgPrefs.begin("rpg_mc", false);
            prefsLoaded = true;
        }
        loadSave();
        phase = 0;
        clearEffects();
        showMsg("Explore o Reino! Pegue baus!", 3200);
        sendSfx("START");
        sendStateTelemetry("RPG", (uint32_t)level, gold);
        ledFx.flash(18, 36, 28, 220);
    }

    void newGame() {
        zone = 0; px = 7; py = 6; facing = DIR_DOWN;
        level = 1; exp = 0;
        maxHp = 36; hp = 36;
        maxMp = 14; mp = 14;
        gold = 20; potions = 2;
        weapon = 0; armor = 0;
        chestMask = 0;
        bossDefeated = false;
        stepsSinceBattle = 0;
        phase = 0;
        saveProgress();
        showMsg("Nova aventura comecou!", 2800);
        sendSfx("START");
        sendStateTelemetry("RPG", (uint32_t)level, gold);
    }

    GameResult update(const TouchEvent& ev, const PcInput& pc, bool bootPressed, unsigned long now) {
        if (bootPressed) {
            if (phase == 3) { phase = 0; sendSfx("CLICK"); return RES_PLAYING; }
            if (phase == 0) { phase = 3; pauseSel = 0; sendSfx("PAUSE"); return RES_PLAYING; }
            if (phase == 2) { phase = 0; sendSfx("CLICK"); return RES_PLAYING; }
        }

        if (lastPressedDir != DIR_NONE && now >= lastPressedUntilMs) {
            lastPressedDir = DIR_NONE;
        }

        // Phase 3: Pause & Hero Status Sheet
        if (phase == 3) {
            if (pc.cmd == KEY_ESC || pc.cmd == KEY_PAUSE) { phase = 0; sendSfx("CLICK"); return RES_PLAYING; }
            if (pc.cmd == KEY_UP)   { pauseSel = (pauseSel + 2) % 3; sendSfx("CLICK"); }
            if (pc.cmd == KEY_DOWN) { pauseSel = (pauseSel + 1) % 3; sendSfx("CLICK"); }
            if (pc.cmd == KEY_OK) {
                if (pauseSel == 0) { phase = 0; sendSfx("CLICK"); }
                else if (pauseSel == 1) { newGame(); }
                else { saveProgress(); sendSfx("CLICK"); return RES_EXIT_MENU; }
                return RES_PLAYING;
            }
            if (ev.tapped) {
                if (ev.tapX >= 36 && ev.tapX <= 204 && ev.tapY >= 174 && ev.tapY <= 206) { phase = 0; sendSfx("CLICK"); }
                else if (ev.tapX >= 36 && ev.tapX <= 204 && ev.tapY >= 214 && ev.tapY <= 246) { newGame(); }
                else if (ev.tapX >= 36 && ev.tapX <= 204 && ev.tapY >= 254 && ev.tapY <= 286) { saveProgress(); sendSfx("CLICK"); return RES_EXIT_MENU; }
            }
            return RES_PLAYING;
        }

        // Phase 2: Village Shop
        if (phase == 2) {
            if (pc.cmd == KEY_ESC) { phase = 0; sendSfx("CLICK"); return RES_PLAYING; }
            if (pc.cmd == KEY_UP)   { shopSel = (shopSel + 3) % 4; sendSfx("CLICK"); }
            if (pc.cmd == KEY_DOWN) { shopSel = (shopSel + 1) % 4; sendSfx("CLICK"); }
            if (pc.cmd == KEY_1) buyShopItem(0);
            if (pc.cmd == KEY_2) buyShopItem(1);
            if (pc.cmd == KEY_3) buyShopItem(2);
            if (pc.cmd == KEY_4) { phase = 0; sendSfx("CLICK"); }
            if (pc.cmd == KEY_OK) {
                if (shopSel == 3) { phase = 0; sendSfx("CLICK"); }
                else buyShopItem(shopSel);
            }
            if (ev.tapped) {
                if (ev.tapX >= 22 && ev.tapX <= 218) {
                    if (ev.tapY >= 86 && ev.tapY <= 126)       buyShopItem(0);
                    else if (ev.tapY >= 134 && ev.tapY <= 174) buyShopItem(1);
                    else if (ev.tapY >= 182 && ev.tapY <= 222) buyShopItem(2);
                    else if (ev.tapY >= 242 && ev.tapY <= 282) { phase = 0; sendSfx("CLICK"); }
                }
            }
            return RES_PLAYING;
        }

        // Phase 4 (Victory) & Phase 5 (Defeat)
        if (phase == 4 || phase == 5) {
            if (pc.cmd == KEY_OK || ev.tapped) {
                if (phase == 5) {
                    // Respawn in Village with full HP!
                    zone = 0; px = 7; py = 6;
                    hp = maxHp; mp = maxMp;
                    phase = 0;
                    saveProgress();
                    showMsg("Recuperada na Fonte da Vila!", 2600);
                    sendSfx("BONUS");
                } else {
                    phase = 0;
                    showMsg("Heroina do Reino! Continue explorando!", 2800);
                    sendSfx("CLICK");
                }
                sendStateTelemetry("RPG", (uint32_t)level, gold);
            } else if (pc.cmd == KEY_ESC) {
                saveProgress();
                return RES_EXIT_MENU;
            }
            return RES_PLAYING;
        }

        // Phase 1: Turn-Based Battle
        if (phase == 1) {
            if (enemyTurnPending) {
                if (now >= enemyActMs) {
                    enemyTurnPending = false;
                    runEnemyTurn(now);
                }
                return RES_PLAYING;
            }
            if (pc.cmd == KEY_1) executeBattleAction(0, now);
            else if (pc.cmd == KEY_2) executeBattleAction(1, now);
            else if (pc.cmd == KEY_3) executeBattleAction(2, now);
            else if (pc.cmd == KEY_4 || pc.cmd == KEY_ESC) executeBattleAction(3, now);
            else if (pc.cmd == KEY_LEFT || pc.cmd == KEY_RIGHT) { battleSel = (battleSel % 2 == 0) ? battleSel + 1 : battleSel - 1; sendSfx("CLICK"); }
            else if (pc.cmd == KEY_UP || pc.cmd == KEY_DOWN)    { battleSel = (battleSel + 2) % 4; sendSfx("CLICK"); }
            else if (pc.cmd == KEY_OK) executeBattleAction(battleSel, now);

            if (ev.tapped && ev.tapY >= 214 && ev.tapY <= 314) {
                int col = (ev.tapX < 120) ? 0 : 1;
                int row = (ev.tapY < 264) ? 0 : 1;
                executeBattleAction(row * 2 + col, now);
            }
            return RES_PLAYING;
        }

        // Phase 0: World Exploration
        if (pc.cmd == KEY_PAUSE || pc.cmd == KEY_ESC) {
            phase = 3; pauseSel = 0; sendSfx("PAUSE"); return RES_PLAYING;
        }
        if (ev.tapped && ev.tapY < RPG_MAP_Y && ev.tapX >= 204) {
            phase = 3; pauseSel = 0; sendSfx("PAUSE"); return RES_PLAYING;
        }

        Dir moveDir = keyToDir(pc.cmd);
        if (ev.swipeDir != DIR_NONE && ev.y < BAR_Y) {
            moveDir = ev.swipeDir;
        }
        if (ev.tapped && ev.tapY >= BAR_Y - 2) {
            bool hitMenu = false;
            Dir d = checkBottomDpadHit(ev.tapX, ev.tapY, hitMenu);
            if (hitMenu) { phase = 3; pauseSel = 0; sendSfx("PAUSE"); return RES_PLAYING; }
            if (d != DIR_NONE) moveDir = d;
        }

        if (moveDir != DIR_NONE && (now - lastMoveMs >= 135)) {
            lastMoveMs = now;
            lastPressedDir = moveDir;
            lastPressedUntilMs = now + 160;
            tryMovePlayer(moveDir, now);
        }

        return RES_PLAYING;
    }

    void render(GFXcanvas16& c, unsigned long now) {
        if (phase == 1) { renderBattle(c, now); return; }
        if (phase == 2) { renderShop(c, now);   return; }
        if (phase == 3) { renderPause(c, now);  return; }
        if (phase == 4 || phase == 5) { renderEnding(c, now); return; }

        // Exploration Screen (0..23 HUD, 24..247 Map 15x14, 248..279 Msg Bar, 280..319 D-Pad)
        c.fillRect(0, 0, SCREEN_W, RPG_MAP_Y, C_BG_DARK);
        c.setTextSize(1);
        c.setTextColor(C_GOLD);
        c.setCursor(4, 4);
        c.printf("Nv%u", level);

        c.setTextColor(C_RED);
        c.setCursor(32, 4);
        c.printf("HP%u/%u", hp, maxHp);

        c.setTextColor(C_CYAN);
        c.setCursor(92, 4);
        c.printf("MP%u", mp);

        c.setTextColor(C_YELLOW);
        c.setCursor(130, 4);
        c.printf("%uG", gold);

        if (isPcConnected(now)) {
            c.fillRoundRect(186, 4, 20, 14, 3, C_DARKGREEN);
            c.setTextColor(C_LIME);
            c.setCursor(190, 7);
            c.print("PC");
        }
        c.fillRoundRect(212, 3, 24, 18, 4, C_PANEL);
        c.drawRoundRect(212, 3, 24, 18, 4, C_MINT);
        c.fillRect(219, 7, 3, 10, C_WHITE);
        c.fillRect(225, 7, 3, 10, C_WHITE);
        c.drawFastHLine(0, RPG_MAP_Y - 1, SCREEN_W, C_MINT);

        // Render 15x14 Tile Map
        uint16_t floorCol = (zone == 0) ? rgb565(34, 92, 44)
                          : (zone == 1) ? rgb565(22, 68, 36)
                          : (zone == 2) ? rgb565(36, 26, 56)
                          : rgb565(46, 24, 34);
        uint16_t wallCol  = (zone == 0) ? rgb565(18, 60, 26)
                          : (zone == 1) ? rgb565(12, 44, 22)
                          : (zone == 2) ? rgb565(74, 48, 118)
                          : rgb565(78, 36, 44);
        uint16_t waterCol = (zone == 3) ? C_ORANGE : C_BLUE;

        for (int r = 0; r < RPG_H; ++r) {
            for (int col = 0; col < RPG_W; ++col) {
                int x = col * TILE_SZ;
                int y = RPG_MAP_Y + r * TILE_SZ;
                char ch = RPG_ZONES[zone][r][col];
                c.fillRect(x, y, TILE_SZ, TILE_SZ, floorCol);

                if (ch == '#') {
                    c.fillRoundRect(x + 1, y + 1, 14, 14, 3, wallCol);
                    if (zone <= 1) c.fillCircle(x + 8, y + 7, 5, rgb565(34, 115, 48));
                    else if (zone == 2) c.drawLine(x + 4, y + 12, x + 8, y + 3, C_LILAC);
                    else c.drawRect(x + 1, y + 1, 14, 14, rgb565(120, 58, 66));
                } else if (ch == '~') {
                    c.fillRect(x, y, TILE_SZ, TILE_SZ, waterCol);
                    int wave = ((now / 300 + col + r) % 2) * 3;
                    c.drawFastHLine(x + 2 + wave, y + 6, 6, (zone == 3) ? C_YELLOW : C_CYAN);
                } else if (ch == '=') {
                    c.fillRect(x, y, TILE_SZ, TILE_SZ, (zone == 3) ? rgb565(148, 28, 48) : rgb565(145, 108, 68));
                    c.drawFastHLine(x, y + 7, TILE_SZ, (zone == 3) ? C_GOLD : rgb565(110, 78, 44));
                } else if (ch == 'H') {
                    c.fillRect(x + 1, y + 2, 14, 13, rgb565(168, 52, 74));
                    c.fillTriangle(x, y + 6, x + 8, y, x + 15, y + 6, C_GOLD);
                    c.fillRect(x + 6, y + 9, 4, 5, C_CYAN);
                } else if (ch == 'F') {
                    // Glowing Healing Fountain!
                    c.fillCircle(x + 8, y + 8, 7, C_CYAN);
                    c.fillCircle(x + 8, y + 8, 4 + ((now / 260) % 2), C_WHITE);
                } else if (ch == 'S') {
                    // Village Shopkeeper!
                    c.fillRoundRect(x + 2, y + 2, 12, 12, 3, C_GOLD);
                    c.setTextSize(1); c.setTextColor(C_BG_DARK);
                    c.setCursor(x + 5, y + 5); c.print("$");
                } else if (ch == 'C') {
                    int cid = chestIndex(zone, r, col);
                    bool opened = (cid >= 0) && ((chestMask & (1 << cid)) != 0);
                    c.fillRoundRect(x + 2, y + 4, 12, 10, 2, opened ? C_GRAY : C_BROWN);
                    c.drawRoundRect(x + 2, y + 4, 12, 10, 2, opened ? C_SILVER : C_GOLD);
                    if (!opened) c.fillRect(x + 6, y + 7, 4, 3, C_GOLD);
                } else if (ch == 'B' && !bossDefeated) {
                    // Dragon Boss on throne!
                    c.fillCircle(x + 8, y + 8, 7, C_RED);
                    c.fillTriangle(x + 2, y + 3, x + 5, y + 1, x + 6, y + 6, C_GOLD);
                    c.fillTriangle(x + 14, y + 3, x + 11, y + 1, x + 10, y + 6, C_GOLD);
                    c.drawPixel(x + 5, y + 7, C_YELLOW);
                    c.drawPixel(x + 10, y + 7, C_YELLOW);
                }
            }
        }

        // Draw Buddy Heroine Sprite!
        {
            int hx = px * TILE_SZ + 8;
            int hy = RPG_MAP_Y + py * TILE_SZ + 8;
            c.fillCircle(hx, hy - 1, 6, C_PINK);
            c.drawCircle(hx, hy - 1, 6, C_WHITE);
            // Cute cat ears on hero!
            c.fillTriangle(hx - 6, hy - 4, hx - 4, hy - 9, hx - 1, hy - 5, C_HOTPINK);
            c.fillTriangle(hx + 6, hy - 4, hx + 4, hy - 9, hx + 1, hy - 5, C_HOTPINK);
            // Eyes
            c.drawPixel(hx - 2, hy - 1, C_BG_DARK);
            c.drawPixel(hx + 2, hy - 1, C_BG_DARK);
            // Tiny golden sword at side!
            c.drawLine(hx + 6, hy + 4, hx + 8, hy - 4, C_GOLD);
        }

        updateAndDrawEffects(c);

        // Message & Zone bar (248..279)
        c.fillRect(0, 248, SCREEN_W, 32, C_PANEL);
        c.drawFastHLine(0, 248, SCREEN_W, C_CYAN);
        c.setTextSize(1);
        c.setTextColor(C_CYAN);
        c.setCursor(6, 252);
        c.printf("[%s] Poc:%u", RPG_ZONE_NAMES[zone], potions);
        c.setTextColor(C_WHITE);
        c.setCursor(6, 265);
        c.print((now < msgUntilMs) ? msg : "Ande p/ explorar ou MENU p/ status");

        drawBottomDpad(c, lastPressedDir, "STAT", C_MINT);
        ledFx.update(now, (zone == 3) ? 34 : 12, (zone <= 1) ? 30 : 12, (zone == 2) ? 36 : 16, false);
    }

private:
    void showMsg(const char* txt, unsigned long dur = 2400) {
        snprintf(msg, sizeof(msg), "%.38s", txt);
        msgUntilMs = millis() + dur;
    }

    int chestIndex(uint8_t z, int r, int c) const {
        if (z == 0 && r == 5 && c == 3)  return 0; // Vila: +30G
        if (z == 1 && r == 1 && c == 13) return 1; // Floresta 1: Espada Ferro
        if (z == 1 && r == 9 && c == 3)  return 2; // Floresta 2: +2 Pocoes
        if (z == 2 && r == 3 && c == 3)  return 3; // Caverna 1: Cota Malha
        if (z == 2 && r == 9 && c == 13) return 4; // Caverna 2: Espada Cristal
        if (z == 3 && r == 1 && c == 3)  return 5; // Castelo 1: Armadura Ouro
        if (z == 3 && r == 1 && c == 11) return 6; // Castelo 2: Espada Estelar
        return -1;
    }

    void loadSave() {
        level        = max((uint8_t)1, rpgPrefs.getUChar("lv", 1));
        exp          = rpgPrefs.getUShort("exp", 0);
        maxHp        = 30 + level * 6;
        maxMp        = 10 + level * 4;
        hp           = min(maxHp, (uint16_t)rpgPrefs.getUShort("hp", maxHp));
        if (hp == 0) hp = maxHp;
        mp           = min(maxMp, (uint16_t)rpgPrefs.getUShort("mp", maxMp));
        gold         = rpgPrefs.getUShort("gold", 20);
        potions      = rpgPrefs.getUChar("pot", 2);
        weapon       = min((uint8_t)3, rpgPrefs.getUChar("wpn", 0));
        armor        = min((uint8_t)2, rpgPrefs.getUChar("arm", 0));
        chestMask    = rpgPrefs.getUShort("ch", 0);
        bossDefeated = rpgPrefs.getBool("boss", false);
        zone         = rpgPrefs.getUChar("zn", 0) % 4;
        px           = constrain((int8_t)rpgPrefs.getChar("px", 7), (int8_t)1, (int8_t)(RPG_W - 2));
        py           = constrain((int8_t)rpgPrefs.getChar("py", 6), (int8_t)1, (int8_t)(RPG_H - 2));
    }

    void saveProgress() {
        if (!prefsLoaded) return;
        rpgPrefs.putUChar("lv", level);
        rpgPrefs.putUShort("exp", exp);
        rpgPrefs.putUShort("hp", hp);
        rpgPrefs.putUShort("mp", mp);
        rpgPrefs.putUShort("gold", gold);
        rpgPrefs.putUChar("pot", potions);
        rpgPrefs.putUChar("wpn", weapon);
        rpgPrefs.putUChar("arm", armor);
        rpgPrefs.putUShort("ch", chestMask);
        rpgPrefs.putBool("boss", bossDefeated);
        rpgPrefs.putUChar("zn", zone);
        rpgPrefs.putChar("px", px);
        rpgPrefs.putChar("py", py);
    }

    void tryMovePlayer(Dir d, unsigned long now) {
        facing = d;
        int nx = px + DIR_DX[d];
        int ny = py + DIR_DY[d];

        // Zone transitions across open borders!
        if (nx >= RPG_W) {
            if (zone == 0) { zone = 1; px = 1; saveProgress(); showMsg("Entrou na Floresta Encantada!"); sendSfx("CLICK"); return; }
            if (zone == 2) { zone = 3; px = 1; saveProgress(); showMsg("Castelo do Dragao! Cuidado!");   sendSfx("POWER"); return; }
            return;
        }
        if (nx < 0) {
            if (zone == 1) { zone = 0; px = RPG_W - 2; saveProgress(); showMsg("Voltou para a Vila Magica!"); sendSfx("CLICK"); return; }
            if (zone == 3) { zone = 2; px = RPG_W - 2; saveProgress(); showMsg("Entrou na Caverna de Cristal!"); sendSfx("CLICK"); return; }
            return;
        }
        if (ny >= RPG_H) {
            if (zone == 0) { zone = 2; py = 1; saveProgress(); showMsg("Entrou na Caverna de Cristal!"); sendSfx("CLICK"); return; }
            if (zone == 1) { zone = 3; py = 1; saveProgress(); showMsg("Castelo do Dragao! Cuidado!");   sendSfx("POWER"); return; }
            return;
        }
        if (ny < 0) {
            if (zone == 2) { zone = 0; py = RPG_H - 2; saveProgress(); showMsg("Voltou para a Vila Magica!"); sendSfx("CLICK"); return; }
            if (zone == 3) { zone = 1; py = RPG_H - 2; saveProgress(); showMsg("Entrou na Floresta Encantada!"); sendSfx("CLICK"); return; }
            return;
        }

        char tile = RPG_ZONES[zone][ny][nx];
        if (tile == '#' || tile == '~' || tile == 'H') return;

        // Special interactive tiles
        if (tile == 'F') {
            hp = maxHp; mp = maxMp;
            saveProgress();
            spawnSparks(nx * TILE_SZ + 8, RPG_MAP_Y + ny * TILE_SZ + 8, C_CYAN, 16, 2.8f);
            showMsg("Fonte Magica! HP e MP 100%!", 2600);
            sendSfx("BONUS");
            return;
        }
        if (tile == 'S') {
            phase = 2;
            shopSel = 0;
            sendSfx("CLICK");
            return;
        }
        if (tile == 'C') {
            openChest(zone, ny, nx);
            return;
        }
        if (tile == 'B' && !bossDefeated) {
            startBattle(4, now);
            return;
        }

        px = (int8_t)nx;
        py = (int8_t)ny;
        stepsSinceBattle++;

        // Random monster encounters outside the Village!
        if (zone > 0 && stepsSinceBattle >= 5 && random(0, 100) < 22) {
            stepsSinceBattle = 0;
            uint8_t mid = 0;
            if (zone == 1)      mid = (uint8_t)random(0, 2); // Slime / Morcego
            else if (zone == 2) mid = (uint8_t)random(1, 4); // Morcego / Goblin / Golem
            else                mid = (uint8_t)random(2, 4); // Goblin / Golem
            startBattle(mid, now);
        }
    }

    void openChest(uint8_t z, int r, int c) {
        int cid = chestIndex(z, r, c);
        if (cid < 0 || (chestMask & (1 << cid))) {
            showMsg("Este bau ja foi aberto!", 1600);
            sendSfx("CLICK");
            return;
        }
        chestMask |= (1 << cid);
        spawnSparks(c * TILE_SZ + 8, RPG_MAP_Y + r * TILE_SZ + 8, C_GOLD, 18, 3.0f);
        sendSfx("BONUS");
        if (cid == 0)      { gold += 35; showMsg("Bau: +35 Ouro!"); }
        else if (cid == 1) { if (weapon < 1) weapon = 1; showMsg("Achou: Espada de Ferro!"); }
        else if (cid == 2) { potions += 2; showMsg("Bau: +2 Pocoes de Cura!"); }
        else if (cid == 3) { if (armor < 1) armor = 1; showMsg("Achou: Cota de Malha!"); }
        else if (cid == 4) { if (weapon < 2) weapon = 2; showMsg("Achou: Espada de Cristal!"); }
        else if (cid == 5) { if (armor < 2) armor = 2; showMsg("Achou: Armadura de Ouro!"); }
        else if (cid == 6) { if (weapon < 3) weapon = 3; showMsg("Achou: ESPADA ESTELAR!"); sendSfx("RECORD"); }
        saveProgress();
        sendStateTelemetry("RPG", (uint32_t)level, gold);
    }

    void buyShopItem(int idx) {
        if (idx == 0) {
            if (gold >= 15) { gold -= 15; potions++; showMsg("Comprou +1 Pocao!"); sendSfx("BONUS"); saveProgress(); }
            else sendSfx("DIE");
        } else if (idx == 1) {
            if (weapon < 3 && gold >= 45) { gold -= 45; weapon++; showMsg("Espada melhorada!"); sendSfx("POWER"); saveProgress(); }
            else sendSfx("DIE");
        } else if (idx == 2) {
            if (armor < 2 && gold >= 40) { gold -= 40; armor++; showMsg("Armadura melhorada!"); sendSfx("POWER"); saveProgress(); }
            else sendSfx("DIE");
        }
        sendStateTelemetry("RPG", (uint32_t)level, gold);
    }

    // ===== Turn-Based Battle Engine =====
    void startBattle(uint8_t mid, unsigned long now) {
        enemyId = mid;
        enemyMaxHp = RPG_MONSTERS[mid].maxHp;
        enemyHp = enemyMaxHp;
        battleSel = 0;
        enemyTurnPending = false;
        enemyShake = 0;
        phase = 1;
        snprintf(battleLog, sizeof(battleLog), "%s apareceu!", RPG_MONSTERS[mid].name);
        sendSfx(mid == 4 ? "POWER" : "START");
        ledFx.flash(36, 6, 16, 260);
    }

    int playerAtk() const { return 5 + level * 2 + RPG_WPN_ATK[weapon]; }
    int playerDef() const { return 2 + level + RPG_ARM_DEF[armor]; }
    uint16_t expForNextLevel() const { return (uint16_t)(level * 30); }

    void executeBattleAction(int act, unsigned long now) {
        const RpgMonster& m = RPG_MONSTERS[enemyId];
        if (act == 0) {
            // Sword Attack
            bool crit = (random(0, 100) < 18);
            int dmg = max(2, playerAtk() - (int)m.def + (int)random(-2, 4));
            if (crit) dmg = (dmg * 3) / 2;
            enemyHp = max((int16_t)0, (int16_t)(enemyHp - dmg));
            enemyShake = 8;
            spawnSparks(120, 106, crit ? C_GOLD : C_CYAN, 14, 3.0f);
            snprintf(battleLog, sizeof(battleLog), crit ? "CRITICO! -%d HP!" : "Espada causou -%d HP!", dmg);
            sendSfx(crit ? "BONUS" : "EAT");
        } else if (act == 1) {
            // Star Magic (-4 MP)
            if (mp < 4) {
                snprintf(battleLog, sizeof(battleLog), "MP insuficiente! (precisa 4)");
                sendSfx("DIE");
                return;
            }
            mp -= 4;
            int dmg = max(8, (int)(playerAtk() * 1.55f) + (int)random(0, 6));
            enemyHp = max((int16_t)0, (int16_t)(enemyHp - dmg));
            enemyShake = 10;
            spawnSparks(120, 106, C_MAGENTA, 20, 3.4f);
            snprintf(battleLog, sizeof(battleLog), "Raio Estelar! -%d HP!", dmg);
            sendSfx("POWER");
        } else if (act == 2) {
            // Potion
            if (potions == 0) {
                snprintf(battleLog, sizeof(battleLog), "Sem pocoes!");
                sendSfx("DIE");
                return;
            }
            potions--;
            uint16_t heal = max((uint16_t)20, (uint16_t)(maxHp / 2));
            hp = min(maxHp, (uint16_t)(hp + heal));
            snprintf(battleLog, sizeof(battleLog), "Pocao! +%u HP!", heal);
            sendSfx("BONUS");
        } else {
            // Flee
            if (enemyId == 4) {
                snprintf(battleLog, sizeof(battleLog), "Nao da p/ fugir do Dragao!");
                sendSfx("DIE");
            } else if (random(0, 100) < 70) {
                phase = 0;
                showMsg("Escapou da batalha!", 1800);
                sendSfx("SHRINK");
                return;
            } else {
                snprintf(battleLog, sizeof(battleLog), "Nao conseguiu fugir!");
                sendSfx("PAUSE");
            }
        }

        // Check Enemy Defeated
        if (enemyHp <= 0) {
            gold += m.goldReward;
            exp  += m.expReward;
            bool leveled = false;
            while (level < 20 && exp >= expForNextLevel()) {
                exp -= expForNextLevel();
                level++;
                maxHp = 30 + level * 6;
                maxMp = 10 + level * 4;
                hp = maxHp; mp = maxMp;
                leveled = true;
            }
            if (enemyId == 4) {
                bossDefeated = true;
                phase = 4;
                saveProgress();
                sendSfx("CLEAR");
                ledFx.flash(40, 32, 8, 500);
                sendStateTelemetry("RPG", (uint32_t)level, gold);
                return;
            }
            saveProgress();
            phase = 0;
            if (leveled) {
                char lb[40];
                snprintf(lb, sizeof(lb), "SUBIU P/ NIVEL %u! HP/MP 100%%!", level);
                showMsg(lb, 3200);
                sendSfx("RECORD");
            } else {
                char wb[40];
                snprintf(wb, sizeof(wb), "Venceu! +%u EXP +%u Ouro!", m.expReward, m.goldReward);
                showMsg(wb, 2600);
                sendSfx("CLEAR");
            }
            sendStateTelemetry("RPG", (uint32_t)level, gold);
            return;
        }

        enemyTurnPending = true;
        enemyActMs = now + 520;
    }

    void runEnemyTurn(unsigned long now) {
        const RpgMonster& m = RPG_MONSTERS[enemyId];
        int dmg = max(1, (int)m.atk - (playerDef() / 2) + (int)random(-1, 3));
        if (dmg >= (int)hp) {
            hp = 0;
            phase = 5;
            shakeFrames = 10;
            sendSfx("DIE");
            ledFx.flash(45, 0, 0, 480);
        } else {
            hp -= (uint16_t)dmg;
            shakeFrames = 6;
            snprintf(battleLog, sizeof(battleLog), "%s atacou! -%d HP!", m.name, dmg);
            sendSfx("DIE");
            ledFx.flash(36, 4, 4, 220);
        }
    }

    // ===== Battle, Shop, Pause & Ending Renderers =====
    void drawMonsterSprite(GFXcanvas16& c, int cx, int cy, uint8_t id, uint16_t col, unsigned long now) {
        int bob = (int)(sinf(now * 0.006f) * 3.0f);
        cy += bob;
        if (id == 0) {
            // Cute Blue Slime
            c.fillCircle(cx, cy + 4, 24, col);
            c.fillRect(cx - 24, cy + 8, 49, 16, col);
            c.fillCircle(cx - 9, cy + 2, 4, C_WHITE);
            c.fillCircle(cx + 9, cy + 2, 4, C_WHITE);
            c.fillCircle(cx - 8, cy + 3, 2, C_BG_DARK);
            c.fillCircle(cx + 10, cy + 3, 2, C_BG_DARK);
            c.fillCircle(cx - 12, cy - 8, 4, C_WHITE);
        } else if (id == 1) {
            // Shadow Bat
            int flap = (int)(sinf(now * 0.016f) * 10.0f);
            c.fillTriangle(cx - 10, cy, cx - 38, cy - 12 + flap, cx - 22, cy + 12, col);
            c.fillTriangle(cx + 10, cy, cx + 38, cy - 12 + flap, cx + 22, cy + 12, col);
            c.fillCircle(cx, cy, 16, col);
            c.fillCircle(cx - 5, cy - 2, 3, C_YELLOW);
            c.fillCircle(cx + 5, cy - 2, 3, C_YELLOW);
        } else if (id == 2) {
            // Goblin Warrior
            c.fillTriangle(cx - 18, cy - 4, cx - 32, cy - 12, cx - 14, cy + 4, col);
            c.fillTriangle(cx + 18, cy - 4, cx + 32, cy - 12, cx + 14, cy + 4, col);
            c.fillCircle(cx, cy, 20, col);
            c.fillRect(cx - 12, cy + 14, 24, 14, C_BROWN);
            c.fillCircle(cx - 7, cy - 3, 4, C_RED);
            c.fillCircle(cx + 7, cy - 3, 4, C_RED);
            c.drawFastHLine(cx - 8, cy + 8, 16, C_WHITE);
        } else if (id == 3) {
            // Crystal Golem
            c.fillRoundRect(cx - 24, cy - 22, 48, 46, 8, col);
            c.drawRoundRect(cx - 24, cy - 22, 48, 46, 8, C_WHITE);
            c.fillRect(cx - 12, cy - 8, 8, 6, C_CYAN);
            c.fillRect(cx + 4,  cy - 8, 8, 6, C_CYAN);
            c.fillTriangle(cx, cy - 32, cx - 10, cy - 20, cx + 10, cy - 20, C_CYAN);
        } else {
            // Final Boss: Dark Dragon!
            int flap = (int)(sinf(now * 0.012f) * 8.0f);
            c.fillTriangle(cx - 18, cy, cx - 54, cy - 24 + flap, cx - 26, cy + 18, rgb565(150, 20, 40));
            c.fillTriangle(cx + 18, cy, cx + 54, cy - 24 + flap, cx + 26, cy + 18, rgb565(150, 20, 40));
            c.fillCircle(cx, cy, 26, C_RED);
            c.fillTriangle(cx - 18, cy - 18, cx - 28, cy - 34, cx - 6, cy - 20, C_GOLD);
            c.fillTriangle(cx + 18, cy - 18, cx + 28, cy - 34, cx + 6, cy - 20, C_GOLD);
            c.fillCircle(cx - 9, cy - 4, 5, C_YELLOW);
            c.fillCircle(cx + 9, cy - 4, 5, C_YELLOW);
            c.fillCircle(cx - 9, cy - 4, 2, C_BG_DARK);
            c.fillCircle(cx + 9, cy - 4, 2, C_BG_DARK);
            c.fillTriangle(cx - 8, cy + 12, cx - 4, cy + 18, cx, cy + 12, C_WHITE);
            c.fillTriangle(cx, cy + 12, cx + 4, cy + 18, cx + 8, cy + 12, C_WHITE);
        }
    }

    void renderBattle(GFXcanvas16& c, unsigned long now) {
        const RpgMonster& m = RPG_MONSTERS[enemyId];
        c.fillScreen(C_BG);

        int ox = 0, oy = 0;
        if (shakeFrames > 0) { ox = random(-3, 4); oy = random(-3, 4); shakeFrames--; }

        // Enemy Header & HP Bar
        c.fillRect(0, 0, SCREEN_W, 38, C_BG_DARK);
        drawCenteredText(c, m.name, 120, 5, 1, m.col);
        c.drawRoundRect(24, 19, 192, 12, 4, C_WHITE);
        int ew = (enemyMaxHp > 0) ? (enemyHp * 188) / enemyMaxHp : 0;
        if (ew > 0) c.fillRoundRect(26, 21, constrain(ew, 0, 188), 8, 3, C_RED);
        c.drawFastHLine(0, 37, SCREEN_W, m.col);

        // Monster Stage
        int ex = 120 + ox + (enemyShake > 0 ? random(-5, 6) : 0);
        if (enemyShake > 0) enemyShake--;
        drawMonsterSprite(c, ex, 102 + oy, m.spriteId, m.col, now);

        // Battle Log & Player Status Strip
        c.fillRoundRect(8, 152, 224, 24, 6, C_PANEL);
        c.drawRoundRect(8, 152, 224, 24, 6, C_CYAN);
        drawCenteredText(c, battleLog, 120, 160, 1, C_WHITE);

        c.fillRoundRect(8, 182, 224, 26, 6, C_BG_DARK);
        c.drawRoundRect(8, 182, 224, 26, 6, C_GOLD);
        c.setTextSize(1);
        c.setTextColor(C_GOLD);  c.setCursor(14, 191); c.printf("Nv.%u", level);
        c.setTextColor(C_GREEN); c.setCursor(52, 191); c.printf("HP:%u/%u", hp, maxHp);
        c.setTextColor(C_CYAN);  c.setCursor(124, 191); c.printf("MP:%u/%u", mp, maxMp);
        c.setTextColor(C_PINK);  c.setCursor(188, 191); c.printf("P:%u", potions);

        // 4 Battle Action Buttons (2x2 grid, y=216..314)
        char potLbl[16];
        snprintf(potLbl, sizeof(potLbl), "3.POCAO (%u)", potions);
        const char* actLbl[4] = { "1.ATACAR", "2.MAGIA -4", potLbl, "4.FUGIR" };
        uint16_t actCol[4]    = { C_RED, C_MAGENTA, C_GREEN, C_CYAN };

        for (int i = 0; i < 4; ++i) {
            int col = i % 2, row = i / 2;
            int bx = 8 + col * 116;
            int by = 216 + row * 50;
            bool sel = (battleSel == i);
            drawNeonButton(c, bx, by, 108, 44, actLbl[i], sel ? C_WHITE : actCol[i],
                           sel ? C_PANEL_HI : C_PANEL, actCol[i], 1);
        }

        updateAndDrawEffects(c);
        ledFx.update(now, 32, 6, 14, false);
    }

    void renderShop(GFXcanvas16& c, unsigned long now) {
        c.fillScreen(C_BG);
        drawCenteredText(c, "LOJA DA VILA", 120, 14, 2, C_GOLD);
        char gBuf[24];
        snprintf(gBuf, sizeof(gBuf), "Seu Ouro: %u G", gold);
        drawCenteredText(c, gBuf, 120, 44, 1, C_YELLOW);
        drawCenteredText(c, "Toque ou Setas + OK", 120, 60, 1, C_SILVER);

        char wLbl[32], aLbl[32];
        if (weapon < 3) snprintf(wLbl, sizeof(wLbl), "2.UP ESPADA (%s) - 45G", RPG_WEAPONS[weapon + 1]);
        else            snprintf(wLbl, sizeof(wLbl), "2.ESPADA NO MAXIMO!");
        if (armor < 2)  snprintf(aLbl, sizeof(aLbl), "3.UP ARMADURA (%s) - 40G", RPG_ARMORS[armor + 1]);
        else            snprintf(aLbl, sizeof(aLbl), "3.ARMADURA NO MAXIMO!");

        drawNeonButton(c, 22,  86, 196, 40, "1.POCAO CURA (+HP) - 15G", C_GREEN, shopSel == 0 ? C_PANEL_HI : C_PANEL, C_WHITE, 1);
        drawNeonButton(c, 22, 134, 196, 40, wLbl,                       C_CYAN,  shopSel == 1 ? C_PANEL_HI : C_PANEL, C_WHITE, 1);
        drawNeonButton(c, 22, 182, 196, 40, aLbl,                       C_GOLD,  shopSel == 2 ? C_PANEL_HI : C_PANEL, C_WHITE, 1);
        drawNeonButton(c, 22, 242, 196, 40, "4.SAIR DA LOJA",           C_PINK,  shopSel == 3 ? C_PANEL_HI : C_BG_DARK, C_WHITE, 1);
        ledFx.update(now, 32, 24, 4, false);
    }

    void renderPause(GFXcanvas16& c, unsigned long now) {
        c.fillScreen(C_BG);
        c.fillRoundRect(14, 12, 212, 152, 10, C_PANEL);
        c.drawRoundRect(14, 12, 212, 152, 10, C_MINT);
        drawCenteredText(c, "STATUS DA HEROINA", 120, 20, 1, C_MINT);

        c.setTextSize(1);
        c.setTextColor(C_GOLD);   c.setCursor(24, 40);  c.printf("Nivel: %u  (EXP %u/%u)", level, exp, expForNextLevel());
        c.setTextColor(C_GREEN);  c.setCursor(24, 58);  c.printf("HP: %u/%u   MP: %u/%u", hp, maxHp, mp, maxMp);
        c.setTextColor(C_CYAN);   c.setCursor(24, 76);  c.printf("ATQ: %d   DEF: %d", playerAtk(), playerDef());
        c.setTextColor(C_YELLOW); c.setCursor(24, 94);  c.printf("Ouro: %u G   Pocoes: %u", gold, potions);
        c.setTextColor(C_WHITE);  c.setCursor(24, 112); c.printf("Arma: %s", RPG_WEAPONS[weapon]);
        c.setTextColor(C_SILVER); c.setCursor(24, 130); c.printf("Armadura: %s", RPG_ARMORS[armor]);
        c.setTextColor(bossDefeated ? C_GOLD : C_PINK);
        c.setCursor(24, 148);
        c.print(bossDefeated ? "Dragao Derrotado! [CAMPEA]" : "Missao: Derrote o Dragao!");

        drawNeonButton(c, 36, 174, 168, 32, "CONTINUAR",      C_GREEN, pauseSel == 0 ? C_PANEL_HI : C_PANEL, C_WHITE, 1);
        drawNeonButton(c, 36, 214, 168, 32, "NOVO JOGO",      C_GOLD,  pauseSel == 1 ? C_PANEL_HI : C_PANEL, C_WHITE, 1);
        drawNeonButton(c, 36, 254, 168, 32, "VOLTAR AO MENU", C_PINK,  pauseSel == 2 ? C_PANEL_HI : C_PANEL, C_WHITE, 1);
        ledFx.update(now, 10, 28, 22, false);
    }

    void renderEnding(GFXcanvas16& c, unsigned long now) {
        c.fillScreen(C_BG);
        bool win = (phase == 4);
        c.fillRoundRect(16, 40, 208, 220, 12, C_PANEL);
        c.drawRoundRect(16, 40, 208, 220, 12, win ? C_GOLD : C_RED);
        drawCenteredText(c, win ? "PARABENS!!" : "DERROTADA...", 120, 68, 2, win ? C_GOLD : C_RED);
        drawCenteredText(c, win ? "Voce derrotou o" : "A Buddy desmaiou!", 120, 114, 1, C_WHITE);
        drawCenteredText(c, win ? "DRAGAO SOMBRIO!" : "Vamos voltar a Vila", 120, 132, 1, win ? C_MINT : C_CYAN);
        drawCenteredText(c, win ? "Heroina do Reino! <3" : "e recuperar na Fonte!", 120, 152, 1, C_PINK);
        drawNeonButton(c, 38, 198, 164, 40, "CONTINUAR", C_GREEN, C_BG_DARK, C_WHITE, 2);
        ledFx.update(now, win ? 0 : 40, win ? 0 : 4, win ? 0 : 4, win);
    }
};
