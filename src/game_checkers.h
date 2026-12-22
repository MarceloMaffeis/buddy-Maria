#pragma once

#include <Arduino.h>
#include "arcade_hw.h"
#include "game_chess.h" // shares wood colors & GameResult

// Piece encoding: 0=empty, +1=White man, +2=White King (Dama), -1=Red/Black man, -2=Red/Black King
struct DamaMove {
    int8_t fr, fc, tr, tc;
    int8_t capR, capC; // -1 if quiet move
};

struct DamaUndo {
    int8_t moved = 0;
    int8_t captured = 0;
    bool promoted = false;
};

class CheckersGame {
public:
    static constexpr int BOARD_Y = 26;
    static constexpr int SQ = 30; // 8 * 30 = 240px!

    // Phases: 0=mode_select, 1=playing, 3=paused, 4=game_over
    uint8_t phase = 0;
    int modeSel = 0; // 0=1P Facil, 1=1P Medio, 2=2 Jogadores
    bool vsAi = true;
    uint8_t aiDepth = 3;

    int8_t b[8][8];
    int8_t turn = 1; // +1 White (bottom), -1 Crimson/Dark (top)

    int selR = -1, selC = -1;
    int curR = 5, curC = 0;
    bool mustContinueJump = false;
    int8_t chainR = -1, chainC = -1;

    DamaMove allMoves[64];
    int allCount = 0;
    bool mustCapture = false;
    bool legalDst[8][8];

    int8_t lastFR = -1, lastFC = -1, lastTR = -1, lastTC = -1;
    int whiteLeft = 12, darkLeft = 12;
    int8_t winner = 0;
    char statusMsg[36] = "Vez das Brancas";
    int pauseSel = 0;
    bool aiPending = false;
    unsigned long aiThinkAtMs = 0;

    void openModeSelect() {
        phase = 0;
        modeSel = 0;
        clearEffects();
        sendSfx("CLICK");
        sendStateTelemetry("CHECKERS", 0, 0);
    }

    void startMatch(bool useAi, uint8_t depth) {
        vsAi = useAi;
        aiDepth = depth;
        resetBoard();
        phase = 1;
        aiPending = false;
        sendSfx("START");
        sendStateTelemetry("CHECKERS", (uint32_t)whiteLeft, (uint16_t)darkLeft);
        ledFx.flash(36, 12, 16, 220);
    }

    void resetBoard() {
        memset(b, 0, sizeof(b));
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 8; ++c) {
                if ((r + c) & 1) b[r][c] = -1;
            }
        }
        for (int r = 5; r < 8; ++r) {
            for (int c = 0; c < 8; ++c) {
                if ((r + c) & 1) b[r][c] = 1;
            }
        }
        turn = 1;
        selR = selC = -1;
        curR = 5; curC = 0;
        mustContinueJump = false;
        chainR = chainC = -1;
        lastFR = lastFC = lastTR = lastTC = -1;
        winner = 0;
        recountPieces();
        refreshAllMoves();
        snprintf(statusMsg, sizeof(statusMsg), "Vez das Brancas");
    }

    GameResult update(const TouchEvent& ev, const PcInput& pc, bool bootPressed, unsigned long now) {
        if (bootPressed) {
            if (phase == 0 || phase == 4) { sendSfx("CLICK"); return RES_EXIT_MENU; }
            if (phase == 1) { phase = 3; pauseSel = 0; sendSfx("PAUSE"); return RES_PLAYING; }
            if (phase == 3) { phase = 1; sendSfx("CLICK"); return RES_PLAYING; }
        }

        // Phase 0: Mode Selector
        if (phase == 0) {
            if (pc.cmd == KEY_ESC) { sendSfx("CLICK"); return RES_EXIT_MENU; }
            if (pc.cmd == KEY_UP)   { modeSel = (modeSel + 2) % 3; sendSfx("CLICK"); }
            if (pc.cmd == KEY_DOWN) { modeSel = (modeSel + 1) % 3; sendSfx("CLICK"); }
            if (pc.cmd == KEY_1) { startMatch(true, 1); return RES_PLAYING; }
            if (pc.cmd == KEY_2) { startMatch(true, 3); return RES_PLAYING; }
            if (pc.cmd == KEY_3) { startMatch(false, 1); return RES_PLAYING; }
            if (pc.cmd == KEY_OK) {
                if (modeSel == 0) startMatch(true, 1);
                else if (modeSel == 1) startMatch(true, 3);
                else startMatch(false, 1);
                return RES_PLAYING;
            }
            if (ev.tapped) {
                int x = ev.tapX, y = ev.tapY;
                if (x >= 24 && x <= 216 && y >= 108 && y <= 150) { startMatch(true, 1); return RES_PLAYING; }
                if (x >= 24 && x <= 216 && y >= 160 && y <= 202) { startMatch(true, 3); return RES_PLAYING; }
                if (x >= 24 && x <= 216 && y >= 212 && y <= 254) { startMatch(false, 1); return RES_PLAYING; }
                if (x >= 60 && x <= 180 && y >= 270 && y <= 306) { sendSfx("CLICK"); return RES_EXIT_MENU; }
            }
            return RES_PLAYING;
        }

        // Phase 3: Pause Menu
        if (phase == 3) {
            if (pc.cmd == KEY_ESC || pc.cmd == KEY_PAUSE) { phase = 1; sendSfx("CLICK"); return RES_PLAYING; }
            if (pc.cmd == KEY_UP)   { pauseSel = (pauseSel + 2) % 3; sendSfx("CLICK"); }
            if (pc.cmd == KEY_DOWN) { pauseSel = (pauseSel + 1) % 3; sendSfx("CLICK"); }
            if (pc.cmd == KEY_OK) {
                if (pauseSel == 0) { phase = 1; sendSfx("CLICK"); }
                else if (pauseSel == 1) { openModeSelect(); }
                else { sendSfx("CLICK"); return RES_EXIT_MENU; }
                return RES_PLAYING;
            }
            if (ev.tapped) {
                if (ev.tapX >= 45 && ev.tapX <= 195 && ev.tapY >= 122 && ev.tapY <= 156) { phase = 1; sendSfx("CLICK"); }
                else if (ev.tapX >= 45 && ev.tapX <= 195 && ev.tapY >= 166 && ev.tapY <= 200) { openModeSelect(); }
                else if (ev.tapX >= 45 && ev.tapX <= 195 && ev.tapY >= 210 && ev.tapY <= 244) { sendSfx("CLICK"); return RES_EXIT_MENU; }
            }
            return RES_PLAYING;
        }

        // Phase 4: Game Over
        if (phase == 4) {
            if (pc.cmd == KEY_OK)  { startMatch(vsAi, aiDepth); return RES_PLAYING; }
            if (pc.cmd == KEY_ESC) { sendSfx("CLICK"); return RES_EXIT_MENU; }
            if (ev.tapped && ev.tapY >= 266) {
                if (ev.tapX < 120) { startMatch(vsAi, aiDepth); return RES_PLAYING; }
                else { sendSfx("CLICK"); return RES_EXIT_MENU; }
            }
            return RES_PLAYING;
        }

        // Phase 1: Playing
        if (pc.cmd == KEY_PAUSE || pc.cmd == KEY_ESC) {
            phase = 3; pauseSel = 0; sendSfx("PAUSE"); return RES_PLAYING;
        }
        if (ev.tapped && ((ev.tapY < BOARD_Y && ev.tapX >= 204) || (ev.tapY >= 268 && ev.tapX >= 174))) {
            phase = 3; pauseSel = 0; sendSfx("PAUSE"); return RES_PLAYING;
        }
        if (ev.tapped && ev.tapY >= 268 && ev.tapX >= 110 && ev.tapX < 172) {
            openModeSelect(); return RES_PLAYING;
        }

        if (aiPending && now >= aiThinkAtMs) {
            aiPending = false;
            runAiMove(now);
            return RES_PLAYING;
        }

        if (vsAi && turn == -1) return RES_PLAYING;

        if (pc.cmd == KEY_UP)    { curR = (curR + 7) % 8; sendSfx("CLICK"); }
        if (pc.cmd == KEY_DOWN)  { curR = (curR + 1) % 8; sendSfx("CLICK"); }
        if (pc.cmd == KEY_LEFT)  { curC = (curC + 7) % 8; sendSfx("CLICK"); }
        if (pc.cmd == KEY_RIGHT) { curC = (curC + 1) % 8; sendSfx("CLICK"); }
        if (pc.cmd == KEY_OK)    { handleSquareSelect(curR, curC, now); }

        if (ev.tapped && ev.tapY >= BOARD_Y && ev.tapY < BOARD_Y + 8 * SQ) {
            int r = constrain((ev.tapY - BOARD_Y) / SQ, 0, 7);
            int c = constrain(ev.tapX / SQ, 0, 7);
            curR = r; curC = c;
            handleSquareSelect(r, c, now);
        }

        return RES_PLAYING;
    }

    void render(GFXcanvas16& c, unsigned long now) {
        if (phase == 0) {
            renderModeSelect(c, now);
            return;
        }

        // Top HUD (0..25)
        c.fillRect(0, 0, SCREEN_W, BOARD_Y, C_BG_DARK);
        c.setTextSize(1);
        if (phase == 4) {
            c.setTextColor(C_GOLD);
            c.setCursor(6, 5);
            c.print(statusMsg);
        } else if (aiPending) {
            c.setTextColor(C_CYAN);
            c.setCursor(6, 5);
            c.print("BUDDY PENSANDO...");
        } else {
            c.fillCircle(12, 12, 5, (turn == 1) ? C_IVORY : C_RED);
            c.drawCircle(12, 12, 5, C_GOLD);
            c.setTextColor((turn == 1) ? C_IVORY : C_PINK);
            c.setCursor(22, 5);
            c.printf("VEZ: %s", (turn == 1) ? "BRANCAS" : "VERMELH");
        }

        c.setTextColor(C_GOLD);
        c.setCursor(132, 5);
        c.printf("B%d V%d", whiteLeft, darkLeft);

        if (isPcConnected(now)) {
            c.fillRoundRect(186, 4, 20, 14, 3, C_DARKGREEN);
            c.setTextColor(C_LIME);
            c.setCursor(190, 7);
            c.print("PC");
        }
        c.fillRoundRect(212, 3, 24, 18, 4, C_PANEL);
        c.drawRoundRect(212, 3, 24, 18, 4, C_RED);
        c.fillRect(219, 7, 3, 10, C_WHITE);
        c.fillRect(225, 7, 3, 10, C_WHITE);
        c.drawFastHLine(0, BOARD_Y - 1, SCREEN_W, C_RED);

        // 8x8 Board
        bool pcOn = isPcConnected(now);
        for (int r = 0; r < 8; ++r) {
            for (int col = 0; col < 8; ++col) {
                int x = col * SQ;
                int y = BOARD_Y + r * SQ;
                bool dark = ((r + col) & 1) != 0;
                bool isLast = (r == lastFR && col == lastFC) || (r == lastTR && col == lastTC);
                uint16_t sqCol = isLast ? (dark ? C_WOOD_LASTD : C_WOOD_LAST) : (dark ? C_WOOD_DK : C_WOOD_LT);
                c.fillRect(x, y, SQ, SQ, sqCol);

                // Hint ring on pieces with mandatory capture
                if (phase == 1 && mustCapture && !(vsAi && turn == -1)) {
                    for (int i = 0; i < allCount; ++i) {
                        if (allMoves[i].fr == r && allMoves[i].fc == col) {
                            if ((now / 260) % 2 == 0) c.drawRect(x + 1, y + 1, SQ - 2, SQ - 2, C_GOLD);
                            break;
                        }
                    }
                }

                if (r == selR && col == selC) {
                    c.drawRect(x, y, SQ, SQ, C_GOLD);
                    c.drawRect(x + 1, y + 1, SQ - 2, SQ - 2, C_GOLD);
                }

                if (legalDst[r][col]) {
                    c.fillCircle(x + SQ / 2, y + SQ / 2, 5, mustCapture ? C_GOLD : C_GREEN);
                    c.drawCircle(x + SQ / 2, y + SQ / 2, 6, C_BG_DARK);
                }

                if (b[r][col] != 0) {
                    drawCheckerPiece(c, x + SQ / 2, y + SQ / 2, b[r][col]);
                }

                if (pcOn && phase == 1 && r == curR && col == curC) {
                    c.drawRect(x, y, SQ, SQ, C_CYAN);
                    c.drawRect(x + 1, y + 1, SQ - 2, SQ - 2, C_WHITE);
                }
            }
        }

        // Bottom Bar (266..319)
        c.fillRect(0, 266, SCREEN_W, 54, C_BG_DARK);
        c.drawFastHLine(0, 266, SCREEN_W, C_RED);

        if (phase == 4) {
            drawCenteredText(c, statusMsg, 120, 271, 1, C_GOLD);
            drawNeonButton(c, 8, 286, 108, 28, "JOGAR DE NOVO", C_GREEN, C_PANEL, C_WHITE, 1);
            drawNeonButton(c, 124, 286, 108, 28, "MENU JOGOS", C_PINK, C_PANEL, C_WHITE, 1);
        } else {
            c.setTextSize(1);
            c.setTextColor(mustCapture ? C_GOLD : C_SILVER);
            c.setCursor(8, 273);
            c.print(mustCapture ? "Captura obrigatoria!" : statusMsg);
            c.setTextColor(C_CYAN);
            c.setCursor(8, 289);
            c.print(vsAi ? (aiDepth == 1 ? "Modo: 1P Facil" : "Modo: 1P Medio") : "Modo: 2 Jogadores");
            c.setTextColor(C_GRAY);
            c.setCursor(8, 304);
            c.print("Dama Brasileira");

            drawNeonButton(c, 112, 276, 58, 34, "MODO", C_CYAN, C_PANEL, C_WHITE, 1);
            drawNeonButton(c, 176, 276, 58, 34, "MENU", C_PINK, C_PANEL, C_WHITE, 1);
        }

        updateAndDrawEffects(c);

        if (phase == 3) {
            c.fillRoundRect(30, 86, 180, 174, 12, C_PANEL);
            c.drawRoundRect(30, 86, 180, 174, 12, C_RED);
            drawCenteredText(c, "DAMA", 120, 98, 2, C_RED);
            drawNeonButton(c, 45, 122, 150, 34, "CONTINUAR",      C_GREEN, pauseSel == 0 ? C_PANEL_HI : C_BG, C_WHITE, 1);
            drawNeonButton(c, 45, 166, 150, 34, "TROCAR MODO",    C_CYAN,  pauseSel == 1 ? C_PANEL_HI : C_BG, C_WHITE, 1);
            drawNeonButton(c, 45, 210, 150, 34, "VOLTAR AO MENU", C_PINK,  pauseSel == 2 ? C_PANEL_HI : C_BG, C_WHITE, 1);
        }

        if (phase == 4 && winner == 1) ledFx.update(now, 0, 0, 0, true);
        else ledFx.update(now, (turn == 1) ? 26 : 36, (turn == 1) ? 24 : 6, (turn == 1) ? 18 : 10, false);
    }

private:
    void renderModeSelect(GFXcanvas16& c, unsigned long now) {
        c.fillScreen(C_BG);
        c.fillRoundRect(12, 12, 216, 82, 12, C_PANEL);
        c.drawRoundRect(12, 12, 216, 82, 12, C_RED);
        drawCheckerPiece(c, 36, 52, 2);
        drawCheckerPiece(c, 204, 52, -2);
        drawCenteredText(c, "JOGO DE", 120, 22, 2, C_IVORY);
        drawCenteredText(c, "DAMA", 120, 44, 2, C_RED);
        drawCenteredText(c, "Regras Brasileiras", 120, 72, 1, C_GOLD);

        drawNeonButton(c, 24, 108, 192, 42, "1P · FACIL (vs Buddy)", C_GREEN, modeSel == 0 ? C_PANEL_HI : C_PANEL, C_WHITE, 1);
        drawNeonButton(c, 24, 160, 192, 42, "1P · MEDIO (vs Buddy)", C_GOLD,  modeSel == 1 ? C_PANEL_HI : C_PANEL, C_WHITE, 1);
        drawNeonButton(c, 24, 212, 192, 42, "2 JOGADORES (Local)",   C_CYAN,  modeSel == 2 ? C_PANEL_HI : C_PANEL, C_WHITE, 1);
        drawNeonButton(c, 60, 270, 120, 34, "VOLTAR",                C_PINK,  C_BG_DARK, C_WHITE, 1);
        ledFx.update(now, 32, 8, 12, false);
    }

    void drawCheckerPiece(GFXcanvas16& c, int cx, int cy, int8_t p) {
        bool isW = (p > 0);
        bool isKing = (abs(p) == 2);
        uint16_t mainCol = isW ? C_IVORY : rgb565(215, 42, 68);
        uint16_t rimCol  = isW ? C_IVORY_OUT : rgb565(90, 14, 28);
        uint16_t ringCol = isW ? C_IVORY_SH : rgb565(255, 110, 130);

        // 3D stacked rim + top disc
        c.fillCircle(cx, cy + 2, 11, rimCol);
        c.fillCircle(cx, cy,     11, mainCol);
        c.drawCircle(cx, cy,     11, isW ? C_IVORY_OUT : C_GOLD);
        c.drawCircle(cx, cy,      7, ringCol);
        if (isKing) {
            // Medieval golden crown on top of Dama!
            c.fillRect(cx - 6, cy + 1, 13, 3, C_GOLD);
            c.fillTriangle(cx - 6, cy + 1, cx - 6, cy - 4, cx - 2, cy + 1, C_GOLD);
            c.fillTriangle(cx - 3, cy + 1, cx,     cy - 6, cx + 3, cy + 1, C_GOLD);
            c.fillTriangle(cx + 2, cy + 1, cx + 6, cy - 4, cx + 6, cy + 1, C_GOLD);
            c.drawPixel(cx, cy - 5, C_WHITE);
        } else {
            c.fillCircle(cx - 3, cy - 3, 2, C_WHITE);
        }
    }

    bool inBounds(int r, int c) const { return r >= 0 && r < 8 && c >= 0 && c < 8; }

    void recountPieces() {
        whiteLeft = 0; darkLeft = 0;
        for (int r = 0; r < 8; ++r) {
            for (int c = 0; c < 8; ++c) {
                if (b[r][c] > 0) whiteLeft++;
                else if (b[r][c] < 0) darkLeft++;
            }
        }
    }

    int genMovesForSide(int8_t side, DamaMove* out, int maxOut, bool& hasCap, int onlyR = -1, int onlyC = -1) const {
        static constexpr int8_t diag[4][2] = {{-1,-1},{-1,1},{1,-1},{1,1}};
        int capCnt = 0;

        // 1. Collect all captures first (Brazilian rules: backward captures + flying kings!)
        for (int r = 0; r < 8; ++r) {
            if (onlyR >= 0 && r != onlyR) continue;
            for (int c = 0; c < 8; ++c) {
                if (onlyC >= 0 && c != onlyC) continue;
                int8_t p = b[r][c];
                if (p == 0 || (p > 0 ? 1 : -1) != side) continue;
                bool king = (abs(p) == 2);

                for (int d = 0; d < 4; ++d) {
                    int dr = diag[d][0], dc = diag[d][1];
                    if (!king) {
                        int mr = r + dr, mc = c + dc;
                        int lr = r + 2 * dr, lc = c + 2 * dc;
                        if (inBounds(lr, lc) && b[mr][mc] != 0 && (b[mr][mc] > 0 ? 1 : -1) == -side && b[lr][lc] == 0) {
                            if (capCnt < maxOut) out[capCnt++] = {(int8_t)r, (int8_t)c, (int8_t)lr, (int8_t)lc, (int8_t)mr, (int8_t)mc};
                        }
                    } else {
                        int nr = r + dr, nc = c + dc;
                        int enemyR = -1, enemyC = -1;
                        while (inBounds(nr, nc)) {
                            if (b[nr][nc] != 0) {
                                if ((b[nr][nc] > 0 ? 1 : -1) == -side && enemyR < 0) {
                                    enemyR = nr; enemyC = nc;
                                } else {
                                    break;
                                }
                            } else if (enemyR >= 0) {
                                if (capCnt < maxOut) out[capCnt++] = {(int8_t)r, (int8_t)c, (int8_t)nr, (int8_t)nc, (int8_t)enemyR, (int8_t)enemyC};
                            }
                            nr += dr; nc += dc;
                        }
                    }
                }
            }
        }

        if (capCnt > 0) {
            hasCap = true;
            return capCnt;
        }

        hasCap = false;
        if (onlyR >= 0 && mustContinueJump) return 0;

        // 2. Quiet moves
        int qCnt = 0;
        for (int r = 0; r < 8; ++r) {
            if (onlyR >= 0 && r != onlyR) continue;
            for (int c = 0; c < 8; ++c) {
                if (onlyC >= 0 && c != onlyC) continue;
                int8_t p = b[r][c];
                if (p == 0 || (p > 0 ? 1 : -1) != side) continue;
                bool king = (abs(p) == 2);
                int dStart = (!king && side == -1) ? 2 : 0;
                int dEnd   = (!king && side ==  1) ? 2 : 4;
                for (int d = dStart; d < dEnd; ++d) {
                    int dr = diag[d][0], dc = diag[d][1];
                    int nr = r + dr, nc = c + dc;
                    while (inBounds(nr, nc) && b[nr][nc] == 0) {
                        if (qCnt < maxOut) out[qCnt++] = {(int8_t)r, (int8_t)c, (int8_t)nr, (int8_t)nc, -1, -1};
                        if (!king) break;
                        nr += dr; nc += dc;
                    }
                }
            }
        }
        return qCnt;
    }

    void refreshAllMoves() {
        allCount = genMovesForSide(turn, allMoves, 64, mustCapture,
                                   mustContinueJump ? chainR : -1,
                                   mustContinueJump ? chainC : -1);
        memset(legalDst, 0, sizeof(legalDst));
        if (mustContinueJump) {
            selR = chainR; selC = chainC;
            for (int i = 0; i < allCount; ++i) legalDst[allMoves[i].tr][allMoves[i].tc] = true;
        }
    }

    void handleSquareSelect(int r, int c, unsigned long now) {
        if (selR >= 0 && legalDst[r][c]) {
            for (int i = 0; i < allCount; ++i) {
                if (allMoves[i].fr == selR && allMoves[i].fc == selC && allMoves[i].tr == r && allMoves[i].tc == c) {
                    commitMove(allMoves[i], now);
                    return;
                }
            }
        }
        if (mustContinueJump) return;

        // Select own piece that has at least one legal move
        bool validPiece = false;
        memset(legalDst, 0, sizeof(legalDst));
        for (int i = 0; i < allCount; ++i) {
            if (allMoves[i].fr == r && allMoves[i].fc == c) {
                legalDst[allMoves[i].tr][allMoves[i].tc] = true;
                validPiece = true;
            }
        }
        if (validPiece) {
            selR = r; selC = c;
            sendSfx("CLICK");
        } else {
            selR = selC = -1;
        }
    }

    DamaUndo applyRaw(const DamaMove& m, bool allowPromote) {
        DamaUndo u;
        u.moved = b[m.fr][m.fc];
        b[m.fr][m.fc] = 0;
        if (m.capR >= 0) {
            u.captured = b[m.capR][m.capC];
            b[m.capR][m.capC] = 0;
        }
        int8_t placed = u.moved;
        if (allowPromote && abs(placed) == 1) {
            if ((placed == 1 && m.tr == 0) || (placed == -1 && m.tr == 7)) {
                placed = (int8_t)(placed * 2);
                u.promoted = true;
            }
        }
        b[m.tr][m.tc] = placed;
        return u;
    }

    void undoRaw(const DamaMove& m, const DamaUndo& u) {
        b[m.fr][m.fc] = u.moved;
        b[m.tr][m.tc] = 0;
        if (m.capR >= 0) b[m.capR][m.capC] = u.captured;
    }

    void commitMove(const DamaMove& m, unsigned long now) {
        bool wasCap = (m.capR >= 0);
        // Apply without premature promotion first to check multi-jump chain
        applyRaw(m, false);
        lastFR = m.fr; lastFC = m.fc; lastTR = m.tr; lastTC = m.tc;
        recountPieces();

        float px = m.tc * SQ + SQ / 2.0f;
        float py = BOARD_Y + m.tr * SQ + SQ / 2.0f;
        if (wasCap) {
            spawnSparks(m.capC * SQ + SQ / 2.0f, BOARD_Y + m.capR * SQ + SQ / 2.0f, C_GOLD, 14, 2.8f);
        }

        // Check multi-jump continuation
        if (wasCap) {
            DamaMove follow[16];
            bool moreCap = false;
            int nFollow = genMovesForSide(turn, follow, 16, moreCap, m.tr, m.tc);
            if (moreCap && nFollow > 0) {
                mustContinueJump = true;
                chainR = m.tr; chainC = m.tc;
                curR = m.tr; curC = m.tc;
                refreshAllMoves();
                snprintf(statusMsg, sizeof(statusMsg), "Continue capturando!");
                sendSfx("BONUS");
                sendStateTelemetry("CHECKERS", (uint32_t)whiteLeft, (uint16_t)darkLeft);
                if (vsAi && turn == -1) {
                    aiPending = true;
                    aiThinkAtMs = now + 300;
                }
                return;
            }
        }

        // End of move: promote if landed on back rank!
        bool promoted = false;
        if (b[m.tr][m.tc] == 1 && m.tr == 0)       { b[m.tr][m.tc] = 2;  promoted = true; }
        else if (b[m.tr][m.tc] == -1 && m.tr == 7) { b[m.tr][m.tc] = -2; promoted = true; }

        mustContinueJump = false;
        chainR = chainC = -1;
        selR = selC = -1;

        turn = -turn;
        refreshAllMoves();

        if (whiteLeft == 0 || darkLeft == 0 || allCount == 0) {
            phase = 4;
            winner = (whiteLeft == 0 || (turn == 1 && allCount == 0)) ? -1 : 1;
            snprintf(statusMsg, sizeof(statusMsg), "VITORIA: %s!", (winner == 1) ? "BRANCAS" : "VERMELHAS");
            spawnSparks(120, 146, C_GOLD, 24, 3.6f);
            sendSfx((!vsAi || winner == 1) ? "CLEAR" : "DIE");
            sendStateTelemetry("CHECKERS", (uint32_t)whiteLeft, (uint16_t)darkLeft);
            return;
        }

        if (promoted) {
            spawnSparks(px, py, C_GOLD, 16, 3.0f);
            snprintf(statusMsg, sizeof(statusMsg), "COROOU DAMA!");
            sendSfx("POWER");
        } else if (wasCap) {
            snprintf(statusMsg, sizeof(statusMsg), "Peca capturada!");
            sendSfx("EAT");
        } else {
            snprintf(statusMsg, sizeof(statusMsg), "Vez das %s", (turn == 1) ? "Brancas" : "Vermelhas");
            sendSfx("CLICK");
        }

        sendStateTelemetry("CHECKERS", (uint32_t)whiteLeft, (uint16_t)darkLeft);

        if (vsAi && turn == -1 && phase == 1) {
            aiPending = true;
            aiThinkAtMs = now + 260;
        }
    }

    // ===== Alpha-Beta Checkers AI =====
    int evaluateBoard() const {
        int score = 0;
        for (int r = 0; r < 8; ++r) {
            for (int c = 0; c < 8; ++c) {
                int8_t p = b[r][c];
                if (!p) continue;
                int8_t side = (p > 0) ? 1 : -1;
                int val = (abs(p) == 2) ? 340 : 100;
                // Encourage advancing pawns & holding center
                if (abs(p) == 1) val += (side == 1) ? (7 - r) * 6 : r * 6;
                if (c >= 2 && c <= 5) val += 8;
                score += side * val;
            }
        }
        return score;
    }

    int alphaBeta(int depth, int alpha, int beta, int8_t side) {
        if (depth == 0) return side * evaluateBoard();
        DamaMove moves[64];
        bool hasCap = false;
        int n = genMovesForSide(side, moves, 64, hasCap);
        if (n == 0) return -15000 - depth * 100;
        int best = -30000;
        for (int i = 0; i < n; ++i) {
            DamaUndo u = applyRaw(moves[i], true);
            int sc = -alphaBeta(depth - 1, -beta, -alpha, -side);
            undoRaw(moves[i], u);
            if (sc > best) best = sc;
            if (sc > alpha) alpha = sc;
            if (alpha >= beta) break;
        }
        return best;
    }

    void runAiMove(unsigned long now) {
        if (allCount == 0) return;
        int bestScore = -30000;
        int bestIdx = 0;
        int d = (aiDepth == 1) ? 1 : 3;
        for (int i = 0; i < allCount; ++i) {
            DamaUndo u = applyRaw(allMoves[i], true);
            int sc = -alphaBeta(d - 1, -30000, 30000, 1);
            undoRaw(allMoves[i], u);
            sc += (aiDepth == 1) ? (int)random(-40, 41) : (int)random(-5, 6);
            if (sc > bestScore) {
                bestScore = sc;
                bestIdx = i;
            }
        }
        commitMove(allMoves[bestIdx], now);
    }
};
