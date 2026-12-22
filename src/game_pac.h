#pragma once

#include <Arduino.h>
#include "arcade_hw.h"
#include "arcade_ranking.h"
#include "game_snake.h" // for GameResult

static constexpr const char* PAC_MAZE_TEMPLATE[GRID_H] = {
    "###############", // 00
    "#O.....#.....O#", // 01
    "#.##.#.#.#.##.#", // 02
    "#.............#", // 03
    "#.##.#####.##.#", // 04
    "#.............#", // 05
    "####.#===#.####", // 06
    "     #GGG#     ", // 07 (Warp tunnel!)
    "####.#####.####", // 08
    "#......F......#", // 09 (Fruit spot!)
    "#.##.##.##.##.#", // 10
    "#......P......#", // 11 (Pac start!)
    "#.##.#.#.#.##.#", // 12
    "#O...#.#.#...O#", // 13
    "#.............#", // 14
    "###############"  // 15
};

class PacGame {
public:
    enum GhostMode : uint8_t {
        GH_IN_HOUSE = 0,
        GH_EXITING,
        GH_ACTIVE,
        GH_FRIGHT,
        GH_EATEN
    };

    struct Ghost {
        float x = 7.0f, y = 7.0f;
        Dir dir = DIR_LEFT;
        GhostMode mode = GH_IN_HOUSE;
        uint16_t color = C_RED;
        unsigned long releaseMs = 0;
        int8_t lastDecideX = -1, lastDecideY = -1;
    };

    char maze[GRID_H][GRID_W + 1];
    int totalDots = 0;
    int dotsLeft = 0;

    float pacX = 7.0f, pacY = 11.0f;
    Dir pacDir = DIR_LEFT;
    Dir pacNextDir = DIR_LEFT;
    float mouthPhase = 0.0f;

    Ghost ghosts[4];
    uint32_t score = 0;
    int stage = 1;
    int lives = 3;
    int ghostCombo = 0;

    unsigned long frightUntilMs = 0;
    unsigned long readyUntilMs = 0;
    unsigned long dyingUntilMs = 0;
    unsigned long stageClearUntilMs = 0;
    bool paused = false;
    int  pauseSel = 0;
    bool dotToneFlip = false;
    unsigned long pauseStartMs = 0;
    unsigned long lastTickMs = 0;

    bool fruitActive = false;
    bool fruit1Spawned = false;
    bool fruit2Spawned = false;
    unsigned long fruitUntilMs = 0;

    Dir lastPressedDir = DIR_NONE;
    unsigned long lastPressedUntilMs = 0;

    void start() {
        score = 0;
        stage = 1;
        lives = 3;
        paused = false;
        clearEffects();
        loadStage(millis());
        ledFx.flash(36, 32, 0, 260);
        sendSfx("START");
        sendStateTelemetry("PAC", score, (uint16_t)stage);
    }

    void togglePause(unsigned long now) {
        if (dyingUntilMs > now || stageClearUntilMs > now) return;
        if (!paused) {
            paused = true;
            pauseSel = 0;
            pauseStartMs = now;
            sendSfx("PAUSE");
            sendStateTelemetry("PAUSE", score, (uint16_t)stage);
        } else {
            unsigned long dt = now - pauseStartMs;
            lastTickMs += dt;
            if (frightUntilMs > pauseStartMs) frightUntilMs += dt;
            if (readyUntilMs > pauseStartMs) readyUntilMs += dt;
            if (fruitActive) fruitUntilMs += dt;
            for (int i = 0; i < 4; ++i) {
                if (ghosts[i].releaseMs > pauseStartMs) ghosts[i].releaseMs += dt;
            }
            paused = false;
            sendSfx("CLICK");
            sendStateTelemetry("PAC", score, (uint16_t)stage);
        }
    }

    void setInputDir(Dir d, unsigned long now) {
        if (d == DIR_NONE) return;
        pacNextDir = d;
        lastPressedDir = d;
        lastPressedUntilMs = now + 180;
    }

    GameResult update(const TouchEvent& ev, const PcInput& pc, bool bootPressed, unsigned long now) {
        if (bootPressed || pc.cmd == KEY_PAUSE) {
            togglePause(now);
            return RES_PLAYING;
        }

        if (paused) {
            if (pc.cmd == KEY_ESC) {
                sendSfx("CLICK");
                return RES_EXIT_MENU;
            }
            if (pc.cmd == KEY_UP || pc.cmd == KEY_DOWN) {
                pauseSel = (pauseSel + 1) % 2;
                sendSfx("CLICK");
            } else if (pc.cmd == KEY_OK) {
                if (pauseSel == 0) togglePause(now);
                else { sendSfx("CLICK"); return RES_EXIT_MENU; }
            }
            if (ev.tapped) {
                if (ev.tapX >= 45 && ev.tapX <= 195 && ev.tapY >= 132 && ev.tapY <= 168) {
                    togglePause(now);
                } else if (ev.tapX >= 45 && ev.tapX <= 195 && ev.tapY >= 180 && ev.tapY <= 216) {
                    sendSfx("CLICK");
                    return RES_EXIT_MENU;
                }
            }
            return RES_PLAYING;
        }

        if (pc.cmd == KEY_ESC) {
            togglePause(now);
            return RES_PLAYING;
        }
        Dir keyDir = keyToDir(pc.cmd);
        if (keyDir != DIR_NONE) setInputDir(keyDir, now);

        if (ev.tapped && ev.tapY < HUD_H + 4 && ev.tapX >= 200) {
            togglePause(now);
            return RES_PLAYING;
        }

        if (ev.swipeDir != DIR_NONE && ev.y < BAR_Y + 6) {
            setInputDir(ev.swipeDir, now);
        }

        if (ev.tapped && ev.tapY >= BAR_Y - 2) {
            bool hitMenu = false;
            Dir d = checkBottomDpadHit(ev.tapX, ev.tapY, hitMenu);
            if (hitMenu) {
                togglePause(now);
                return RES_PLAYING;
            }
            if (d != DIR_NONE) setInputDir(d, now);
        }

        if (lastPressedDir != DIR_NONE && now >= lastPressedUntilMs) {
            lastPressedDir = DIR_NONE;
        }

        float dt = constrain((now - lastTickMs) / 1000.0f, 0.001f, 0.06f);
        lastTickMs = now;

        if (stageClearUntilMs > 0) {
            if (now >= stageClearUntilMs) {
                stageClearUntilMs = 0;
                stage++;
                loadStage(now);
            }
            return RES_PLAYING;
        }

        if (dyingUntilMs > 0) {
            if (now >= dyingUntilMs) {
                dyingUntilMs = 0;
                if (lives <= 0) return RES_GAME_OVER;
                resetActors(now);
            }
            return RES_PLAYING;
        }

        if (now < readyUntilMs) return RES_PLAYING;

        if (frightUntilMs > 0 && now >= frightUntilMs) {
            frightUntilMs = 0;
            ghostCombo = 0;
            for (int i = 0; i < 4; ++i) {
                if (ghosts[i].mode == GH_FRIGHT) ghosts[i].mode = GH_ACTIVE;
            }
        }

        if (fruitActive && now >= fruitUntilMs) fruitActive = false;

        updatePac(dt, now);
        updateGhosts(dt, now);

        for (int i = 0; i < 4; ++i) {
            if (ghosts[i].mode == GH_IN_HOUSE || ghosts[i].mode == GH_EATEN) continue;
            float dx = pacX - ghosts[i].x;
            float dy = pacY - ghosts[i].y;
            if (dx * dx + dy * dy < 0.42f) {
                if (ghosts[i].mode == GH_FRIGHT) {
                    ghosts[i].mode = GH_EATEN;
                    ghosts[i].lastDecideX = -1;
                    ghosts[i].lastDecideY = -1;
                    uint32_t pts = 200UL << min(ghostCombo, 3);
                    ghostCombo++;
                    score += pts;
                    float sx = ghosts[i].x * TILE_SZ + 8.0f;
                    float sy = ARENA_Y + ghosts[i].y * TILE_SZ + 8.0f;
                    spawnSparks(sx, sy, C_CYAN, 16, 3.0f);
                    char buf[10];
                    snprintf(buf, sizeof(buf), "+%lu", (unsigned long)pts);
                    spawnPopup(sx - 12, sy - 6, buf, C_CYAN);
                    ledFx.flash(36, 4, 40, 260);
                    sendSfx("GHOST");
                    sendStateTelemetry("PAC", score, (uint16_t)stage);
                } else {
                    lives--;
                    dyingUntilMs = now + 1150;
                    shakeFrames = 10;
                    float sx = pacX * TILE_SZ + 8.0f;
                    float sy = ARENA_Y + pacY * TILE_SZ + 8.0f;
                    spawnSparks(sx, sy, C_YELLOW, 22, 3.2f);
                    ledFx.flash(45, 0, 0, 500);
                    sendSfx("DIE");
                    return RES_PLAYING;
                }
            }
        }

        return RES_PLAYING;
    }

    void render(GFXcanvas16& c, unsigned long now) {
        bool frightOn = (frightUntilMs > now);

        c.fillRect(0, 0, SCREEN_W, HUD_H, C_BG_DARK);
        c.setTextSize(1);
        c.setTextColor(C_YELLOW);
        c.setCursor(6, 5);
        c.printf("PTS %lu", (unsigned long)score);

        c.setTextColor(C_CYAN);
        c.setCursor(86, 5);
        c.printf("F%d", stage);

        for (int i = 0; i < lives; ++i) {
            int lx = 118 + i * 15;
            c.fillCircle(lx, 10, 5, C_YELLOW);
            c.fillTriangle(lx, 10, lx + 6, 6, lx + 6, 14, C_BG_DARK);
        }

        if (isPcConnected(now)) {
            c.fillRoundRect(186, 4, 20, 14, 3, C_DARKGREEN);
            c.setTextColor(C_LIME);
            c.setCursor(190, 7);
            c.print("PC");
        }

        c.fillRoundRect(212, 3, 24, 18, 4, C_PANEL);
        c.drawRoundRect(212, 3, 24, 18, 4, C_YELLOW);
        c.fillRect(219, 7, 3, 10, C_WHITE);
        c.fillRect(225, 7, 3, 10, C_WHITE);

        if (frightOn) {
            unsigned long dur = max(3500UL, 7200UL - (unsigned long)(stage - 1) * 550UL);
            int w = (int)((frightUntilMs - now) * (SCREEN_W - 12) / dur);
            c.fillRect(6, 19, constrain(w, 0, SCREEN_W - 12), 3, C_CYAN);
        }
        c.drawFastHLine(0, HUD_H - 1, SCREEN_W, frightOn ? C_CYAN : C_BLUE);

        int ox = 0, oy = 0;
        if (shakeFrames > 0) {
            ox = random(-3, 4);
            oy = random(-3, 4);
            shakeFrames--;
        }

        c.fillRect(0, ARENA_Y, SCREEN_W, ARENA_H, C_BG);

        bool flashMaze = (stageClearUntilMs > now) && ((now / 140) % 2 == 0);
        uint16_t wallFill = flashMaze ? C_PANEL_HI : C_MAZE_FILL;
        uint16_t wallEdge = flashMaze ? C_WHITE : (frightOn ? C_CYAN : C_MAZE_EDGE);

        for (int r = 0; r < GRID_H; ++r) {
            for (int col = 0; col < GRID_W; ++col) {
                int x = col * TILE_SZ + ox;
                int y = ARENA_Y + r * TILE_SZ + oy;
                char ch = maze[r][col];

                if (ch == '#') {
                    c.fillRect(x + 1, y + 1, TILE_SZ - 2, TILE_SZ - 2, wallFill);
                    if (r == 0 || maze[r - 1][col] != '#')          c.drawFastHLine(x + 1, y + 1, TILE_SZ - 2, wallEdge);
                    if (r == GRID_H - 1 || maze[r + 1][col] != '#') c.drawFastHLine(x + 1, y + TILE_SZ - 2, TILE_SZ - 2, wallEdge);
                    if (col == 0 || maze[r][col - 1] != '#')        c.drawFastVLine(x + 1, y + 1, TILE_SZ - 2, wallEdge);
                    if (col == GRID_W - 1 || maze[r][col + 1] != '#') c.drawFastVLine(x + TILE_SZ - 2, y + 1, TILE_SZ - 2, wallEdge);
                } else if (ch == '=') {
                    c.fillRect(x, y + 6, TILE_SZ, 4, C_PINK);
                } else if (ch == '.') {
                    c.fillCircle(x + 8, y + 8, 2, rgb565(255, 220, 175));
                } else if (ch == 'O') {
                    int pr = 4 + ((now / 180) % 2);
                    c.fillCircle(x + 8, y + 8, pr, C_GOLD);
                    c.fillCircle(x + 8, y + 8, 2, C_WHITE);
                }
            }
        }

        if (fruitActive) {
            int fx = 7 * TILE_SZ + 8 + ox;
            int fy = ARENA_Y + 9 * TILE_SZ + 8 + oy + (int)(1.5f * sinf(now * 0.008f));
            drawFruit(c, fx, fy, stage);
        }

        {
            int px = (int)(pacX * TILE_SZ + 8.0f) + ox;
            int py = ARENA_Y + (int)(pacY * TILE_SZ + 8.0f) + oy;
            if (dyingUntilMs > now) {
                float p = 1.0f - (float)(dyingUntilMs - now) / 1150.0f;
                int rad = max(1, (int)(7.0f * (1.0f - p)));
                c.fillCircle(px, py, rad, C_YELLOW);
            } else {
                c.fillCircle(px, py, 7, C_YELLOW);
                int open = (int)(4.5f + 3.5f * sinf(mouthPhase));
                if (open > 1) {
                    if (pacDir == DIR_RIGHT)     c.fillTriangle(px, py, px + 8, py - open, px + 8, py + open, C_BG);
                    else if (pacDir == DIR_LEFT) c.fillTriangle(px, py, px - 8, py - open, px - 8, py + open, C_BG);
                    else if (pacDir == DIR_UP)   c.fillTriangle(px, py, px - open, py - 8, px + open, py - 8, C_BG);
                    else                         c.fillTriangle(px, py, px - open, py + 8, px + open, py + 8, C_BG);
                }
                int ex = px + ((pacDir == DIR_UP || pacDir == DIR_DOWN) ? 3 : 0);
                int ey = py + ((pacDir == DIR_LEFT || pacDir == DIR_RIGHT) ? -3 : 0);
                c.fillCircle(ex, ey, 1, C_BG_DARK);
            }
        }

        if (dyingUntilMs <= now) {
            for (int i = 0; i < 4; ++i) drawGhost(c, ghosts[i], ox, oy, now);
        }

        updateAndDrawEffects(c);

        if (now < readyUntilMs) {
            c.fillRoundRect(56, 134, 128, 30, 8, C_BG_DARK);
            c.drawRoundRect(56, 134, 128, 30, 8, C_YELLOW);
            drawCenteredText(c, "PREPARE-SE!", 120, 145, 1, C_YELLOW);
        } else if (stageClearUntilMs > now) {
            c.fillRoundRect(40, 130, 160, 38, 8, C_BG_DARK);
            c.drawRoundRect(40, 130, 160, 38, 8, C_GREEN);
            drawCenteredText(c, "FASE COMPLETA!", 120, 144, 1, C_GREEN);
        }

        if (paused) {
            c.fillRoundRect(30, 96, 180, 138, 12, C_PANEL);
            c.drawRoundRect(30, 96, 180, 138, 12, C_YELLOW);
            drawCenteredText(c, "PAUSADO", 120, 108, 2, C_YELLOW);
            drawNeonButton(c, 45, 132, 150, 36, "CONTINUAR", C_GREEN, pauseSel == 0 ? C_PANEL_HI : C_BG, C_WHITE, 1);
            drawNeonButton(c, 45, 180, 150, 36, "VOLTAR AO MENU", C_PINK, pauseSel == 1 ? C_PANEL_HI : C_BG, C_WHITE, 1);
        }

        drawBottomDpad(c, lastPressedDir, "MENU", C_YELLOW);

        bool rainbow = (stageClearUntilMs > now);
        ledFx.update(now, frightOn ? 4 : 30, frightOn ? 14 : 24, frightOn ? 40 : 2, rainbow);
    }

private:
    void loadStage(unsigned long now) {
        totalDots = 0;
        for (int r = 0; r < GRID_H; ++r) {
            strncpy(maze[r], PAC_MAZE_TEMPLATE[r], GRID_W);
            maze[r][GRID_W] = '\0';
            for (int c = 0; c < GRID_W; ++c) {
                if (maze[r][c] == '.' || maze[r][c] == 'O') totalDots++;
                if (maze[r][c] == 'P' || maze[r][c] == 'F') maze[r][c] = ' ';
            }
        }
        dotsLeft = totalDots;
        fruitActive = false;
        fruit1Spawned = false;
        fruit2Spawned = false;
        resetActors(now);
    }

    void resetActors(unsigned long now) {
        pacX = 7.0f; pacY = 11.0f;
        pacDir = DIR_LEFT;
        pacNextDir = DIR_LEFT;
        frightUntilMs = 0;
        ghostCombo = 0;
        readyUntilMs = now + 1300;
        lastTickMs = now;

        const uint16_t gCols[4] = { C_RED, C_PINK, C_CYAN, C_ORANGE };
        const float startX[4]   = { 7.0f, 6.0f, 7.0f, 8.0f };
        const float startY[4]   = { 5.0f, 7.0f, 7.0f, 7.0f };
        const unsigned long rel[4] = { 0, 2200, 4800, 7400 };

        for (int i = 0; i < 4; ++i) {
            ghosts[i].x = startX[i];
            ghosts[i].y = startY[i];
            ghosts[i].color = gCols[i];
            ghosts[i].dir = (i % 2 == 0) ? DIR_LEFT : DIR_RIGHT;
            ghosts[i].mode = (i == 0) ? GH_ACTIVE : GH_IN_HOUSE;
            ghosts[i].releaseMs = readyUntilMs + rel[i];
            ghosts[i].lastDecideX = -1;
            ghosts[i].lastDecideY = -1;
        }
    }

    bool isWalkable(int c, int r) const {
        if (r == 7 && (c < 0 || c >= GRID_W)) return true;
        if (c < 0 || c >= GRID_W || r < 0 || r >= GRID_H) return false;
        char ch = maze[r][c];
        return (ch != '#' && ch != '=' && ch != 'G');
    }

    void updatePac(float dt, unsigned long now) {
        float speed = 4.6f + min(1.2f, (stage - 1) * 0.2f);
        float step = speed * dt;

        if (pacNextDir != DIR_NONE && pacNextDir == oppositeDir(pacDir)) {
            pacDir = pacNextDir;
        }

        int cx = (int)roundf(pacX);
        int cy = (int)roundf(pacY);
        float distC = fabsf(pacX - cx) + fabsf(pacY - cy);

        if (pacNextDir != DIR_NONE && pacNextDir != pacDir && distC <= 0.24f) {
            if (isWalkable(cx + DIR_DX[pacNextDir], cy + DIR_DY[pacNextDir])) {
                pacX = (float)cx;
                pacY = (float)cy;
                pacDir = pacNextDir;
            }
        }

        float nx = pacX + DIR_DX[pacDir] * step;
        float ny = pacY + DIR_DY[pacDir] * step;

        int aheadX = (int)roundf(pacX) + DIR_DX[pacDir];
        int aheadY = (int)roundf(pacY) + DIR_DY[pacDir];
        bool blockedAhead = !isWalkable(aheadX, aheadY);

        if (blockedAhead) {
            if ((DIR_DX[pacDir] > 0 && nx > cx) || (DIR_DX[pacDir] < 0 && nx < cx)) nx = (float)cx;
            if ((DIR_DY[pacDir] > 0 && ny > cy) || (DIR_DY[pacDir] < 0 && ny < cy)) ny = (float)cy;
        } else {
            if (DIR_DX[pacDir] != 0) ny = (float)cy;
            if (DIR_DY[pacDir] != 0) nx = (float)cx;
            mouthPhase += dt * 16.0f;
        }

        if (cy == 7) {
            if (nx < -0.45f) nx = GRID_W - 0.55f;
            else if (nx > GRID_W - 0.55f) nx = -0.45f;
        }

        pacX = nx;
        pacY = ny;

        int tx = constrain((int)roundf(pacX), 0, GRID_W - 1);
        int ty = constrain((int)roundf(pacY), 0, GRID_H - 1);
        char& cell = maze[ty][tx];

        if (cell == '.') {
            cell = ' ';
            score += 10;
            dotsLeft--;
            dotToneFlip = !dotToneFlip;
            sendSfx(dotToneFlip ? "DOT1" : "DOT2");
            sendStateTelemetry("PAC", score, (uint16_t)stage);
            checkFruitSpawns(now);
        } else if (cell == 'O') {
            cell = ' ';
            score += 50;
            dotsLeft--;
            unsigned long dur = max(3500UL, 7200UL - (unsigned long)(stage - 1) * 550UL);
            frightUntilMs = now + dur;
            ghostCombo = 0;
            for (int i = 0; i < 4; ++i) {
                if (ghosts[i].mode == GH_ACTIVE || ghosts[i].mode == GH_FRIGHT) {
                    ghosts[i].mode = GH_FRIGHT;
                    ghosts[i].dir = oppositeDir(ghosts[i].dir);
                    ghosts[i].lastDecideX = -1;
                    ghosts[i].lastDecideY = -1;
                }
            }
            float sx = tx * TILE_SZ + 8.0f;
            float sy = ARENA_Y + ty * TILE_SZ + 8.0f;
            spawnSparks(sx, sy, C_CYAN, 16, 3.0f);
            spawnPopup(sx - 16, sy - 6, "POWER!", C_CYAN);
            ledFx.flash(4, 24, 42, 320);
            sendSfx("POWER");
            sendStateTelemetry("PAC", score, (uint16_t)stage);
            checkFruitSpawns(now);
        }

        if (fruitActive && fabsf(pacX - 7.0f) < 0.6f && fabsf(pacY - 9.0f) < 0.6f) {
            fruitActive = false;
            uint32_t pts = (stage == 1) ? 100 : ((stage == 2) ? 300 : ((stage == 3) ? 500 : 1000));
            score += pts;
            float sx = 7 * TILE_SZ + 8.0f;
            float sy = ARENA_Y + 9 * TILE_SZ + 8.0f;
            spawnSparks(sx, sy, C_GOLD, 18, 3.2f);
            char buf[12];
            snprintf(buf, sizeof(buf), "+%lu!", (unsigned long)pts);
            spawnPopup(sx - 14, sy - 6, buf, C_GOLD);
            ledFx.flash(40, 28, 4, 300);
            sendSfx("BONUS");
            sendStateTelemetry("PAC", score, (uint16_t)stage);
        }

        if (dotsLeft <= 0 && stageClearUntilMs == 0) {
            score += 250;
            stageClearUntilMs = now + 1800;
            spawnSparks(120, ARENA_Y + 128, C_GOLD, 28, 3.8f);
            spawnPopup(84, ARENA_Y + 120, "+250 CLEAR!", C_GREEN);
            ledFx.flash(10, 42, 18, 500);
            sendSfx("CLEAR");
            sendStateTelemetry("PAC", score, (uint16_t)stage);
        }
    }

    void checkFruitSpawns(unsigned long now) {
        int eaten = totalDots - dotsLeft;
        if (!fruit1Spawned && eaten >= (totalDots * 30) / 100) {
            fruit1Spawned = true;
            fruitActive = true;
            fruitUntilMs = now + 9500;
        } else if (!fruit2Spawned && eaten >= (totalDots * 70) / 100) {
            fruit2Spawned = true;
            fruitActive = true;
            fruitUntilMs = now + 9500;
        }
    }

    void updateGhosts(float dt, unsigned long now) {
        float baseSpd = 3.55f + min(1.35f, (stage - 1) * 0.22f);

        for (int i = 0; i < 4; ++i) {
            Ghost& g = ghosts[i];

            if (g.mode == GH_IN_HOUSE) {
                g.y = 7.0f + 0.18f * sinf(now * 0.008f + i * 1.5f);
                if (now >= g.releaseMs) {
                    g.mode = GH_EXITING;
                    g.y = 7.0f;
                }
                continue;
            }

            if (g.mode == GH_EXITING) {
                float step = 3.2f * dt;
                if (fabsf(g.x - 7.0f) > 0.08f) {
                    g.x += (g.x < 7.0f ? step : -step);
                    if (fabsf(g.x - 7.0f) <= step) g.x = 7.0f;
                } else {
                    g.x = 7.0f;
                    g.y -= step;
                    if (g.y <= 5.0f) {
                        g.y = 5.0f;
                        g.mode = (frightUntilMs > now) ? GH_FRIGHT : GH_ACTIVE;
                        g.dir = (i % 2 == 0) ? DIR_LEFT : DIR_RIGHT;
                        g.lastDecideX = 7;
                        g.lastDecideY = 5;
                    }
                }
                continue;
            }

            if (g.mode == GH_EATEN && fabsf(g.x - 7.0f) < 0.25f && fabsf(g.y - 5.0f) < 0.25f) {
                g.x = 7.0f;
                g.y = 7.0f;
                g.mode = GH_IN_HOUSE;
                g.releaseMs = now + 700;
                continue;
            }

            float spd = (g.mode == GH_EATEN) ? 7.2f : ((g.mode == GH_FRIGHT) ? (baseSpd * 0.62f) : baseSpd);
            float step = spd * dt;

            int cx = (int)roundf(g.x);
            int cy = (int)roundf(g.y);
            float distC = fabsf(g.x - cx) + fabsf(g.y - cy);

            if (distC <= 0.18f && (cx != g.lastDecideX || cy != g.lastDecideY)) {
                g.x = (float)cx;
                g.y = (float)cy;
                g.lastDecideX = cx;
                g.lastDecideY = cy;

                int targetX = (int)roundf(pacX);
                int targetY = (int)roundf(pacY);
                if (g.mode == GH_EATEN) {
                    targetX = 7;
                    targetY = 5;
                } else if (g.mode == GH_ACTIVE) {
                    bool scatter = ((now / 1000) % 22) < 4;
                    if (scatter) {
                        const int scX[4] = { 13, 1, 13, 1 };
                        const int scY[4] = { 1, 1, 14, 14 };
                        targetX = scX[i];
                        targetY = scY[i];
                    } else if (i == 1) {
                        targetX += DIR_DX[pacDir] * 3;
                        targetY += DIR_DY[pacDir] * 3;
                    } else if (i == 2) {
                        targetX += DIR_DX[pacDir] * 2 + (targetX - (int)ghosts[0].x) / 2;
                        targetY += DIR_DY[pacDir] * 2 + (targetY - (int)ghosts[0].y) / 2;
                    } else if (i == 3) {
                        float d2 = (g.x - pacX) * (g.x - pacX) + (g.y - pacY) * (g.y - pacY);
                        if (d2 < 22.0f) { targetX = 1; targetY = 14; }
                    }
                }

                Dir bestDir = DIR_NONE;
                float bestScore = 1e9f;
                Dir rev = oppositeDir(g.dir);
                Dir validDirs[4];
                int validCnt = 0;

                for (int d = 0; d < 4; ++d) {
                    Dir cand = (Dir)d;
                    if (cand == rev) continue;
                    int nx = cx + DIR_DX[d];
                    int ny = cy + DIR_DY[d];
                    if (!isWalkable(nx, ny)) continue;
                    validDirs[validCnt++] = cand;
                    float dx = (float)(nx - targetX);
                    float dy = (float)(ny - targetY);
                    float dist2 = dx * dx + dy * dy;
                    if (dist2 < bestScore) {
                        bestScore = dist2;
                        bestDir = cand;
                    }
                }

                if (validCnt > 0) {
                    g.dir = (g.mode == GH_FRIGHT) ? validDirs[random(0, validCnt)] : bestDir;
                } else if (isWalkable(cx + DIR_DX[rev], cy + DIR_DY[rev])) {
                    g.dir = rev;
                }
            }

            g.x += DIR_DX[g.dir] * step;
            g.y += DIR_DY[g.dir] * step;

            if (cy == 7) {
                if (g.x < -0.45f) { g.x = GRID_W - 0.55f; g.lastDecideX = -1; }
                else if (g.x > GRID_W - 0.55f) { g.x = -0.45f; g.lastDecideX = -1; }
            }
        }
    }

    void drawGhost(GFXcanvas16& c, const Ghost& g, int ox, int oy, unsigned long now) {
        int gx = (int)(g.x * TILE_SZ + 8.0f) + ox;
        int gy = ARENA_Y + (int)(g.y * TILE_SZ + 8.0f) + oy;

        if (g.mode != GH_EATEN) {
            uint16_t bodyCol = g.color;
            if (g.mode == GH_FRIGHT) {
                bool flash = (frightUntilMs > now) && ((frightUntilMs - now) < 2000) && ((now / 130) % 2 == 0);
                bodyCol = flash ? C_WHITE : C_BLUE;
            }
            c.fillCircle(gx, gy - 1, 6, bodyCol);
            c.fillRect(gx - 6, gy - 1, 13, 6, bodyCol);
            int w = (now / 120) % 2;
            c.fillCircle(gx - 4 + w, gy + 5, 2, bodyCol);
            c.fillCircle(gx, gy + 5, 2, bodyCol);
            c.fillCircle(gx + 4 - w, gy + 5, 2, bodyCol);
        }

        if (g.mode == GH_FRIGHT) {
            c.fillRect(gx - 3, gy - 2, 2, 2, C_WHITE);
            c.fillRect(gx + 2, gy - 2, 2, 2, C_WHITE);
            c.drawFastHLine(gx - 3, gy + 2, 7, C_PINK);
        } else {
            c.fillCircle(gx - 3, gy - 2, 2, C_WHITE);
            c.fillCircle(gx + 3, gy - 2, 2, C_WHITE);
            int pdx = DIR_DX[g.dir];
            int pdy = DIR_DY[g.dir];
            c.drawPixel(gx - 3 + pdx, gy - 2 + pdy, C_BLUE);
            c.drawPixel(gx + 3 + pdx, gy - 2 + pdy, C_BLUE);
        }
    }

    void drawFruit(GFXcanvas16& c, int x, int y, int stg) {
        if (stg == 1) {
            c.drawLine(x - 3, y + 1, x, y - 5, C_LIME);
            c.drawLine(x + 3, y + 1, x, y - 5, C_LIME);
            c.fillCircle(x - 3, y + 2, 3, C_RED);
            c.fillCircle(x + 3, y + 3, 3, C_RED);
            c.drawPixel(x - 4, y + 1, C_WHITE);
            c.drawPixel(x + 2, y + 2, C_WHITE);
        } else if (stg == 2) {
            c.fillTriangle(x - 5, y - 2, x + 5, y - 2, x, y + 6, C_PINK);
            c.fillCircle(x - 2, y - 2, 3, C_PINK);
            c.fillCircle(x + 2, y - 2, 3, C_PINK);
            c.fillRect(x - 3, y - 6, 7, 2, C_GREEN);
        } else if (stg == 3) {
            c.fillCircle(x, y, 5, C_ORANGE);
            c.fillCircle(x - 2, y - 2, 1, C_YELLOW);
            c.fillRect(x - 1, y - 7, 3, 2, C_GREEN);
        } else {
            c.fillRect(x - 5, y, 11, 4, C_GOLD);
            c.fillTriangle(x - 5, y, x - 5, y - 5, x - 1, y, C_GOLD);
            c.fillTriangle(x - 2, y, x, y - 6, x + 2, y, C_GOLD);
            c.fillTriangle(x + 1, y, x + 5, y - 5, x + 5, y, C_GOLD);
        }
    }
};
