/*
 * game.c -- SPACE SHOOTER DELUXE (Penembak Luar Angkasa Mini) untuk RV32 Game Kit
 *
 * Fitur Wajib (Bagian G & G.3):
 *   - Kontrol keyboard: Panah Kiri/Kanan (atau A/D), Spasi (tembak),
 *     Enter (mulai/ulang), P (jeda), ESC (menu), Panah Atas/Bawah (pilih level).
 *   - Sinkron 60 FPS memakai wait_vsync().
 *   - Skor tampil di layar VGA dan 7-segment (score_show).
 *   - 3 baris musuh (3x7 = 21 musuh) bergerak berbaris kiri-kanan & turun di tepi.
 *   - Maksimal 3 peluru pemain di layar (MAX_PBULLETS = 3), menghancurkan musuh.
 *   - Kondisi kalah (musuh mencapai baris pemain / nyawa habis) & menang
 *     (semua gelombang bersih), dapat diulang tanpa reset board.
 *
 * Peningkatan Visual & Gameplay (Bagian G.3 & G.4):
 *   - Latar bintang parallax 2 lapis bergerak mulus tanpa merusak sprite/perisai.
 *   - Sprite 2 lapis warna (bodi + inti/kokpit) + animasi 2 frame untuk semua musuh.
 *   - Animasi api pendorong (thruster) pesawat pemain & efek kedip saat kebal.
 *   - Efek ledakan partikel multi-warna (kuning -> oranye -> merah) + popup skor.
 *   - Mystery UFO merah melintas di atas arena (bonus poin + jatuhkan Power-Up).
 *   - Sistem Power-Up jatuh:
 *       [T] TRIPLE SHOT : tembakan menyebar 3 arah sekaligus
 *       [R] RAPID FIRE  : jeda tembak super cepat
 *       [S] SHIELD FIX  : memperbaiki perisai yang rusak
 *       [H] +1 NYAWA    : tambah 1 nyawa (maks 4)
 *   - Sistem Combo (x1..x4) untuk tembakan beruntun yang cepat.
 *   - Musuh komandan berzirah (2 HP) di Gelombang 2 & 3 dengan efek kilat kena.
 *   - Layar Menu dengan judul berbayang 3D, bintang bergerak, preview musuh & UFO,
 *     serta teks berkedip; layar Jeda, Wave Clear, dan Game Over yang rapi.
 *   - Rendering diferensial murni (tanpa fb_clear per frame) & fixed-point x16.
 */

#include "hal.h"

/* ---- Palet Warna Tambahan (RGB332: rrrgggbb) ---------------------------- */
#define COL_STAR_FAR    RGB(64, 96, 128)    /* biru redup bintang jauh */
#define COL_STAR_NEAR   RGB(192, 224, 255)  /* putih kebiruan bintang dekat */
#define COL_HUD_LINE    RGB(32, 96, 192)    /* garis pemisah HUD */
#define COL_SHADOW      RGB(64, 32, 128)    /* bayangan judul 3D */
#define COL_DARKRED     RGB(128, 0, 0)
#define COL_DARKGREEN   RGB(0, 128, 64)
#define COL_GOLD        RGB(255, 192, 0)
#define COL_PINK        RGB(255, 96, 192)
#define COL_SKY         RGB(64, 192, 255)

/* ---- Konstanta Arena & Objek -------------------------------------------- */
#define HUD_H           11
#define PLAY_LEFT       4
#define PLAY_RIGHT      156
#define PLAY_TOP        14

#define PLAYER_W        8
#define PLAYER_H        6
#define PLAYER_Y        106
#define PLAYER_SPEED_FP 26      /* 1.625 px/frame (fixed-point x16) */
#define PLAYER_LIVES    3
#define PLAYER_MAXLIVES 4

#define ENEMY_ROWS      3
#define ENEMY_COLS      7
#define ENEMY_COUNT     (ENEMY_ROWS * ENEMY_COLS)
#define ENEMY_W         8
#define ENEMY_H         6
#define ENEMY_SPACING_Y 12
#define ENEMY_STEP_X    2
#define ENEMY_DROP_Y    5

#define MAX_PBULLETS    3       /* Sesuai petunjuk jobsheet: maks 3 peluru */
#define MAX_EBULLETS    4
#define BULLET_W        2
#define BULLET_H        4

#define SHIELD_COUNT    3
#define SHIELD_COLS     6
#define SHIELD_ROWS     3
#define SHIELD_CELL     3
#define SHIELD_Y        90

#define MAX_STARS       22
#define MAX_PARTICLES   24
#define MAX_POPUPS      4
#define MAX_POWERUPS    2
#define MAX_WAVES       3

#define UFO_W           8
#define UFO_H           5
#define UFO_Y           14

/* ---- Sprite 1-bit per piksel (lebar 8) ---------------------------------- */

/* Pesawat Pemain: bodi + kokpit terpisah untuk efek 2 warna */
static const uint8_t spr_player_body[PLAYER_H] = {
    0x18, /* ...##... */
    0x18, /* ...##... */
    0x3C, /* ..####.. */
    0x66, /* .##..##. */
    0xFF, /* ######## */
    0xA5  /* #.#..#.# */
};
static const uint8_t spr_player_cockpit[PLAYER_H] = {
    0x00,
    0x00,
    0x00,
    0x18, /* ...##... */
    0x18, /* ...##... */
    0x00
};

/* Mini ikon nyawa di HUD (5x4) */
static const uint8_t spr_life[4] = {
    0x20, /* ..#..... */
    0x70, /* .###.... */
    0xF8, /* #####... */
    0xA8  /* #.#.#... */
};

/* Baris 0: Komandan UFO (2 frame animasi + inti) */
static const uint8_t spr_e0_f0[ENEMY_H] = {
    0x3C, /* ..####.. */
    0x7E, /* .######. */
    0xDB, /* ##.##.## */
    0xFF, /* ######## */
    0x24, /* ..#..#.. */
    0x42  /* .#....#. */
};
static const uint8_t spr_e0_f1[ENEMY_H] = {
    0x3C, /* ..####.. */
    0x7E, /* .######. */
    0xDB, /* ##.##.## */
    0xFF, /* ######## */
    0x5A, /* .#.##.#. */
    0x81  /* #......# */
};
static const uint8_t spr_e0_core[ENEMY_H] = {
    0x00, 0x00, 0x24, 0x00, 0x00, 0x00
};

/* Baris 1: Kepiting Luar Angkasa (2 frame animasi + inti) */
static const uint8_t spr_e1_f0[ENEMY_H] = {
    0x42, /* .#....#. */
    0x24, /* ..#..#.. */
    0x7E, /* .######. */
    0xDB, /* ##.##.## */
    0xFF, /* ######## */
    0x81  /* #......# */
};
static const uint8_t spr_e1_f1[ENEMY_H] = {
    0x24, /* ..#..#.. */
    0x5A, /* .#.##.#. */
    0xFF, /* ######## */
    0xDB, /* ##.##.## */
    0x7E, /* .######. */
    0x42  /* .#....#. */
};
static const uint8_t spr_e1_core[ENEMY_H] = {
    0x00, 0x00, 0x00, 0x24, 0x00, 0x00
};

/* Baris 2: Gurita Mini (2 frame animasi + inti) */
static const uint8_t spr_e2_f0[ENEMY_H] = {
    0x18, /* ...##... */
    0x3C, /* ..####.. */
    0x7E, /* .######. */
    0x5A, /* .#.##.#. */
    0x3C, /* ..####.. */
    0x66  /* .##..##. */
};
static const uint8_t spr_e2_f1[ENEMY_H] = {
    0x18, /* ...##... */
    0x3C, /* ..####.. */
    0x7E, /* .######. */
    0x5A, /* .#.##.#. */
    0x3C, /* ..####.. */
    0x99  /* #..##..# */
};
static const uint8_t spr_e2_core[ENEMY_H] = {
    0x00, 0x00, 0x00, 0x24, 0x00, 0x00
};

/* Mystery Bonus UFO (8x5) */
static const uint8_t spr_ufo_body[UFO_H] = {
    0x18, /* ...##... */
    0x7E, /* .######. */
    0xFF, /* ######## */
    0xDB, /* ##.##.## */
    0x24  /* ..#..#.. */
};
static const uint8_t spr_ufo_lights[UFO_H] = {
    0x00, 0x00, 0x5A, 0x00, 0x00
};

static const uint8_t *const enemy_spr[ENEMY_ROWS][2] = {
    { spr_e0_f0, spr_e0_f1 },
    { spr_e1_f0, spr_e1_f1 },
    { spr_e2_f0, spr_e2_f1 }
};
static const uint8_t *const enemy_core[ENEMY_ROWS] = {
    spr_e0_core, spr_e1_core, spr_e2_core
};
static const uint8_t enemy_col[ENEMY_ROWS] = {
    COLOR_MAGENTA, COLOR_CYAN, COLOR_GREEN
};
static const uint8_t enemy_core_col[ENEMY_ROWS] = {
    COLOR_YELLOW, COLOR_WHITE, COL_GOLD
};
static const int enemy_pts[ENEMY_ROWS] = { 30, 20, 10 };
static const int shield_x_pos[SHIELD_COUNT] = { 26, 71, 116 };

/* ---- Struktur Data & State Machine -------------------------------------- */
typedef enum {
    ST_MENU,
    ST_PLAY,
    ST_PAUSE,
    ST_WAVECLEAR,
    ST_GAMEOVER
} state_t;

typedef enum {
    PWR_TRIPLE = 0,
    PWR_RAPID  = 1,
    PWR_SHIELD = 2,
    PWR_LIFE   = 3
} pwr_kind_t;

typedef struct {
    int x, y;
    uint8_t alive;
    uint8_t type;       /* 0..2 sesuai baris */
    uint8_t hp;         /* 1 atau 2 (komandan berzirah di wave >= 2) */
    uint8_t flash;      /* kilat putih saat kena tapi belum hancur */
} enemy_t;

typedef struct {
    int x_fp, y_fp;
    int vx_fp, vy_fp;
    uint8_t active;
    uint8_t color;
} bullet_t;

typedef struct {
    int x_fp, y_fp;
    int vx_fp, vy_fp;
    uint8_t life;
    uint8_t color;
} particle_t;

typedef struct {
    int x, y;
    int val;
    uint8_t life;
    uint8_t color;
} popup_t;

typedef struct {
    int x, y_fp;
    uint8_t active;
    uint8_t kind;
} powerup_t;

typedef struct {
    int x;
    int y_fp;
    int vy_fp;
    uint8_t color;
} star_t;

typedef struct {
    int x_fp;
    int vx_fp;
    uint8_t active;
    int spawn_timer;
} ufo_t;

typedef struct {
    state_t state;
    int score;
    int hi_score;
    int wave;
    int difficulty;     /* 0 = MUDAH, 1 = NORMAL, 2 = SULIT */
    int win;
    int screen_ver;

    /* Efek layar & combo */
    int border_flash;
    uint8_t border_col;
    int combo;
    int combo_timer;

    /* Pemain */
    int player_x_fp;
    int lives;
    int fire_cd;
    int invuln_timer;
    int triple_timer;
    int rapid_timer;

    /* Musuh */
    enemy_t enemies[ENEMY_COUNT];
    int enemies_alive;
    int enemy_dir;
    int enemy_anim;
    int enemy_move_timer;
    int enemy_fire_timer;

    /* Bonus UFO */
    ufo_t ufo;

    /* Peluru, partikel, popup, power-up, bintang */
    bullet_t   pbullets[MAX_PBULLETS];
    bullet_t   ebullets[MAX_EBULLETS];
    particle_t particles[MAX_PARTICLES];
    popup_t    popups[MAX_POPUPS];
    powerup_t  powerups[MAX_POWERUPS];
    star_t     stars[MAX_STARS];

    /* Perisai: HP 0 (hancur), 1 (retak), 2 (utuh) */
    uint8_t shields[SHIELD_COUNT][SHIELD_ROWS][SHIELD_COLS];
} game_t;

/* ---- Fungsi Bantu Internal ---------------------------------------------- */
static int aabb_overlap(int ax, int ay, int aw, int ah,
                        int bx, int by, int bw, int bh)
{
    return (ax < bx + bw) && (ax + aw > bx) &&
           (ay < by + bh) && (ay + ah > by);
}

static void init_stars(game_t *g)
{
    for (int i = 0; i < MAX_STARS; i++) {
        uint16_t r = rand16();
        g->stars[i].x = 2 + (int)(r % (SCREEN_W - 4));
        g->stars[i].y_fp = (int)((HUD_H + 2 + ((r >> 8) % (SCREEN_H - HUD_H - 4))) << 4);
        if (i & 1) {
            g->stars[i].vy_fp = 6;      /* bintang dekat: lebih cepat */
            g->stars[i].color = COL_STAR_NEAR;
        } else {
            g->stars[i].vy_fp = 3;      /* bintang jauh: lambat */
            g->stars[i].color = COL_STAR_FAR;
        }
    }
}

static void update_stars(game_t *g, int min_y)
{
    for (int i = 0; i < MAX_STARS; i++) {
        g->stars[i].y_fp += g->stars[i].vy_fp;
        if ((g->stars[i].y_fp >> 4) >= SCREEN_H - 1) {
            g->stars[i].y_fp = min_y << 4;
            g->stars[i].x = 2 + (int)(rand16() % (SCREEN_W - 4));
        }
    }
}

static void spawn_explosion(game_t *g, int cx, int cy, uint8_t main_col, int count)
{
    static const int8_t vx_tbl[8] = { 18, -18,  12, -12,  22, -22,   6,  -6 };
    static const int8_t vy_tbl[8] = { -14, -14,  14,  14,   2,   2, -20,  18 };
    int spawned = 0;
    for (int i = 0; i < MAX_PARTICLES && spawned < count; i++) {
        if (g->particles[i].life == 0) {
            int k = (spawned + (int)(rand16() & 7)) & 7;
            g->particles[i].x_fp = cx << 4;
            g->particles[i].y_fp = cy << 4;
            g->particles[i].vx_fp = vx_tbl[k];
            g->particles[i].vy_fp = vy_tbl[k];
            g->particles[i].life = (uint8_t)(10 + (rand16() & 7));
            g->particles[i].color = (spawned & 1) ? COLOR_YELLOW : main_col;
            spawned++;
        }
    }
}

static void spawn_popup(game_t *g, int x, int y, int val, uint8_t col)
{
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (g->popups[i].life == 0) {
            if (x < PLAY_LEFT) x = PLAY_LEFT;
            if (x > SCREEN_W - 18) x = SCREEN_W - 18;
            g->popups[i].x = x;
            g->popups[i].y = y;
            g->popups[i].val = val;
            g->popups[i].life = 28;
            g->popups[i].color = col;
            return;
        }
    }
}

static void spawn_powerup(game_t *g, int x, int y, int force_kind)
{
    for (int i = 0; i < MAX_POWERUPS; i++) {
        if (!g->powerups[i].active) {
            g->powerups[i].x = x;
            g->powerups[i].y_fp = y << 4;
            g->powerups[i].active = 1;
            if (force_kind >= 0) {
                g->powerups[i].kind = (uint8_t)force_kind;
            } else {
                g->powerups[i].kind = (uint8_t)(rand16() & 3);
            }
            return;
        }
    }
}

static void init_shields(game_t *g)
{
    for (int s = 0; s < SHIELD_COUNT; s++) {
        for (int r = 0; r < SHIELD_ROWS; r++) {
            for (int c = 0; c < SHIELD_COLS; c++) {
                if (r == SHIELD_ROWS - 1 && (c == 2 || c == 3))
                    g->shields[s][r][c] = 0;
                else
                    g->shields[s][r][c] = 2;
            }
        }
    }
}

static void repair_shields(game_t *g)
{
    for (int s = 0; s < SHIELD_COUNT; s++) {
        for (int r = 0; r < SHIELD_ROWS; r++) {
            for (int c = 0; c < SHIELD_COLS; c++) {
                if (r == SHIELD_ROWS - 1 && (c == 2 || c == 3)) continue;
                if (g->shields[s][r][c] < 2) g->shields[s][r][c]++;
            }
        }
    }
}

static void init_wave(game_t *g, int wave)
{
    g->wave = wave;
    g->enemies_alive = ENEMY_COUNT;
    g->enemy_dir = 1;
    g->enemy_anim = 0;
    g->enemy_move_timer = 0;
    g->enemy_fire_timer = 45;

    int start_y = PLAY_TOP + 8 + ((wave - 1) << 1);
    int idx = 0;
    for (int r = 0; r < ENEMY_ROWS; r++) {
        for (int c = 0; c < ENEMY_COLS; c++) {
            g->enemies[idx].x     = 24 + (c << 4);
            g->enemies[idx].y     = start_y + r * ENEMY_SPACING_Y;
            g->enemies[idx].alive = 1;
            g->enemies[idx].type  = (uint8_t)r;
            /* Komandan baris atas berzirah (2 HP) mulai gelombang 2 */
            g->enemies[idx].hp    = (r == 0 && wave >= 2) ? 2 : 1;
            g->enemies[idx].flash = 0;
            idx++;
        }
    }

    g->ufo.active = 0;
    g->ufo.spawn_timer = 260 + (int)(rand16() & 127);

    for (int i = 0; i < MAX_PBULLETS; i++)  g->pbullets[i].active = 0;
    for (int i = 0; i < MAX_EBULLETS; i++)  g->ebullets[i].active = 0;
    for (int i = 0; i < MAX_PARTICLES; i++) g->particles[i].life = 0;
    for (int i = 0; i < MAX_POPUPS; i++)    g->popups[i].life = 0;
    for (int i = 0; i < MAX_POWERUPS; i++)  g->powerups[i].active = 0;
    g->fire_cd = 10;
}

static void start_new_game(game_t *g)
{
    g->score = 0;
    g->win = 0;
    g->lives = PLAYER_LIVES;
    g->player_x_fp = ((SCREEN_W - PLAYER_W) >> 1) << 4;
    g->invuln_timer = 0;
    g->triple_timer = 0;
    g->rapid_timer = 0;
    g->combo = 0;
    g->combo_timer = 0;
    g->border_flash = 0;
    init_shields(g);
    init_wave(g, 1);
    g->state = ST_PLAY;
    g->screen_ver++;
}

static int calc_enemy_interval(const game_t *g)
{
    int base = 18 - (g->wave << 2) - (g->difficulty << 1);
    int bonus_slow = g->enemies_alive >> 2;
    int interval = base + bonus_slow;
    if (interval < 2) interval = 2;
    return interval;
}

static int hit_shield(game_t *g, int bx, int by, int bw, int bh)
{
    for (int s = 0; s < SHIELD_COUNT; s++) {
        int sx = shield_x_pos[s];
        if (!aabb_overlap(bx, by, bw, bh,
                          sx, SHIELD_Y,
                          SHIELD_COLS * SHIELD_CELL,
                          SHIELD_ROWS * SHIELD_CELL)) {
            continue;
        }
        for (int r = 0; r < SHIELD_ROWS; r++) {
            for (int c = 0; c < SHIELD_COLS; c++) {
                if (g->shields[s][r][c] == 0) continue;
                int cx = sx + c * SHIELD_CELL;
                int cy = SHIELD_Y + r * SHIELD_CELL;
                if (aabb_overlap(bx, by, bw, bh, cx, cy, SHIELD_CELL, SHIELD_CELL)) {
                    g->shields[s][r][c]--;
                    return 1;
                }
            }
        }
    }
    return 0;
}

static void spawn_player_bullet(game_t *g)
{
    int px = (g->player_x_fp >> 4) + 3;
    int cd = (g->rapid_timer > 0) ? 5 : 10;

    if (g->triple_timer > 0) {
        /* Gunakan slot yang tersedia (maks 3 peluru) untuk tembakan menyebar */
        static const int8_t spread_vx[3] = { -8, 0, 8 };
        int fired = 0;
        for (int i = 0; i < MAX_PBULLETS && fired < 3; i++) {
            if (!g->pbullets[i].active) {
                g->pbullets[i].x_fp = px << 4;
                g->pbullets[i].y_fp = (PLAYER_Y - BULLET_H) << 4;
                g->pbullets[i].vx_fp = spread_vx[fired];
                g->pbullets[i].vy_fp = -46;
                g->pbullets[i].active = 1;
                g->pbullets[i].color = COLOR_CYAN;
                fired++;
            }
        }
        if (fired > 0) g->fire_cd = cd + 3;
        return;
    }

    for (int i = 0; i < MAX_PBULLETS; i++) {
        if (!g->pbullets[i].active) {
            g->pbullets[i].x_fp = px << 4;
            g->pbullets[i].y_fp = (PLAYER_Y - BULLET_H) << 4;
            g->pbullets[i].vx_fp = 0;
            g->pbullets[i].vy_fp = -46;
            g->pbullets[i].active = 1;
            g->pbullets[i].color = (g->rapid_timer > 0) ? COLOR_ORANGE : COLOR_YELLOW;
            g->fire_cd = cd;
            return;
        }
    }
}

static void spawn_enemy_bullet(game_t *g)
{
    int slot = -1;
    for (int i = 0; i < MAX_EBULLETS; i++) {
        if (!g->ebullets[i].active) { slot = i; break; }
    }
    if (slot < 0) return;

    int start_col = (int)(rand16() & 7);
    if (start_col >= ENEMY_COLS) start_col -= ENEMY_COLS;

    for (int step = 0; step < ENEMY_COLS; step++) {
        int col = start_col + step;
        if (col >= ENEMY_COLS) col -= ENEMY_COLS;

        for (int r = ENEMY_ROWS - 1; r >= 0; r--) {
            int idx = r * ENEMY_COLS + col;
            if (g->enemies[idx].alive) {
                g->ebullets[slot].x_fp = (g->enemies[idx].x + 3) << 4;
                g->ebullets[slot].y_fp = (g->enemies[idx].y + ENEMY_H) << 4;
                g->ebullets[slot].vx_fp = 0;
                g->ebullets[slot].vy_fp = 18 + (g->wave << 2) + (g->difficulty << 2);
                g->ebullets[slot].active = 1;
                g->ebullets[slot].color = (r == 0) ? COL_PINK : COLOR_RED;
                return;
            }
        }
    }
}

static void add_score(game_t *g, int base_pts, int x, int y, uint8_t col)
{
    int mult = 1;
    if (g->combo >= 6) mult = 3;
    else if (g->combo >= 3) mult = 2;

    int pts = base_pts;
    if (mult == 2) pts = base_pts << 1;
    else if (mult == 3) pts = (base_pts << 1) + base_pts;

    g->score += pts;
    if (g->score > g->hi_score) g->hi_score = g->score;
    spawn_popup(g, x, y, pts, col);
}

/* ---- 4 Fungsi Utama Game (Sesuai Kerangka Jobsheet Langkah 6) ----------- */

static void game_init(game_t *g)
{
    g->state      = ST_MENU;
    g->score      = 0;
    g->hi_score   = 0;
    g->wave       = 1;
    g->difficulty = 1;
    g->win        = 0;
    g->screen_ver = 1;
    g->lives      = PLAYER_LIVES;
    g->player_x_fp = ((SCREEN_W - PLAYER_W) >> 1) << 4;
    init_stars(g);
}

static void game_input(game_t *g)
{
    if (g->state == ST_MENU) {
        if (key_pressed(KEY_UP) || key_pressed(KEY_W)) {
            if (g->difficulty > 0) g->difficulty--;
        }
        if (key_pressed(KEY_DOWN) || key_pressed(KEY_S)) {
            if (g->difficulty < 2) g->difficulty++;
        }
        if (key_pressed(KEY_ENTER) || key_pressed(KEY_SPACE)) {
            start_new_game(g);
        }
        return;
    }

    if (g->state == ST_PAUSE) {
        if (key_pressed(KEY_P) || key_pressed(KEY_ENTER)) {
            g->state = ST_PLAY;
            g->screen_ver++;
        } else if (key_pressed(KEY_ESC)) {
            g->state = ST_MENU;
            g->screen_ver++;
        }
        return;
    }

    if (g->state == ST_WAVECLEAR) {
        if (key_pressed(KEY_ENTER) || key_pressed(KEY_SPACE)) {
            init_wave(g, g->wave + 1);
            g->state = ST_PLAY;
            g->screen_ver++;
        }
        return;
    }

    if (g->state == ST_GAMEOVER) {
        if (key_pressed(KEY_ENTER) || key_pressed(KEY_SPACE)) {
            start_new_game(g);
        } else if (key_pressed(KEY_ESC)) {
            g->state = ST_MENU;
            g->screen_ver++;
        }
        return;
    }

    /* ST_PLAY */
    if (key_pressed(KEY_P)) {
        g->state = ST_PAUSE;
        g->screen_ver++;
        return;
    }

    if (key_down(KEY_LEFT) || key_down(KEY_A)) {
        g->player_x_fp -= PLAYER_SPEED_FP;
        if (g->player_x_fp < (PLAY_LEFT << 4))
            g->player_x_fp = PLAY_LEFT << 4;
    }
    if (key_down(KEY_RIGHT) || key_down(KEY_D)) {
        g->player_x_fp += PLAYER_SPEED_FP;
        if (g->player_x_fp > ((PLAY_RIGHT - PLAYER_W) << 4))
            g->player_x_fp = (PLAY_RIGHT - PLAYER_W) << 4;
    }
    if (key_down(KEY_SPACE) && g->fire_cd == 0) {
        spawn_player_bullet(g);
    }
}

static void game_update(game_t *g)
{
    if (g->state == ST_MENU) {
        update_stars(g, 2);
        return;
    }
    if (g->state != ST_PLAY) return;

    update_stars(g, HUD_H + 2);

    if (g->fire_cd > 0)      g->fire_cd--;
    if (g->invuln_timer > 0) g->invuln_timer--;
    if (g->triple_timer > 0) g->triple_timer--;
    if (g->rapid_timer > 0)  g->rapid_timer--;
    if (g->border_flash > 0) g->border_flash--;
    if (g->combo_timer > 0) {
        g->combo_timer--;
        if (g->combo_timer == 0) g->combo = 0;
    }

    int px = g->player_x_fp >> 4;

    /* 1. Perbarui partikel ledakan & popup skor */
    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (g->particles[i].life == 0) continue;
        g->particles[i].x_fp += g->particles[i].vx_fp;
        g->particles[i].y_fp += g->particles[i].vy_fp;
        g->particles[i].life--;
        if (g->particles[i].life == 6) g->particles[i].color = COLOR_ORANGE;
        else if (g->particles[i].life == 3) g->particles[i].color = COLOR_RED;
    }
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (g->popups[i].life > 0) {
            g->popups[i].life--;
            if ((g->popups[i].life & 3) == 0 && g->popups[i].y > HUD_H + 2)
                g->popups[i].y--;
        }
    }

    /* 2. Perbarui Mystery Bonus UFO */
    if (!g->ufo.active) {
        if (g->ufo.spawn_timer > 0) {
            g->ufo.spawn_timer--;
        } else {
            g->ufo.active = 1;
            if (rand16() & 1) {
                g->ufo.x_fp = PLAY_LEFT << 4;
                g->ufo.vx_fp = 14;
            } else {
                g->ufo.x_fp = (PLAY_RIGHT - UFO_W) << 4;
                g->ufo.vx_fp = -14;
            }
        }
    } else {
        g->ufo.x_fp += g->ufo.vx_fp;
        int ux = g->ufo.x_fp >> 4;
        if (ux < PLAY_LEFT - 2 || ux + UFO_W > PLAY_RIGHT + 2) {
            g->ufo.active = 0;
            g->ufo.spawn_timer = 320 + (int)(rand16() & 127);
        }
    }

    /* 3. Perbarui Power-Up jatuh */
    for (int i = 0; i < MAX_POWERUPS; i++) {
        if (!g->powerups[i].active) continue;
        g->powerups[i].y_fp += 10;
        int py = g->powerups[i].y_fp >> 4;
        if (py >= SCREEN_H - 6) {
            g->powerups[i].active = 0;
            continue;
        }
        if (aabb_overlap(g->powerups[i].x, py, 6, 6,
                         px, PLAYER_Y, PLAYER_W, PLAYER_H)) {
            uint8_t k = g->powerups[i].kind;
            g->powerups[i].active = 0;
            g->border_flash = 8;
            g->border_col = COLOR_CYAN;
            if (k == PWR_TRIPLE) {
                g->triple_timer = 360;
            } else if (k == PWR_RAPID) {
                g->rapid_timer = 360;
            } else if (k == PWR_SHIELD) {
                repair_shields(g);
            } else if (k == PWR_LIFE) {
                if (g->lives < PLAYER_MAXLIVES) g->lives++;
                else add_score(g, 50, px, PLAYER_Y - 6, COLOR_GREEN);
            }
        }
    }

    /* 4. Perbarui peluru pemain */
    for (int i = 0; i < MAX_PBULLETS; i++) {
        if (!g->pbullets[i].active) continue;
        g->pbullets[i].x_fp += g->pbullets[i].vx_fp;
        g->pbullets[i].y_fp += g->pbullets[i].vy_fp;
        int bx = g->pbullets[i].x_fp >> 4;
        int by = g->pbullets[i].y_fp >> 4;

        if (by <= HUD_H + 1 || bx < PLAY_LEFT || bx + BULLET_W > PLAY_RIGHT) {
            g->pbullets[i].active = 0;
            continue;
        }
        if (hit_shield(g, bx, by, BULLET_W, BULLET_H)) {
            g->pbullets[i].active = 0;
            spawn_explosion(g, bx, by, COLOR_GREEN, 3);
            continue;
        }

        /* Tabrakan dengan Mystery UFO */
        if (g->ufo.active &&
            aabb_overlap(bx, by, BULLET_W, BULLET_H,
                         g->ufo.x_fp >> 4, UFO_Y, UFO_W, UFO_H)) {
            int ux = g->ufo.x_fp >> 4;
            g->ufo.active = 0;
            g->ufo.spawn_timer = 360;
            g->pbullets[i].active = 0;
            g->combo++;
            g->combo_timer = 120;
            add_score(g, 100, ux, UFO_Y + 2, COL_GOLD);
            spawn_explosion(g, ux + 4, UFO_Y + 2, COLOR_RED, 8);
            spawn_powerup(g, ux + 1, UFO_Y + 5, -1);
            continue;
        }

        /* Tabrakan dengan musuh formasi */
        for (int e = 0; e < ENEMY_COUNT; e++) {
            if (!g->enemies[e].alive) continue;
            if (aabb_overlap(bx, by, BULLET_W, BULLET_H,
                             g->enemies[e].x, g->enemies[e].y, ENEMY_W, ENEMY_H)) {
                g->pbullets[i].active = 0;
                if (g->enemies[e].hp > 1) {
                    g->enemies[e].hp--;
                    g->enemies[e].flash = 6;
                    spawn_explosion(g, bx, by, COLOR_WHITE, 4);
                } else {
                    g->enemies[e].alive = 0;
                    g->enemies_alive--;
                    g->combo++;
                    g->combo_timer = 110;
                    add_score(g, enemy_pts[g->enemies[e].type],
                              g->enemies[e].x, g->enemies[e].y,
                              enemy_col[g->enemies[e].type]);
                    spawn_explosion(g, g->enemies[e].x + 4, g->enemies[e].y + 3,
                                    enemy_col[g->enemies[e].type], 6);
                    /* Peluang 1/8 menjatuhkan Power-Up */
                    if ((rand16() & 7) == 0) {
                        spawn_powerup(g, g->enemies[e].x + 1, g->enemies[e].y + 4, -1);
                    }
                }
                break;
            }
        }
    }

    /* Cek kondisi menang (semua musuh hancur) */
    if (g->enemies_alive <= 0) {
        if (g->wave >= MAX_WAVES) {
            g->win = 1;
            g->state = ST_GAMEOVER;
        } else {
            g->state = ST_WAVECLEAR;
        }
        g->screen_ver++;
        return;
    }

    /* 5. Perbarui peluru musuh */
    for (int i = 0; i < MAX_EBULLETS; i++) {
        if (!g->ebullets[i].active) continue;
        g->ebullets[i].y_fp += g->ebullets[i].vy_fp;
        int bx = g->ebullets[i].x_fp >> 4;
        int by = g->ebullets[i].y_fp >> 4;

        if (by + BULLET_H >= SCREEN_H - 1) {
            g->ebullets[i].active = 0;
            continue;
        }
        if (hit_shield(g, bx, by, BULLET_W, BULLET_H)) {
            g->ebullets[i].active = 0;
            spawn_explosion(g, bx, by, COLOR_ORANGE, 3);
            continue;
        }
        if (g->invuln_timer == 0 &&
            aabb_overlap(bx, by, BULLET_W, BULLET_H,
                         px, PLAYER_Y, PLAYER_W, PLAYER_H)) {
            g->ebullets[i].active = 0;
            g->lives--;
            g->combo = 0;
            g->combo_timer = 0;
            g->invuln_timer = 75;
            g->border_flash = 12;
            g->border_col = COLOR_RED;
            spawn_explosion(g, px + 4, PLAYER_Y + 3, COLOR_RED, 8);
            if (g->lives <= 0) {
                g->win = 0;
                g->state = ST_GAMEOVER;
                g->screen_ver++;
                return;
            }
        }
    }

    /* 6. Tembakan balasan musuh secara acak */
    if (g->enemy_fire_timer > 0) {
        g->enemy_fire_timer--;
    } else {
        spawn_enemy_bullet(g);
        int base_cd = 46 - (g->wave << 3) - (g->difficulty << 3);
        if (base_cd < 14) base_cd = 14;
        g->enemy_fire_timer = base_cd + (int)(rand16() & 31);
    }

    /* Kurangi timer kilat musuh berzirah */
    for (int e = 0; e < ENEMY_COUNT; e++) {
        if (g->enemies[e].flash > 0) g->enemies[e].flash--;
    }

    /* 7. Gerakan formasi musuh kiri-kanan + animasi 2 frame */
    g->enemy_move_timer++;
    if (g->enemy_move_timer >= calc_enemy_interval(g)) {
        g->enemy_move_timer = 0;
        g->enemy_anim ^= 1;

        int hit_edge = 0;
        for (int e = 0; e < ENEMY_COUNT; e++) {
            if (!g->enemies[e].alive) continue;
            int nx = g->enemies[e].x + (g->enemy_dir > 0 ? ENEMY_STEP_X : -ENEMY_STEP_X);
            if (nx < PLAY_LEFT || nx + ENEMY_W > PLAY_RIGHT) {
                hit_edge = 1;
                break;
            }
        }

        if (hit_edge) {
            g->enemy_dir = -g->enemy_dir;
            for (int e = 0; e < ENEMY_COUNT; e++) {
                if (!g->enemies[e].alive) continue;
                g->enemies[e].y += ENEMY_DROP_Y;
                hit_shield(g, g->enemies[e].x, g->enemies[e].y, ENEMY_W, ENEMY_H);
                if (g->enemies[e].y + ENEMY_H >= PLAYER_Y) {
                    g->win = 0;
                    g->state = ST_GAMEOVER;
                    g->screen_ver++;
                    return;
                }
            }
        } else {
            int dx = (g->enemy_dir > 0) ? ENEMY_STEP_X : -ENEMY_STEP_X;
            for (int e = 0; e < ENEMY_COUNT; e++) {
                if (!g->enemies[e].alive) continue;
                g->enemies[e].x += dx;
            }
        }
    }
}

/* ---- Renderer Diferensial Canggih (Tanpa fb_clear per frame) ------------ */
typedef struct {
    int screen_ver;
    int last_diff;
    int last_blink;

    int px;
    int pvisible;
    int thrust;
    int score;
    int wave;
    int lives;
    int combo_mult;
    int pwr_bar;
    uint8_t border_col;

    int ex[ENEMY_COUNT];
    int ey[ENEMY_COUNT];
    uint8_t ealive[ENEMY_COUNT];
    uint8_t eanim[ENEMY_COUNT];
    uint8_t eflash[ENEMY_COUNT];

    int ux;
    uint8_t uact;

    int pbx[MAX_PBULLETS], pby[MAX_PBULLETS];
    uint8_t pbact[MAX_PBULLETS];

    int ebx[MAX_EBULLETS], eby[MAX_EBULLETS];
    uint8_t ebact[MAX_EBULLETS];

    int partx[MAX_PARTICLES], party[MAX_PARTICLES];
    uint8_t partact[MAX_PARTICLES], partcol[MAX_PARTICLES];

    int popx[MAX_POPUPS], popy[MAX_POPUPS];
    uint8_t popact[MAX_POPUPS];

    int pwrx[MAX_POWERUPS], pwry[MAX_POWERUPS];
    uint8_t pwract[MAX_POWERUPS];

    int starx[MAX_STARS], stary[MAX_STARS];
    uint8_t starcol[MAX_STARS];

    uint8_t shields[SHIELD_COUNT][SHIELD_ROWS][SHIELD_COLS];
} render_t;

static void draw_centered(int y, const char *s, uint8_t c, int scale)
{
    int x = (SCREEN_W - fb_text_width(s, scale)) >> 1;
    fb_text_big(x, y, s, c, scale);
}

static void draw_title_shadow(int y, const char *s, uint8_t fg, uint8_t sh, int scale)
{
    int x = (SCREEN_W - fb_text_width(s, scale)) >> 1;
    fb_text_big(x + 1, y + 1, s, sh, scale);
    fb_text_big(x, y, s, fg, scale);
}

static void draw_stars_diff(const game_t *g, render_t *r)
{
    for (int i = 0; i < MAX_STARS; i++) {
        int ox = r->starx[i];
        int oy = r->stary[i];
        if (ox >= 0 && fb_get(ox, oy) == r->starcol[i]) {
            fb_pixel(ox, oy, COLOR_BLACK);
        }
        int nx = g->stars[i].x;
        int ny = g->stars[i].y_fp >> 4;
        if (fb_get(nx, ny) == COLOR_BLACK) {
            fb_pixel(nx, ny, g->stars[i].color);
        }
        r->starx[i] = nx;
        r->stary[i] = ny;
        r->starcol[i] = g->stars[i].color;
    }
}

static void draw_menu_difficulty(int diff)
{
    static const char *const labels[3] = { "MUDAH", "NORMAL", "SULIT" };
    fb_rect(38, 73, 84, 24, COLOR_BLACK);
    fb_frame(38, 73, 84, 24, COLOR_DARKGRAY);
    for (int i = 0; i < 3; i++) {
        int y = 76 + i * 7;
        uint8_t col = (i == diff) ? COLOR_YELLOW : COLOR_GRAY;
        if (i == diff) {
            fb_text(44, y, ">", COLOR_CYAN);
            fb_text(112, y, "<", COLOR_CYAN);
        }
        draw_centered(y, labels[i], col, 1);
    }
}

static void draw_hud_values(const game_t *g, render_t *r)
{
    if (g->score != r->score) {
        fb_rect(22, 2, 24, 6, COLOR_BLACK);
        fb_number(22, 2, g->score, COLOR_YELLOW);
        r->score = g->score;
    }

    int cm = (g->combo >= 6) ? 3 : (g->combo >= 3) ? 2 : 1;
    if (cm != r->combo_mult) {
        fb_rect(48, 2, 14, 6, COLOR_BLACK);
        if (cm == 2) fb_text(48, 2, "X2", COLOR_CYAN);
        else if (cm == 3) fb_text(48, 2, "X3", COLOR_MAGENTA);
        r->combo_mult = cm;
    }

    if (g->wave != r->wave) {
        fb_rect(76, 2, 8, 6, COLOR_BLACK);
        fb_number(76, 2, g->wave, COL_SKY);
        r->wave = g->wave;
    }

    /* Bar indikator power-up aktif (T/R) */
    int pwr_t = (g->triple_timer > g->rapid_timer) ? g->triple_timer : g->rapid_timer;
    int bar = pwr_t >> 4; /* 0..22 piksel */
    if (bar > 20) bar = 20;
    if (bar != r->pwr_bar) {
        fb_rect(88, 2, 26, 6, COLOR_BLACK);
        if (bar > 0) {
            uint8_t col = (g->triple_timer >= g->rapid_timer) ? COLOR_CYAN : COLOR_ORANGE;
            fb_text(88, 2, (g->triple_timer >= g->rapid_timer) ? "T" : "R", col);
            fb_rect(93, 3, bar, 3, col);
        }
        r->pwr_bar = bar;
    }

    if (g->lives != r->lives) {
        fb_rect(126, 2, 32, 6, COLOR_BLACK);
        for (int i = 0; i < g->lives; i++) {
            fb_sprite(127 + i * 8, 3, spr_life, 5, 4, COLOR_GREEN);
        }
        r->lives = g->lives;
    }
}

static void draw_static_screen(const game_t *g, render_t *r)
{
    fb_clear(COLOR_BLACK);
    for (int i = 0; i < MAX_STARS; i++) r->starx[i] = -1;

    if (g->state == ST_MENU) {
        fb_frame(1, 1, SCREEN_W - 2, SCREEN_H - 2, COL_HUD_LINE);
        draw_title_shadow(6, "SPACE", COLOR_CYAN, COL_SHADOW, 2);
        draw_title_shadow(19, "SHOOTER", COLOR_YELLOW, COL_DARKRED, 2);

        /* Showcase musuh + bonus UFO */
        fb_sprite(12, 36, spr_e0_f0, ENEMY_W, ENEMY_H, COLOR_MAGENTA);
        fb_sprite(12, 36, spr_e0_core, ENEMY_W, ENEMY_H, COLOR_YELLOW);
        fb_text(22, 37, "30", COLOR_WHITE);

        fb_sprite(46, 36, spr_e1_f0, ENEMY_W, ENEMY_H, COLOR_CYAN);
        fb_sprite(46, 36, spr_e1_core, ENEMY_W, ENEMY_H, COLOR_WHITE);
        fb_text(56, 37, "20", COLOR_WHITE);

        fb_sprite(80, 36, spr_e2_f0, ENEMY_W, ENEMY_H, COLOR_GREEN);
        fb_sprite(80, 36, spr_e2_core, ENEMY_W, ENEMY_H, COL_GOLD);
        fb_text(90, 37, "10", COLOR_WHITE);

        fb_sprite(114, 37, spr_ufo_body, UFO_W, UFO_H, COLOR_RED);
        fb_sprite(114, 37, spr_ufo_lights, UFO_W, UFO_H, COLOR_YELLOW);
        fb_text(124, 37, "100", COL_GOLD);

        /* Petunjuk singkat & info power-up */
        draw_centered(49, "KIRI/KANAN:GERAK  SPASI:TEMBAK", COLOR_GRAY, 1);
        draw_centered(57, "T:TRIPLE  R:RAPID  S:PERISAI", COL_SKY, 1);
        draw_centered(65, "ATAS/BAWAH:LEVEL  P:JEDA", COLOR_GRAY, 1);

        draw_menu_difficulty(g->difficulty);
        r->last_diff = g->difficulty;
        r->last_blink = -1;

        if (g->hi_score > 0) {
            fb_text(44, 111, "TERTINGGI:", COLOR_DARKGRAY);
            fb_number(88, 111, g->hi_score, COL_GOLD);
        }
        return;
    }

    if (g->state == ST_PAUSE) {
        fb_frame(24, 30, 112, 58, COLOR_CYAN);
        fb_frame(26, 32, 108, 54, COL_HUD_LINE);
        draw_title_shadow(42, "JEDA", COLOR_YELLOW, COL_SHADOW, 2);
        draw_centered(62, "P / ENTER : LANJUT", COLOR_WHITE, 1);
        draw_centered(72, "ESC : MENU UTAMA", COLOR_GRAY, 1);
        return;
    }

    if (g->state == ST_WAVECLEAR) {
        fb_frame(14, 24, 132, 72, COLOR_GREEN);
        fb_frame(16, 26, 128, 68, COL_DARKGREEN);
        draw_title_shadow(34, "GELOMBANG", COLOR_GREEN, COL_DARKGREEN, 1);
        draw_title_shadow(43, "BERSIH!", COLOR_YELLOW, COL_DARKRED, 2);
        fb_text(44, 61, "SKOR:", COLOR_WHITE);
        fb_number(70, 61, g->score, COLOR_YELLOW);
        draw_centered(72, "KOMANDAN BERZIRAH MENANTI!", COLOR_CYAN, 1);
        draw_centered(84, "TEKAN ENTER LANJUT", COLOR_WHITE, 1);
        return;
    }

    if (g->state == ST_GAMEOVER) {
        uint8_t col = g->win ? COLOR_GREEN : COLOR_RED;
        uint8_t sh  = g->win ? COL_DARKGREEN : COL_DARKRED;
        fb_frame(12, 18, 136, 84, col);
        fb_frame(14, 20, 132, 80, COLOR_DARKGRAY);
        draw_title_shadow(28, g->win ? "MENANG!" : "GAME OVER", col, sh, 2);

        fb_text(38, 50, "SKOR AKHIR:", COLOR_WHITE);
        fb_number(88, 50, g->score, COLOR_YELLOW);

        fb_text(38, 60, "TERTINGGI :", COLOR_GRAY);
        fb_number(88, 60, g->hi_score, COLOR_CYAN);

        draw_centered(75, "ENTER : MAIN LAGI", COLOR_WHITE, 1);
        draw_centered(86, "ESC   : MENU UTAMA", COLOR_GRAY, 1);
        return;
    }

    /* ST_PLAY: HUD statis + reset semua cache */
    fb_text(3, 2, "SKOR", COLOR_WHITE);
    fb_text(66, 2, "W:", COLOR_WHITE);
    fb_text(116, 2, "HP", COLOR_WHITE);
    fb_rect(0, HUD_H - 1, SCREEN_W, 1, COL_HUD_LINE);
    fb_rect(0, SCREEN_H - 1, SCREEN_W, 1, COL_HUD_LINE);

    r->score = -1;
    r->wave  = -1;
    r->lives = -1;
    r->combo_mult = -1;
    r->pwr_bar = -1;
    r->border_col = COL_HUD_LINE;
    r->px = -1;
    r->pvisible = 0;
    r->thrust = 0;
    r->uact = 0;

    for (int i = 0; i < ENEMY_COUNT; i++) {
        r->ealive[i] = 0;
        r->ex[i] = -1;
        r->ey[i] = -1;
        r->eanim[i] = 0xFF;
        r->eflash[i] = 0;
    }
    for (int i = 0; i < MAX_PBULLETS; i++)  r->pbact[i] = 0;
    for (int i = 0; i < MAX_EBULLETS; i++)  r->ebact[i] = 0;
    for (int i = 0; i < MAX_PARTICLES; i++) r->partact[i] = 0;
    for (int i = 0; i < MAX_POPUPS; i++)    r->popact[i] = 0;
    for (int i = 0; i < MAX_POWERUPS; i++)  r->pwract[i] = 0;
    for (int s = 0; s < SHIELD_COUNT; s++)
        for (int rr = 0; rr < SHIELD_ROWS; rr++)
            for (int c = 0; c < SHIELD_COLS; c++)
                r->shields[s][rr][c] = 0xFF;
}

static void game_draw(const game_t *g)
{
    static render_t r = { .screen_ver = -1 };
    static int last_seg_score = -1;
    static uint16_t last_led = 0xFFFF;

    /* 7-segment: skor 4 digit desimal */
    if (g->score != last_seg_score) {
        int s = g->score;
        if (s > 9999) s = 9999;
        score_show(s / 100, s % 100);
        last_seg_score = g->score;
    }

    /* LED Basys 3: LED0..3 = nyawa, LED4..6 = wave, LED8..10 = status power-up/combo */
    uint16_t led = (uint16_t)(((1u << g->lives) - 1u) |
                              (((1u << g->wave) - 1u) << 4));
    if (g->triple_timer > 0) led |= (1u << 8);
    if (g->rapid_timer > 0)  led |= (1u << 9);
    if (g->combo >= 3)       led |= (1u << 10);
    if (led != last_led) {
        led_set(led);
        last_led = led;
    }

    /* Ganti layar bila state berubah */
    if (r.screen_ver != g->screen_ver) {
        r.screen_ver = g->screen_ver;
        draw_static_screen(g, &r);
    }

    if (g->state == ST_MENU) {
        draw_stars_diff(g, &r);
        if (g->difficulty != r.last_diff) {
            draw_menu_difficulty(g->difficulty);
            r.last_diff = g->difficulty;
        }
        int blink = (int)((frame_count() >> 4) & 1);
        if (blink != r.last_blink) {
            fb_rect(22, 101, 116, 7, COLOR_BLACK);
            if (blink) draw_centered(101, "TEKAN ENTER UNTUK MULAI", COLOR_WHITE, 1);
            r.last_blink = blink;
        }
        return;
    }

    if (g->state != ST_PLAY) return;

    /* 0. Efek kilat garis batas saat kena / dapat power-up */
    uint8_t bcol = (g->border_flash > 0) ? g->border_col : COL_HUD_LINE;
    if (bcol != r.border_col) {
        fb_rect(0, HUD_H - 1, SCREEN_W, 1, bcol);
        fb_rect(0, SCREEN_H - 1, SCREEN_W, 1, bcol);
        r.border_col = bcol;
    }

    /* 1. Bintang latar parallax */
    draw_stars_diff(g, &r);

    /* 2. HUD */
    draw_hud_values(g, &r);

    /* 3. Perisai */
    for (int s = 0; s < SHIELD_COUNT; s++) {
        int sx = shield_x_pos[s];
        for (int rr = 0; rr < SHIELD_ROWS; rr++) {
            for (int c = 0; c < SHIELD_COLS; c++) {
                uint8_t hp = g->shields[s][rr][c];
                if (hp != r.shields[s][rr][c]) {
                    uint8_t col = (hp == 2) ? COLOR_GREEN :
                                  (hp == 1) ? COLOR_ORANGE : COLOR_BLACK;
                    fb_rect(sx + c * SHIELD_CELL, SHIELD_Y + rr * SHIELD_CELL,
                            SHIELD_CELL, SHIELD_CELL, col);
                    r.shields[s][rr][c] = hp;
                }
            }
        }
    }

    /* 4. Mystery UFO */
    int ux = g->ufo.x_fp >> 4;
    if (r.uact && (!g->ufo.active || ux != r.ux)) {
        fb_rect(r.ux, UFO_Y, UFO_W, UFO_H, COLOR_BLACK);
    }
    if (g->ufo.active) {
        fb_sprite(ux, UFO_Y, spr_ufo_body, UFO_W, UFO_H, COLOR_RED);
        uint8_t lcol = ((frame_count() >> 2) & 1) ? COLOR_YELLOW : COLOR_WHITE;
        fb_sprite(ux, UFO_Y, spr_ufo_lights, UFO_W, UFO_H, lcol);
        r.ux = ux;
    }
    r.uact = g->ufo.active;

    /* 5. Musuh formasi (2 lapis warna + animasi 2 frame + efek kilat zirah) */
    for (int i = 0; i < ENEMY_COUNT; i++) {
        const enemy_t *e = &g->enemies[i];
        uint8_t fl = (e->flash > 0) ? 1 : 0;
        int changed = (e->alive != r.ealive[i]) ||
                      (e->alive && (e->x != r.ex[i] || e->y != r.ey[i] ||
                                    (uint8_t)g->enemy_anim != r.eanim[i] ||
                                    fl != r.eflash[i]));
        if (changed) {
            if (r.ealive[i]) {
                fb_rect(r.ex[i], r.ey[i], ENEMY_W, ENEMY_H, COLOR_BLACK);
            }
            if (e->alive) {
                uint8_t b_col = fl ? COLOR_WHITE :
                                (e->hp > 1 ? COL_GOLD : enemy_col[e->type]);
                uint8_t c_col = fl ? COLOR_YELLOW : enemy_core_col[e->type];
                fb_sprite(e->x, e->y, enemy_spr[e->type][g->enemy_anim],
                          ENEMY_W, ENEMY_H, b_col);
                fb_sprite(e->x, e->y, enemy_core[e->type],
                          ENEMY_W, ENEMY_H, c_col);
                r.ex[i] = e->x;
                r.ey[i] = e->y;
                r.eanim[i] = (uint8_t)g->enemy_anim;
                r.eflash[i] = fl;
            }
            r.ealive[i] = e->alive;
        }
    }

    /* 6. Power-Up kapsul */
    static const char *const pwr_ch[4] = { "T", "R", "S", "H" };
    static const uint8_t pwr_col[4] = { COLOR_CYAN, COLOR_ORANGE, COLOR_GREEN, COL_PINK };
    for (int i = 0; i < MAX_POWERUPS; i++) {
        if (r.pwract[i]) {
            fb_rect(r.pwrx[i], r.pwry[i], 6, 7, COLOR_BLACK);
        }
        if (g->powerups[i].active) {
            int py = g->powerups[i].y_fp >> 4;
            uint8_t k = g->powerups[i].kind & 3;
            fb_frame(g->powerups[i].x, py, 6, 7, COLOR_WHITE);
            fb_text(g->powerups[i].x + 2, py + 1, pwr_ch[k], pwr_col[k]);
            r.pwrx[i] = g->powerups[i].x;
            r.pwry[i] = py;
        }
        r.pwract[i] = g->powerups[i].active;
    }

    /* 7. Peluru pemain */
    for (int i = 0; i < MAX_PBULLETS; i++) {
        if (r.pbact[i]) {
            fb_rect(r.pbx[i], r.pby[i], BULLET_W, BULLET_H, COLOR_BLACK);
        }
        if (g->pbullets[i].active) {
            int nx = g->pbullets[i].x_fp >> 4;
            int ny = g->pbullets[i].y_fp >> 4;
            fb_rect(nx, ny, BULLET_W, BULLET_H, g->pbullets[i].color);
            fb_pixel(nx, ny, COLOR_WHITE);
            r.pbx[i] = nx;
            r.pby[i] = ny;
        }
        r.pbact[i] = g->pbullets[i].active;
    }

    /* 8. Peluru musuh */
    for (int i = 0; i < MAX_EBULLETS; i++) {
        if (r.ebact[i]) {
            fb_rect(r.ebx[i], r.eby[i], BULLET_W, BULLET_H, COLOR_BLACK);
        }
        if (g->ebullets[i].active) {
            int nx = g->ebullets[i].x_fp >> 4;
            int ny = g->ebullets[i].y_fp >> 4;
            fb_rect(nx, ny, BULLET_W, BULLET_H, g->ebullets[i].color);
            r.ebx[i] = nx;
            r.eby[i] = ny;
        }
        r.ebact[i] = g->ebullets[i].active;
    }

    /* 9. Partikel ledakan (hanya menggambar di piksel kosong agar aman) */
    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (r.partact[i]) {
            if (fb_get(r.partx[i], r.party[i]) == r.partcol[i]) {
                fb_pixel(r.partx[i], r.party[i], COLOR_BLACK);
            }
        }
        if (g->particles[i].life > 0) {
            int nx = g->particles[i].x_fp >> 4;
            int ny = g->particles[i].y_fp >> 4;
            if (ny > HUD_H && ny < SCREEN_H - 1 && fb_get(nx, ny) == COLOR_BLACK) {
                fb_pixel(nx, ny, g->particles[i].color);
            }
            r.partx[i] = nx;
            r.party[i] = ny;
            r.partcol[i] = g->particles[i].color;
            r.partact[i] = 1;
        } else {
            r.partact[i] = 0;
        }
    }

    /* 10. Popup skor melayang */
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (r.popact[i]) {
            fb_rect(r.popx[i], r.popy[i], 16, 5, COLOR_BLACK);
        }
        if (g->popups[i].life > 0) {
            fb_number(g->popups[i].x, g->popups[i].y, g->popups[i].val, g->popups[i].color);
            r.popx[i] = g->popups[i].x;
            r.popy[i] = g->popups[i].y;
            r.popact[i] = 1;
        } else {
            r.popact[i] = 0;
        }
    }

    /* 11. Pesawat pemain (2 warna + api pendorong berkedip) */
    int px = g->player_x_fp >> 4;
    int pvis = (g->invuln_timer == 0) || ((g->invuln_timer & 4) != 0);
    int thr = (int)((frame_count() >> 1) & 1);
    if (px != r.px || pvis != r.pvisible || thr != r.thrust) {
        if (r.pvisible && r.px >= 0) {
            fb_rect(r.px, PLAYER_Y, PLAYER_W, PLAYER_H + 3, COLOR_BLACK);
        }
        if (pvis) {
            uint8_t hull = (g->triple_timer > 0) ? COL_SKY : COLOR_WHITE;
            fb_sprite(px, PLAYER_Y, spr_player_body, PLAYER_W, PLAYER_H, hull);
            fb_sprite(px, PLAYER_Y, spr_player_cockpit, PLAYER_W, PLAYER_H, COLOR_CYAN);
            /* Api pendorong di bawah pesawat */
            fb_rect(px + 3, PLAYER_Y + PLAYER_H, 2, 1 + thr, thr ? COLOR_YELLOW : COLOR_ORANGE);
            if (thr) fb_pixel(px + 3, PLAYER_Y + PLAYER_H + 2, COLOR_RED);
        }
        r.px = px;
        r.pvisible = pvis;
        r.thrust = thr;
    }
}

int main(void)
{
    game_t g;
    hal_init();
    game_init(&g);
    for (;;) {
        wait_vsync();
        game_input(&g);
        game_update(&g);
        game_draw(&g);
    }
}
