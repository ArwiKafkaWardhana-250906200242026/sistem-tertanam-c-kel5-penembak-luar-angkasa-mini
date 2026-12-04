/* game.c (v2) - Penembak Luar Angkasa Mini, 1 atau 2 pemain
 *
 * Aturan kit: hanya fungsi di hal.h, tanpa printf/malloc, tanpa *, /, %
 * dengan variabel (RV32I tidak punya instruksi kali/bagi). Perkalian
 * dengan konstanta ditulis sebagai geser: c*12 = (c<<3)+(c<<2).
 *
 * Menu    : ATAS/BAWAH pilih pemain, KIRI/KANAN pilih kesulitan,
 *           ENTER = mulai
 * P1      : KIRI/KANAN gerak, SPASI tembak
 * P2      : A/D gerak, W tembak
 * Jeda    : P atau ENTER untuk lanjut
 * Musuh   : 1 pemain = 3 baris (24 musuh), 2 pemain = 4 baris (32 musuh),
 *           dan musuh lebih sering menembak pada mode 2 pemain
 * Co-op   : musuh dan gelombang dipakai bersama, skor dihitung per pemain.
 *           Pemain yang kena peluru musuh gugur; GAME OVER bila semua
 *           pemain gugur atau musuh mencapai baris pemain.
 * Menang  : semua musuh hancur, ENTER lanjut ke gelombang lebih cepat.
 * Fitur   : perisai hancur, partikel ledakan, banner gelombang, menu
 *           kesulitan, power-up (rapid/shield/bonus), rekor sesi.
 */
#include "hal.h"

#define PY        108         /* y pesawat pemain */
#define BARIS_MAX 4
#define KOLOM     8
#define MAX_PB    3           /* peluru maksimal per pemain di layar */
#define MAX_EB    3           /* peluru musuh maksimal di layar */
#define MAX_PART  24          /* partikel ledakan */
#define BANNER    60          /* frame banner gelombang (1 detik) */
#define SHIELD_N  4           /* jumlah bunker */
#define SHIELD_H  6
#define PU_RAPID  0
#define PU_SHIELD 1
#define PU_BONUS  2

#define C_PB_ENEMY 0xE3       /* magenta */
#define C_TEXT     0xFF
#define C_DIM      0x6D       /* abu-abu */
#define C_SHIELD   0x1C       /* hijau */

typedef enum { ST_MENU, ST_PLAY, ST_PAUSE, ST_GAMEOVER } state_t;

typedef struct {
    int x, y, vx, vy;
    int life;
    uint8_t col;
} particle_t;

typedef struct {
    state_t state;
    int np;                           /* jumlah pemain: 1 atau 2 */
    int rows;                         /* baris musuh = np + 2 */
    int score2;                       /* nomor gelombang */
    int win;
    int pick, start;                  /* hasil game_input (menu) */
    int mv[2], fire[2];               /* hasil game_input (permainan) */
    int px[2], p_on[2], p_score[2];
    int fx, fy, dir, tick;            /* origin formasi musuh, arah, timer */
    int alive_n;
    int redraw_all, redraw_en, score_dirty;
    uint8_t alive[BARIS_MAX][KOLOM];
    int pb_x[2][4], pb_y[2][4], pb_on[2][4];   /* lebar 4 agar indeks = geser */
    int eb_x[4], eb_y[4], eb_on[4];
    uint8_t shield[SHIELD_N][SHIELD_H];
    particle_t part[MAX_PART];
    int pu_on, pu_x, pu_y, pu_type;
    int rapid[2], pshield[2], fire_cd[2];
    int diff;                         /* 0 mudah, 1 sedang, 2 sulit */
    int best;                         /* rekor sesi (tidak persisten) */
    int pause, banner;
} game_t;

/* Sprite 1 bit per piksel, lebar 8 (bit paling kiri = piksel kiri) */
static const uint8_t SPR_P[5]  = { 0x18, 0x18, 0x7E, 0xFF, 0xFF };
static const uint8_t SPR_E0[6] = { 0x18, 0x3C, 0x7E, 0xDB, 0xFF, 0x24 };
static const uint8_t SPR_E1[6] = { 0x42, 0x24, 0x7E, 0xDB, 0xFF, 0x5A };
static const uint8_t SPR_E2[6] = { 0x3C, 0x7E, 0xFF, 0xE7, 0xFF, 0x42 };
static const uint8_t SPR_E3[6] = { 0x3C, 0x7E, 0xDB, 0xFF, 0x24, 0x5A };
static const uint8_t SHIELD_SHAPE[SHIELD_H] = { 0x7E, 0xFF, 0xFF, 0xFF, 0xE7, 0xC3 };

/* ---------- fungsi bantu ---------- */

static int cap99(int v) { return v > 99 ? 99 : v; }

static int pcol(int k) { return k ? 0xF0 : 0x1F; }        /* P1 cyan, P2 oranye */
static int ecol(int r) { return r == 0 ? 0xE0 : r == 1 ? 0xFC : r == 2 ? 0x1C : 0x93; }

static int ex_of(const game_t *g, int c) { return g->fx + (c << 3) + (c << 2); }  /* c*12 */
static int ey_of(const game_t *g, int r) { return g->fy + (r << 3) + (r << 1); }  /* r*10 */

static int shield_x(int i) { return 20 + (i << 5) + (i << 2); }  /* i*36 */

static int step_delay(const game_t *g)
{
    /* makin sedikit musuh dan makin tinggi gelombang, makin cepat */
    int total  = g->rows << 3;
    int killed = total - g->alive_n;
    int base   = (g->diff == 0) ? 26 : (g->diff == 2) ? 18 : 22;
    int d = base - (g->score2 << 2) - (killed >> 1);
    return d < 3 ? 3 : d;
}

static int fire_mask(const game_t *g)
{
    int m = (g->np == 1) ? 63 : 31;
    if (g->diff == 0)      m = (m << 1) | 1;  /* mudah: 1/128 atau 1/64 */
    else if (g->diff == 2) m >>= 1;           /* sulit: 1/32 atau 1/16 */
    return m;
}

static int eb_speed(const game_t *g) { return g->diff == 0 ? 1 : 2; }

static void shield_reset(game_t *g)
{
    int i, r;
    for (i = 0; i < SHIELD_N; i++)
        for (r = 0; r < SHIELD_H; r++) g->shield[i][r] = SHIELD_SHAPE[r];
}

static void shield_draw_one(const game_t *g, int i)
{
    int r, b, x = shield_x(i);
    for (r = 0; r < SHIELD_H; r++)
        for (b = 0; b < 8; b++)
            if (g->shield[i][r] & (1 << b))
                fb_pixel(x + b, 88 + r, C_SHIELD);
}

static void shield_draw_all(const game_t *g)
{
    int i;
    for (i = 0; i < SHIELD_N; i++) shield_draw_one(g, i);
}

static int shield_hit(game_t *g, int x, int y)
{
    int i, dx, dy, lx, ly;
    for (i = 0; i < SHIELD_N; i++) {
        if (x < shield_x(i) || x >= shield_x(i) + 8) continue;
        if (y < 88 || y >= 88 + SHIELD_H) continue;
        lx = x - shield_x(i);
        ly = y - 88;
        if (!(g->shield[i][ly] & (1 << lx))) continue;
        for (dy = 0; dy < 2; dy++) {
            if (ly + dy >= SHIELD_H) break;
            for (dx = 0; dx < 2; dx++) {
                if (lx + dx >= 8) break;
                g->shield[i][ly + dy] &= ~(1 << (lx + dx));
                fb_pixel(shield_x(i) + lx + dx, 88 + ly + dy, 0);
            }
        }
        return 1;
    }
    return 0;
}

static void part_clear(game_t *g)
{
    int i;
    for (i = 0; i < MAX_PART; i++) g->part[i].life = 0;
}

static void part_spawn(game_t *g, int x, int y, int col)
{
    int i, n = 0;
    for (i = 0; i < MAX_PART && n < 4; i++) {
        if (g->part[i].life) continue;
        g->part[i].x = x;
        g->part[i].y = y;
        g->part[i].vx = (n & 1) ? 2 : -2;
        g->part[i].vy = (n & 2) ? 1 : -1;
        g->part[i].life = 10 + (rand16() & 3);
        g->part[i].col = (uint8_t)col;
        n++;
    }
}

static void part_update(game_t *g)
{
    int i;
    for (i = 0; i < MAX_PART; i++) {
        if (!g->part[i].life) continue;
        fb_pixel(g->part[i].x, g->part[i].y, 0);
        g->part[i].x += g->part[i].vx;
        g->part[i].y += g->part[i].vy;
        g->part[i].vy++;
        g->part[i].life--;
        if (g->part[i].life && g->part[i].x > 0 && g->part[i].x < 159 &&
            g->part[i].y > 6 && g->part[i].y < 118)
            fb_pixel(g->part[i].x, g->part[i].y, g->part[i].col);
        else
            g->part[i].life = 0;
    }
}

static void maybe_drop(game_t *g, int x, int y)
{
    int r;
    if (g->pu_on) return;
    if ((rand16() & 15) != 0) return;
    r = rand16() & 7;
    g->pu_type = (r < 3) ? PU_RAPID : (r < 6) ? PU_SHIELD : PU_BONUS;
    g->pu_x = x;
    g->pu_y = y;
    g->pu_on = 1;
}

static void pu_apply(game_t *g, int k)
{
    if (g->pu_type == PU_RAPID) {
        g->rapid[k] = 360;
        g->fire_cd[k] = 0;
    } else if (g->pu_type == PU_SHIELD) {
        g->pshield[k] = 1;
    } else {
        g->p_score[k] += 5;
        g->score_dirty = 1;
    }
    g->pu_on = 0;
}

static void pu_update(game_t *g)
{
    int k;
    if (!g->pu_on) return;
    fb_rect(g->pu_x, g->pu_y, 5, 5, 0);
    g->pu_y++;
    if (g->pu_y >= 118) { g->pu_on = 0; return; }
    for (k = 0; k < g->np; k++) {
        if (!g->p_on[k]) continue;
        if (g->pu_x + 5 > g->px[k] && g->pu_x < g->px[k] + 8 &&
            g->pu_y + 5 > PY && g->pu_y < PY + 5) {
            pu_apply(g, k);
            return;
        }
    }
}

static void pu_draw(const game_t *g)
{
    int x, y;
    if (!g->pu_on) return;
    x = g->pu_x; y = g->pu_y;
    if (g->pu_type == PU_RAPID) {
        fb_rect(x + 2, y, 1, 5, 0xFC);
        fb_rect(x + 1, y + 2, 3, 1, 0xFC);
    } else if (g->pu_type == PU_SHIELD) {
        fb_frame(x, y, 5, 5, 0x1F);
        fb_pixel(x + 2, y + 2, 0x1F);
    } else {
        fb_rect(x + 2, y, 1, 5, 0x1C);
        fb_rect(x, y + 2, 5, 1, 0x1C);
    }
}

static void center_text(int y, const char *s, int scale, int c)
{
    int x = (160 - fb_text_width(s, scale)) >> 1;
    if (scale <= 1) fb_text(x, y, s, c);
    else            fb_text_big(x, y, s, c, scale);
}

static void wave_reset(game_t *g)
{
    int r, c, i, k;
    g->rows = g->np + 2;              /* 1 pemain: 3 baris, 2 pemain: 4 baris */
    for (r = 0; r < BARIS_MAX; r++)
        for (c = 0; c < KOLOM; c++) g->alive[r][c] = (r < g->rows) ? 1 : 0;
    g->alive_n = g->rows << 3;        /* rows * KOLOM */
    g->fx = 34; g->fy = 14; g->dir = 2; g->tick = 0;
    for (k = 0; k < 2; k++) {
        g->p_on[k] = (k < g->np) ? 1 : 0;
        for (i = 0; i < 4; i++) g->pb_on[k][i] = 0;
    }
    if (g->np == 1) { g->px[0] = 76; }
    else            { g->px[0] = 50; g->px[1] = 102; }
    for (i = 0; i < 4; i++) g->eb_on[i] = 0;
    shield_reset(g);
    part_clear(g);
    g->pu_on = 0;
    for (k = 0; k < 2; k++) {
        g->rapid[k] = 0;
        g->pshield[k] = 0;
        g->fire_cd[k] = 0;
    }
    g->banner = BANNER;
    g->redraw_en = 1;
    g->score_dirty = 1;
}

static void end_game(game_t *g, int win)
{
    int top = g->p_score[0] > g->p_score[1] ? g->p_score[0] : g->p_score[1];
    if (top > g->best) g->best = top;
    g->banner = 0;
    g->pause = 0;
    g->pu_on = 0;
    g->win = win;
    g->state = ST_GAMEOVER;
    g->redraw_all = 1;
}

/* ---------- empat fungsi utama ---------- */

static void game_init(game_t *g)
{
    g->state = ST_MENU;
    g->np = 1;
    g->score2 = 1;
    g->diff = 1;
    g->best = 0;
    g->pause = 0;
    g->p_score[0] = 0; g->p_score[1] = 0;
    g->win = 0;
    g->pick = 0; g->start = 0;
    g->mv[0] = g->mv[1] = 0;
    g->fire[0] = g->fire[1] = 0;
    g->redraw_all = 1; g->redraw_en = 0; g->score_dirty = 0;
    wave_reset(g);
}

static void game_input(game_t *g)
{
    g->pick = 0;
    if (key_pressed(KEY_UP))   g->pick = 1;
    if (key_pressed(KEY_DOWN)) g->pick = 2;
    g->start = key_pressed(KEY_ENTER);
    g->pause = key_pressed(KEY_P);

    if (g->state == ST_MENU) {
        if (key_pressed(KEY_LEFT) && g->diff > 0)  { g->diff--; g->redraw_all = 1; }
        if (key_pressed(KEY_RIGHT) && g->diff < 2) { g->diff++; g->redraw_all = 1; }
    }

    g->mv[0] = 0;
    if (key_down(KEY_LEFT))  g->mv[0] -= 2;
    if (key_down(KEY_RIGHT)) g->mv[0] += 2;
    g->fire[0] = key_pressed(KEY_SPACE) ||
                 (g->rapid[0] && g->fire_cd[0] == 0 && key_down(KEY_SPACE));

    g->mv[1] = 0;
    if (key_down(KEY_A)) g->mv[1] -= 2;
    if (key_down(KEY_D)) g->mv[1] += 2;
    g->fire[1] = key_pressed(KEY_W) ||
                 (g->rapid[1] && g->fire_cd[1] == 0 && key_down(KEY_W));
}

static void game_update(game_t *g)
{
    int i, k, r, c, hit, alive_p;

    if (g->state == ST_PAUSE) {
        if (g->pause || g->start) {
            g->state = ST_PLAY;
            g->redraw_all = 1;
        }
        return;
    }
    if (g->state == ST_MENU) {
        if (g->pick && g->np != g->pick) { g->np = g->pick; g->redraw_all = 1; }
        if (g->start) {
            g->p_score[0] = 0; g->p_score[1] = 0;
            g->score2 = 1;
            wave_reset(g);
            g->state = ST_PLAY;
            g->redraw_all = 1;
        }
        return;
    }
    if (g->state == ST_GAMEOVER) {
        if (g->start) {
            if (g->win) { g->score2++; wave_reset(g); g->state = ST_PLAY; }
            else        { g->state = ST_MENU; }
            g->redraw_all = 1;
        }
        return;
    }

    /* ----- ST_PLAY ----- */

    if (g->pause) { g->state = ST_PAUSE; return; }
    if (g->banner) {
        g->banner--;
        if (!g->banner) g->redraw_all = 1;
        return;
    }

    for (k = 0; k < 2; k++) {
        if (g->rapid[k])   g->rapid[k]--;
        if (g->fire_cd[k]) g->fire_cd[k]--;
    }

    for (k = 0; k < g->np; k++) {
        if (!g->p_on[k]) continue;

        /* pemain: hapus posisi lama bila bergerak */
        if (g->mv[k]) {
            if (g->pshield[k]) fb_rect(g->px[k] - 1, PY - 1, 10, 7, 0);
            else               fb_rect(g->px[k], PY, 8, 5, 0);
            g->px[k] += g->mv[k];
            if (g->px[k] < 2)   g->px[k] = 2;
            if (g->px[k] > 150) g->px[k] = 150;
        }

        /* tembak: pakai slot peluru kosong milik pemain ini (maks 3) */
        if (g->fire[k]) {
            for (i = 0; i < MAX_PB; i++) {
                if (!g->pb_on[k][i]) {
                    g->pb_on[k][i] = 1;
                    g->pb_x[k][i] = g->px[k] + 3;
                    g->pb_y[k][i] = PY - 3;
                    if (g->rapid[k]) g->fire_cd[k] = 6;
                    break;
                }
            }
        }
    }

    /* peluru pemain: gerak 4 piksel ke atas + tabrakan dengan musuh */
    for (k = 0; k < g->np; k++) {
        for (i = 0; i < MAX_PB; i++) {
            if (!g->pb_on[k][i]) continue;
            fb_rect(g->pb_x[k][i], g->pb_y[k][i], 1, 3, 0);
            g->pb_y[k][i] -= 4;
            if (g->pb_y[k][i] < 8) { g->pb_on[k][i] = 0; continue; }
            hit = 0;
            for (r = 0; r < g->rows && !hit; r++) {
                for (c = 0; c < KOLOM; c++) {
                    int ex, ey;
                    if (!g->alive[r][c]) continue;
                    ex = ex_of(g, c); ey = ey_of(g, r);
                    if (g->pb_x[k][i] >= ex && g->pb_x[k][i] < ex + 8 &&
                        g->pb_y[k][i] < ey + 6 && g->pb_y[k][i] + 3 > ey) {
                        g->alive[r][c] = 0;
                        g->alive_n--;
                        g->p_score[k]++;
                        g->score_dirty = 1;
                        g->pb_on[k][i] = 0;
                        fb_rect(ex, ey, 8, 6, 0);
                        part_spawn(g, ex + 4, ey + 3, ecol(r));
                        maybe_drop(g, ex + 4, ey + 3);
                        hit = 1;
                        break;
                    }
                }
            }
        }
    }

    /* semua musuh hancur = menang */
    if (g->alive_n == 0) { end_game(g, 1); return; }

    /* formasi musuh bergerak tiap beberapa frame */
    g->tick++;
    if (g->tick >= step_delay(g)) {
        int minc = KOLOM, maxc = -1, maxr = -1, left, right;
        g->tick = 0;
        for (r = 0; r < g->rows; r++)
            for (c = 0; c < KOLOM; c++)
                if (g->alive[r][c]) {
                    if (c < minc) minc = c;
                    if (c > maxc) maxc = c;
                    if (r > maxr) maxr = r;
                    fb_rect(ex_of(g, c), ey_of(g, r), 8, 6, 0);   /* hapus posisi lama */
                }
        left  = g->fx + (minc << 3) + (minc << 2);
        right = g->fx + (maxc << 3) + (maxc << 2) + 8;
        if ((g->dir > 0 && right + g->dir > 158) ||
            (g->dir < 0 && left + g->dir < 2)) {
            g->dir = -g->dir;          /* sentuh tepi: balik arah dan turun */
            g->fy += 4;
        } else {
            g->fx += g->dir;
        }
        g->redraw_en = 1;
        /* musuh mencapai baris pemain = kalah */
        if (g->fy + (maxr << 3) + (maxr << 1) + 6 >= PY) { end_game(g, 0); return; }
    }

    /* musuh menembak acak (lebih sering bila 2 pemain / sulit) dari kolom acak,
     * dari baris terbawah yang masih hidup di kolom itu */
    if ((rand16() & fire_mask(g)) == 0) {
        c = rand16() & 7;
        for (r = g->rows - 1; r >= 0; r--) {
            if (g->alive[r][c]) {
                for (i = 0; i < g->np + 1; i++) {      /* slot: 2 (1P) atau 3 (2P) */
                    if (!g->eb_on[i]) {
                        g->eb_on[i] = 1;
                        g->eb_x[i] = ex_of(g, c) + 3;
                        g->eb_y[i] = ey_of(g, r) + 6;
                        break;
                    }
                }
                break;
            }
        }
    }

    /* peluru musuh: gerak ke bawah, kena perisai/pemain */
    for (i = 0; i < MAX_EB; i++) {
        if (!g->eb_on[i]) continue;
        fb_rect(g->eb_x[i], g->eb_y[i], 1, 3, 0);
        g->eb_y[i] += eb_speed(g);
        if (g->eb_y[i] >= 118) { g->eb_on[i] = 0; continue; }
        if (shield_hit(g, g->eb_x[i], g->eb_y[i]) ||
            shield_hit(g, g->eb_x[i], g->eb_y[i] + 1) ||
            shield_hit(g, g->eb_x[i], g->eb_y[i] + 2)) {
            g->eb_on[i] = 0;
            continue;
        }
        for (k = 0; k < g->np; k++) {
            if (g->p_on[k] &&
                g->eb_x[i] >= g->px[k] && g->eb_x[i] < g->px[k] + 8 &&
                g->eb_y[i] + 3 > PY && g->eb_y[i] < PY + 5) {
                g->eb_on[i] = 0;
                if (g->pshield[k]) {
                    g->pshield[k] = 0;
                    fb_rect(g->px[k] - 1, PY - 1, 10, 7, 0);
                } else {
                    g->p_on[k] = 0;
                    fb_rect(g->px[k], PY, 8, 5, 0);
                }
                break;
            }
        }
    }

    pu_update(g);
    part_update(g);

    /* semua pemain gugur = kalah */
    alive_p = 0;
    for (k = 0; k < g->np; k++) if (g->p_on[k]) alive_p++;
    if (alive_p == 0) { end_game(g, 0); return; }
}

static void game_draw(const game_t *gc)
{
    game_t *g = (game_t *)gc;   /* flag redraw perlu dihapus setelah digambar */
    int i, k, r, c;
    const char *dname;

    if (g->redraw_all) {
        g->redraw_all = 0;
        fb_clear(0);                           /* hanya saat ganti layar */
        if (g->state == ST_MENU) {
            dname = g->diff == 0 ? "MUDAH" : g->diff == 2 ? "SULIT" : "SEDANG";
            center_text(2,  "PENEMBAK", 2, 0xFC);
            center_text(16, "LUAR ANGKASA", 2, 0xFC);
            center_text(30, "KELOMPOK XX", 1, C_TEXT);          /* TODO: isi nomor kelompok */
            center_text(40, "PILIH PEMAIN ATAS BAWAH", 1, C_TEXT);
            center_text(50, "1 PEMAIN", 1, g->np == 1 ? 0xFC : C_DIM);
            center_text(60, "2 PEMAIN", 1, g->np == 2 ? 0xFC : C_DIM);
            fb_rect(56, g->np == 1 ? 51 : 61, 3, 3, 0xFC);       /* penanda pilihan */
            fb_text(20, 72, "KESULITAN", C_TEXT);
            fb_text(92, 72, dname, 0xFC);
            center_text(80, "KIRI/KANAN UBAH", 1, C_DIM);
            fb_text(52, 90, "REKOR", C_DIM);
            fb_number(84, 90, g->best, 0xFC);
            center_text(100, "P1 PANAH+SPASI  P2 A/D/W", 1, C_TEXT);
            center_text(112, "TEKAN ENTER UNTUK MULAI", 1, 0x1C);
        } else if (g->state == ST_PLAY) {
            fb_text(2, 1, g->np == 1 ? "SKOR" : "P1", C_TEXT);
            fb_text(64, 1, "GEL", C_TEXT);
            if (g->np == 2) fb_text(118, 1, "P2", C_TEXT);
            fb_rect(0, PY + 8, 160, 1, 0x49);          /* garis tanah */
            shield_draw_all(g);
            g->redraw_en = 1;
            g->score_dirty = 1;
        } else if (g->state == ST_GAMEOVER) {
            if (g->win) center_text(16, "MENANG", 2, 0x1C);
            else        center_text(16, "GAME OVER", 2, 0xE0);
            if (g->np == 1) {
                fb_text(52, 46, "SKOR", C_TEXT);
                fb_number(72, 46, g->p_score[0], 0xFC);
                fb_text(52, 60, "REKOR", C_DIM);
                fb_number(84, 60, g->best, 0xFC);
            } else {
                fb_text(36, 44, "P1", pcol(0));
                fb_number(50, 44, g->p_score[0], C_TEXT);
                fb_text(92, 44, "P2", pcol(1));
                fb_number(106, 44, g->p_score[1], C_TEXT);
                if (g->p_score[0] > g->p_score[1])      center_text(60, "P1 TERBAIK", 1, pcol(0));
                else if (g->p_score[1] > g->p_score[0]) center_text(60, "P2 TERBAIK", 1, pcol(1));
                else                                    center_text(60, "SERI", 1, C_TEXT);
                fb_text(60, 72, "REKOR", C_DIM);
                fb_number(84, 72, g->best, 0xFC);
            }
            center_text(84, g->win ? "ENTER UNTUK GELOMBANG BERIKUT"
                                   : "ENTER UNTUK MENU", 1, C_TEXT);
        }
    }

    if (g->state == ST_PAUSE) {
        fb_rect(28, 46, 104, 30, 0);
        fb_frame(28, 46, 104, 30, C_TEXT);
        center_text(52, "JEDA", 1, 0xFC);
        center_text(64, "P / ENTER LANJUT", 1, C_TEXT);
        return;
    }
    if (g->state != ST_PLAY) return;

    if (g->redraw_en) {
        g->redraw_en = 0;
        for (r = 0; r < g->rows; r++) {
            const uint8_t *s = (r == 0) ? SPR_E0 : (r == 1) ? SPR_E1 : (r == 2) ? SPR_E2 : SPR_E3;
            int col = ecol(r);
            for (c = 0; c < KOLOM; c++)
                if (g->alive[r][c]) fb_sprite(ex_of(g, c), ey_of(g, r), s, 8, 6, col);
        }
    }

    for (k = 0; k < g->np; k++) {
        if (g->p_on[k]) {
            fb_sprite(g->px[k], PY, SPR_P, 8, 5, pcol(k));
            if (g->pshield[k]) fb_frame(g->px[k] - 1, PY - 1, 10, 7, 0x1F);
        }
        for (i = 0; i < MAX_PB; i++)
            if (g->pb_on[k][i]) fb_rect(g->pb_x[k][i], g->pb_y[k][i], 1, 3, pcol(k));
    }
    for (i = 0; i < MAX_EB; i++)
        if (g->eb_on[i]) fb_rect(g->eb_x[i], g->eb_y[i], 1, 3, C_PB_ENEMY);

    fb_rect(2, 6, 14, 2, 0);
    for (k = 0; k < g->np; k++)
        if (g->p_on[k] && g->rapid[k])
            fb_rect(2 + (k << 3), 6, 3, 2, 0xFC);

    pu_draw(g);

    if (g->banner) {
        center_text(50, "GELOMBANG", 1, 0xFC);
        fb_number(80, 58, g->score2, 0xFC);
    }

    if (g->score_dirty) {
        g->score_dirty = 0;
        fb_rect(18, 1, 16, 5, 0);
        fb_number(18, 1, g->p_score[0], C_TEXT);
        fb_rect(80, 1, 12, 5, 0);
        fb_number(80, 1, g->score2, C_TEXT);
        if (g->np == 2) {
            fb_rect(130, 1, 16, 5, 0);
            fb_number(130, 1, g->p_score[1], C_TEXT);
            score_show(cap99(g->p_score[0]), cap99(g->p_score[1]));   /* 7-seg: P1 | P2 */
        } else {
            score_show(cap99(g->p_score[0]), cap99(g->score2));       /* 7-seg: skor | gelombang */
        }
    }
}

int main(void)
{
    game_t g;
    hal_init();
    game_init(&g);
    for (;;) { wait_vsync(); game_input(&g); game_update(&g); game_draw(&g); }
}
