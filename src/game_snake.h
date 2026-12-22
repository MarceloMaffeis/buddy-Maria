#pragma once

#include <Arduino.h>
#include "arcade_hw.h"
#include "arcade_ranking.h"

enum GameResult : uint8_t {
    RES_PLAYING = 0,
    RES_GAME_OVER,
    RES_EXIT_MENU
};

class SnakeGame {
public:
    static constexpr int MAX_LEN = GRID_W * GRID_H;

    struct Pt { int8_t x, y; };

    Pt body[MAX_LEN];
    Pt prevBody[MAX_LEN];
    int len = 4;
    Dir dir = DIR_RIGHT;
    Dir turnQ[2] = { DIR_NONE, DIR_NONE };
    int turnQCount = 0;

    bool portalMode = true; // true = wrap walls, false = classic solid walls
    bool paused = false;
    int  pauseSel = 0; // 0=Continuar, 1=Modo, 2=Menu

    uint32_t score = 0;
    int applesEaten = 0;

    Pt food = { 10, 8 };

    bool bonusActive = false;
    Pt bonusPos = { 0, 0 };
    unsigned long bonusUntilMs = 0;

    // Power-ups: 0=none, 1=2X FEVER, 2=SLOW-MO, 3=SHRINK
    uint8_t pwrKind = 0;
    Pt pwrPos = { 0, 0 };
    unsigned long pwrUntilMs = 0;
    unsigned long feverUntilMs = 0;
    unsigned long slowUntilMs = 0;

    unsigned long lastStepMs = 0;
    unsigned long stepIntervalMs = 185;
    unsigned long pauseStartMs = 0;
    Dir lastPressedDir = DIR_NONE;
    unsigned long lastPressedUntilMs = 0;

    void start(bool usePortal) {
        portalMode = usePortal;
        paused = false;
        score = 0;
        applesEaten = 0;
        len = 4;
        dir = DIR_RIGHT;
        turnQCount = 0;
        for (int i = 0; i < len; ++i) {
            body[i] = { (int8_t)(6 - i), 8 };
            prevBody[i] = body[i];
        }
        bonusActive = false;
        pwrKind = 0;
        feverUntilMs = 0;
        slowUntilMs = 0;
        stepIntervalMs = 185;
        lastStepMs = millis();
        lastPressedDir = DIR_NONE;
        clearEffects();
        spawnFood();
        ledFx.flash(0, 35, 18, 220);
        sendSfx("START");
        sendStateTelemetry("SNAKE", score, (uint16_t)len);
    }

    void togglePause(unsigned long now) {
        if (!paused) {
            paused = true;
            pauseSel = 0;
            pauseStartMs = now;
            sendSfx("PAUSE");
            sendStateTelemetry("PAUSE", score, (uint16_t)len);
        } else {
            unsigned long dt = now - pauseStartMs;
            lastStepMs += dt;
            if (bonusActive) bonusUntilMs += dt;
            if (pwrKind != 0) pwrUntilMs += dt;
            if (feverUntilMs > pauseStartMs) feverUntilMs += dt;
            if (slowUntilMs > pauseStartMs) slowUntilMs += dt;
            paused = false;
            sendSfx("CLICK");
            sendStateTelemetry("SNAKE", score, (uint16_t)len);
        }
    }

    void queueTurn(Dir d, unsigned long now) {
        if (d == DIR_NONE) return;
        Dir refDir = (turnQCount > 0) ? turnQ[turnQCount - 1] : dir;
        if (d == refDir || d == oppositeDir(refDir)) return;
        if (turnQCount < 2) {
            turnQ[turnQCount++] = d;
        } else {
            turnQ[1] = d;
        }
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
            if (pc.cmd == KEY_UP) {
                pauseSel = (pauseSel + 2) % 3;
                sendSfx("CLICK");
            } else if (pc.cmd == KEY_DOWN) {
                pauseSel = (pauseSel + 1) % 3;
                sendSfx("CLICK");
            } else if (pc.cmd == KEY_MODE) {
                portalMode = !portalMode;
                sendSfx("CLICK");
            } else if (pc.cmd == KEY_OK) {
                if (pauseSel == 0) togglePause(now);
                else if (pauseSel == 1) { portalMode = !portalMode; sendSfx("CLICK"); }
                else { sendSfx("CLICK"); return RES_EXIT_MENU; }
            }

            if (ev.tapped) {
                if (ev.tapX >= 45 && ev.tapX <= 195 && ev.tapY >= 122 && ev.tapY <= 156) {
                    togglePause(now);
                } else if (ev.tapX >= 45 && ev.tapX <= 195 && ev.tapY >= 166 && ev.tapY <= 200) {
                    portalMode = !portalMode;
                    sendSfx("CLICK");
                } else if (ev.tapX >= 45 && ev.tapX <= 195 && ev.tapY >= 210 && ev.tapY <= 244) {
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
        if (pc.cmd == KEY_MODE) {
            portalMode = !portalMode;
            sendSfx("CLICK");
        }
        Dir keyDir = keyToDir(pc.cmd);
        if (keyDir != DIR_NONE) {
            queueTurn(keyDir, now);
        }

        if (ev.tapped && ev.tapY < HUD_H + 4 && ev.tapX >= 200) {
            togglePause(now);
            return RES_PLAYING;
        }

        if (ev.swipeDir != DIR_NONE && ev.y < BAR_Y + 6) {
            queueTurn(ev.swipeDir, now);
        }

        if (ev.tapped && ev.tapY >= BAR_Y - 2) {
            bool hitMenu = false;
            Dir d = checkBottomDpadHit(ev.tapX, ev.tapY, hitMenu);
            if (hitMenu) {
                togglePause(now);
                return RES_PLAYING;
            }
            if (d != DIR_NONE) queueTurn(d, now);
        }

        if (bonusActive && now >= bonusUntilMs) bonusActive = false;
        if (pwrKind != 0 && now >= pwrUntilMs) pwrKind = 0;

        int baseMs = max(92, 185 - (applesEaten * 3));
        if (now < slowUntilMs) baseMs = (baseMs * 145) / 100;
        stepIntervalMs = (unsigned long)baseMs;

        if (now - lastStepMs >= stepIntervalMs) {
            lastStepMs = now;
            if (turnQCount > 0) {
                Dir next = turnQ[0];
                turnQ[0] = turnQ[1];
                turnQCount--;
                if (next != oppositeDir(dir)) dir = next;
            }

            for (int i = 0; i < len; ++i) prevBody[i] = body[i];

            int nx = body[0].x + DIR_DX[dir];
            int ny = body[0].y + DIR_DY[dir];

            if (portalMode) {
                if (nx < 0) nx = GRID_W - 1;
                else if (nx >= GRID_W) nx = 0;
                if (ny < 0) ny = GRID_H - 1;
                else if (ny >= GRID_H) ny = 0;
            } else {
                if (nx < 0 || nx >= GRID_W || ny < 0 || ny >= GRID_H) {
                    return triggerCrash();
                }
            }

            bool ateFood  = (nx == food.x && ny == food.y);
            bool ateBonus = (bonusActive && nx == bonusPos.x && ny == bonusPos.y);
            bool atePwr   = (pwrKind != 0 && nx == pwrPos.x && ny == pwrPos.y);

            int checkEnd = ateFood ? len : (len - 1);
            for (int i = 0; i < checkEnd; ++i) {
                if (body[i].x == nx && body[i].y == ny) {
                    return triggerCrash();
                }
            }

            if (ateFood && len < MAX_LEN) {
                body[len] = body[len - 1];
                prevBody[len] = body[len - 1];
                len++;
            }

            for (int i = len - 1; i > 0; --i) body[i] = body[i - 1];
            body[0] = { (int8_t)nx, (int8_t)ny };

            float px = nx * TILE_SZ + TILE_SZ / 2.0f;
            float py = ARENA_Y + ny * TILE_SZ + TILE_SZ / 2.0f;
            bool fever = (now < feverUntilMs);
            int mult = fever ? 2 : 1;

            if (ateFood) {
                applesEaten++;
                uint32_t pts = 10 * mult;
                score += pts;
                spawnSparks(px, py, fever ? C_GOLD : C_GREEN, 10, 2.5f);
                char buf[10];
                snprintf(buf, sizeof(buf), "+%lu", (unsigned long)pts);
                spawnPopup(px - 10, py - 6, buf, fever ? C_GOLD : C_LIME);
                ledFx.flash(fever ? 35 : 4, 38, fever ? 4 : 16, 180);
                sendSfx("EAT");
                sendStateTelemetry("SNAKE", score, (uint16_t)len);

                spawnFood();
                if (applesEaten % 4 == 0 && !bonusActive) spawnBonus(now);
                if (applesEaten % 6 == 3 && pwrKind == 0) spawnPowerUp(now);
            }

            if (ateBonus) {
                bonusActive = false;
                uint32_t pts = 50 * mult;
                score += pts;
                spawnSparks(px, py, C_GOLD, 18, 3.4f);
                char buf[12];
                snprintf(buf, sizeof(buf), "+%lu!", (unsigned long)pts);
                spawnPopup(px - 14, py - 6, buf, C_GOLD);
                ledFx.flash(40, 28, 0, 320);
                sendSfx("BONUS");
                sendStateTelemetry("SNAKE", score, (uint16_t)len);
            }

            if (atePwr) {
                uint8_t k = pwrKind;
                pwrKind = 0;
                if (k == 1) {
                    feverUntilMs = now + 10000;
                    spawnSparks(px, py, C_MAGENTA, 18, 3.2f);
                    spawnPopup(px - 22, py - 6, "2X FEVER!", C_MAGENTA);
                    ledFx.flash(36, 4, 38, 350);
                    sendSfx("POWER");
                } else if (k == 2) {
                    slowUntilMs = now + 8000;
                    spawnSparks(px, py, C_CYAN, 16, 2.8f);
                    spawnPopup(px - 22, py - 6, "SLOW-MO!", C_CYAN);
                    ledFx.flash(4, 30, 40, 320);
                    sendSfx("POWER");
                } else if (k == 3) {
                    int trim = min(4, max(0, len - 5));
                    len -= trim;
                    score += 30 * mult;
                    spawnSparks(px, py, C_LIME, 16, 3.0f);
                    spawnPopup(px - 20, py - 6, "SHRINK +30", C_LIME);
                    ledFx.flash(12, 38, 6, 280);
                    sendSfx("SHRINK");
                    sendStateTelemetry("SNAKE", score, (uint16_t)len);
                }
            }
        }

        if (lastPressedDir != DIR_NONE && now >= lastPressedUntilMs) {
            lastPressedDir = DIR_NONE;
        }

        return RES_PLAYING;
    }

    void render(GFXcanvas16& c, unsigned long now) {
        bool fever = (now < feverUntilMs);
        bool slow  = (now < slowUntilMs);

        c.fillRect(0, 0, SCREEN_W, HUD_H, C_BG_DARK);
        c.setTextSize(1);
        c.setTextColor(C_GREEN);
        c.setCursor(6, 4);
        c.printf("PTS %lu", (unsigned long)score);

        uint32_t hi = max(score, ranking.bestScore(GAME_SNAKE));
        c.setTextColor(C_GOLD);
        c.setCursor(76, 4);
        c.printf("HI %lu", (unsigned long)hi);

        c.setTextColor(portalMode ? C_CYAN : C_ORANGE);
        c.setCursor(142, 4);
        c.print(portalMode ? "PORTAL" : "PAREDE");

        if (isPcConnected(now)) {
            c.fillRoundRect(188, 4, 20, 14, 3, C_DARKGREEN);
            c.setTextColor(C_LIME);
            c.setCursor(192, 7);
            c.print("PC");
        }

        c.fillRoundRect(212, 3, 24, 18, 4, C_PANEL);
        c.drawRoundRect(212, 3, 24, 18, 4, C_CYAN);
        c.fillRect(219, 7, 3, 10, C_WHITE);
        c.fillRect(225, 7, 3, 10, C_WHITE);

        if (bonusActive && bonusUntilMs > now) {
            int w = (int)((bonusUntilMs - now) * (SCREEN_W - 12) / 7500UL);
            c.fillRect(6, 18, constrain(w, 0, SCREEN_W - 12), 3, C_GOLD);
        } else if (fever) {
            int w = (int)((feverUntilMs - now) * (SCREEN_W - 12) / 10000UL);
            c.fillRect(6, 18, constrain(w, 0, SCREEN_W - 12), 3, C_MAGENTA);
        } else if (slow) {
            int w = (int)((slowUntilMs - now) * (SCREEN_W - 12) / 8000UL);
            c.fillRect(6, 18, constrain(w, 0, SCREEN_W - 12), 3, C_CYAN);
        }
        c.drawFastHLine(0, HUD_H - 1, SCREEN_W, fever ? C_GOLD : (portalMode ? C_CYAN : C_RED));

        int ox = 0, oy = 0;
        if (shakeFrames > 0) {
            ox = random(-3, 4);
            oy = random(-3, 4);
            shakeFrames--;
        }
        c.fillRect(0, ARENA_Y, SCREEN_W, ARENA_H, C_BG);
        for (int gx = 1; gx < GRID_W; ++gx) c.drawFastVLine(gx * TILE_SZ + ox, ARENA_Y, ARENA_H, C_GRID);
        for (int gy = 1; gy < GRID_H; ++gy) c.drawFastHLine(0, ARENA_Y + gy * TILE_SZ + oy, SCREEN_W, C_GRID);

        uint16_t borderCol = fever ? C_GOLD : (slow ? C_CYAN : (portalMode ? C_BLUE : C_RED));
        c.drawRect(0, ARENA_Y, SCREEN_W, ARENA_H, borderCol);

        // Regular Apple
        {
            int fx = food.x * TILE_SZ + 8 + ox;
            int fy = ARENA_Y + food.y * TILE_SZ + 8 + oy;
            int pulse = (int)(1.4f * sinf(now * 0.01f));
            c.drawCircle(fx, fy, 7 + pulse, rgb565(90, 20, 45));
            c.fillCircle(fx, fy, 5, C_RED);
            c.fillCircle(fx - 2, fy - 2, 1, C_WHITE);
            c.drawFastVLine(fx, fy - 7, 3, C_LIME);
        }

        // Timed Golden Star Bonus
        if (bonusActive) {
            int bx = bonusPos.x * TILE_SZ + 8 + ox;
            int by = ARENA_Y + bonusPos.y * TILE_SZ + 8 + oy;
            bool blink = ((bonusUntilMs - now) < 2000) && ((now / 110) % 2 == 0);
            if (!blink) {
                int r = 6 + ((now / 140) % 2);
                c.fillCircle(bx, by, r, C_GOLD);
                c.drawFastHLine(bx - 7, by, 15, C_WHITE);
                c.drawFastVLine(bx, by - 7, 15, C_WHITE);
                c.fillCircle(bx, by, 3, C_WHITE);
            }
        }

        // Power-Up Orb
        if (pwrKind != 0) {
            int px = pwrPos.x * TILE_SZ + 8 + ox;
            int py = ARENA_Y + pwrPos.y * TILE_SZ + 8 + oy;
            uint16_t pcol = (pwrKind == 1) ? C_MAGENTA : ((pwrKind == 2) ? C_CYAN : C_LIME);
            c.fillRoundRect(px - 6, py - 6, 13, 13, 4, pcol);
            c.drawRoundRect(px - 7, py - 7, 15, 15, 4, C_WHITE);
            c.setTextSize(1);
            c.setTextColor(C_BG_DARK);
            c.setCursor(px - 2, py - 3);
            c.print((pwrKind == 1) ? "2" : ((pwrKind == 2) ? "S" : "-"));
        }

        // Interpolated Snake Body
        float t = paused ? 1.0f : constrain((float)(now - lastStepMs) / (float)stepIntervalMs, 0.0f, 1.0f);
        for (int i = len - 1; i >= 0; --i) {
            float sx = body[i].x;
            float sy = body[i].y;
            if (abs(body[i].x - prevBody[i].x) <= 1 && abs(body[i].y - prevBody[i].y) <= 1) {
                sx = prevBody[i].x + (body[i].x - prevBody[i].x) * t;
                sy = prevBody[i].y + (body[i].y - prevBody[i].y) * t;
            }
            int cx = (int)(sx * TILE_SZ + 8.0f) + ox;
            int cy = ARENA_Y + (int)(sy * TILE_SZ + 8.0f) + oy;

            uint16_t col;
            if (fever) {
                float ph = now * 0.008f + i * 0.45f;
                col = rgb565((uint8_t)(140 + 115 * sinf(ph)),
                             (uint8_t)(140 + 115 * sinf(ph + 2.09f)),
                             (uint8_t)(140 + 115 * sinf(ph + 4.18f)));
            } else if (slow) {
                col = (i == 0) ? C_WHITE : ((i % 2 == 0) ? C_CYAN : C_BLUE);
            } else {
                int fade = min(150, i * 6);
                col = (i == 0) ? C_LIME : rgb565(25, (uint8_t)(240 - fade / 2), (uint8_t)(120 + fade / 2));
            }

            if (i == 0) {
                c.fillRoundRect(cx - 7, cy - 7, 15, 15, 5, col);
                c.drawRoundRect(cx - 7, cy - 7, 15, 15, 5, C_WHITE);
                if ((now / 180) % 4 == 0) {
                    int tx = cx + DIR_DX[dir] * 9;
                    int ty = cy + DIR_DY[dir] * 9;
                    c.drawLine(cx + DIR_DX[dir] * 6, cy + DIR_DY[dir] * 6, tx, ty, C_RED);
                }
                int ex1 = cx, ey1 = cy, ex2 = cx, ey2 = cy;
                if (dir == DIR_RIGHT)     { ex1 = cx + 3; ey1 = cy - 3; ex2 = cx + 3; ey2 = cy + 3; }
                else if (dir == DIR_LEFT) { ex1 = cx - 3; ey1 = cy - 3; ex2 = cx - 3; ey2 = cy + 3; }
                else if (dir == DIR_UP)   { ex1 = cx - 3; ey1 = cy - 3; ex2 = cx + 3; ey2 = cy - 3; }
                else                      { ex1 = cx - 3; ey1 = cy + 3; ex2 = cx + 3; ey2 = cy + 3; }
                c.fillCircle(ex1, ey1, 2, C_WHITE);
                c.fillCircle(ex2, ey2, 2, C_WHITE);
                c.drawPixel(ex1 + DIR_DX[dir], ey1 + DIR_DY[dir], C_BG_DARK);
                c.drawPixel(ex2 + DIR_DX[dir], ey2 + DIR_DY[dir], C_BG_DARK);
            } else {
                int rad = (i == len - 1) ? 4 : 6;
                c.fillRoundRect(cx - rad, cy - rad, rad * 2 + 1, rad * 2 + 1, 4, col);
            }
        }

        updateAndDrawEffects(c);

        if (paused) {
            c.fillRoundRect(30, 86, 180, 174, 12, C_PANEL);
            c.drawRoundRect(30, 86, 180, 174, 12, C_CYAN);
            drawCenteredText(c, "PAUSADO", 120, 98, 2, C_CYAN);
            drawNeonButton(c, 45, 122, 150, 34, "CONTINUAR", C_GREEN, pauseSel == 0 ? C_PANEL_HI : C_BG, C_WHITE, 1);
            drawNeonButton(c, 45, 166, 150, 34,
                           portalMode ? "MODO: PORTAL" : "MODO: PAREDE",
                           portalMode ? C_CYAN : C_ORANGE, pauseSel == 1 ? C_PANEL_HI : C_BG, C_WHITE, 1);
            drawNeonButton(c, 45, 210, 150, 34, "VOLTAR AO MENU", C_PINK, pauseSel == 2 ? C_PANEL_HI : C_BG, C_WHITE, 1);
        }

        drawBottomDpad(c, lastPressedDir, "MENU", C_GREEN);
        ledFx.update(now, fever ? 32 : 4, fever ? 22 : 26, fever ? 32 : 12, fever);
    }

private:
    bool cellOccupied(int x, int y) const {
        for (int i = 0; i < len; ++i) {
            if (body[i].x == x && body[i].y == y) return true;
        }
        if (food.x == x && food.y == y) return true;
        if (bonusActive && bonusPos.x == x && bonusPos.y == y) return true;
        if (pwrKind != 0 && pwrPos.x == x && pwrPos.y == y) return true;
        return false;
    }

    Pt findFreeCell() const {
        for (int tries = 0; tries < 120; ++tries) {
            int x = random(0, GRID_W);
            int y = random(0, GRID_H);
            if (!cellOccupied(x, y)) return { (int8_t)x, (int8_t)y };
        }
        for (int y = 0; y < GRID_H; ++y) {
            for (int x = 0; x < GRID_W; ++x) {
                if (!cellOccupied(x, y)) return { (int8_t)x, (int8_t)y };
            }
        }
        return { 0, 0 };
    }

    void spawnFood() { food = findFreeCell(); }

    void spawnBonus(unsigned long now) {
        bonusPos = findFreeCell();
        bonusActive = true;
        bonusUntilMs = now + 7500;
    }

    void spawnPowerUp(unsigned long now) {
        pwrPos = findFreeCell();
        if (len >= 13 && random(0, 3) == 0) pwrKind = 3;
        else pwrKind = (uint8_t)random(1, 3);
        pwrUntilMs = now + 8500;
    }

    GameResult triggerCrash() {
        float px = body[0].x * TILE_SZ + 8.0f;
        float py = ARENA_Y + body[0].y * TILE_SZ + 8.0f;
        spawnSparks(px, py, C_RED, 24, 3.6f);
        shakeFrames = 8;
        ledFx.flash(45, 0, 0, 480);
        sendSfx("DIE");
        return RES_GAME_OVER;
    }
};
