#pragma once

#include <Arduino.h>
#include "arcade_hw.h"
#include "arcade_ranking.h"
#include "game_snake.h" // for GameResult

class GeniusGame {
public:
    static constexpr int MAX_SEQ = 64;

    uint8_t seq[MAX_SEQ];
    int seqLen = 0;
    int showIdx = 0;
    int inputIdx = 0;
    uint32_t score = 0;
    int maxLevelReached = 1;

    // 0=ready_pause, 1=show_on, 2=show_off, 3=player_input, 4=round_ok, 5=fail_show
    uint8_t phase = 0;
    int litPad = -1;
    int expectedPad = -1;
    unsigned long timerMs = 0;
    bool paused = false;
    int pauseSel = 0; // 0=Continuar, 1=Recomecar, 2=Menu
    unsigned long pauseStartMs = 0;

    static constexpr uint16_t PAD_COL[4]     = { C_HOTPINK, C_GREEN, C_CYAN, C_GOLD };
    static constexpr uint16_t PAD_DIM[4]     = { rgb565(58, 14, 38), rgb565(12, 54, 30), rgb565(10, 44, 58), rgb565(58, 44, 10) };
    static constexpr uint8_t  PAD_LED[4][3]  = { {42, 4, 24}, {4, 42, 16}, {4, 30, 42}, {42, 30, 2} };
    static constexpr const char* PAD_SFX[4]  = { "GENIUS0", "GENIUS1", "GENIUS2", "GENIUS3" };
    static constexpr const char* PAD_NUM[4]  = { "1", "2", "3", "4" };
    static constexpr const char* PAD_NAME[4] = { "ROSA", "VERDE", "CIANO", "SOL" };

    void start() {
        score = 0;
        seqLen = 1;
        maxLevelReached = 1;
        seq[0] = (uint8_t)random(0, 4);
        showIdx = 0;
        inputIdx = 0;
        litPad = -1;
        expectedPad = -1;
        paused = false;
        pauseSel = 0;
        phase = 0;
        timerMs = millis() + 650;
        clearEffects();
        ledFx.flash(24, 10, 38, 220);
        sendSfx("START");
        sendStateTelemetry("GENIUS", score, (uint16_t)seqLen);
    }

    void togglePause(unsigned long now) {
        if (phase == 5) return;
        if (!paused) {
            paused = true;
            pauseSel = 0;
            pauseStartMs = now;
            sendSfx("PAUSE");
            sendStateTelemetry("PAUSE", score, (uint16_t)seqLen);
        } else {
            unsigned long dt = now - pauseStartMs;
            timerMs += dt;
            paused = false;
            sendSfx("CLICK");
            sendStateTelemetry("GENIUS", score, (uint16_t)seqLen);
        }
    }

    GameResult update(const TouchEvent& ev, const PcInput& pc, bool bootPressed, unsigned long now) {
        if (bootPressed || pc.cmd == KEY_PAUSE) {
            togglePause(now);
            return RES_PLAYING;
        }

        if (paused) {
            if (pc.cmd == KEY_ESC) { sendSfx("CLICK"); return RES_EXIT_MENU; }
            if (pc.cmd == KEY_UP)   { pauseSel = (pauseSel + 2) % 3; sendSfx("CLICK"); }
            if (pc.cmd == KEY_DOWN) { pauseSel = (pauseSel + 1) % 3; sendSfx("CLICK"); }
            if (pc.cmd == KEY_OK) {
                if (pauseSel == 0) togglePause(now);
                else if (pauseSel == 1) start();
                else { sendSfx("CLICK"); return RES_EXIT_MENU; }
                return RES_PLAYING;
            }
            if (ev.tapped) {
                if (ev.tapX >= 45 && ev.tapX <= 195 && ev.tapY >= 122 && ev.tapY <= 156) togglePause(now);
                else if (ev.tapX >= 45 && ev.tapX <= 195 && ev.tapY >= 166 && ev.tapY <= 200) start();
                else if (ev.tapX >= 45 && ev.tapX <= 195 && ev.tapY >= 210 && ev.tapY <= 244) { sendSfx("CLICK"); return RES_EXIT_MENU; }
            }
            return RES_PLAYING;
        }

        if (pc.cmd == KEY_ESC) {
            togglePause(now);
            return RES_PLAYING;
        }

        // Top HUD pause or bottom MENU button
        if (ev.tapped && ((ev.tapY < HUD_H + 4 && ev.tapX >= 200) || (ev.tapY >= BAR_Y && ev.tapX >= 170))) {
            togglePause(now);
            return RES_PLAYING;
        }

        // State machine timing
        unsigned long onMs  = (seqLen <= 3) ? 460 : (seqLen <= 7 ? 370 : (seqLen <= 12 ? 290 : 230));
        unsigned long offMs = (seqLen <= 3) ? 170 : (seqLen <= 7 ? 140 : (seqLen <= 12 ? 110 : 90));

        if (phase == 0 && now >= timerMs) {
            showIdx = 0;
            litPad = seq[0];
            phase = 1;
            timerMs = now + onMs;
            sendSfx(PAD_SFX[litPad]);
        } else if (phase == 1 && now >= timerMs) {
            litPad = -1;
            phase = 2;
            timerMs = now + offMs;
        } else if (phase == 2 && now >= timerMs) {
            showIdx++;
            if (showIdx < seqLen) {
                litPad = seq[showIdx];
                phase = 1;
                timerMs = now + onMs;
                sendSfx(PAD_SFX[litPad]);
            } else {
                litPad = -1;
                inputIdx = 0;
                phase = 3;
            }
        } else if (phase == 3) {
            if (litPad >= 0 && now >= timerMs) {
                litPad = -1;
            }
            int pressedPad = -1;
            if (pc.cmd == KEY_1 || pc.cmd == KEY_LEFT)  pressedPad = 0;
            else if (pc.cmd == KEY_2 || pc.cmd == KEY_UP)    pressedPad = 1;
            else if (pc.cmd == KEY_3 || pc.cmd == KEY_DOWN)  pressedPad = 2;
            else if (pc.cmd == KEY_4 || pc.cmd == KEY_RIGHT) pressedPad = 3;
            else if (ev.tapped && ev.tapY >= 52 && ev.tapY <= 276) {
                int col = (ev.tapX < 120) ? 0 : 1;
                int row = (ev.tapY < 164) ? 0 : 1;
                pressedPad = row * 2 + col;
            }

            if (pressedPad >= 0) {
                handlePadInput(pressedPad, now);
            }
        } else if (phase == 4 && now >= timerMs) {
            if (seqLen < MAX_SEQ) {
                seq[seqLen++] = (uint8_t)random(0, 4);
            }
            maxLevelReached = seqLen;
            showIdx = 0;
            litPad = seq[0];
            phase = 1;
            timerMs = now + onMs;
            sendSfx(PAD_SFX[litPad]);
            sendStateTelemetry("GENIUS", score, (uint16_t)seqLen);
        } else if (phase == 5 && now >= timerMs) {
            return RES_GAME_OVER;
        }

        return RES_PLAYING;
    }

    void render(GFXcanvas16& c, unsigned long now) {
        c.fillScreen(C_BG);

        // Top HUD (24px)
        c.fillRect(0, 0, SCREEN_W, HUD_H, C_BG_DARK);
        c.setTextSize(1);
        c.setTextColor(C_MAGENTA);
        c.setCursor(6, 5);
        c.printf("GENIUS Nv.%d", seqLen);

        c.setTextColor(C_GOLD);
        c.setCursor(100, 5);
        c.printf("PTS %lu", (unsigned long)score);

        if (isPcConnected(now)) {
            c.fillRoundRect(186, 4, 20, 14, 3, C_DARKGREEN);
            c.setTextColor(C_LIME);
            c.setCursor(190, 7);
            c.print("PC");
        }

        c.fillRoundRect(212, 3, 24, 18, 4, C_PANEL);
        c.drawRoundRect(212, 3, 24, 18, 4, C_MAGENTA);
        c.fillRect(219, 7, 3, 10, C_WHITE);
        c.fillRect(225, 7, 3, 10, C_WHITE);
        c.drawFastHLine(0, HUD_H - 1, SCREEN_W, C_MAGENTA);

        // Status pill
        int ox = 0, oy = 0;
        if (shakeFrames > 0) {
            ox = random(-3, 4);
            oy = random(-3, 4);
            shakeFrames--;
        }

        const char* statusMsg = "PREPARE-SE...";
        uint16_t statusCol = C_GOLD;
        char turnBuf[28];
        if (phase == 1 || phase == 2) {
            statusMsg = "OBSERVE A SEQUENCIA!";
            statusCol = C_CYAN;
        } else if (phase == 3) {
            snprintf(turnBuf, sizeof(turnBuf), "SUA VEZ! (%d/%d)", inputIdx + 1, seqLen);
            statusMsg = turnBuf;
            statusCol = C_GREEN;
        } else if (phase == 4) {
            statusMsg = "ACERTOU!! PROXIMO NIVEL!";
            statusCol = C_GOLD;
        } else if (phase == 5) {
            statusMsg = "OPS! SEQUENCIA ERRADA!";
            statusCol = C_RED;
        }

        c.fillRoundRect(10, 29, 220, 18, 6, C_PANEL);
        c.drawRoundRect(10, 29, 220, 18, 6, statusCol);
        drawCenteredText(c, statusMsg, 120, 34, 1, statusCol);

        // 4 giant glowing Genius pads
        for (int i = 0; i < 4; ++i) {
            int col = i % 2;
            int row = i / 2;
            int x = 10 + col * 114 + ox;
            int y = 54 + row * 112 + oy;
            int w = 106, h = 104;

            bool lit = (litPad == i);
            bool hintCorrect = (phase == 5 && expectedPad == i && ((now / 130) % 2 == 0));
            bool activeGlow = lit || hintCorrect;

            uint16_t fillCol = activeGlow ? PAD_COL[i] : PAD_DIM[i];
            uint16_t borderCol = activeGlow ? C_WHITE : PAD_COL[i];

            c.fillRoundRect(x, y, w, h, 14, fillCol);
            c.drawRoundRect(x, y, w, h, 14, borderCol);
            c.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 13, borderCol);

            int cx = x + w / 2;
            int cy = y + h / 2 - 4;
            if (activeGlow) {
                c.fillCircle(cx, cy, 24, C_WHITE);
                c.fillCircle(cx, cy, 17, PAD_COL[i]);
                drawCenteredText(c, PAD_NUM[i], cx, cy - 7, 2, C_WHITE);
            } else {
                c.drawCircle(cx, cy, 20, PAD_COL[i]);
                drawCenteredText(c, PAD_NUM[i], cx, cy - 7, 2, PAD_COL[i]);
            }

            drawCenteredText(c, PAD_NAME[i], cx, y + h - 16, 1, activeGlow ? C_BG_DARK : C_WHITE);
        }

        // Progress dots along bottom edge of arena
        int shownDots = min(seqLen, 20);
        int startDotX = 120 - (shownDots * 10) / 2;
        for (int i = 0; i < shownDots; ++i) {
            uint16_t dc = (phase == 3 && i < inputIdx) ? C_GREEN
                        : ((phase == 1 && i == showIdx) ? C_GOLD : C_GRAY);
            c.fillCircle(startDotX + i * 10 + 4, 274, 3, dc);
        }

        updateAndDrawEffects(c);

        // Bottom info & menu bar (y = 280..320)
        c.fillRect(0, BAR_Y, SCREEN_W, BAR_H, C_BG_DARK);
        c.drawFastHLine(0, BAR_Y, SCREEN_W, C_MAGENTA);
        c.setTextSize(1);
        c.setTextColor(C_GOLD);
        c.setCursor(8, BAR_Y + 8);
        c.printf("REC: %lu pts", (unsigned long)max(score, ranking.bestScore(GAME_GENIUS)));
        c.setTextColor(C_SILVER);
        c.setCursor(8, BAR_Y + 22);
        c.print("Teclas: 1 2 3 4 ou Setas");
        drawNeonButton(c, 174, BAR_Y + 5, 60, 30, "MENU", C_PINK, C_PANEL, C_WHITE, 1);

        if (paused) {
            c.fillRoundRect(30, 86, 180, 174, 12, C_PANEL);
            c.drawRoundRect(30, 86, 180, 174, 12, C_MAGENTA);
            drawCenteredText(c, "PAUSADO", 120, 98, 2, C_MAGENTA);
            drawNeonButton(c, 45, 122, 150, 34, "CONTINUAR", C_GREEN, pauseSel == 0 ? C_PANEL_HI : C_BG, C_WHITE, 1);
            drawNeonButton(c, 45, 166, 150, 34, "RECOMECAR", C_CYAN,  pauseSel == 1 ? C_PANEL_HI : C_BG, C_WHITE, 1);
            drawNeonButton(c, 45, 210, 150, 34, "VOLTAR AO MENU", C_PINK, pauseSel == 2 ? C_PANEL_HI : C_BG, C_WHITE, 1);
        }

        // Sync RGB LED with lit pad!
        if (paused) {
            ledFx.update(now, 18, 6, 26, false);
        } else if (phase == 4) {
            ledFx.update(now, 0, 0, 0, true);
        } else if (phase == 5) {
            ledFx.solid(44, 0, 0);
        } else if (litPad >= 0 && litPad < 4) {
            ledFx.solid(PAD_LED[litPad][0], PAD_LED[litPad][1], PAD_LED[litPad][2]);
        } else {
            ledFx.update(now, 6, 4, 12, false);
        }
    }

private:
    void handlePadInput(int pad, unsigned long now) {
        int col = pad % 2;
        int row = pad / 2;
        float px = 10 + col * 114 + 53.0f;
        float py = 54 + row * 112 + 52.0f;

        if (pad == seq[inputIdx]) {
            litPad = pad;
            timerMs = now + 240;
            score += 10;
            inputIdx++;
            sendSfx(PAD_SFX[pad]);
            spawnSparks(px, py, PAD_COL[pad], 8, 2.6f);

            if (inputIdx >= seqLen) {
                uint32_t bonus = (uint32_t)seqLen * 15UL;
                score += bonus;
                phase = 4;
                timerMs = now + 850;
                char buf[12];
                snprintf(buf, sizeof(buf), "+%lu!", (unsigned long)bonus);
                spawnPopup(96, 156, buf, C_GOLD);
                spawnSparks(120, 160, C_GOLD, 18, 3.2f);
                sendSfx("GENIUS_OK");
                sendStateTelemetry("GENIUS", score, (uint16_t)seqLen);
            } else {
                sendStateTelemetry("GENIUS", score, (uint16_t)seqLen);
            }
        } else {
            expectedPad = seq[inputIdx];
            litPad = -1;
            phase = 5;
            timerMs = now + 1150;
            shakeFrames = 10;
            spawnSparks(px, py, C_RED, 20, 3.2f);
            sendSfx("GENIUS_FAIL");
        }
    }
};

constexpr uint16_t    GeniusGame::PAD_COL[4];
constexpr uint16_t    GeniusGame::PAD_DIM[4];
constexpr uint8_t     GeniusGame::PAD_LED[4][3];
constexpr const char* GeniusGame::PAD_SFX[4];
constexpr const char* GeniusGame::PAD_NUM[4];
constexpr const char* GeniusGame::PAD_NAME[4];
