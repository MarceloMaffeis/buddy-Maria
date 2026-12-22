#pragma once

#include <Arduino.h>
#include "arcade_hw.h"
#include "game_snake.h" // for GameResult

// Medieval Wood & Piece Palette
static constexpr uint16_t C_WOOD_LT    = rgb565(228, 200, 152);
static constexpr uint16_t C_WOOD_DK    = rgb565(126,  78,  46);
static constexpr uint16_t C_WOOD_LAST  = rgb565(204, 178,  92);
static constexpr uint16_t C_WOOD_LASTD = rgb565(152, 118,  52);
static constexpr uint16_t C_IVORY      = rgb565(248, 242, 224);
static constexpr uint16_t C_IVORY_SH   = rgb565(212, 198, 172);
static constexpr uint16_t C_IVORY_OUT  = rgb565( 40,  28,  20);
static constexpr uint16_t C_OBSIDIAN   = rgb565( 34,  38,  54);
static constexpr uint16_t C_OBS_HI     = rgb565( 76,  84, 112);
static constexpr uint16_t C_OBS_OUT    = rgb565(222, 198, 138);

// Piece encoding: 0 = empty; +1..+6 = White (P,N,B,R,Q,K); -1..-6 = Black
enum ChessPiece : int8_t {
    CP_NONE = 0,
    CP_P = 1, CP_N = 2, CP_B = 3, CP_R = 4, CP_Q = 5, CP_K = 6
};

struct ChessMove {
    int8_t fr, fc, tr, tc;
    int8_t promo;  // 0 or CP_Q/R/B/N
    uint8_t flags; // 1=ep, 2=castleK, 4=castleQ, 8=doublePawn
};

struct ChessUndo {
    int8_t captured = 0;
    int8_t movedPiece = 0;
    uint8_t castling = 0;
    int8_t epR = -1, epC = -1;
};

static constexpr int16_t CHESS_MAT[7] = { 0, 100, 320, 330, 500, 900, 20000 };

static constexpr int8_t PST_PAWN[64] = {
     0,  0,  0,  0,  0,  0,  0,  0,
    40, 40, 40, 45, 45, 40, 40, 40,
    12, 12, 20, 28, 28, 20, 12, 12,
     5,  5, 10, 24, 24, 10,  5,  5,
     0,  0,  0, 20, 20,  0,  0,  0,
     5, -4, -8,  0,  0, -8, -4,  5,
     5, 10, 10,-18,-18, 10, 10,  5,
     0,  0,  0,  0,  0,  0,  0,  0
};
static constexpr int8_t PST_KNIGHT[64] = {
   -40,-30,-20,-20,-20,-20,-30,-40,
   -30,-15,  0,  4,  4,  0,-15,-30,
   -20,  4, 12, 16, 16, 12,  4,-20,
   -20,  5, 16, 22, 22, 16,  5,-20,
   -20,  4, 16, 22, 22, 16,  4,-20,
   -20,  5, 12, 16, 16, 12,  5,-20,
   -30,-15,  0,  5,  5,  0,-15,-30,
   -40,-30,-20,-20,-20,-20,-30,-40
};
static constexpr int8_t PST_CENTER[64] = {
   -15,-10,-10, -5, -5,-10,-10,-15,
   -10,  0,  4,  4,  4,  4,  0,-10,
   -10,  4, 10, 12, 12, 10,  4,-10,
    -5,  6, 12, 15, 15, 12,  6, -5,
    -5,  4, 12, 15, 15, 12,  4, -5,
   -10,  6, 10, 12, 12, 10,  6,-10,
   -10,  4,  4,  4,  4,  4,  4,-10,
   -15,-10,-10, -5, -5,-10,-10,-15
};

class ChessGame {
public:
    static constexpr int BOARD_Y = 26;
    static constexpr int SQ = 30; // 8 * 30 = 240px!

    // Phases: 0=mode_select, 1=playing, 2=promo_pick, 3=paused, 4=game_over
    uint8_t phase = 0;
    int modeSel = 0; // 0=1P Facil, 1=1P Medio, 2=2 Jogadores
    bool vsAi = true;
    uint8_t aiDepth = 2; // 1=Facil, 2=Medio (with capture search)

    int8_t b[8][8];
    int8_t turn = 1; // +1 White, -1 Black
    uint8_t castling = 0x0F; // bit0=WK, bit1=WQ, bit2=BK, bit3=BQ
    int8_t epR = -1, epC = -1;

    // Selection & Cursor
    int selR = -1, selC = -1;
    int curR = 6, curC = 4;
    bool legalDst[8][8];
    ChessMove legalMoves[64];
    int legalCount = 0;

    // Last move highlight
    int8_t lastFR = -1, lastFC = -1, lastTR = -1, lastTC = -1;

    // Promotion pending
    ChessMove pendingPromo;
    int promoSel = 0; // 0=Q, 1=R, 2=B, 3=N

    // Game status
    bool inCheck = false;
    int8_t winner = 0; // 0=none, 1=White, -1=Black, 2=Draw
    char statusMsg[36] = "Vez das Brancas";
    int pauseSel = 0;
    bool aiPending = false;
    unsigned long aiThinkAtMs = 0;
    int moveNumber = 1;

    void openModeSelect() {
        phase = 0;
        modeSel = 0;
        clearEffects();
        sendSfx("CLICK");
        sendStateTelemetry("CHESS", 0, 0);
    }

    void startMatch(bool useAi, uint8_t depth) {
        vsAi = useAi;
        aiDepth = depth;
        resetBoard();
        phase = 1;
        aiPending = false;
        sendSfx("START");
        sendStateTelemetry("CHESS", (uint32_t)moveNumber, vsAi ? 1 : 2);
        ledFx.flash(36, 28, 12, 220);
    }

    void resetBoard() {
        static constexpr int8_t back[8] = { CP_R, CP_N, CP_B, CP_Q, CP_K, CP_B, CP_N, CP_R };
        memset(b, 0, sizeof(b));
        for (int c = 0; c < 8; ++c) {
            b[0][c] = -back[c];
            b[1][c] = -CP_P;
            b[6][c] =  CP_P;
            b[7][c] =  back[c];
        }
        turn = 1;
        castling = 0x0F;
        epR = epC = -1;
        selR = selC = -1;
        curR = 6; curC = 4;
        lastFR = lastFC = lastTR = lastTC = -1;
        inCheck = false;
        winner = 0;
        moveNumber = 1;
        clearSelection();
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
            if (pc.cmd == KEY_2) { startMatch(true, 2); return RES_PLAYING; }
            if (pc.cmd == KEY_3) { startMatch(false, 1); return RES_PLAYING; }
            if (pc.cmd == KEY_OK) {
                if (modeSel == 0) startMatch(true, 1);
                else if (modeSel == 1) startMatch(true, 2);
                else startMatch(false, 1);
                return RES_PLAYING;
            }
            if (ev.tapped) {
                int x = ev.tapX, y = ev.tapY;
                if (x >= 24 && x <= 216 && y >= 108 && y <= 150) { startMatch(true, 1); return RES_PLAYING; }
                if (x >= 24 && x <= 216 && y >= 160 && y <= 202) { startMatch(true, 2); return RES_PLAYING; }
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

        // Phase 2: Pawn Promotion Picker
        if (phase == 2) {
            static constexpr int8_t opts[4] = { CP_Q, CP_R, CP_B, CP_N };
            if (pc.cmd == KEY_LEFT)  { promoSel = (promoSel + 3) % 4; sendSfx("CLICK"); }
            if (pc.cmd == KEY_RIGHT) { promoSel = (promoSel + 1) % 4; sendSfx("CLICK"); }
            if (pc.cmd == KEY_1) promoSel = 0;
            if (pc.cmd == KEY_2) promoSel = 1;
            if (pc.cmd == KEY_3) promoSel = 2;
            if (pc.cmd == KEY_4) promoSel = 3;
            if (pc.cmd == KEY_OK || pc.cmd == KEY_1 || pc.cmd == KEY_2 || pc.cmd == KEY_3 || pc.cmd == KEY_4) {
                pendingPromo.promo = opts[promoSel];
                phase = 1;
                commitMove(pendingPromo, now);
                return RES_PLAYING;
            }
            if (ev.tapped && ev.tapY >= 132 && ev.tapY <= 192 && ev.tapX >= 20 && ev.tapX <= 220) {
                int idx = constrain((ev.tapX - 20) / 50, 0, 3);
                pendingPromo.promo = opts[idx];
                phase = 1;
                commitMove(pendingPromo, now);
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

        // AI Turn execution (after short readable delay)
        if (aiPending && now >= aiThinkAtMs) {
            aiPending = false;
            runAiMove(now);
            return RES_PLAYING;
        }

        if (vsAi && turn == -1) return RES_PLAYING;

        // Keyboard cursor movement & selection
        if (pc.cmd == KEY_UP)    { curR = (curR + 7) % 8; sendSfx("CLICK"); }
        if (pc.cmd == KEY_DOWN)  { curR = (curR + 1) % 8; sendSfx("CLICK"); }
        if (pc.cmd == KEY_LEFT)  { curC = (curC + 7) % 8; sendSfx("CLICK"); }
        if (pc.cmd == KEY_RIGHT) { curC = (curC + 1) % 8; sendSfx("CLICK"); }
        if (pc.cmd == KEY_OK)    { handleSquareSelect(curR, curC, now); }

        // Touch square selection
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
            c.fillCircle(12, 12, 5, (turn == 1) ? C_IVORY : C_OBSIDIAN);
            c.drawCircle(12, 12, 5, C_GOLD);
            c.setTextColor((turn == 1) ? C_IVORY : C_CYAN);
            c.setCursor(22, 5);
            if (inCheck) c.printf("%s XEQUE!", (turn == 1) ? "BRANCAS" : "PRETAS");
            else         c.printf("VEZ: %s", (turn == 1) ? "BRANCAS" : "PRETAS");
        }

        c.setTextColor(C_GOLD);
        c.setCursor(142, 5);
        c.print(vsAi ? (aiDepth == 1 ? "1P-FAC" : "1P-MED") : "2 JOG");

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
        c.drawFastHLine(0, BOARD_Y - 1, SCREEN_W, C_GOLD);

        // 8x8 Medieval Wooden Board
        bool pcOn = isPcConnected(now);
        for (int r = 0; r < 8; ++r) {
            for (int col = 0; col < 8; ++col) {
                int x = col * SQ;
                int y = BOARD_Y + r * SQ;
                bool dark = ((r + col) & 1) != 0;
                bool isLast = (r == lastFR && col == lastFC) || (r == lastTR && col == lastTC);
                uint16_t sqCol = isLast ? (dark ? C_WOOD_LASTD : C_WOOD_LAST) : (dark ? C_WOOD_DK : C_WOOD_LT);
                c.fillRect(x, y, SQ, SQ, sqCol);

                // King in check glow
                if (inCheck && b[r][col] == turn * CP_K) {
                    c.drawRect(x + 1, y + 1, SQ - 2, SQ - 2, C_RED);
                    c.drawRect(x + 2, y + 2, SQ - 4, SQ - 4, C_RED);
                }

                // Selected square glow
                if (r == selR && col == selC) {
                    c.drawRect(x, y, SQ, SQ, C_GOLD);
                    c.drawRect(x + 1, y + 1, SQ - 2, SQ - 2, C_GOLD);
                }

                // Legal destination markers
                if (legalDst[r][col]) {
                    if (b[r][col] != 0) {
                        c.drawRect(x + 1, y + 1, SQ - 2, SQ - 2, C_RED);
                        c.drawRect(x + 2, y + 2, SQ - 4, SQ - 4, C_GOLD);
                    } else {
                        c.fillCircle(x + SQ / 2, y + SQ / 2, 4, C_GREEN);
                        c.drawCircle(x + SQ / 2, y + SQ / 2, 5, C_BG_DARK);
                    }
                }

                // Piece silhouette
                if (b[r][col] != 0) {
                    drawMedievalPiece(c, x, y, b[r][col]);
                }

                // Keyboard cursor
                if (pcOn && phase == 1 && r == curR && col == curC) {
                    c.drawRect(x, y, SQ, SQ, C_CYAN);
                    c.drawRect(x + 1, y + 1, SQ - 2, SQ - 2, C_WHITE);
                }
            }
        }

        // Bottom Bar (266..319)
        c.fillRect(0, 266, SCREEN_W, 54, C_BG_DARK);
        c.drawFastHLine(0, 266, SCREEN_W, C_GOLD);

        if (phase == 4) {
            drawCenteredText(c, statusMsg, 120, 271, 1, C_GOLD);
            drawNeonButton(c, 8, 286, 108, 28, "JOGAR DE NOVO", C_GREEN, C_PANEL, C_WHITE, 1);
            drawNeonButton(c, 124, 286, 108, 28, "MENU JOGOS", C_PINK, C_PANEL, C_WHITE, 1);
        } else {
            c.setTextSize(1);
            c.setTextColor(inCheck ? C_RED : C_SILVER);
            c.setCursor(8, 273);
            c.print(statusMsg);
            c.setTextColor(C_GOLD);
            c.setCursor(8, 289);
            c.printf("Jogada #%d", moveNumber);
            c.setTextColor(C_GRAY);
            c.setCursor(8, 304);
            c.print("Toque ou Setas+OK");

            drawNeonButton(c, 112, 276, 58, 34, "MODO", C_CYAN, C_PANEL, C_WHITE, 1);
            drawNeonButton(c, 176, 276, 58, 34, "MENU", C_PINK, C_PANEL, C_WHITE, 1);
        }

        updateAndDrawEffects(c);

        // Promotion Modal
        if (phase == 2) {
            c.fillRoundRect(14, 106, 212, 98, 10, C_PANEL);
            c.drawRoundRect(14, 106, 212, 98, 10, C_GOLD);
            drawCenteredText(c, "PROMOCAO! ESCOLHA:", 120, 114, 1, C_GOLD);
            static constexpr int8_t opts[4] = { CP_Q, CP_R, CP_B, CP_N };
            static constexpr const char* names[4] = { "RAIN", "TORR", "BISP", "CAVA" };
            for (int i = 0; i < 4; ++i) {
                int px = 22 + i * 50;
                c.fillRoundRect(px, 132, 46, 60, 6, (i == promoSel) ? C_PANEL_HI : C_WOOD_DK);
                c.drawRoundRect(px, 132, 46, 60, 6, (i == promoSel) ? C_WHITE : C_GOLD);
                drawMedievalPiece(c, px + 8, 136, (int8_t)(turn * opts[i]));
                drawCenteredText(c, names[i], px + 23, 176, 1, C_WHITE);
            }
        }

        // Pause Overlay
        if (phase == 3) {
            c.fillRoundRect(30, 86, 180, 174, 12, C_PANEL);
            c.drawRoundRect(30, 86, 180, 174, 12, C_GOLD);
            drawCenteredText(c, "XADREZ", 120, 98, 2, C_GOLD);
            drawNeonButton(c, 45, 122, 150, 34, "CONTINUAR",     C_GREEN, pauseSel == 0 ? C_PANEL_HI : C_BG, C_WHITE, 1);
            drawNeonButton(c, 45, 166, 150, 34, "TROCAR MODO",   C_CYAN,  pauseSel == 1 ? C_PANEL_HI : C_BG, C_WHITE, 1);
            drawNeonButton(c, 45, 210, 150, 34, "VOLTAR AO MENU", C_PINK, pauseSel == 2 ? C_PANEL_HI : C_BG, C_WHITE, 1);
        }

        if (phase == 4 && winner == 1) ledFx.update(now, 0, 0, 0, true);
        else if (inCheck) ledFx.update(now, 42, 4, 4, false);
        else ledFx.update(now, 26, 20, 8, false);
    }

private:
    void renderModeSelect(GFXcanvas16& c, unsigned long now) {
        c.fillScreen(C_BG);
        c.fillRoundRect(12, 12, 216, 82, 12, C_PANEL);
        c.drawRoundRect(12, 12, 216, 82, 12, C_GOLD);
        // Decorative medieval King + Knight flanking title
        drawMedievalPiece(c, 22, 36, CP_K);
        drawMedievalPiece(c, 188, 36, -CP_N);
        drawCenteredText(c, "XADREZ", 120, 24, 2, C_GOLD);
        drawCenteredText(c, "MEDIEVAL", 120, 46, 2, C_IVORY);
        drawCenteredText(c, "Regras Oficiais", 120, 72, 1, C_SILVER);

        drawNeonButton(c, 24, 108, 192, 42, "1P · FACIL (vs Buddy)", C_GREEN,  modeSel == 0 ? C_PANEL_HI : C_PANEL, C_WHITE, 1);
        drawNeonButton(c, 24, 160, 192, 42, "1P · MEDIO (vs Buddy)", C_GOLD,   modeSel == 1 ? C_PANEL_HI : C_PANEL, C_WHITE, 1);
        drawNeonButton(c, 24, 212, 192, 42, "2 JOGADORES (Local)",   C_CYAN,   modeSel == 2 ? C_PANEL_HI : C_PANEL, C_WHITE, 1);
        drawNeonButton(c, 60, 270, 120, 34, "VOLTAR",                C_PINK,   C_BG_DARK, C_WHITE, 1);
        ledFx.update(now, 28, 20, 6, false);
    }

    // ===== Medieval Silhouette Renderer (30x30 px per square) =====
    void drawMedievalPiece(GFXcanvas16& c, int x, int y, int8_t piece) {
        bool isW = (piece > 0);
        int8_t type = abs(piece);
        uint16_t fill = isW ? C_IVORY     : C_OBSIDIAN;
        uint16_t hi   = isW ? C_WHITE     : C_OBS_HI;
        uint16_t out  = isW ? C_IVORY_OUT : C_OBS_OUT;
        uint16_t trim = C_GOLD;

        // Shared sturdy medieval pedestal base (y+22..y+27)
        c.fillRoundRect(x + 5, y + 23, 20, 5, 2, out);
        c.fillRoundRect(x + 6, y + 24, 18, 3, 1, fill);

        if (type == CP_P) {
            // Medieval Foot-Soldier Pawn
            c.fillTriangle(x + 15, y + 11, x + 7, y + 23, x + 23, y + 23, out);
            c.fillTriangle(x + 15, y + 13, x + 9, y + 22, x + 21, y + 22, fill);
            c.fillRect(x + 10, y + 13, 10, 3, out);
            c.fillRect(x + 11, y + 14, 8, 1, trim);
            c.fillCircle(x + 15, y + 9, 5, out);
            c.fillCircle(x + 15, y + 9, 4, fill);
            c.drawPixel(x + 13, y + 7, hi);
        } else if (type == CP_R) {
            // Medieval Castle Tower Rook (crenellated battlements)
            c.fillRect(x + 8, y + 11, 14, 13, out);
            c.fillRect(x + 9, y + 12, 12, 11, fill);
            // Battlements (3 merlons)
            c.fillRect(x + 6,  y + 5, 18, 6, out);
            c.fillRect(x + 7,  y + 6, 4, 4, fill);
            c.fillRect(x + 13, y + 6, 4, 4, fill);
            c.fillRect(x + 19, y + 6, 4, 4, fill);
            c.fillRect(x + 7,  y + 10, 16, 2, trim);
            // Stone arch window
            c.fillRect(x + 14, y + 15, 2, 4, out);
        } else if (type == CP_N) {
            // Medieval Warhorse Knight
            c.fillTriangle(x + 9, y + 23, x + 12, y + 7, x + 22, y + 23, out);
            c.fillTriangle(x + 10, y + 22, x + 13, y + 9, x + 20, y + 22, fill);
            // Snout facing left + crest + ear
            c.fillTriangle(x + 14, y + 6, x + 6, y + 13, x + 16, y + 15, out);
            c.fillTriangle(x + 14, y + 8, x + 8, y + 13, x + 15, y + 14, fill);
            c.fillTriangle(x + 12, y + 7, x + 15, y + 3, x + 18, y + 7, out); // Ear
            c.fillTriangle(x + 16, y + 7, x + 22, y + 11, x + 21, y + 21, out); // Mane
            c.drawLine(x + 18, y + 9, x + 20, y + 19, trim); // Mane trim
            c.drawPixel(x + 12, y + 10, isW ? C_IVORY_OUT : C_GOLD); // Eye
        } else if (type == CP_B) {
            // Medieval Mitre Bishop
            c.fillTriangle(x + 15, y + 4, x + 8, y + 23, x + 22, y + 23, out);
            c.fillTriangle(x + 15, y + 6, x + 10, y + 22, x + 20, y + 22, fill);
            c.fillCircle(x + 15, y + 11, 5, out);
            c.fillCircle(x + 15, y + 11, 4, fill);
            c.fillCircle(x + 15, y + 4, 2, trim); // Top finial
            c.drawLine(x + 13, y + 10, x + 17, y + 13, out); // Mitre cleft
            c.drawFastHLine(x + 10, y + 17, 10, trim);
        } else if (type == CP_Q) {
            // Medieval Royal Queen (5-point jeweled crown)
            c.fillTriangle(x + 15, y + 10, x + 7, y + 23, x + 23, y + 23, out);
            c.fillTriangle(x + 15, y + 12, x + 9, y + 22, x + 21, y + 22, fill);
            c.fillRect(x + 8, y + 12, 14, 3, trim);
            // Crown points
            c.fillTriangle(x + 7,  y + 13, x + 6,  y + 6, x + 11, y + 13, out);
            c.fillTriangle(x + 11, y + 13, x + 15, y + 4, x + 19, y + 13, out);
            c.fillTriangle(x + 19, y + 13, x + 24, y + 6, x + 23, y + 13, out);
            c.fillTriangle(x + 12, y + 12, x + 15, y + 6, x + 18, y + 12, fill);
            c.fillCircle(x + 6,  y + 5, 1, trim);
            c.fillCircle(x + 15, y + 4, 2, trim);
            c.fillCircle(x + 24, y + 5, 1, trim);
        } else if (type == CP_K) {
            // Medieval Imperial King (Cross + Crown)
            c.fillRect(x + 14, y + 2, 3, 7, trim); // Imperial cross vertical
            c.fillRect(x + 12, y + 4, 7, 2, trim); // Imperial cross horizontal
            c.fillRoundRect(x + 8, y + 8, 14, 6, 3, out);
            c.fillRoundRect(x + 9, y + 9, 12, 4, 2, fill);
            c.drawFastHLine(x + 9, y + 12, 12, trim);
            c.fillTriangle(x + 15, y + 11, x + 7, y + 23, x + 23, y + 23, out);
            c.fillTriangle(x + 15, y + 13, x + 9, y + 22, x + 21, y + 22, fill);
            c.drawFastVLine(x + 15, y + 15, 7, trim);
        }
    }

    // ===== Chess Rules Engine =====
    bool inBounds(int r, int c) const { return r >= 0 && r < 8 && c >= 0 && c < 8; }

    bool isSquareAttacked(int r, int c, int8_t bySide) const {
        // Pawn attacks
        int pr = r + bySide; // White (+1) pawns sit at r+1 and attack r
        if (inBounds(pr, c - 1) && b[pr][c - 1] == bySide * CP_P) return true;
        if (inBounds(pr, c + 1) && b[pr][c + 1] == bySide * CP_P) return true;

        // Knight attacks
        static constexpr int8_t knD[8][2] = {{-2,-1},{-2,1},{-1,-2},{-1,2},{1,-2},{1,2},{2,-1},{2,1}};
        for (int i = 0; i < 8; ++i) {
            int nr = r + knD[i][0], nc = c + knD[i][1];
            if (inBounds(nr, nc) && b[nr][nc] == bySide * CP_N) return true;
        }

        // King attacks
        for (int dr = -1; dr <= 1; ++dr) {
            for (int dc = -1; dc <= 1; ++dc) {
                if (!dr && !dc) continue;
                int nr = r + dr, nc = c + dc;
                if (inBounds(nr, nc) && b[nr][nc] == bySide * CP_K) return true;
            }
        }

        // Rook / Queen straight rays
        static constexpr int8_t rD[4][2] = {{-1,0},{1,0},{0,-1},{0,1}};
        for (int i = 0; i < 4; ++i) {
            int nr = r + rD[i][0], nc = c + rD[i][1];
            while (inBounds(nr, nc)) {
                int8_t p = b[nr][nc];
                if (p != 0) {
                    if (p == bySide * CP_R || p == bySide * CP_Q) return true;
                    break;
                }
                nr += rD[i][0]; nc += rD[i][1];
            }
        }

        // Bishop / Queen diagonal rays
        static constexpr int8_t bD[4][2] = {{-1,-1},{-1,1},{1,-1},{1,1}};
        for (int i = 0; i < 4; ++i) {
            int nr = r + bD[i][0], nc = c + bD[i][1];
            while (inBounds(nr, nc)) {
                int8_t p = b[nr][nc];
                if (p != 0) {
                    if (p == bySide * CP_B || p == bySide * CP_Q) return true;
                    break;
                }
                nr += bD[i][0]; nc += bD[i][1];
            }
        }
        return false;
    }

    bool isKingInCheck(int8_t side) const {
        for (int r = 0; r < 8; ++r) {
            for (int c = 0; c < 8; ++c) {
                if (b[r][c] == side * CP_K) {
                    return isSquareAttacked(r, c, -side);
                }
            }
        }
        return false;
    }

    ChessUndo applyMoveRaw(const ChessMove& m) {
        ChessUndo u;
        u.castling = castling;
        u.epR = epR;
        u.epC = epC;
        u.movedPiece = b[m.fr][m.fc];
        u.captured = b[m.tr][m.tc];

        int8_t side = (u.movedPiece > 0) ? 1 : -1;
        b[m.fr][m.fc] = 0;

        if (m.flags & 1) { // En passant
            int capR = m.fr;
            u.captured = b[capR][m.tc];
            b[capR][m.tc] = 0;
        }
        if (m.flags & 2) { // Kingside castle
            b[m.fr][5] = b[m.fr][7];
            b[m.fr][7] = 0;
        } else if (m.flags & 4) { // Queenside castle
            b[m.fr][3] = b[m.fr][0];
            b[m.fr][0] = 0;
        }

        b[m.tr][m.tc] = (m.promo != 0) ? (int8_t)(side * m.promo) : u.movedPiece;

        // Update en passant square
        if (m.flags & 8) {
            epR = (m.fr + m.tr) / 2;
            epC = m.fc;
        } else {
            epR = epC = -1;
        }

        // Update castling rights
        if (m.fr == 7 && m.fc == 4) castling &= ~0x03;
        if (m.fr == 0 && m.fc == 4) castling &= ~0x0C;
        if ((m.fr == 7 && m.fc == 7) || (m.tr == 7 && m.tc == 7)) castling &= ~0x01;
        if ((m.fr == 7 && m.fc == 0) || (m.tr == 7 && m.tc == 0)) castling &= ~0x02;
        if ((m.fr == 0 && m.fc == 7) || (m.tr == 0 && m.tc == 7)) castling &= ~0x04;
        if ((m.fr == 0 && m.fc == 0) || (m.tr == 0 && m.tc == 0)) castling &= ~0x08;

        return u;
    }

    void undoMoveRaw(const ChessMove& m, const ChessUndo& u) {
        castling = u.castling;
        epR = u.epR;
        epC = u.epC;
        b[m.fr][m.fc] = u.movedPiece;
        if (m.flags & 1) {
            b[m.tr][m.tc] = 0;
            b[m.fr][m.tc] = u.captured;
        } else {
            b[m.tr][m.tc] = u.captured;
        }
        if (m.flags & 2) {
            b[m.fr][7] = b[m.fr][5];
            b[m.fr][5] = 0;
        } else if (m.flags & 4) {
            b[m.fr][0] = b[m.fr][3];
            b[m.fr][3] = 0;
        }
    }

    int genLegalMoves(int8_t side, ChessMove* out, int maxOut, int onlyR = -1, int onlyC = -1) {
        int cnt = 0;
        auto tryAdd = [&](ChessMove m) {
            if (cnt >= maxOut) return;
            ChessUndo u = applyMoveRaw(m);
            bool ok = !isKingInCheck(side);
            undoMoveRaw(m, u);
            if (ok) out[cnt++] = m;
        };

        for (int r = 0; r < 8; ++r) {
            if (onlyR >= 0 && r != onlyR) continue;
            for (int c = 0; c < 8; ++c) {
                if (onlyC >= 0 && c != onlyC) continue;
                int8_t p = b[r][c];
                if (p == 0 || (p > 0 ? 1 : -1) != side) continue;
                int8_t type = abs(p);

                if (type == CP_P) {
                    int dr = -side; // White moves r-1, Black moves r+1
                    int startRow = (side == 1) ? 6 : 1;
                    int promoRow = (side == 1) ? 0 : 7;
                    int nr = r + dr;
                    if (inBounds(nr, c) && b[nr][c] == 0) {
                        if (nr == promoRow) {
                            tryAdd({(int8_t)r, (int8_t)c, (int8_t)nr, (int8_t)c, CP_Q, 0});
                        } else {
                            tryAdd({(int8_t)r, (int8_t)c, (int8_t)nr, (int8_t)c, 0, 0});
                            if (r == startRow && b[r + 2 * dr][c] == 0) {
                                tryAdd({(int8_t)r, (int8_t)c, (int8_t)(r + 2 * dr), (int8_t)c, 0, 8});
                            }
                        }
                    }
                    for (int dc = -1; dc <= 1; dc += 2) {
                        int nc = c + dc;
                        if (!inBounds(nr, nc)) continue;
                        if (b[nr][nc] != 0 && (b[nr][nc] > 0 ? 1 : -1) == -side) {
                            tryAdd({(int8_t)r, (int8_t)c, (int8_t)nr, (int8_t)nc, (nr == promoRow) ? (int8_t)CP_Q : (int8_t)0, 0});
                        } else if (nr == epR && nc == epC) {
                            tryAdd({(int8_t)r, (int8_t)c, (int8_t)nr, (int8_t)nc, 0, 1});
                        }
                    }
                } else if (type == CP_N) {
                    static constexpr int8_t knD[8][2] = {{-2,-1},{-2,1},{-1,-2},{-1,2},{1,-2},{1,2},{2,-1},{2,1}};
                    for (int i = 0; i < 8; ++i) {
                        int nr = r + knD[i][0], nc = c + knD[i][1];
                        if (inBounds(nr, nc) && (b[nr][nc] == 0 || (b[nr][nc] > 0 ? 1 : -1) == -side)) {
                            tryAdd({(int8_t)r, (int8_t)c, (int8_t)nr, (int8_t)nc, 0, 0});
                        }
                    }
                } else if (type == CP_K) {
                    for (int dr = -1; dr <= 1; ++dr) {
                        for (int dc = -1; dc <= 1; ++dc) {
                            if (!dr && !dc) continue;
                            int nr = r + dr, nc = c + dc;
                            if (inBounds(nr, nc) && (b[nr][nc] == 0 || (b[nr][nc] > 0 ? 1 : -1) == -side)) {
                                tryAdd({(int8_t)r, (int8_t)c, (int8_t)nr, (int8_t)nc, 0, 0});
                            }
                        }
                    }
                    // Castling
                    int homeR = (side == 1) ? 7 : 0;
                    if (r == homeR && c == 4 && !isSquareAttacked(homeR, 4, -side)) {
                        bool canK = (side == 1) ? (castling & 0x01) : (castling & 0x04);
                        bool canQ = (side == 1) ? (castling & 0x02) : (castling & 0x08);
                        if (canK && b[homeR][5] == 0 && b[homeR][6] == 0 && b[homeR][7] == side * CP_R &&
                            !isSquareAttacked(homeR, 5, -side) && !isSquareAttacked(homeR, 6, -side)) {
                            tryAdd({(int8_t)homeR, 4, (int8_t)homeR, 6, 0, 2});
                        }
                        if (canQ && b[homeR][3] == 0 && b[homeR][2] == 0 && b[homeR][1] == 0 && b[homeR][0] == side * CP_R &&
                            !isSquareAttacked(homeR, 3, -side) && !isSquareAttacked(homeR, 2, -side)) {
                            tryAdd({(int8_t)homeR, 4, (int8_t)homeR, 2, 0, 4});
                        }
                    }
                } else {
                    static constexpr int8_t dirs[8][2] = {{-1,0},{1,0},{0,-1},{0,1},{-1,-1},{-1,1},{1,-1},{1,1}};
                    int dStart = (type == CP_B) ? 4 : 0;
                    int dEnd   = (type == CP_R) ? 4 : 8;
                    for (int d = dStart; d < dEnd; ++d) {
                        int nr = r + dirs[d][0], nc = c + dirs[d][1];
                        while (inBounds(nr, nc)) {
                            if (b[nr][nc] == 0) {
                                tryAdd({(int8_t)r, (int8_t)c, (int8_t)nr, (int8_t)nc, 0, 0});
                            } else {
                                if ((b[nr][nc] > 0 ? 1 : -1) == -side) {
                                    tryAdd({(int8_t)r, (int8_t)c, (int8_t)nr, (int8_t)nc, 0, 0});
                                }
                                break;
                            }
                            nr += dirs[d][0]; nc += dirs[d][1];
                        }
                    }
                }
            }
        }
        return cnt;
    }

    void clearSelection() {
        selR = selC = -1;
        legalCount = 0;
        memset(legalDst, 0, sizeof(legalDst));
    }

    void handleSquareSelect(int r, int c, unsigned long now) {
        // If tapping a highlighted legal destination, execute move!
        if (selR >= 0 && legalDst[r][c]) {
            for (int i = 0; i < legalCount; ++i) {
                if (legalMoves[i].tr == r && legalMoves[i].tc == c) {
                    if (legalMoves[i].promo != 0) {
                        pendingPromo = legalMoves[i];
                        promoSel = 0;
                        phase = 2;
                        sendSfx("CLICK");
                        return;
                    }
                    commitMove(legalMoves[i], now);
                    return;
                }
            }
        }

        // Otherwise select own piece
        int8_t p = b[r][c];
        if (p != 0 && (p > 0 ? 1 : -1) == turn) {
            clearSelection();
            selR = r; selC = c;
            legalCount = genLegalMoves(turn, legalMoves, 64, r, c);
            for (int i = 0; i < legalCount; ++i) {
                legalDst[legalMoves[i].tr][legalMoves[i].tc] = true;
            }
            sendSfx("CLICK");
        } else {
            clearSelection();
        }
    }

    bool isInsufficientMaterial() const {
        int minors = 0;
        for (int r = 0; r < 8; ++r) {
            for (int c = 0; c < 8; ++c) {
                int8_t t = abs(b[r][c]);
                if (t == CP_P || t == CP_R || t == CP_Q) return false;
                if (t == CP_N || t == CP_B) minors++;
            }
        }
        return minors <= 1;
    }

    void commitMove(const ChessMove& m, unsigned long now) {
        bool isCap = (b[m.tr][m.tc] != 0) || (m.flags & 1);
        applyMoveRaw(m);
        lastFR = m.fr; lastFC = m.fc; lastTR = m.tr; lastTC = m.tc;
        clearSelection();

        float px = m.tc * SQ + SQ / 2.0f;
        float py = BOARD_Y + m.tr * SQ + SQ / 2.0f;
        if (isCap) spawnSparks(px, py, C_GOLD, 12, 2.6f);

        if (turn == -1) moveNumber++;
        turn = -turn;
        inCheck = isKingInCheck(turn);

        ChessMove probe[128];
        int nMoves = genLegalMoves(turn, probe, 128);

        if (nMoves == 0) {
            phase = 4;
            if (inCheck) {
                winner = -turn;
                snprintf(statusMsg, sizeof(statusMsg), "XEQUE-MATE! %s!", (winner == 1) ? "BRANCAS" : "PRETAS");
                spawnSparks(120, 146, C_GOLD, 24, 3.6f);
                sendSfx((!vsAi || winner == 1) ? "CLEAR" : "DIE");
            } else {
                winner = 2;
                snprintf(statusMsg, sizeof(statusMsg), "AFOGADO! EMPATE!");
                sendSfx("PAUSE");
            }
            sendStateTelemetry("CHESS", (uint32_t)moveNumber, vsAi ? 1 : 2);
            return;
        }

        if (isInsufficientMaterial()) {
            phase = 4;
            winner = 2;
            snprintf(statusMsg, sizeof(statusMsg), "EMPATE (MATERIAL)");
            sendSfx("PAUSE");
            return;
        }

        if (inCheck) {
            snprintf(statusMsg, sizeof(statusMsg), "XEQUE nas %s!", (turn == 1) ? "Brancas" : "Pretas");
            sendSfx("POWER");
            ledFx.flash(45, 4, 4, 280);
        } else if (m.promo != 0 || (m.flags & 6)) {
            snprintf(statusMsg, sizeof(statusMsg), (m.promo != 0) ? "Promocao!" : "Roque!");
            sendSfx("BONUS");
        } else if (isCap) {
            snprintf(statusMsg, sizeof(statusMsg), "Peca capturada!");
            sendSfx("EAT");
        } else {
            snprintf(statusMsg, sizeof(statusMsg), "Vez das %s", (turn == 1) ? "Brancas" : "Pretas");
            sendSfx("CLICK");
        }

        sendStateTelemetry("CHESS", (uint32_t)moveNumber, vsAi ? 1 : 2);

        if (vsAi && turn == -1 && phase == 1) {
            aiPending = true;
            aiThinkAtMs = now + 260;
        }
    }

    // ===== Fast Alpha-Beta Minimax Chess AI =====
    int evaluateBoard() const {
        int score = 0;
        for (int r = 0; r < 8; ++r) {
            for (int c = 0; c < 8; ++c) {
                int8_t p = b[r][c];
                if (!p) continue;
                int8_t side = (p > 0) ? 1 : -1;
                int8_t type = abs(p);
                int idx = (side == 1) ? (r * 8 + c) : ((7 - r) * 8 + c);
                int val = CHESS_MAT[type];
                if (type == CP_P) val += PST_PAWN[idx];
                else if (type == CP_N) val += PST_KNIGHT[idx];
                else if (type == CP_B || type == CP_Q) val += PST_CENTER[idx];
                score += side * val;
            }
        }
        return score;
    }

    int alphaBeta(int depth, int alpha, int beta, int8_t side) {
        if (depth == 0) return side * evaluateBoard();
        ChessMove moves[128];
        int n = genLegalMoves(side, moves, 128);
        if (n == 0) {
            return isKingInCheck(side) ? (-19000 - depth * 100) : 0;
        }
        // Order captures first for huge alpha-beta speedup
        for (int i = 0; i < n; ++i) {
            if (b[moves[i].tr][moves[i].tc] != 0) {
                ChessMove tmp = moves[0]; moves[0] = moves[i]; moves[i] = tmp;
            }
        }
        int best = -30000;
        for (int i = 0; i < n; ++i) {
            ChessUndo u = applyMoveRaw(moves[i]);
            int sc = -alphaBeta(depth - 1, -beta, -alpha, -side);
            undoMoveRaw(moves[i], u);
            if (sc > best) best = sc;
            if (sc > alpha) alpha = sc;
            if (alpha >= beta) break;
        }
        return best;
    }

    void runAiMove(unsigned long now) {
        ChessMove moves[128];
        int n = genLegalMoves(-1, moves, 128);
        if (n == 0) return;

        int bestScore = -30000;
        int bestIdx = 0;
        int searchD = (aiDepth == 1) ? 1 : 2;

        for (int i = 0; i < n; ++i) {
            ChessUndo u = applyMoveRaw(moves[i]);
            int sc = -alphaBeta(searchD - 1, -30000, 30000, 1);
            undoMoveRaw(moves[i], u);
            // Add tiny variety in Facil mode so games feel fresh
            sc += (aiDepth == 1) ? (int)random(-35, 36) : (int)random(-4, 5);
            if (sc > bestScore) {
                bestScore = sc;
                bestIdx = i;
            }
        }
        commitMove(moves[bestIdx], now);
    }
};
