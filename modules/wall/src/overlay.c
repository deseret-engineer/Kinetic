/* The FPS monitor: a few lines of text in a corner of the wallpaper. The text
 * is rasterised on the CPU into a tiny texture only when it changes (twice a
 * second), so drawing it costs one small quad per frame. */
#include "lw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct {
  char c;
  uint8_t rows[7]; /* 5 bits per row, most significant bit on the left */
} font[] = {
    {'0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}}, {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'2', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}}, {'3', {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}},
    {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}}, {'5', {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
    {'6', {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E}}, {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}}, {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C}},
    {'A', {0x0E, 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11}}, {'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
    {'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}}, {'D', {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C}},
    {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}}, {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
    {'G', {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F}}, {'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'I', {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}}, {'J', {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}},
    {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}}, {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
    {'M', {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}}, {'N', {0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11}},
    {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}}, {'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
    {'Q', {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}}, {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
    {'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}}, {'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}}, {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}}, {'X', {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}},
    {'Y', {0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04}}, {'Z', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}},
    {'x', {0x00, 0x00, 0x11, 0x0A, 0x04, 0x0A, 0x11}}, {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C}},
    {':', {0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00}}, {'%', {0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03}},
    {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}}, {'(', {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02}},
    {')', {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08}}, {'/', {0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00}},
    {'@', {0x0E, 0x11, 0x01, 0x0D, 0x15, 0x15, 0x0E}}, {'_', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F}},
    {'+', {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}}, {'=', {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00}},
};

static const uint8_t *glyph(char c) {
  if (c >= 'a' && c <= 'z' && c != 'x') c -= 32;
  for (size_t i = 0; i < sizeof font / sizeof font[0]; i++)
    if (font[i].c == c) return font[i].rows;
  return NULL;
}

const uint8_t *lw_glyph5x7(char c) { return c == 'x' ? glyph('X') : glyph(c); }

#define CW 6 /* glyph cell: 5 px + 1 px spacing */
#define CH 9 /* 7 px + 2 px line gap */
#define PAD 3

static GLuint prog, tex;
static GLint u_rect;
static int tex_w, tex_h;
static char shown[512];

static void rasterise(const char *text) {
  int cols = 0, lines = 1, col = 0;
  for (const char *p = text; *p; p++) {
    if (*p == '\n') lines++, col = 0;
    else if (++col > cols) cols = col;
  }
  tex_w = cols * CW + PAD * 2 - 1;
  tex_h = lines * CH + PAD * 2 - 2;
  uint8_t *px = calloc((size_t)tex_w * tex_h, 4);
  for (int i = 0; i < tex_w * tex_h; i++) px[i * 4 + 3] = 170; /* translucent black panel */
  int x = 0, line = 0;
  for (const char *p = text; *p; p++) {
    if (*p == '\n') {
      line++, x = 0;
      continue;
    }
    const uint8_t *g = glyph(*p);
    for (int r = 0; g && r < 7; r++)
      for (int c = 0; c < 5; c++) {
        if (!(g[r] >> (4 - c) & 1)) continue;
        int tx = PAD + x * CW + c, ty = PAD + line * CH + r; /* ty counts from the top */
        uint8_t *d = px + ((size_t)ty * tex_w + tx) * 4;
        d[0] = d[1] = d[2] = d[3] = 255;
      }
    x++;
  }
  if (!tex) glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, tex_w, tex_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  free(px);
}

/* where the text's panel goes: x, y, w, h in GL pixels (from the bottom left) */
void lw_overlay_box(const char *text, const char *corner, int fb_w, int fb_h, int box[4]) {
  if (strcmp(text, shown)) {
    snprintf(shown, sizeof shown, "%s", text);
    rasterise(text);
  }
  int s = fb_h / 450 > 1 ? fb_h / 450 : 1; /* integer zoom keeps the pixels crisp */
  int w = tex_w * s, h = tex_h * s, m = 8 * s;
  int top = m + fb_h * 45 / 1000; /* clear of the Omarchy bar, which the wallpaper extends under */
  box[0] = strstr(corner, "right") ? fb_w - w - m : m;
  box[1] = strstr(corner, "bottom") ? m : fb_h - h - top;
  box[2] = w, box[3] = h;
}

/* corner: "top-left", "top-right", "bottom-left" or "bottom-right" */
void lw_overlay_draw(const char *text, const char *corner, int fb_w, int fb_h) {
  if (!prog) {
    const char *fs = "#version 300 es\nprecision mediump float;\n"
                     "uniform sampler2D t; uniform vec4 rect; out vec4 o;\n"
                     "void main(){ vec2 uv = (gl_FragCoord.xy - rect.xy) / rect.zw; uv.y = 1.0 - uv.y;\n"
                     "  vec4 c = texture(t, uv); o = vec4(c.rgb * c.a, c.a); }\n";
    prog = lw_gl_program(lw_vs_fullscreen, fs, NULL, 0);
    if (!prog) return;
    u_rect = glGetUniformLocation(prog, "rect");
    glUseProgram(prog);
    glUniform1i(glGetUniformLocation(prog, "t"), 0);
  }
  int box[4];
  lw_overlay_box(text, corner, fb_w, fb_h, box);
  int x = box[0], y = box[1], w = box[2], h = box[3];
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glViewport(x, y, w, h);
  glUseProgram(prog);
  glUniform4f(u_rect, (float)x, (float)y, (float)w, (float)h);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, tex);
  glEnable(GL_BLEND);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  glDisable(GL_BLEND);
  glViewport(0, 0, fb_w, fb_h);
}

void lw_overlay_reset(void) { /* after a GL context change */
  prog = tex = 0;
  shown[0] = 0;
}
