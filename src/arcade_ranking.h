#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include "arcade_hw.h"

enum GameId : uint8_t {
    GAME_SNAKE  = 0,
    GAME_PAC    = 1,
    GAME_GENIUS = 2,
    GAME_STARS  = 3,
    GAME_COUNT  = 4
};

struct ScoreEntry {
    uint32_t score = 0;
    uint16_t meta  = 0;   // Snake: len, Pac: stage, Genius: level, Stars: combo/caught
    char     name[4] = "---";
};

class ArcadeRanking {
public:
    static constexpr int TOP_N = 5;

    ScoreEntry boards[GAME_COUNT][TOP_N];
    char lastInitials[4] = "MCR";

    void begin() {
        prefs.begin("neon_arc", false);
        String saved = prefs.isKey("last_ini") ? prefs.getString("last_ini", "MCR") : String("MCR");
        if (saved.length() >= 3) {
            lastInitials[0] = saved[0];
            lastInitials[1] = saved[1];
            lastInitials[2] = saved[2];
            lastInitials[3] = '\0';
        }
        loadBoard(GAME_SNAKE,  "snk");
        loadBoard(GAME_PAC,    "pac");
        loadBoard(GAME_GENIUS, "gen");
        loadBoard(GAME_STARS,  "str");
    }

    uint32_t bestScore(GameId g) const {
        return boards[g][0].score;
    }

    bool qualifies(GameId g, uint32_t score) const {
        return score > 0 && score > boards[g][TOP_N - 1].score;
    }

    int insertScore(GameId g, uint32_t score, uint16_t meta, const char initials[4]) {
        if (score == 0) return -1;
        int pos = -1;
        for (int i = 0; i < TOP_N; ++i) {
            if (score > boards[g][i].score) {
                pos = i;
                break;
            }
        }
        if (pos < 0) return -1;

        for (int i = TOP_N - 1; i > pos; --i) {
            boards[g][i] = boards[g][i - 1];
        }
        boards[g][pos].score = score;
        boards[g][pos].meta  = meta;
        memcpy(boards[g][pos].name, initials, 3);
        boards[g][pos].name[3] = '\0';

        memcpy(lastInitials, initials, 3);
        lastInitials[3] = '\0';
        prefs.putString("last_ini", lastInitials);

        saveBoard(g, prefixFor(g));
        return pos;
    }

    void resetAll() {
        for (int g = 0; g < GAME_COUNT; ++g) {
            for (int i = 0; i < TOP_N; ++i) {
                boards[g][i].score = 0;
                boards[g][i].meta  = 0;
                strcpy(boards[g][i].name, "---");
            }
            saveBoard((GameId)g, prefixFor((GameId)g));
        }
    }

private:
    Preferences prefs;

    static const char* prefixFor(GameId g) {
        if (g == GAME_SNAKE)  return "snk";
        if (g == GAME_PAC)    return "pac";
        if (g == GAME_GENIUS) return "gen";
        return "str";
    }

    void loadBoard(GameId g, const char* prefix) {
        char key[16];
        for (int i = 0; i < TOP_N; ++i) {
            snprintf(key, sizeof(key), "%s_s%d", prefix, i);
            boards[g][i].score = prefs.getUInt(key, 0);
            snprintf(key, sizeof(key), "%s_m%d", prefix, i);
            boards[g][i].meta = prefs.getUShort(key, 0);
            snprintf(key, sizeof(key), "%s_n%d", prefix, i);
            String n = prefs.isKey(key) ? prefs.getString(key, "---") : String("---");
            if (n.length() >= 3) {
                boards[g][i].name[0] = n[0];
                boards[g][i].name[1] = n[1];
                boards[g][i].name[2] = n[2];
                boards[g][i].name[3] = '\0';
            } else {
                strcpy(boards[g][i].name, "---");
            }
        }
    }

    void saveBoard(GameId g, const char* prefix) {
        char key[16];
        for (int i = 0; i < TOP_N; ++i) {
            snprintf(key, sizeof(key), "%s_s%d", prefix, i);
            prefs.putUInt(key, boards[g][i].score);
            snprintf(key, sizeof(key), "%s_m%d", prefix, i);
            prefs.putUShort(key, boards[g][i].meta);
            snprintf(key, sizeof(key), "%s_n%d", prefix, i);
            prefs.putString(key, boards[g][i].name);
        }
    }
};

static ArcadeRanking ranking;
