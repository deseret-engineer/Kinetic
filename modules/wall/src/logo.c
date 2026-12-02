/* logo.c: a logo as blocks, for the `@logo` channel.
 *
 * A wallpaper that draws a logo out of blocks (the Omarchy wallpaper's floating mark) can let it
 * be changed: a choice parameter `logo` (a built-in shape by name, "text" or "image"; anything
 * else, its own), and the text settings `logoText` and `logoImage`. The engine turns them into a
 * grid of cells, at most 32 x 32, and hands the shaders a small texture (LW_LOGO_W x LW_LOGO_H,
 * RGBA8, read with texelFetch, values 0..255):
 *   x < 32, y < 32       the cells, y from the bottom: red 255 where filled
 *   x 32..63, rows 0..2  the boxes the filled cells make (at most LW_LOGO_BOXES, in turn by
 *                        rows of 32): x0, y0, x1, y1 in cells (the far edges outside)
 *   x 32..63, rows 4..19 the filled cells in turn (at most LW_LOGO_BLOCKS): x, y
 *   (63, 31)             columns, rows, boxes
 *   (62, 31)             filled cells: low byte, high byte
 * Text is laid out in the 5 x 7 pixel font of the FPS monitor, on up to three lines, whichever
 * makes the squarest grid. An image (PNG, JPEG, WebP) is fitted into 24 cells on its long side
 * (fewer for a small one: a cell a pixel), a cell filled where most of it is covered: by alpha
 * where the image has any, else where it stands out from its border's color. */
#include "lw.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define G 32 /* the largest grid */

struct grid {
  int w, h;
  bool c[G][G]; /* [y][x], y from the bottom */
};

/* 15 x 15 shapes, top row first ('#' filled) */
static const struct {
  const char *name;
  const char *rows[15];
} shapes[] = {
    {"ring",
     {".....#####.....", "...#########...", "..####...####..", ".###.......###.", ".##.........##.", "###.........###",
      "###.........###", "###.........###", "###.........###", "###.........###", ".##.........##.", ".###.......###.",
      "..####...####..", "...#########...", ".....#####....."}},
    {"heart",
     {"..####...####..", ".######.######.", "###############", "###############", "###############", "###############",
      ".#############.", "..###########..", "...#########...", "....#######....", ".....#####.....", "......###......",
      ".......#.......", "...............", "..............."}},
    {"star",
     {".......#.......", "......###......", "......###......", ".....#####.....", ".....#####.....", "###############",
      ".#############.", "..###########..", "...#########...", "...#########...", "..#####.#####..", "..####...####..",
      ".####.....####.", ".###.......###.", ".#...........#."}},
    {"diamond",
     {".......#.......", "......###......", ".....##.##.....", "....##...##....", "...##.....##...", "..##.......##..",
      ".##.........##.", "##...........##", ".##.........##.", "..##.......##..", "...##.....##...", "....##...##....",
      ".....##.##.....", "......###......", ".......#......."}},
    {"bolt",
     {"........#####..", ".......#####...", "......#####....", ".....#####.....", "....#####......", "...###########.",
      "..###########..", ".......#####...", "......#####....", ".....#####.....", "....#####......", "...####........",
      "..###..........", ".##............", "#.............."}},
};

/* Omarchy's own, row by row from the top as om_block has it (bit x: column x from the left) */
static void omarchy(struct grid *g) {
  static const int rows[15] = {0x7FFF, 0x4081, 0x58FD, 0x5005, 0x5005, 0x5005, 0x5005, 0x5007,
                               0x5005, 0x5005, 0x5005, 0x5005, 0x5FFD, 0x4081, 0x7EFF};
  memset(g, 0, sizeof *g);
  g->w = g->h = 15;
  for (int y = 0; y < 15; y++)
    for (int x = 0; x < 15; x++) g->c[14 - y][x] = (rows[y] >> x) & 1;
}

static bool shape(struct grid *g, const char *name) {
  if (!strcmp(name, "omarchy")) {
    omarchy(g);
    return true;
  }
  for (size_t i = 0; i < sizeof shapes / sizeof shapes[0]; i++) {
    if (strcmp(shapes[i].name, name)) continue;
    memset(g, 0, sizeof *g);
    g->w = g->h = 15;
    for (int y = 0; y < 15; y++)
      for (int x = 0; x < 15; x++) g->c[14 - y][x] = shapes[i].rows[y][x] == '#';
    return true;
  }
  return false;
}

/* the filled part only: its empty rows and columns cut away */
static bool trim(struct grid *g) {
  int x0 = G, y0 = G, x1 = -1, y1 = -1;
  for (int y = 0; y < g->h; y++)
    for (int x = 0; x < g->w; x++)
      if (g->c[y][x]) {
        if (x < x0) x0 = x;
        if (y < y0) y0 = y;
        if (x > x1) x1 = x;
        if (y > y1) y1 = y;
      }
  if (x1 < 0) return false;
  struct grid t = {x1 - x0 + 1, y1 - y0 + 1, {{0}}};
  for (int y = 0; y < t.h; y++)
    for (int x = 0; x < t.w; x++) t.c[y][x] = g->c[y + y0][x + x0];
  *g = t;
  return true;
}

/* text: up to three lines, broken between words where it can, the squarest that fits */
static bool text(struct grid *g, const char *s, char *why, size_t whylen) {
  char t[64];
  int n = 0;
  for (const char *p = s; *p && n < 24; p++) {
    char c = (char)toupper((unsigned char)*p);
    if (c == ' ' && (n == 0 || t[n - 1] == ' ')) continue;
    if (c == ' ' || lw_glyph5x7(c)) t[n++] = c;
  }
  while (n > 0 && t[n - 1] == ' ') n--;
  t[n] = 0;
  if (!n) {
    snprintf(why, whylen, "no letters or digits to draw in \"%s\"", s);
    return false;
  }
  int best = -1, best_side = 1 << 30;
  char lines[3][32] = {{0}}, cand[3][32];
  bool spaced = strchr(t, ' ') != NULL;
  for (int L = 1; L <= 3; L++) {
    memset(cand, 0, sizeof cand);
    if (!spaced) { /* even lines: as long as each other as they can be */
      int per = (n + L - 1) / L;
      for (int i = 0; i < n; i++) cand[i / per][i % per] = t[i];
    } else { /* between words: a line ends at the last space before it would pass the even length */
      int per = (n + L - 1) / L, line = 0, len = 0;
      for (int i = 0; i < n && line < L; i++) {
        if (t[i] == ' ') {
          int next = i + 1; /* the next word's length */
          while (next < n && t[next] != ' ') next++;
          if (len > 0 && len + (next - i) > per && line < L - 1) {
            line++, len = 0;
            continue;
          }
        }
        if (len < 31) cand[line][len++] = t[i];
      }
    }
    int used = 0, widest = 0;
    for (int k = 0; k < 3; k++) {
      int l = (int)strlen(cand[k]);
      while (l > 0 && cand[k][l - 1] == ' ') cand[k][--l] = 0;
      if (l) used = k + 1;
      if (l > widest) widest = l;
    }
    int cols = widest * 6 - 1, rows = used * 9 - 2;
    int side = cols > rows ? cols : rows;
    if (cols <= G && rows <= G && side < best_side) best = L, best_side = side, memcpy(lines, cand, sizeof lines);
  }
  if (best < 0) {
    snprintf(why, whylen, "\"%s\" is too long to draw (24 letters on three lines at most)", s);
    return false;
  }
  memset(g, 0, sizeof *g);
  int used = 0, widest = 0;
  for (int k = 0; k < 3; k++) {
    int l = (int)strlen(lines[k]);
    if (l) used = k + 1;
    if (l > widest) widest = l;
  }
  g->w = widest * 6 - 1, g->h = used * 9 - 2;
  for (int k = 0; k < used; k++) {
    int l = (int)strlen(lines[k]), x0 = (widest - l) * 3; /* each line centered */
    for (int i = 0; i < l; i++) {
      const uint8_t *rows = lw_glyph5x7(lines[k][i]);
      for (int r = 0; rows && r < 7; r++)
        for (int b = 0; b < 5; b++)
          if (rows[r] >> (4 - b) & 1) g->c[g->h - 1 - (k * 9 + r)][x0 + i * 6 + b] = true;
    }
  }
  return trim(g);
}

/* an image: its cells where it is covered (alpha) or stands out from its border's color */
static float *coverage(const uint8_t *px, int w, int h) {
  float *m = malloc(sizeof *m * (size_t)w * h);
  if (!m) return NULL;
  long translucent = 0;
  for (long i = 0; i < (long)w * h; i++) translucent += px[i * 4 + 3] < 250;
  if (translucent > (long)w * h / 100) {
    for (long i = 0; i < (long)w * h; i++) m[i] = px[i * 4 + 3] / 255.0f;
    return m;
  }
  double bg = 0;
  long nb = 0;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      if (x == 0 || y == 0 || x == w - 1 || y == h - 1) {
        const uint8_t *p = px + ((size_t)y * w + x) * 4;
        bg += 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2], nb++;
      }
  bg /= nb > 0 ? nb : 1;
  for (long i = 0; i < (long)w * h; i++) {
    const uint8_t *p = px + i * 4;
    double l = 0.299 * p[0] + 0.587 * p[1] + 0.114 * p[2];
    m[i] = fabs(l - bg) > 64 ? 1.0f : 0.0f;
  }
  return m;
}

static int boxes(const struct grid *g, int out[][4], int max);

static bool image(struct grid *g, const char *path, char *why, size_t whylen) {
  char full[LW_PATH];
  const char *home = getenv("HOME");
  if (path[0] == '~' && path[1] == '/' && home) snprintf(full, sizeof full, "%s/%s", home, path + 2);
  else if (path[0] != '/' && home) snprintf(full, sizeof full, "%s/%s", home, path);
  else snprintf(full, sizeof full, "%s", path);
  int w = 0, h = 0;
  uint8_t *px = full[0] ? lw_image_load(full, &w, &h) : NULL;
  if (!px || w < 1 || h < 1) {
    snprintf(why, whylen, full[0] ? "cannot read the image %s (PNG, JPEG or WebP)" : "no image chosen", full);
    free(px);
    return false;
  }
  float *m = coverage(px, w, h);
  free(px);
  if (!m) return false;
  /* what stands out, cut to its own bounds (rows top first in the image) */
  int x0 = w, y0 = h, x1 = -1, y1 = -1;
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      if (m[(size_t)y * w + x] >= 0.5f) {
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
      }
  if (x1 < 0) {
    snprintf(why, whylen, "nothing in %s stands out to draw (it is all one color)", full);
    free(m);
    return false;
  }
  int cw = x1 - x0 + 1, ch = y1 - y0 + 1, longest = cw > ch ? cw : ch;
  int cells = longest < 24 ? longest : 24;
  bool ok = false;
  for (; cells >= 6 && !ok; cells -= 2) {
    memset(g, 0, sizeof *g);
    float scale = (float)longest / cells; /* image pixels a cell */
    g->w = cw >= ch ? cells : (int)fmaxf(1, roundf(cw / scale));
    g->h = ch >= cw ? cells : (int)fmaxf(1, roundf(ch / scale));
    for (int cy = 0; cy < g->h; cy++)
      for (int cx = 0; cx < g->w; cx++) {
        int px0 = x0 + (int)(cx * scale), px1 = x0 + (int)((cx + 1) * scale);
        int py0 = y0 + (int)(cy * scale), py1 = y0 + (int)((cy + 1) * scale);
        if (px1 <= px0) px1 = px0 + 1;
        if (py1 <= py0) py1 = py0 + 1;
        double sum = 0;
        int k = 0;
        for (int y = py0; y < py1 && y <= y1; y++)
          for (int x = px0; x < px1 && x <= x1; x++) sum += m[(size_t)y * w + x], k++;
        g->c[g->h - 1 - cy][cx] = k > 0 && sum / k >= 0.5; /* the image's top row is the grid's top */
      }
    int b[LW_LOGO_BOXES + 1][4], filled = 0;
    for (int y = 0; y < g->h; y++)
      for (int x = 0; x < g->w; x++) filled += g->c[y][x];
    ok = filled > 0 && filled <= LW_LOGO_BLOCKS && boxes(g, b, LW_LOGO_BOXES + 1) <= LW_LOGO_BOXES && trim(g);
  }
  free(m);
  if (!ok) snprintf(why, whylen, "%s is too detailed to build out of blocks", full);
  return ok;
}

/* the filled cells as boxes: from each cell not yet in one, as far right as it goes, then up as
 * long as the whole row goes on (how many; at most max) */
static int boxes(const struct grid *g, int out[][4], int max) {
  bool used[G][G] = {{0}};
  int n = 0;
  for (int y = 0; y < g->h; y++)
    for (int x = 0; x < g->w; x++) {
      if (!g->c[y][x] || used[y][x]) continue;
      int x1 = x;
      while (x1 < g->w && g->c[y][x1] && !used[y][x1]) x1++;
      int y1 = y + 1;
      for (; y1 < g->h; y1++) {
        bool row = true;
        for (int k = x; k < x1 && row; k++) row = g->c[y1][k] && !used[y1][k];
        if (!row) break;
      }
      for (int yy = y; yy < y1; yy++)
        for (int k = x; k < x1; k++) used[yy][k] = true;
      if (n < max) out[n][0] = x, out[n][1] = y, out[n][2] = x1, out[n][3] = y1;
      n++;
    }
  return n;
}

bool lw_logo_build(const char *kind, const char *txt, const char *img, uint8_t *rgba, char *why, size_t whylen) {
  struct grid g;
  bool ok = true;
  why[0] = 0;
  if (!strcmp(kind, "text")) ok = text(&g, txt ? txt : "", why, whylen);
  else if (!strcmp(kind, "image")) ok = image(&g, img ? img : "", why, whylen);
  else if (!shape(&g, kind)) omarchy(&g);
  if (ok) ok = trim(&g);
  if (!ok) omarchy(&g); /* (why says what went wrong) */
  int b[LW_LOGO_BOXES][4], nb = boxes(&g, b, LW_LOGO_BOXES);
  if (nb > LW_LOGO_BOXES) nb = LW_LOGO_BOXES; /* (images are made coarser until they fit; text and shapes do) */
  memset(rgba, 0, (size_t)LW_LOGO_W * LW_LOGO_H * 4);
#define AT(x, y) (rgba + ((size_t)(y) * LW_LOGO_W + (x)) * 4)
  int filled = 0;
  for (int y = 0; y < g.h; y++)
    for (int x = 0; x < g.w; x++) {
      if (!g.c[y][x]) continue;
      AT(x, y)[0] = 255;
      if (filled < LW_LOGO_BLOCKS) {
        uint8_t *p = AT(32 + filled % 32, 4 + filled / 32);
        p[0] = (uint8_t)x, p[1] = (uint8_t)y;
      }
      filled++;
    }
  if (filled > LW_LOGO_BLOCKS) filled = LW_LOGO_BLOCKS;
  for (int i = 0; i < nb; i++) {
    uint8_t *p = AT(32 + i % 32, i / 32);
    for (int k = 0; k < 4; k++) p[k] = (uint8_t)b[i][k];
  }
  uint8_t *m = AT(63, 31), *f = AT(62, 31);
  m[0] = (uint8_t)g.w, m[1] = (uint8_t)g.h, m[2] = (uint8_t)nb;
  f[0] = (uint8_t)(filled & 255), f[1] = (uint8_t)(filled >> 8);
#undef AT
  return ok;
}
