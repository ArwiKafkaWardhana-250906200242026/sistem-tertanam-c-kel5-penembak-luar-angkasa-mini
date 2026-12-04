/*
 * game.c -- STARLIGHT SHOOTER : Penembak Luar Angkasa Mini (Jobsheet G.3)
 *           RV32I (tanpa ekstensi M), FPGA Basys 3, 160x120 RGB332, 60 FPS.
 *
 * Wajib : pesawat bergerak kiri/kanan dan menembak (Spasi), formasi musuh minimal
 *         3 baris bergerak kiri-kanan dan turun saat menyentuh tepi, skor di VGA
 *         dan 7-segment, kalah bila formasi mencapai baris pemain, menang bila
 *         semua musuh hancur, bisa main lagi tanpa reset.
 * Bonus : musuh membalas tembakan, perisai (bunker) bisa hancur, gelombang makin
 *         cepat, bentuk musuh berbeda tiap baris.
 * Tambahan : MISI 5 level (MUDAH/SEDANG/SULIT) dengan boss, mode ENDLESS,
 *         meteor jatuh (di MISI, meteor yang lolos ke bawah mengurangi nyawa),
 *         item R/W/P (maks 8 kali), Shield tanpa batas, Ultimate Laser, jeda.
 *
 * Kontrol : A/D atau panah kiri/kanan = gerak | Spasi = tembak (maks 3 peluru)
 *           E / Enter = Ultimate | P = jeda
 *           Menu: W/S pilih, Enter OK, A / panah kiri kembali
 * Board   : LED0..3 = nyawa, LED4..13 = energi, 7-segment = skor (0..9999)
 */
#include "hal.h"

#define NAMA_KELOMPOK "KELOMPOK 00"     /* GANTI dengan nomor kelompok */

/* ---- warna RGB332 ---- */
#define C_BG       0x01
#define C_PINK     0xF6
#define C_WHITE    0xFF
#define C_GOLD     0xFC
#define C_CRYSTAL  0xA3
#define C_METEOR   0xEC
#define C_CYAN     0x1F
#define C_RED      0xE0
#define C_GREEN    0x1C
#define C_MAGENTA  0xE3
#define C_BOSS     0x62
#define C_DIM      0x49

/* ---- ukuran ---- */
#define PLAYER_W     12
#define PLAYER_H     8
#define PLAYER_Y     108            /* baris pemain = batas kalah */
#define PSPEED       2
#define COLS         8
#define MAX_ROWS     5
#define COL_STEP     14
#define ROW_STEP     9
#define EN_W         8
#define EN_H         6
#define FORM_W       106            /* 7 x COL_STEP + EN_W */
#define FORM_X0      27
#define FORM_Y0      14
#define MAX_BULLETS  3              /* sesuai petunjuk jobsheet */
#define MAX_EBULLETS 8
#define MAX_METEORS  6
#define BUNKERS      3
#define BK_COLS      5              /* blok 4x3 piksel */
#define BK_ROWS      2
#define BK_Y         93
#define BOSS_W       32
#define BOSS_H       14
#define BOSS_Y       18
#define MAX_ERASE    32

/* ---- aturan ---- */
#define LEVELS       5
#define ENERGY_MAX   10
#define LASER_FRAMES 20
#define MAX_PICKUPS  8

typedef enum { ST_MENU, ST_DIFF, ST_PLAY, ST_PAUSE, ST_GAMEOVER, ST_WIN } state_t;
enum { MODE_MISSION, MODE_ENDLESS };
enum { IT_SHIELD, IT_RATE, IT_WIDE, IT_POWER };
enum { TX_SHIELD, TX_RATE, TX_WIDE, TX_POWER, TX_MAX, TX_LEAK };

typedef struct { int x, y, vx, vy, active; } obj_t;

typedef struct {
    state_t state;
    int in_left, in_right, in_fire, in_ult, in_pause, in_start;
    int p_up, p_down, p_back;

    int mode, diff, level, msel, dsel;
    int need_redraw, sel_dirty, hud_dirty, lock;

    int px;                                     /* piksel */
    int hp, energy, shield, inv, fire_cd, laser_t;
    int w_rate, w_wide, w_power, pickups;
    int score, wave, waves_left;
    int toast, toast_id, banner, banner_kind;   /* 0 = BOSS, 1 = LEVEL, 2 = WAVE */
    int landed;                                 /* kalah karena formasi sampai bawah */

    /* formasi musuh */
    int rows, alive, fx, fy, dir, step_cd;
    uint8_t ehp[MAX_ROWS][COLS];                /* 0 = hancur */

    /* boss */
    int boss_on, boss_x, boss_vx, boss_hp, boss_max, boss_cd, boss_flash, boss_kills;

    int meteor_cd, item_cd;
    obj_t pb[MAX_BULLETS];                      /* x,y piksel */
    obj_t eb[MAX_EBULLETS];                     /* x piksel, y fixed-point x16 */
    obj_t mt[MAX_METEORS];                      /* x,y x16; vy x16; active 2 = dari boss */
    obj_t item;                                 /* x piksel, y x16; vx = jenis */
    uint8_t bk[BUNKERS][BK_ROWS][BK_COLS];
} game_t;

/* ---- sprite ---- */
static const char PLAYER_SPR[PLAYER_H][PLAYER_W + 1] = {
    ".....GG.....",
    ".....WW.....",
    ".PP.PPPP.PP.",
    "PPPPPPPPPPPP",
    "PP.PWGGWP.PP",
    "P.WWWWWWWW.P",
    ".WWWWWWWWWW.",
    "..G......G.."
};
static const uint8_t SPR_CRYSTAL[6] = { 0x18, 0x7E, 0xDB, 0xFF, 0x66, 0x18 };
static const uint8_t SPR_METEOR[6]  = { 0x3C, 0x7F, 0xFF, 0xFF, 0x7E, 0x3C };
static const uint8_t SPR_SHIP[6]    = { 0x81, 0xBD, 0xFF, 0x7E, 0x24, 0x42 };
static const uint8_t SPR_ITEM[7]    = { 0x10, 0x38, 0x7C, 0xFE, 0x7C, 0x38, 0x10 };
static const uint8_t SPR_HEART[5]   = { 0x50, 0xF8, 0xF8, 0x70, 0x20 };
static const uint8_t SPR_ARROW[5]   = { 0x80, 0xC0, 0xE0, 0xC0, 0x80 };
static const uint8_t *const ROW_SPR[MAX_ROWS] = { SPR_SHIP, SPR_CRYSTAL, SPR_METEOR, SPR_SHIP, SPR_CRYSTAL };
static const uint8_t ROW_COL[MAX_ROWS] = { C_CYAN, C_CRYSTAL, C_METEOR, C_GREEN, C_MAGENTA };

/* ---- tabel kesulitan: MUDAH, SEDANG, SULIT ---- */
static const uint8_t D_HP[3]     = { 4, 4, 3 };
static const uint8_t D_WAVES[3]  = { 1, 2, 2 };        /* formasi per level sebelum boss */
static const uint8_t D_STEP[3]   = { 12, 10, 8 };      /* frame per langkah formasi      */
static const uint8_t D_SHOOT[3]  = { 2, 4, 6 };        /* peluang tembak per 256         */
static const uint8_t D_BOSSHP[3] = { 20, 30, 40 };
static const uint16_t D_METEOR[3] = { 360, 300, 240 }; /* jeda meteor (frame)            */

static const char *const DIFF_TXT[3] = { "MUDAH", "SEDANG", "SULIT" };
static const char *const TOAST_TXT[6] = {
    "SHIELD AKTIF", "RAPID FIRE NAIK", "PELURU LEBAR", "POWER SHOT NAIK",
    "BONUS ENERGI", "METEOR LOLOS"
};
static const uint8_t I_COL[4] = { C_CYAN, C_GOLD, C_GREEN, C_MAGENTA };
static const char *const I_LBL[4] = { "S", "R", "W", "P" };
static const uint8_t BK_X[BUNKERS] = { 20, 70, 120 };

static int best_score[2];

/* daftar kotak objek bergerak yang dihapus di frame berikutnya */
static struct { int x, y, w, h; } er[MAX_ERASE];
static int er_n;
/* formasi yang sedang tampil di layar */
static uint8_t shown[MAX_ROWS][COLS];
static int shown_x, shown_y;

/* ================= fungsi bantu ================= */

static int aabb(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh)
{
    return (ax < bx + bw) && (bx < ax + aw) && (ay < by + bh) && (by < ay + ah);
}

static void track(int x, int y, int w, int h)
{
    if (er_n < MAX_ERASE) {
        er[er_n].x = x; er[er_n].y = y; er[er_n].w = w; er[er_n].h = h;
        er_n++;
    }
}

static obj_t *free_slot(obj_t *a, int n)
{
    for (int i = 0; i < n; i++)
        if (!a[i].active) return &a[i];
    return 0;
}

static void clear_objs(obj_t *a, int n)
{
    for (int i = 0; i < n; i++) a[i].active = 0;
}

static void ctext(int y, const char *s, uint8_t c, int scale)
{
    fb_text_big((SCREEN_W - fb_text_width(s, scale)) >> 1, y, s, c, scale);
}

static void add_energy(game_t *g, int n)
{
    g->energy += n;
    if (g->energy > ENERGY_MAX) g->energy = ENERGY_MAX;
    g->hud_dirty = 1;
}

static void set_toast(game_t *g, int id)
{
    g->toast = 75;
    g->toast_id = id;
}

/* ================= persiapan ================= */

static void build_bunkers(game_t *g)
{
    for (int b = 0; b < BUNKERS; b++)
        for (int r = 0; r < BK_ROWS; r++)
            for (int c = 0; c < BK_COLS; c++) g->bk[b][r][c] = 1;
}

/* formasi baru: 3 baris, bertambah sampai 5; baris atas jadi lebih kuat */
static void new_formation(game_t *g)
{
    g->rows = 3 + (g->wave >= 3) + (g->wave >= 6);
    for (int r = 0; r < MAX_ROWS; r++)
        for (int c = 0; c < COLS; c++) {
            int hp = 0;
            if (r < g->rows) hp = (r == 0 && g->wave >= 3) ? 2 : 1;
            g->ehp[r][c] = (uint8_t)hp;
        }
    g->alive = g->rows << 3;
    g->fx = FORM_X0;
    g->fy = FORM_Y0;
    g->dir = 1;
    g->step_cd = 45;
}

static void start_game(game_t *g)
{
    g->px = (SCREEN_W - PLAYER_W) >> 1;
    g->hp = D_HP[g->diff];
    g->level = 1;
    g->wave = 1;
    g->waves_left = D_WAVES[g->diff];
    g->score = g->energy = g->shield = g->inv = g->fire_cd = g->laser_t = 0;
    g->w_rate = g->w_wide = g->w_power = g->pickups = 0;
    g->toast = g->landed = 0;
    g->boss_on = g->boss_kills = g->boss_flash = 0;
    g->meteor_cd = D_METEOR[g->diff];
    g->item_cd = 420;
    clear_objs(g->pb, MAX_BULLETS);
    clear_objs(g->eb, MAX_EBULLETS);
    clear_objs(g->mt, MAX_METEORS);
    g->item.active = 0;
    build_bunkers(g);
    new_formation(g);
    g->banner = 60;
    g->banner_kind = (g->mode == MODE_MISSION) ? 1 : 2;
    g->state = ST_PLAY;
    g->need_redraw = 1;
}

static void game_init(game_t *g)
{
    g->mode = MODE_MISSION;
    g->diff = 1;
    g->msel = 0;
    g->dsel = 1;
    g->lock = 0;
    g->state = ST_MENU;
    g->need_redraw = 1;
    g->sel_dirty = 1;
}

static void game_input(game_t *g)
{
    g->in_left  = key_down(KEY_A) || key_down(KEY_LEFT);
    g->in_right = key_down(KEY_D) || key_down(KEY_RIGHT);
    g->in_fire  = key_down(KEY_SPACE);
    g->in_ult   = key_pressed(KEY_E) || key_pressed(KEY_ENTER);
    g->in_pause = key_pressed(KEY_P);
    g->in_start = key_pressed(KEY_ENTER);
    g->p_up     = key_pressed(KEY_W) || key_pressed(KEY_UP);
    g->p_down   = key_pressed(KEY_S) || key_pressed(KEY_DOWN);
    g->p_back   = key_pressed(KEY_A) || key_pressed(KEY_LEFT);
}

/* ================= logika ================= */

static void end_game(game_t *g, state_t st)
{
    if (g->score > best_score[g->mode]) best_score[g->mode] = g->score;
    g->state = st;
    g->need_redraw = 1;
    g->lock = 45;
    led_set(st == ST_WIN ? 0xFFFF : 0);
}

static void hurt(game_t *g)
{
    if (g->inv) return;
    if (g->shield) {
        g->shield = 0;
        g->inv = 30;
    } else {
        g->hp--;
        g->inv = 90;
        if (g->w_rate > 0)  g->w_rate--;         /* senjata turun satu level */
        if (g->w_wide > 0)  g->w_wide--;
        g->w_power = 0;
    }
    g->hud_dirty = 1;
}

static void pickup(game_t *g, int type)
{
    int tx = type;
    if (type == IT_SHIELD) {
        if (!g->shield) g->shield = 1;
        else { add_energy(g, 5); tx = TX_MAX; }
    } else {
        g->pickups++;
        if (type == IT_RATE && g->w_rate < 2)       g->w_rate++;
        else if (type == IT_WIDE && g->w_wide < 2)  g->w_wide++;
        else if (type == IT_POWER && g->w_power < 1) g->w_power++;
        else { add_energy(g, 3); tx = TX_MAX; }
    }
    set_toast(g, tx);
    g->score += 5;
    g->hud_dirty = 1;
}

static void start_boss(game_t *g)
{
    g->boss_on = 1;
    g->boss_x = (SCREEN_W - BOSS_W) >> 1;
    g->boss_vx = 1;
    g->boss_max = D_BOSSHP[g->diff] + (g->boss_kills << 3) + (g->boss_kills << 1);
    if (g->boss_max > 120) g->boss_max = 120;
    g->boss_hp = g->boss_max;
    g->boss_cd = 90;
    g->banner = 75;
    g->banner_kind = 0;
}

static void formation_cleared(game_t *g)
{
    g->wave++;
    g->hud_dirty = 1;
    if (--g->waves_left <= 0) {
        start_boss(g);
    } else {
        new_formation(g);
        g->banner = 60;
        g->banner_kind = 2;
    }
}

static void boss_defeated(game_t *g)
{
    g->boss_on = 0;
    g->boss_kills++;
    g->score += 25;
    add_energy(g, 5);
    clear_objs(g->eb, MAX_EBULLETS);
    clear_objs(g->mt, MAX_METEORS);
    if (g->mode == MODE_MISSION) {
        if (g->level >= LEVELS) {
            g->score += 50 << g->diff;
            end_game(g, ST_WIN);
            return;
        }
        g->level++;
        if (g->hp < D_HP[g->diff]) g->hp++;
    }
    g->waves_left = D_WAVES[g->diff];
    build_bunkers(g);
    new_formation(g);
    g->banner = 75;
    g->banner_kind = (g->mode == MODE_MISSION) ? 1 : 2;
    g->need_redraw = 1;
}

static void damage_enemy(game_t *g, int r, int c, int dmg)
{
    if (g->ehp[r][c] > dmg) {
        g->ehp[r][c] = (uint8_t)(g->ehp[r][c] - dmg);
        return;
    }
    g->ehp[r][c] = 0;
    g->alive--;
    g->score += (r == 0) ? 3 : 1;
    if (g->laser_t == 0) add_energy(g, 1);
    g->hud_dirty = 1;
}

/* kotak mengenai bunker -> satu blok hancur, kembalikan 1 */
static int hit_bunker(game_t *g, int x, int y, int w, int h)
{
    if (y + h <= BK_Y || y >= BK_Y + 6) return 0;
    for (int b = 0; b < BUNKERS; b++) {
        int by = BK_Y;
        for (int r = 0; r < BK_ROWS; r++, by += 3) {
            int bx = BK_X[b];
            for (int c = 0; c < BK_COLS; c++, bx += 4)
                if (g->bk[b][r][c] && aabb(x, y, w, h, bx, by, 4, 3)) {
                    g->bk[b][r][c] = 0;
                    return 1;
                }
        }
    }
    return 0;
}

static void update_player(game_t *g)
{
    if (g->in_left)  g->px -= PSPEED;
    if (g->in_right) g->px += PSPEED;
    if (g->px < 2) g->px = 2;
    if (g->px > SCREEN_W - PLAYER_W - 2) g->px = SCREEN_W - PLAYER_W - 2;
    if (g->fire_cd > 0) g->fire_cd--;
    if (g->inv > 0)     g->inv--;
    if (g->toast > 0)   g->toast--;

    if (g->in_fire && g->fire_cd == 0) {
        obj_t *b = free_slot(g->pb, MAX_BULLETS);
        if (b) {
            b->active = 1;
            b->x = g->px + 5 - g->w_wide;            /* lebar 2, 4, atau 6 */
            b->y = PLAYER_Y - 4;
            g->fire_cd = 12 - (g->w_rate << 2);
        }
    }
    if (g->in_ult && g->energy >= ENERGY_MAX && g->laser_t == 0) {
        g->laser_t = LASER_FRAMES;
        g->energy = 0;
        g->hud_dirty = 1;
    }
}

/* formasi: geser 2 piksel per langkah, turun 4 piksel saat menyentuh tepi */
static void update_formation(game_t *g)
{
    if (g->alive <= 0 || --g->step_cd > 0) return;

    int cmin = COLS, cmax = -1, rmax = 0;
    for (int r = 0; r < g->rows; r++)
        for (int c = 0; c < COLS; c++)
            if (g->ehp[r][c]) {
                if (c < cmin) cmin = c;
                if (c > cmax) cmax = c;
                rmax = r;
            }
    int left = g->fx, right = g->fx + EN_W, bottom = g->fy + EN_H;
    for (int c = 0; c < cmin; c++) left += COL_STEP;
    for (int c = 0; c < cmax; c++) right += COL_STEP;
    for (int r = 0; r < rmax; r++) bottom += ROW_STEP;

    if ((g->dir > 0 && right + 2 > SCREEN_W - 2) || (g->dir < 0 && left - 2 < 2)) {
        g->dir = -g->dir;
        g->fy += 4;
        bottom += 4;
    } else {
        g->fx += g->dir > 0 ? 2 : -2;
    }
    if (bottom >= PLAYER_Y) g->landed = 1;

    /* makin cepat tiap level/wave dan makin sedikit musuh tersisa */
    int iv = D_STEP[g->diff] - (g->wave >> 1);
    if (iv < 3) iv = 3;
    if (g->alive <= 16) iv -= 1;
    if (g->alive <= 6)  iv -= 2;
    g->step_cd = iv < 2 ? 2 : iv;
}

static void enemy_fire(game_t *g)
{
    int chance = D_SHOOT[g->diff] + (g->wave >> 1);
    if (g->alive <= 0 || (rand16() & 0xFF) >= chance) return;
    int c = rand16() & (COLS - 1);
    for (int r = g->rows - 1; r >= 0; r--) {
        if (!g->ehp[r][c]) continue;                 /* penembak = musuh terbawah */
        obj_t *b = free_slot(g->eb, MAX_EBULLETS);
        if (!b) return;
        int x = g->fx + 3, y = g->fy + EN_H;
        for (int i = 0; i < c; i++) x += COL_STEP;
        for (int i = 0; i < r; i++) y += ROW_STEP;
        b->active = 1;
        b->x = x;
        b->y = y << 4;
        b->vy = 20 + g->level + g->level;
        return;
    }
}

static void drop_meteor(game_t *g, int x, int y, int vx, int vy, int kind)
{
    obj_t *m = free_slot(g->mt, MAX_METEORS);
    if (!m) return;
    m->active = kind;
    m->x = x << 4;
    m->y = y << 4;
    m->vx = vx;
    m->vy = vy;
}

static void update_boss(game_t *g)
{
    if (g->boss_flash > 0) g->boss_flash--;
    if (g->banner > 0) return;
    g->boss_x += g->boss_vx;
    if (g->boss_x < 2 || g->boss_x > SCREEN_W - BOSS_W - 2) {
        g->boss_vx = -g->boss_vx;
        g->boss_x += g->boss_vx;
    }
    if (--g->boss_cd <= 0) {
        int dx = g->px - (g->boss_x + 10);           /* kira-kira membidik pemain */
        int vx = dx >> 3;
        int vy = 14 + (g->boss_kills << 1);
        drop_meteor(g, g->boss_x + 12, BOSS_Y + BOSS_H, vx, vy, 2);
        if (g->boss_kills >= 2) drop_meteor(g, g->boss_x + 2, BOSS_Y + BOSS_H, vx - 6, vy, 2);
        if (g->boss_kills >= 3) drop_meteor(g, g->boss_x + 22, BOSS_Y + BOSS_H, vx + 6, vy, 2);
        g->boss_cd = 80 - (g->boss_kills << 3) - (g->diff << 3);
        if (g->boss_cd < 30) g->boss_cd = 30;
    }
}

static void update_objects(game_t *g)
{
    int ppx = g->px + 1, ppy = PLAYER_Y + 1;         /* hitbox pemain 10x6 */

    /* peluru pemain */
    for (int i = 0; i < MAX_BULLETS; i++) {
        obj_t *b = &g->pb[i];
        if (!b->active) continue;
        int w = 2 + (g->w_wide << 1), dmg = 1 + g->w_power;
        b->y -= 3 + g->w_rate;
        if (b->y < 11) { b->active = 0; continue; }
        if (hit_bunker(g, b->x, b->y, w, 4)) { b->active = 0; continue; }
        int ey = g->fy;
        for (int r = 0; r < g->rows && b->active; r++, ey += ROW_STEP) {
            int ex = g->fx;
            for (int c = 0; c < COLS; c++, ex += COL_STEP)
                if (g->ehp[r][c] && aabb(b->x, b->y, w, 4, ex, ey, EN_W, EN_H)) {
                    b->active = 0;
                    damage_enemy(g, r, c, dmg);
                    break;
                }
        }
        for (int j = 0; j < MAX_METEORS && b->active; j++) {
            obj_t *m = &g->mt[j];
            if (m->active && aabb(b->x, b->y, w, 4, m->x >> 4, m->y >> 4, 8, 6)) {
                m->active = 0;
                b->active = 0;
                g->score += 2;
                g->hud_dirty = 1;
            }
        }
        if (b->active && g->boss_on && g->banner == 0 &&
            aabb(b->x, b->y, w, 4, g->boss_x, BOSS_Y, BOSS_W, BOSS_H)) {
            b->active = 0;
            g->boss_hp -= dmg;
            g->boss_flash = 3;
            g->hud_dirty = 1;
        }
    }

    /* peluru musuh */
    for (int i = 0; i < MAX_EBULLETS; i++) {
        obj_t *b = &g->eb[i];
        if (!b->active) continue;
        b->y += b->vy;
        int y = b->y >> 4;
        if (y > SCREEN_H - 4 || hit_bunker(g, b->x, y, 2, 4)) { b->active = 0; continue; }
        if (aabb(ppx, ppy, 10, 6, b->x, y, 2, 4)) { b->active = 0; hurt(g); }
    }

    /* meteor: yang lolos ke bawah mengurangi nyawa di MISI (bukan meteor boss) */
    for (int i = 0; i < MAX_METEORS; i++) {
        obj_t *m = &g->mt[i];
        if (!m->active) continue;
        m->x += m->vx;
        m->y += m->vy;
        int x = m->x >> 4, y = m->y >> 4;
        if (x < 0 || x > SCREEN_W - 8) { m->active = 0; continue; }
        if (aabb(ppx, ppy, 10, 6, x, y, 8, 6)) { m->active = 0; hurt(g); continue; }
        if (hit_bunker(g, x, y, 8, 6)) { m->active = 0; continue; }
        if (y > SCREEN_H - 6) {
            if (m->active == 1 && g->mode == MODE_MISSION) {
                g->hp--;
                set_toast(g, TX_LEAK);
                g->hud_dirty = 1;
            }
            m->active = 0;
        }
    }

    /* item jatuh */
    if (g->item.active) {
        g->item.y += 8;
        int y = g->item.y >> 4;
        if (aabb(g->px, PLAYER_Y, PLAYER_W, PLAYER_H, g->item.x, y, 7, 7)) {
            g->item.active = 0;
            pickup(g, g->item.vx);
        } else if (y > SCREEN_H - 7) {
            g->item.active = 0;
        }
    }

    /* Ultimate Laser: lajur vertikal di atas pemain */
    if (g->laser_t > 0) {
        int lx = g->px + 1;
        int ey = g->fy;
        for (int r = 0; r < g->rows; r++, ey += ROW_STEP) {
            int ex = g->fx;
            for (int c = 0; c < COLS; c++, ex += COL_STEP)
                if (g->ehp[r][c] && aabb(lx, 11, 10, PLAYER_Y - 11, ex, ey, EN_W, EN_H))
                    damage_enemy(g, r, c, 9);
        }
        for (int i = 0; i < MAX_EBULLETS; i++)
            if (g->eb[i].active && aabb(lx, 11, 10, PLAYER_Y - 11, g->eb[i].x, g->eb[i].y >> 4, 2, 4))
                g->eb[i].active = 0;
        for (int i = 0; i < MAX_METEORS; i++)
            if (g->mt[i].active && aabb(lx, 11, 10, PLAYER_Y - 11, g->mt[i].x >> 4, g->mt[i].y >> 4, 8, 6))
                g->mt[i].active = 0;
        if (g->boss_on && g->banner == 0 && aabb(lx, 11, 10, PLAYER_Y - 11, g->boss_x, BOSS_Y, BOSS_W, BOSS_H)) {
            g->boss_hp--;
            g->boss_flash = 2;
            g->hud_dirty = 1;
        }
    }
}

static void spawn_logic(game_t *g)
{
    if (g->banner > 0) return;
    if (!g->boss_on && --g->meteor_cd <= 0) {        /* makin sering & banyak tiap wave */
        int n = 1 + (g->wave >= 5);                  /* maks 2, kecepatan dibedakan */
        for (int k = 0; k < n; k++)
            drop_meteor(g, 4 + (rand16() & 127) + (rand16() & 15), 11, 0,
                        8 + (g->level << 1) - (k << 2), 1);
        int iv = D_METEOR[g->diff] - (g->wave << 3);
        g->meteor_cd = (iv < 120 ? 120 : iv) + (rand16() & 31);
    }
    if (--g->item_cd <= 0) {
        if (!g->item.active) {
            int type = rand16() & 3;
            if (g->pickups >= MAX_PICKUPS) type = IT_SHIELD;
            g->item.active = 1;
            g->item.x = 8 + (rand16() & 127);
            g->item.y = 11 << 4;
            g->item.vx = type;
        }
        g->item_cd = 480 + (rand16() & 0xFF);
    }
}

static void update_play(game_t *g)
{
    if (g->in_pause) { g->state = ST_PAUSE; g->need_redraw = 1; return; }
    if (g->banner > 0) g->banner--;
    if (g->laser_t > 0) g->laser_t--;

    update_player(g);
    if (g->banner == 0) {
        update_formation(g);
        enemy_fire(g);
    }
    if (g->boss_on) update_boss(g);
    update_objects(g);

    /* kalah diperiksa dulu supaya tidak bisa menang dengan nyawa 0 */
    if (g->hp <= 0 || g->landed) { end_game(g, ST_GAMEOVER); return; }

    /* formasi yang turun melewati bunker menghancurkannya */
    if (g->alive > 0) {
        int ey = g->fy;
        for (int r = 0; r < g->rows; r++, ey += ROW_STEP) {
            int ex = g->fx;
            for (int c = 0; c < COLS; c++, ex += COL_STEP)
                if (g->ehp[r][c]) hit_bunker(g, ex, ey, EN_W, EN_H);
        }
    }

    if (g->boss_on) {
        if (g->boss_hp <= 0) boss_defeated(g);
    } else if (g->alive <= 0) {
        formation_cleared(g);
    }
    if (g->state == ST_PLAY) spawn_logic(g);
}

static void game_update(game_t *g)
{
    switch (g->state) {
    case ST_MENU:
        if (g->p_up || g->p_down) { g->msel ^= 1; g->sel_dirty = 1; }
        else if (g->in_start) {
            g->mode = g->msel ? MODE_ENDLESS : MODE_MISSION;
            if (g->mode == MODE_MISSION) { g->state = ST_DIFF; g->need_redraw = 1; }
            else { g->diff = 1; start_game(g); }
        }
        break;
    case ST_DIFF:
        if (g->p_up)        { g->dsel = g->dsel > 0 ? g->dsel - 1 : 2; g->sel_dirty = 1; }
        else if (g->p_down) { g->dsel = g->dsel < 2 ? g->dsel + 1 : 0; g->sel_dirty = 1; }
        else if (g->p_back) { g->state = ST_MENU; g->need_redraw = 1; }
        else if (g->in_start) { g->diff = g->dsel; start_game(g); }
        break;
    case ST_PLAY:
        update_play(g);
        break;
    case ST_PAUSE:
        if (g->in_pause) { g->state = ST_PLAY; g->need_redraw = 1; }
        break;
    default:                                          /* GAME OVER / MENANG */
        if (g->lock > 0) g->lock--;
        else if (g->in_start) start_game(g);
        else if (g->p_back) { g->state = ST_MENU; g->need_redraw = 1; }
        break;
    }
}

/* ================= gambar ================= */

static void draw_player(int x, int y)
{
    for (int j = 0; j < PLAYER_H; j++)
        for (int i = 0; i < PLAYER_W; i++) {
            char ch = PLAYER_SPR[j][i];
            if (ch != '.') fb_pixel(x + i, y + j, ch == 'P' ? C_PINK : ch == 'W' ? C_WHITE : C_GOLD);
        }
}

/* skor di 7-segment: ubah ke BCD dengan pengurangan (tanpa / dan %) */
static void seg_score(int v)
{
    int d3 = 0, d2 = 0, d1 = 0;
    if (v > 9999) v = 9999;
    while (v >= 1000) { v -= 1000; d3++; }
    while (v >= 100)  { v -= 100;  d2++; }
    while (v >= 10)   { v -= 10;   d1++; }
    seg7_hex((uint16_t)((d3 << 12) | (d2 << 8) | (d1 << 4) | v));
}

static void draw_hud(const game_t *g)
{
    fb_rect(0, 0, SCREEN_W, 10, C_BG);
    for (int i = 0, x = 2; i < g->hp; i++, x += 7) fb_sprite(x, 2, SPR_HEART, 5, 5, C_PINK);
    fb_frame(32, 1, 32, 7, COLOR_GRAY);                       /* energi Ultimate */
    fb_rect(33, 2, (g->energy << 1) + g->energy, 5, g->energy >= ENERGY_MAX ? C_GOLD : C_MAGENTA);
    fb_text(68, 2, "I", C_WHITE);                             /* sisa jatah item */
    fb_number(73, 2, MAX_PICKUPS - g->pickups, C_GREEN);
    fb_text(86, 2, g->mode == MODE_MISSION ? "L" : "W", C_WHITE);
    fb_number(92, 2, g->mode == MODE_MISSION ? g->level : g->wave, C_CYAN);
    fb_text(112, 2, "SKOR", C_WHITE);
    fb_number(132, 2, g->score, C_GOLD);
    if (g->boss_on) fb_rect(20, 12, g->boss_hp, 2, C_RED);    /* HP boss (maks 120) */
    seg_score(g->score);
    led_set((uint16_t)(((1u << g->hp) - 1u) | (((1u << g->energy) - 1u) << 4)));
}

static void draw_play(game_t *g)
{
    if (g->need_redraw) {
        fb_clear(C_BG);
        er_n = 0;
        for (int r = 0; r < MAX_ROWS; r++)
            for (int c = 0; c < COLS; c++) shown[r][c] = 0;
        g->hud_dirty = 1;
        g->need_redraw = 0;
    }

    /* 1) hapus objek bergerak di posisi lama */
    for (int i = 0; i < er_n; i++) fb_rect(er[i].x, er[i].y, er[i].w, er[i].h, C_BG);
    er_n = 0;
    if (g->hud_dirty) fb_rect(0, 12, SCREEN_W, 2, C_BG);

    /* 2) hapus musuh formasi yang pindah atau hancur */
    int moved = (g->fx != shown_x) || (g->fy != shown_y);
    int ey = shown_y;
    for (int r = 0; r < MAX_ROWS; r++, ey += ROW_STEP) {
        int ex = shown_x;
        for (int c = 0; c < COLS; c++, ex += COL_STEP)
            if (shown[r][c] && (moved || !g->ehp[r][c])) fb_rect(ex, ey, EN_W, EN_H, C_BG);
    }

    /* 3) bunker, lalu formasi */
    for (int b = 0; b < BUNKERS; b++) {
        int by = BK_Y;
        for (int r = 0; r < BK_ROWS; r++, by += 3) {
            int bx = BK_X[b];
            for (int c = 0; c < BK_COLS; c++, bx += 4)
                fb_rect(bx, by, 4, 3, g->bk[b][r][c] ? C_GREEN : C_BG);
        }
    }
    ey = g->fy;
    for (int r = 0; r < MAX_ROWS; r++, ey += ROW_STEP) {
        int ex = g->fx;
        for (int c = 0; c < COLS; c++, ex += COL_STEP) {
            shown[r][c] = g->ehp[r][c];
            if (g->ehp[r][c])
                fb_sprite(ex, ey, ROW_SPR[r], EN_W, EN_H, g->ehp[r][c] > 1 ? C_WHITE : ROW_COL[r]);
        }
    }
    shown_x = g->fx;
    shown_y = g->fy;

    /* 4) objek bergerak */
    if (g->laser_t > 0) {
        fb_rect(g->px + 1, 14, 10, PLAYER_Y - 14, C_MAGENTA);
        fb_rect(g->px + 4, 14, 4, PLAYER_Y - 14, C_WHITE);
        track(g->px + 1, 14, 10, PLAYER_Y - 14);
    }
    if (g->boss_on) {
        fb_rect(g->boss_x, BOSS_Y, BOSS_W, BOSS_H - 4, C_BOSS);
        fb_rect(g->boss_x + 4, BOSS_Y + 10, BOSS_W - 8, 4, C_BOSS);
        fb_rect(g->boss_x, BOSS_Y + 3, BOSS_W, 2, C_METEOR);
        fb_rect(g->boss_x + 12, BOSS_Y + 6, 8, 5, g->boss_flash ? C_WHITE : C_GOLD);
        track(g->boss_x, BOSS_Y, BOSS_W, BOSS_H);
    }
    for (int i = 0; i < MAX_BULLETS; i++) {
        const obj_t *b = &g->pb[i];
        if (!b->active) continue;
        int w = 2 + (g->w_wide << 1);
        fb_rect(b->x, b->y, w, 4, g->w_power ? C_WHITE : C_GOLD);
        track(b->x, b->y, w, 4);
    }
    for (int i = 0; i < MAX_EBULLETS; i++) {
        const obj_t *b = &g->eb[i];
        if (!b->active) continue;
        fb_rect(b->x, b->y >> 4, 2, 4, C_RED);
        track(b->x, b->y >> 4, 2, 4);
    }
    for (int i = 0; i < MAX_METEORS; i++) {
        const obj_t *m = &g->mt[i];
        if (!m->active) continue;
        fb_sprite(m->x >> 4, m->y >> 4, SPR_METEOR, 8, 6, C_RED);
        track(m->x >> 4, m->y >> 4, 8, 6);
    }
    if (g->item.active) {
        int x = g->item.x, y = g->item.y >> 4;
        fb_sprite(x, y, SPR_ITEM, 7, 7, I_COL[g->item.vx]);
        fb_text(x + 2, y + 1, I_LBL[g->item.vx], C_BG);
        track(x, y, 7, 7);
    }
    if (!(g->inv & 4)) {                              /* berkedip saat kebal */
        draw_player(g->px, PLAYER_Y);
        track(g->px, PLAYER_Y, PLAYER_W, PLAYER_H);
    }
    if (g->shield) {
        fb_frame(g->px - 2, PLAYER_Y - 2, PLAYER_W + 4, PLAYER_H + 4, C_CYAN);
        track(g->px - 2, PLAYER_Y - 2, PLAYER_W + 4, PLAYER_H + 4);
    }

    /* 5) teks */
    if (g->banner > 0) {
        const char *s = g->banner_kind == 0 ? "BOSS" : g->banner_kind == 1 ? "LEVEL" : "WAVE";
        fb_text_big(48, 72, s, g->banner_kind ? C_GOLD : C_RED, 2);
        track(48, 72, 48, 10);
        if (g->banner_kind) {
            fb_number(100, 74, g->banner_kind == 1 ? g->level : g->wave, C_GOLD);
            track(100, 74, 16, 6);
        }
    }
    if (g->toast > 0) {
        const char *s = TOAST_TXT[g->toast_id];
        int w = fb_text_width(s, 1), x = (SCREEN_W - w) >> 1;
        fb_text(x, 101, s, C_WHITE);
        track(x, 101, w, 6);
    }

    if (g->hud_dirty) { draw_hud(g); g->hud_dirty = 0; }
}

static void draw_option(int y, const char *s, int selected)
{
    int x = (SCREEN_W - fb_text_width(s, 2)) >> 1;
    fb_text_big(x, y, s, selected ? C_GOLD : COLOR_GRAY, 2);
    if (selected) fb_sprite(x - 8, y + 2, SPR_ARROW, 3, 5, C_GOLD);
}

static void draw_menu(game_t *g)
{
    if (g->need_redraw) {
        fb_clear(C_BG);
        ctext(4,   "STARLIGHT", C_GOLD, 3);
        ctext(23,  "SPACE SHOOTER", C_PINK, 2);
        ctext(36,  NAMA_KELOMPOK, C_CYAN, 1);
        ctext(86,  "TEKAN ENTER UNTUK MULAI", C_WHITE, 1);
        ctext(96,  "W S PILIH MODE", COLOR_GRAY, 1);
        ctext(104, "A D GERAK  SPASI TEMBAK", COLOR_GRAY, 1);
        ctext(112, "E ULTIMATE  P JEDA", COLOR_GRAY, 1);
        g->sel_dirty = 1;
        g->need_redraw = 0;
        seg_score(0);
        led_set(0);
    }
    if (g->sel_dirty) {
        fb_rect(0, 46, SCREEN_W, 36, C_BG);
        draw_option(50, "MISI", g->msel == 0);
        draw_option(66, "ENDLESS", g->msel == 1);
        g->sel_dirty = 0;
    }
}

static void draw_diff(game_t *g)
{
    if (g->need_redraw) {
        fb_clear(C_BG);
        ctext(10,  "KESULITAN", C_GOLD, 2);
        ctext(96,  "METEOR LOLOS KURANGI NYAWA", C_WHITE, 1);
        ctext(108, "A KEMBALI  ENTER MULAI", COLOR_GRAY, 1);
        g->sel_dirty = 1;
        g->need_redraw = 0;
    }
    if (g->sel_dirty) {
        fb_rect(0, 30, SCREEN_W, 56, C_BG);
        int y = 34;
        for (int i = 0; i < 3; i++, y += 18) draw_option(y, DIFF_TXT[i], g->dsel == i);
        g->sel_dirty = 0;
    }
}

static void draw_pause(game_t *g)
{
    if (!g->need_redraw) return;
    fb_rect(36, 46, 88, 28, C_BG);
    fb_frame(36, 46, 88, 28, C_WHITE);
    ctext(50, "PAUSE", C_GOLD, 2);
    ctext(64, "TEKAN P LAGI", C_WHITE, 1);
    g->need_redraw = 0;
}

static void draw_result(game_t *g)
{
    if (!g->need_redraw) return;
    fb_clear(C_BG);
    if (g->state == ST_WIN) ctext(10, "KAMU MENANG", C_GOLD, 2);
    else {
        ctext(8, "GAME OVER", C_RED, 3);
        ctext(28, g->landed ? "MUSUH MENCAPAI BARISMU" : "NYAWA HABIS", C_WHITE, 1);
    }
    fb_text(36, 46, "SKOR AKHIR", C_WHITE);
    fb_number(100, 46, g->score, C_GOLD);
    fb_text(36, 56, "SKOR TERBAIK", COLOR_GRAY);
    fb_number(100, 56, best_score[g->mode], C_CYAN);
    fb_text(36, 66, g->mode == MODE_MISSION ? "LEVEL" : "WAVE", COLOR_GRAY);
    fb_number(100, 66, g->mode == MODE_MISSION ? g->level : g->wave, C_CYAN);
    ctext(96,  "ENTER MAIN LAGI", C_GOLD, 1);
    ctext(108, "A KE MENU", C_WHITE, 1);
    seg_score(g->score);
    g->need_redraw = 0;
}

static void game_draw(game_t *g)
{
    switch (g->state) {
    case ST_MENU:  draw_menu(g);   break;
    case ST_DIFF:  draw_diff(g);   break;
    case ST_PLAY:  draw_play(g);   break;
    case ST_PAUSE: draw_pause(g);  break;
    default:       draw_result(g); break;
    }
}

int main(void)
{
    static game_t g;
    hal_init();
    game_init(&g);
    for (;;) {
        wait_vsync();
        game_input(&g);
        game_update(&g);
        game_draw(&g);
    }
}