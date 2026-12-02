/* Wallpaper packages: a directory holding wallpaper.toml plus GLSL fragment
 * shaders written against a Shadertoy-compatible interface, extended with
 * Omarchy uniforms (theme colors, workspace, battery, audio, pointer). */
#include "lw.h"
#include <GLES2/gl2ext.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { CH_NONE, CH_TEXTURE, CH_PASS, CH_AUDIO, CH_BACKGROUND, CH_LOGO };

/* Buffer formats. Fewer channels and bits mean less memory bandwidth, which is
 * what most simulations are limited by; 32-bit floats cannot be filtered. */
static const struct {
  const char *name;
  GLenum ifmt;
  int kind; /* 0 = 8-bit, 1 = half float, 2 = float */
} formats[] = {
    {"rgba8", GL_RGBA8, 0},     {"rg8", GL_RG8, 0},         {"r8", GL_R8, 0},
    {"rgba16f", GL_RGBA16F, 1}, {"rg16f", GL_RG16F, 1},     {"r16f", GL_R16F, 1},
    {"rgba32f", GL_RGBA32F, 2}, {"rg32f", GL_RG32F, 2},     {"r32f", GL_R32F, 2},
    /* three floats in 32 bits (no alpha): half the memory traffic of rgba16f, for big HDR buffers */
    {"r11g11b10f", GL_R11F_G11F_B10F, 1},
    /* 10 bits a color, 2 of alpha, fixed point: a finished picture (0..1) with no banding */
    {"rgb10a2", GL_RGB10_A2, 0},
};
#define NFORMATS (int)(sizeof formats / sizeof formats[0])

struct channel {
  int kind, pass;
  GLuint tex;
  int w, h;
};

/* What a pass draws: a fullscreen triangle (the Shadertoy model) or geometry
 * whose vertices a mainVertex() function places: points, lines or triangles. */
enum { DRAW_FULLSCREEN, DRAW_POINTS, DRAW_LINES, DRAW_LINE_STRIP, DRAW_TRIANGLES, DRAW_TRIANGLE_STRIP };
static const char *draw_names[] = {"fullscreen", "points", "lines", "line_strip", "triangles", "triangle_strip"};
static const GLenum draw_modes[] = {GL_TRIANGLES, GL_POINTS, GL_LINES, GL_LINE_STRIP, GL_TRIANGLES, GL_TRIANGLE_STRIP};

enum { BLEND_NONE, BLEND_ADD, BLEND_ALPHA, BLEND_MULTIPLY, BLEND_MAX, BLEND_MIN };
static const char *blend_names[] = {"none", "add", "alpha", "multiply", "max", "min"};

/* A setting that is a constant or tracks a wallpaper parameter live. */
struct live {
  float v;
  int param;
};

struct pass {
  char name[32];
  GLuint prog;
  GLint u_res, u_time, u_dt, u_frame, u_mouse, u_date, u_chanres, u_pass, u_src, u_srcsize, u_count;
  GLint u_bg, u_fg, u_accent, u_pal, u_dark, u_ws, u_focus, u_batt, u_audio, u_day, u_ptr, u_weather, u_weather2, u_sun, u_place, u_theme_age;
  GLint u_sound, u_reverse, u_epoch, u_parallax, u_shift, u_screen;
  GLint u_param[LW_MAX_PARAMS];
  struct channel ch[LW_MAX_CHANNELS];
  float scale, scale_y; /* of the output's size, across and up and down */
  int fixed_w, fixed_h; /* size = [w, h]: e.g. one texel per particle */
  int format; /* index into formats[] */
  bool nearest, repeat, mipmap, depth;
  bool persist; /* saved to disk, restored on the next load: gardens that keep growing */
  int kind;     /* the precision actually allocated (0 8-bit, 1 half, 2 float) */
  bool fresh;   /* targets were just (re)created */
  bool unrun;   /* ...and nothing has been drawn into them yet: run even when `every` says wait */
  bool fresh_stencil; /* a checker pass's stencil is not marked yet: draw it all, and mark it */
  int draw, blend, src_pass;
  bool accumulate; /* one persistent target that is drawn onto, instead of ping-pong */
  bool checker;    /* checker = true: one persistent target, half its pixels drawn each frame (a stencil
                    * checkerboard, alternating), the rest kept from the frame before; read with lw_checker() */
  struct live iterations, every, fade, count;
  /* when to skip the pass entirely (not drawn, not cleared; readers keep what it last made):
   * `when`, a condition on the parameters (as a parameter's own `when`), and `active_after`,
   * events after which it runs for `active_for` seconds and is idle otherwise */
  char when[96];
  int events;            /* EV_* bits; 0: always */
  struct live active_for;
  GLuint fbo[2], tex[2], depth_rb;
  int cur, w, h, levels;
  double last_time;
  /* uniform cache: theme and parameters only change occasionally */
  float theme_cache[58], param_cache[LW_MAX_PARAMS][3];
  bool cache_valid;
  char shader[64], vertex[64]; /* its files, for rebuilding (specialize) */
  bool final;
  int mip_levels; /* mipmap = N: that many levels at most (0: all of them) */
  /* scissor = N (geometry passes): drawn, and cleared, only inside the rectangle lw_Frame[N]
   * held a couple of frames ago (uv: lo.xy, hi.xy; empty: the pass sits out). What lies
   * outside is left as it was: its readers look only where the rectangle is now. */
  int scissor;
  /* samples = N (geometry passes): drawn multisampled, its edges smooth. Tile memory holds the
   * samples and the GPU averages them as it writes the texture out (multisampled render to
   * texture), so the buffer and its readers stay as they are; on an Adreno X1 (freedreno) four
   * samples still cost about four draws. ms: what it got (0: none) */
  int samples, ms;
  /* damage: what of the picture changes when this pass runs: DMG_ALL (unless a wallpaper
   * says otherwise), DMG_NONE (what reads it shows the change: the sea, for its waves), or a
   * rectangle in lw_Frame (a scissor pass's own, by default). last: that rectangle the time
   * before (screen pixels), so that what moved out of it is drawn again too */
  int damage;
  int last[4];
  /* interlace = true (a scissor pass): at 45 fps and more, half its rectangle a frame, the
   * lower half and the upper taking turns */
  bool interlace;
  float hz; /* hz = N: no more often than N times a second (0: every frame it is due) */
  int phase; /* which of its `every` frames it runs on (by default its place among the passes: they take turns) */
  /* slices = N (a fullscreen buffer that does not read itself): a band of it at a time, N in
   * turn, `every` frames apart (1 by default; scaled by every_fps), drawn in place: a slow
   * costly field spread over frames, never a costly frame; whole when anything wants it now
   * (its events, moved, a new target) */
  int slices;
  bool unscissored; /* KINETIC_UNSCISSORED names it (tests): its rectangle is the whole target */
  /* slow = f (a scissor pass): the top f of its rectangle changes slowly on screen (the far
   * sea): drawn half as often as the rest */
  float slow;
  /* moved = N: run as soon as lw_Frame[N] (where what it draws is, in screen pixels) has moved
   * by three quarters of a pixel since it last ran, else every `every` frames */
  int moved;
  float moved_at[4];
  bool moved_known;
};

enum { DMG_ALL = -1, DMG_NONE = -2 };

/* A few boxes (x0, y0, x1, y1 in a target's GL pixels): what changed, kept apart where one box
 * around them would be much bigger (the sea along the bottom, the mark in the middle) */
#define RG_BOXES 4
struct region {
  int n;
  int b[RG_BOXES][4];
};

struct lw_wallpaper {
  struct lw_wallpaper_info info;
  struct pass pass[LW_MAX_PASSES];
  int npass; /* the last pass draws to the screen */
  /* uniforms = true: a small buffer whose pixels the passes after it read as uniforms
   * (lw_Frame[i], one vec4 a pixel), copied on the GPU into a uniform buffer each frame:
   * what is the same for every pixel is worked out once and read for free */
  int uniforms_pass;  /* -1: none */
  GLuint frame_ubo;
  /* lw_Frame as the CPU sees it, for scissor rectangles: copied each frame into one of three
   * small buffers, read back once its fence says the GPU is done (a frame or two later), so
   * nothing ever waits on the GPU */
  bool wants_frame_cpu, frame_cpu_known;
  GLuint frame_copy[3];
  GLsync frame_fence[3];
  int frame_copy_age[3], frame_copy_next;
  float frame_cpu[LW_FRAME_VEC4S][4];
  /* specialize = true: its choice, switch and bits settings are compile-time constants, and
   * so is each slider's being at zero (lw_off_<name>), so the compiler drops every path they
   * rule out (a shader is as slow as its heaviest path); changing one (or a slider reaching or
   * leaving zero) rebuilds the programs (respecialize), keeping buffers and time */
  bool specialize, respecialize;
  bool building, rebuilt; /* new programs on their way (builder.c); new programs in, not drawn yet */
  GLuint logo_tex;        /* @logo (logo.c), and what it was made from */
  char logo_made[3][LW_TEXT_MAX];
  GLuint old[LW_MAX_PASSES * 4]; /* programs no longer drawn with, deleted from old_at (its clock) on */
  int nold;
  double old_at;
  /* every_fps = N: a pass's `every` counts frames at N fps; drawn faster, it skips
   * proportionally more, so it updates as often a second (and costs as much) */
  float every_fps;
  bool hears; /* what lw_hears was compiled as: whether it listens to sound (specialized) */
  double touched; /* when a parameter last changed (its own clock): every pass runs at full rate for a moment */
  int frame;
  int sound_param; /* index of lw_sound, -1 for wallpapers that always listen */
  GLuint fade_prog;
  GLuint stencil_prog; /* marks a checker pass's stencil: 1 on the even cells */
  char *common; /* common.glsl, shared by every stage */
  float epoch;
  double clock; /* the wallpaper's own time at the last render */
  char state[LW_PATH]; /* where persistent buffers live; empty = nothing persists */
  double last_save;
  float away; /* seconds between the last save and this restore (for catching up) */
  /* The fill monitor: every so often a 32x32 coverage map of one buffer is
   * rendered and read back through a pixel buffer and a fence, so the CPU never
   * waits for the GPU. */
  struct {
    int pass, channel, valid, param, measured;
    float above, full, low, empty, coverage, rev, rev_s;
    float settle, settle_min, peak, rev_from, ramp, grace;
    double start; /* clock at the last (re)start: nothing happens for `grace` seconds */ /* "settled": stopped spreading for `settle` seconds */
    bool reversing, reset_pending;
    double rev_since, peak_time;
    GLuint prog, fbo, tex, pbo;
    GLint u_mask, u_vmask, u_above;
    GLsync fence;
  } fill;
  /* Partial redraws (the image's `damage`): what changed this frame (frame_rg; frame_full:
   * all of it), the last frames' (hist), and what was drawn: the union over the target's age
   * (redraw) */
  struct region frame_rg, redraw_rg, hist_rg[4];
  bool cover_drawn; /* this frame redrew where view->cover is (or all of it) */
  bool frame_full, redraw_full, hist_full[4];
  int target_w, target_h;
  /* bench --passes: each pass's GPU time (a timer query around it), summed over the frames */
  bool profile;
  GLuint prof_q[LW_MAX_PASSES];
  double prof_ns[LW_MAX_PASSES], prof_whole_ns;
  int prof_runs[LW_MAX_PASSES], prof_frames, prof_whole;
};

static const char *preamble =
    "precision highp float;\nprecision highp int;\nprecision highp sampler2D;\n"
    "uniform vec3 iResolution;\nuniform float iTime;\nuniform float iTimeDelta;\nuniform int iFrame;\n"
    "uniform vec4 iMouse;\nuniform vec4 iDate;\n"
    "uniform sampler2D iChannel0;\nuniform sampler2D iChannel1;\nuniform sampler2D iChannel2;\nuniform sampler2D iChannel3;\n"
    "uniform sampler2D iChannel4;\nuniform sampler2D iChannel5;\nuniform sampler2D iChannel6;\nuniform sampler2D iChannel7;\n"
    "uniform sampler2D iChannel8;\nuniform sampler2D iChannel9;\nuniform sampler2D iChannel10;\nuniform sampler2D iChannel11;\n"
    "uniform vec3 iChannelResolution[12];\n"
    "uniform int iPass;\n"       /* iteration index within a pass that runs several times a frame */
    "uniform int iCount;\n"      /* vertices drawn by a geometry pass */
    "uniform vec3 uBackground;\nuniform vec3 uForeground;\nuniform vec3 uAccent;\nuniform vec3 uPalette[16];\n"
    "uniform float uDark;\n"
    "uniform vec4 uWorkspace;\n" /* smoothed index, seconds since switch, index, windows */
    "uniform float uFocus;\n"    /* seconds since the active window changed */
    "uniform vec4 uBattery;\n"   /* level, charging, on battery, present */
    "uniform vec4 uAudio;\n"     /* bass, mid, treble, level */
    "uniform float uDayTime;\n"  /* local hours, 0..24 */
    "uniform vec4 uWeather;\n"   /* live weather: cloud cover, rain, thunder (0..1), 1 while known */
    "uniform vec4 uWeather2;\n"  /* and: sunrise, sunset (local hours), wind (0..1), temperature (°C) */
    "uniform vec4 uSun;\n"
    "uniform vec4 uPlace;\n"  /* where and when: latitude, longitude (degrees, east +), days from 2000-01-01 to today's local date, the UTC offset (hours) */      /* the sun where you are today: sunrise, sunset (local hours), sin(height) at noon, at midnight */
    "uniform float uThemeAge;\n" /* seconds since the Omarchy theme last changed */
    "uniform vec4 uPointer;\n"   /* smoothed xy 0..1, presence, seconds since click */
    "uniform vec4 uSound;\n"     /* loudness, seconds since the last onset, its strength, onset count; 0/1e4 when off */
    "uniform float uReverse;\n"  /* 0..1: the fill monitor asks the simulation to run back */
    "uniform float uEpoch;\n"    /* increments on every automatic restart: mix it into seeds */
    "uniform vec2 uParallax;\n"  /* workspace parallax: how far the view has panned, in screens */
    "uniform vec2 lw_Shift;\n"
    "uniform vec2 iScreen;\n"    /* the size of the picture the wallpaper makes (its last pass), in pixels, in every pass */   /* the same in pixels, applied to the image pass of wallpapers that pan */
    /* Layered parallax: how far a layer at `depth` (0 still, 1 moves with the view)
     * has panned, in screen heights: add it to a position like vec2(uv.x * aspect, uv.y). */
    "vec2 lw_pan(float depth){ return uParallax * vec2(iResolution.x / iResolution.y, 1.0) * depth; }\n"
    /* A small standard library, so most wallpapers need no boilerplate.
     * lw_hash: the short fract/dot hash popularized by The Art of Code (Martijn Steinrucken). */
    "float lw_hash(vec2 p){ p = fract(p * vec2(123.34, 456.21)); p += dot(p, p + 45.32); return fract(p.x * p.y); }\n"
    "vec2 lw_hash2(vec2 p){ float n = lw_hash(p); return vec2(n, lw_hash(p + n + 17.17)); }\n"
    /* integer hash: exact and uncorrelated for particle ids and seeds. Chris Wellons'
     * lowbias32, from hash-prospector (public domain). See THIRD-PARTY.md */
    "uint lw_uhash(uint x){ x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }\n"
    "float lw_rand(int id, int salt){ return float(lw_uhash(uint(id) * 1664525u + lw_uhash(uint(salt)))) / 4294967295.0; }\n"
    "float lw_noise(vec2 p);\n"
    "float lw_fbm(vec2 p){ float a = 0.5, s = 0.0; for (int i = 0; i < 5; i++) { s += a * lw_noise(p);\n"
    "  p = p * 2.02 + vec2(17.3, 9.1); a *= 0.5; } return s; }\n"
    "vec3 lw_dither(vec3 c, vec2 fc){ return c + (lw_hash(fc + fract(iTime)) - 0.5) / 255.0; }\n"
    "float lw_luma(vec3 c){ return dot(c, vec3(0.299, 0.587, 0.114)); }\n"
    /* what one frame adds to a `fade` trail, scaled so the trail holds the same light at
       any frame rate (the fade itself is per second): 1 at 60 fps, more at fewer */
    "float lw_trail_gain(float fade){ return fade <= 0.0 || fade >= 1.0 ? 1.0 :"
    " (1.0 - pow(fade, min(iTimeDelta, 0.25) * 60.0)) / (1.0 - fade); }\n"
    /* glow on dark themes, ink on light ones */
    "vec3 lw_blend(vec3 base, vec3 c, float a){ return mix(mix(base, c, clamp(a, 0.0, 1.0)), base + c * a, uDark); }\n"
    /* aspect-correct 'cover' coordinates for a texture of the given size */
    "vec2 lw_cover(vec2 uv, vec2 tex, vec2 res){ float ta = tex.x / tex.y, ra = res.x / res.y;\n"
    "  vec2 s = ta > ra ? vec2(ra / ta, 1.0) : vec2(1.0, ta / ra); return (uv - 0.5) * s + 0.5; }\n"
    /* smooth palette gradient through theme colors 1..6 */
    "vec3 lw_palette(float t){ t = fract(t) * 6.0; int i = int(t); float f = smoothstep(0.0, 1.0, fract(t));\n"
    "  return mix(uPalette[1 + i], uPalette[1 + (i + 1) % 6], f); }\n"
    /* perspective projection into the uv-homogeneous position mainVertex() writes */
    /* a checker pass's target, whole: the cells drawn this frame as they are, the others from
       the frame before, kept within their fresh neighbors' range so nothing ghosts */
    "vec4 lw_checker(sampler2D s, ivec2 p){ vec4 c = texelFetch(s, p, 0);\n"
    "  if ((((p.x >> 1) + (p.y >> 1) + iFrame) & 1) == 0) return c;\n"
    "  ivec2 m = textureSize(s, 0) - 1, q = p & 1, h = 2 - q, l = 1 + q; /* the nearest fresh pixels, in the cells around */\n"
    "  vec4 a = texelFetch(s, clamp(p + ivec2(h.x, 0), ivec2(0), m), 0), b = texelFetch(s, clamp(p - ivec2(l.x, 0), ivec2(0), m), 0);\n"
    "  vec4 d = texelFetch(s, clamp(p + ivec2(0, h.y), ivec2(0), m), 0), e = texelFetch(s, clamp(p - ivec2(0, l.y), ivec2(0), m), 0);\n"
    "  return clamp(c, min(min(a, b), min(d, e)), max(max(a, b), max(d, e))); }\n"
    "vec4 lw_perspective(vec3 p, float focal, float aspect){ float w = max(p.z, 1e-4);\n"
    "  return vec4((p.x * focal / aspect + w) * 0.5, (p.y * focal + w) * 0.5, clamp(p.z / 100.0, 0.0, 1.0) * w, w); }\n";

static const char *search_dirs(int i, char buf[LW_PATH]) {
  const char *env = getenv("KINETIC_WALL_PATH");
  switch (i) {
  case 0:
    if (env && *env) return env;
    return "";
  case 1:
    lw_dir_config(buf, "wallpapers");
    return buf;
  case 2: {
    const char *d = getenv("XDG_DATA_HOME");
    if (d && *d)
      snprintf(buf, LW_PATH, "%s/kinetic/wallpapers", d);
    else
      snprintf(buf, LW_PATH, "%s/.local/share/kinetic/wallpapers", lw_home());
    return buf;
  }
  case 3: return "/usr/local/share/kinetic/wallpapers";
  case 4: return "/usr/share/kinetic/wallpapers";
  }
  return NULL;
}

static bool is_wallpaper_dir(const char *dir) {
  char p[LW_PATH + 32];
  struct stat st;
  snprintf(p, sizeof p, "%s/wallpaper.toml", dir);
  return stat(p, &st) == 0;
}

bool lw_wallpaper_find(const char *id, char dir[LW_PATH]) {
  if (strchr(id, '/')) {
    char *real = realpath(id, NULL); /* a buffer of our own would have to hold PATH_MAX */
    bool fits = snprintf(dir, LW_PATH, "%s", real ? real : id) < LW_PATH;
    free(real);
    return fits && is_wallpaper_dir(dir);
  }
  char buf[LW_PATH];
  const char *base;
  for (int i = 0; (base = search_dirs(i, buf)); i++) {
    if (!*base) continue;
    if (snprintf(dir, LW_PATH, "%s/%s", base, id) >= LW_PATH) continue; /* too long to be one */
    if (is_wallpaper_dir(dir)) return true;
  }
  return false;
}

void lw_wallpaper_each(lw_wallpaper_cb cb, void *data) {
  char seen[128][64];
  int nseen = 0;
  char buf[LW_PATH];
  const char *base;
  for (int i = 0; (base = search_dirs(i, buf)); i++) {
    if (!*base) continue;
    struct dirent **list;
    int n = scandir(base, &list, NULL, alphasort);
    for (int j = 0; j < n; j++) {
      const char *name = list[j]->d_name;
      char dir[LW_PATH * 2];
      snprintf(dir, sizeof dir, "%s/%s", base, name);
      bool dup = false;
      for (int k = 0; k < nseen; k++) dup |= !strcmp(seen[k], name);
      /* a name that would not fit in seen[] could not be told from a longer one: skipped */
      if (name[0] != '.' && !dup && strlen(name) < sizeof seen[0] && strlen(dir) < LW_PATH && is_wallpaper_dir(dir) &&
          nseen < 128) {
        memcpy(seen[nseen++], name, strlen(name) + 1); /* fits: checked above */
        cb(name, dir, data);
      }
      free(list[j]);
    }
    if (n >= 0) free(list);
  }
}

static void tval_str(const struct lw_tval *v, char *out, size_t len) {
  if (v->type == LW_T_STR)
    snprintf(out, len, "%s", v->s);
  else
    snprintf(out, len, "%g", v->n);
}

static struct lw_param *add_param(struct lw_wallpaper_info *info, const char *name) {
  if (info->nparams >= LW_MAX_PARAMS) return NULL;
  struct lw_param *p = &info->params[info->nparams++];
  memset(p, 0, sizeof *p);
  snprintf(p->name, sizeof p->name, "%s", name);
  snprintf(p->label, sizeof p->label, "%s", name);
  for (char *c = p->label; *c; c++)
    if (*c == '_') *c = ' ';
  if (p->label[0] >= 'a' && p->label[0] <= 'z') p->label[0] -= 32;
  p->max = 1;
  return p;
}

/* Parameters come in a short form, `[params] speed = [1.0, 0.0, 4.0]`, and a
 * long form, `[param.rule] type = "choice" ...`, for everything richer. */
static void read_params(const struct lw_toml *t, struct lw_wallpaper_info *info) {
  const char *key, *table;
  const struct lw_tval *v;
  struct lw_param *p;
  for (int i = 0; lw_toml_each(t, "params", i, &key, &v) && (p = add_param(info, key)); i++) {
    if (v->type == LW_T_BOOL) {
      p->type = LW_P_BOOL;
      p->def[0] = (float)v->n;
    } else if (v->type == LW_T_ARR && v->len >= 1) {
      p->def[0] = (float)v->arr[0].n;
      if (v->len >= 3) p->min = (float)v->arr[1].n, p->max = (float)v->arr[2].n;
    } else {
      p->def[0] = (float)v->n;
      p->max = p->def[0] > 1 ? p->def[0] * 4 : 1;
    }
  }
  char group[32] = ""; /* a setting without a group takes the one before's */
  for (int i = 0; (table = lw_toml_table(t, i)); i++) {
    if (strncmp(table, "param.", 6) || !(p = add_param(info, table + 6))) continue;
    const char *type = lw_toml_str(t, table, "type", "float");
    p->type = !strcmp(type, "int") ? LW_P_INT : !strcmp(type, "bool") ? LW_P_BOOL : !strcmp(type, "choice") ? LW_P_CHOICE
            : !strcmp(type, "bits") ? LW_P_BITS : !strcmp(type, "color") ? LW_P_COLOR : !strcmp(type, "text") ? LW_P_TEXT
            : LW_P_FLOAT;
    snprintf(p->label, sizeof p->label, "%s", lw_toml_str(t, table, "label", p->label));
    snprintf(p->desc, sizeof p->desc, "%s", lw_toml_str(t, table, "description", ""));
    p->min = (float)lw_toml_num(t, table, "min", 0);
    p->max = (float)lw_toml_num(t, table, "max", 1);
    p->step = (float)lw_toml_num(t, table, "step", p->type == LW_P_INT ? 1 : 0);
    p->def[0] = (float)lw_toml_num(t, table, "default", 0);
    p->restart = lw_toml_bool(t, table, "restart", false);
    snprintf(p->group, sizeof p->group, "%s", lw_toml_str(t, table, "group", group));
    snprintf(group, sizeof group, "%s", p->group);
    snprintf(p->when, sizeof p->when, "%s", lw_toml_str(t, table, "when", ""));
    const struct lw_tval *opts = lw_toml_get(t, table, "options");
    if (p->type == LW_P_CHOICE && opts && opts->type == LW_T_ARR) {
      const char *def = lw_toml_str(t, table, "default", NULL);
      for (int o = 0; o < opts->len && o < LW_MAX_OPTIONS; o++) {
        tval_str(&opts->arr[o], p->options[o], sizeof p->options[o]);
        if (def && !strcmp(def, p->options[o])) p->def[0] = (float)o;
        p->nopt++;
      }
      p->min = 0, p->max = (float)(p->nopt > 0 ? p->nopt - 1 : 0);
    } else if (p->type == LW_P_BITS) {
      p->bits = (int)lw_clampf((float)lw_toml_num(t, table, "bits", 9), 1, 16);
      p->min = 0, p->max = (float)((1 << p->bits) - 1);
      for (int o = 0; opts && opts->type == LW_T_ARR && o < opts->len && o < LW_MAX_OPTIONS && o < p->bits; o++) {
        tval_str(&opts->arr[o], p->options[o], sizeof p->options[o]); /* a label for each chip */
        p->nopt++;
      }
    } else if (p->type == LW_P_BOOL) {
      p->min = 0, p->max = 1;
    } else if (p->type == LW_P_COLOR) {
      if (!lw_parse_hex(lw_toml_str(t, table, "default", "#ffffff"), p->def)) p->def[0] = p->def[1] = p->def[2] = 1;
    } else if (p->type == LW_P_TEXT) {
      lw_text_clean(p->text[1], lw_toml_str(t, table, "default", ""));
      snprintf(p->file, sizeof p->file, "%s", lw_toml_str(t, table, "file", ""));
    }
  }
  for (int i = 0; i < info->nparams; i++) {
    memcpy(info->params[i].value, info->params[i].def, sizeof info->params[i].def);
    memcpy(info->params[i].text[0], info->params[i].text[1], LW_TEXT_MAX);
  }

  /* [preset.<Name>] tables set several parameters at once */
  for (int i = 0; (table = lw_toml_table(t, i)); i++) {
    if (strncmp(table, "preset.", 7) || info->npresets >= LW_MAX_PRESETS) continue;
    struct lw_preset *pr = &info->presets[info->npresets++];
    snprintf(pr->name, sizeof pr->name, "%s", table + 7);
    for (int k = 0; pr->n < 10 && lw_toml_each(t, table, k, &key, &v); k++) {
      snprintf(pr->key[pr->n], 32, "%s", key);
      tval_str(v, pr->val[pr->n++], 32);
    }
  }
}

/* Engine features that every wallpaper gets, as ordinary parameters so the
 * panel, presets and saved state handle them like any other. */
static void inject_params(const struct lw_toml *t, struct lw_wallpaper_info *info) {
  struct lw_param *p;
  if (info->fill && (p = add_param(info, "lw_on_full"))) {
    p->type = LW_P_CHOICE;
    snprintf(p->label, sizeof p->label, "When the screen fills");
    snprintf(p->desc, sizeof p->desc, "%s", info->fill_reverse ? "Keep going, start over with a new seed, or run it back until the screen clears"
                                                                : "Keep going, or start over with a new seed");
    const char *opts[] = {"continue", "restart", "reverse"};
    p->nopt = info->fill_reverse ? 3 : 2;
    for (int i = 0; i < p->nopt; i++) snprintf(p->options[i], sizeof p->options[i], "%s", opts[i]);
    p->max = (float)(p->nopt - 1);
    const char *def = lw_toml_str(t, "fill", "default", info->fill_reverse ? "reverse" : "restart");
    for (int i = 0; i < p->nopt; i++)
      if (!strcmp(def, opts[i])) p->def[0] = (float)i;
    p->value[0] = p->def[0];
  }
  if (!info->audio && (p = add_param(info, "lw_sound"))) { /* audio wallpapers always listen */
    p->type = LW_P_CHOICE;
    snprintf(p->label, sizeof p->label, "React to sound");
    snprintf(p->desc, sizeof p->desc, "global follows the Sound setting in the Engine tab");
    const char *opts[] = {"global", "off", "on"};
    p->nopt = 3;
    for (int i = 0; i < 3; i++) snprintf(p->options[i], sizeof p->options[i], "%s", opts[i]);
    p->max = 2;
    for (int i = 0; i < info->nparams - 1; i++) /* first among the wallpaper's own sound settings, if it has a Sound group */
      if (!strcmp(info->params[i].group, "Sound")) {
        struct lw_param moved = *p;
        snprintf(moved.group, sizeof moved.group, "Sound");
        memmove(&info->params[i + 1], &info->params[i], sizeof *p * (size_t)(info->nparams - 1 - i));
        info->params[i] = moved;
        break;
      }
  }
}

static bool uses_channel(const struct lw_toml *t, const char *what) {
  char table[32];
  int nb = lw_toml_count(t, "buffer");
  for (int i = -1; i < nb; i++) {
    if (i < 0)
      snprintf(table, sizeof table, "image");
    else
      snprintf(table, sizeof table, "buffer.%d", i);
    const struct lw_tval *ch = lw_toml_get(t, table, "channels");
    for (int c = 0; ch && ch->type == LW_T_ARR && c < ch->len; c++)
      if (ch->arr[c].type == LW_T_STR && !strcmp(ch->arr[c].s, what)) return true;
  }
  return false;
}

static struct lw_toml *read_manifest(const char *dir, struct lw_wallpaper_info *info, char *err, size_t errlen) {
  char path[LW_PATH + 32];
  snprintf(path, sizeof path, "%s/wallpaper.toml", dir);
  struct lw_toml *t = lw_toml_load(path);
  if (!t) {
    snprintf(err, errlen, "cannot read %s", path);
    return NULL;
  }
  memset(info, 0, sizeof *info);
  const char *slash = strrchr(dir, '/');
  snprintf(info->id, sizeof info->id, "%s", slash ? slash + 1 : dir);
  snprintf(info->dir, sizeof info->dir, "%s", dir);
  snprintf(info->title, sizeof info->title, "%s", lw_toml_str(t, "", "name", info->id));
  snprintf(info->author, sizeof info->author, "%s", lw_toml_str(t, "", "author", ""));
  snprintf(info->description, sizeof info->description, "%s", lw_toml_str(t, "", "description", ""));
  info->fps = info->def_fps = (float)lw_toml_num(t, "", "fps", 60);
  info->fps_active = info->def_fps_active = lw_clampf((float)lw_toml_num(t, "", "fps_active", 0), 0, 240);
  info->scale = info->def_scale = lw_clampf((float)lw_toml_num(t, "", "scale", 1), 0.1f, 2.0f);
  info->preview_time = (float)lw_toml_num(t, "", "preview_time", 12);
  info->preview_warmup = lw_clampf((float)lw_toml_num(t, "", "preview_warmup", 6), 0, 600);
  info->pointer = lw_toml_bool(t, "", "pointer", false);
  info->adaptive = lw_toml_bool(t, "", "adaptive", true);
  info->parallax = lw_clampf((float)lw_toml_num(t, "", "parallax", 0), 0, 4);
  /* audio = "optional": "@audio" is read when the React to sound setting listens, and is
   * silent otherwise; without it, a wallpaper reading "@audio" always listens */
  const char *aud = lw_toml_str(t, "", "audio", NULL);
  info->audio = lw_toml_bool(t, "", "audio", false) || (uses_channel(t, "@audio") && !(aud && !strcmp(aud, "optional")));
  info->background = uses_channel(t, "@background");
  info->nbuffers = lw_toml_count(t, "buffer");
  info->fill = lw_toml_get(t, "fill", "buffer") != NULL;
  info->fill_reverse = info->fill && lw_toml_bool(t, "fill", "reverse", false);
  const struct lw_tval *w = lw_toml_get(t, "", "weather");
  info->sun = lw_toml_bool(t, "", "sun", false);
  info->nweather = 0;
  for (int i = 0; w && w->type == LW_T_ARR && i < w->len && info->nweather < 4; i++)
    if (w->arr[i].type == LW_T_STR) snprintf(info->weather[info->nweather++], 32, "%s", w->arr[i].s);
  read_params(t, info);
  inject_params(t, info);
  int want = 2; /* room for the engine's own (When the screen fills, React to sound) */
  for (int i = 0; lw_toml_each(t, "params", i, &(const char *){0}, &(const struct lw_tval *){0}); i++) want++;
  for (int i = 0; lw_toml_table(t, i); i++) want += !strncmp(lw_toml_table(t, i), "param.", 6);
  if (want > LW_MAX_PARAMS) {
    snprintf(err, errlen, "%d parameters: at most %d (with the engine's own %d)", want - 2, LW_MAX_PARAMS - 2, 2);
    lw_toml_free(t);
    return NULL;
  }
  return t;
}

bool lw_wallpaper_read_info(const char *dir, struct lw_wallpaper_info *info, char *err, size_t errlen) {
  struct lw_toml *t = read_manifest(dir, info, err, errlen);
  lw_toml_free(t);
  return t != NULL;
}

/* Value noise is the hot spot of most wallpapers. On GLES 3.1+ one
 * textureGather of a random texture replaces four ALU hashes per octave;
 * interpolation stays in full-precision ALU, so there is no filtering banding. */
static const char *noise_gather =
    "uniform sampler2D lw_Noise;\n"
    "float lw_noise(vec2 p){ vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);\n"
    "  vec4 g = textureGather(lw_Noise, (i + 1.0) / 256.0, 0);\n"
    "  return mix(mix(g.w, g.z, f.x), mix(g.x, g.y, f.x), f.y); }\n";
static const char *noise_hash =
    "float lw_noise(vec2 p){ vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);\n"
    "  return mix(mix(lw_hash(i), lw_hash(i + vec2(1.0, 0.0)), f.x),\n"
    "             mix(lw_hash(i + vec2(0.0, 1.0)), lw_hash(i + vec2(1.0, 1.0)), f.x), f.y); }\n";
#define NOISE_UNIT (LW_MAX_CHANNELS + 1)
/* The engine's own texture work (new targets, restored state, mipmaps) binds here, a unit
 * no shader reads: on whatever unit was active it would replace what a pass reads there
 * (it once put a buffer where lw_noise reads, after a pass with no channels). */
#define SCRATCH_UNIT (LW_MAX_CHANNELS + 2)

static bool gles31(void) {
  static int cached = -1;
  if (cached < 0) {
    int major = 0, minor = 0;
    const char *v = (const char *)glGetString(GL_VERSION);
    cached = v && sscanf(v, "OpenGL ES %d.%d", &major, &minor) == 2 && (major > 3 || (major == 3 && minor >= 1));
  }
  return cached;
}

static GLuint noise_texture(void) {
  static GLuint tex;
  if (!tex) {
    uint8_t *px = malloc(256 * 256 * 4);
    uint32_t x = 0x9e3779b9u;
    for (int i = 0; i < 256 * 256 * 4; i++) {
      x ^= x << 13, x ^= x >> 17, x ^= x << 5;
      px[i] = (uint8_t)(x >> 24);
    }
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 256, 256);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 256, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    free(px);
  }
  return tex;
}

/* version line + shared declarations + the noise implementation for this GPU */
static bool use_gather(void) { return gles31() && !getenv("KINETIC_HASH_NOISE"); }

static size_t write_preamble(char *src, size_t cap) {
  bool g = use_gather();
  return (size_t)snprintf(src, cap, "#version %s es\n%s%s", g ? "310" : "300", preamble, g ? noise_gather : noise_hash);
}

static char *read_shader(struct lw_wallpaper *wp, const char *file, char *err, size_t errlen) {
  char path[LW_PATH + 128];
  snprintf(path, sizeof path, "%s/%s", wp->info.dir, file);
  char *src = lw_read_file(path, NULL);
  if (!src) snprintf(err, errlen, "cannot read shader %s", path);
  return src;
}

/* Parameters become uniforms, then common.glsl, then the stage's own code. */
static bool specialized(const struct lw_wallpaper *wp, const struct lw_param *p) {
  return wp->specialize && (p->type == LW_P_CHOICE || p->type == LW_P_BOOL || p->type == LW_P_BITS);
}

static bool listens(struct lw_wallpaper *wp) { return wp->info.audio || lw_wallpaper_sound(wp) > 0; }

static size_t shared_decls(struct lw_wallpaper *wp, char *src, size_t cap) {
  size_t n = 0;
  for (int i = 0; i < wp->info.nparams; i++) {
    const struct lw_param *p = &wp->info.params[i];
    if (p->type == LW_P_TEXT) continue; /* text never reaches the shaders (the engine reads it: @logo) */
    if (specialized(wp, p)) n += (size_t)snprintf(src + n, cap - n, "const float %s = %.1f;\n", p->name, p->value[0]);
    else n += (size_t)snprintf(src + n, cap - n, "uniform %s %s;\n", p->type == LW_P_COLOR ? "vec3" : "float", p->name);
    /* and a slider's being at zero, so a shader can drop what it does (lw_off_rain: no rain) */
    if (wp->specialize && (p->type == LW_P_FLOAT || p->type == LW_P_INT))
      n += (size_t)snprintf(src + n, cap - n, "const bool lw_off_%s = %s;\n", p->name, p->value[0] == 0 ? "true" : "false");
  }
  if (wp->uniforms_pass >= 0) n += (size_t)snprintf(src + n, cap - n, "layout(std140) uniform lw_FrameBlock { vec4 lw_Frame[%d]; };\n", LW_FRAME_VEC4S);
  /* whether it listens to sound now (React to sound, or the engine's Sound setting): compiled in
   * when specialized, so what reacts to sound costs nothing while nothing is heard */
  wp->hears = !wp->specialize || listens(wp);
  n += (size_t)snprintf(src + n, cap - n, "const bool lw_hears = %s;\n", wp->hears ? "true" : "false");
  if (wp->common) n += (size_t)snprintf(src + n, cap - n, "#line 1 1\n%s\n", wp->common);
  return n;
}

/* Geometry passes: the vertex stage fetches this vertex's texel from the
 * source buffer (particle state, a mesh baked into a buffer...) and hands it
 * to mainVertex(), which places it. `pos` is in uv space (0..1) with depth in
 * z and a homogeneous w, so perspective is just a division by w. */
static const char *geom_vs_head =
    "uniform sampler2D lw_Source;\nuniform ivec2 lw_SourceSize;\n"
    "LW_VARYING out vec4 lw_Color;\nLW_VARYING out vec4 lw_State;\nLW_VARYING out vec4 lw_Data;\n"
    "vec4 lw_data = vec4(0.0);\n"; /* anything extra for the fragment stage */
static const char *geom_vs_main =
    "void main(){ int id = gl_VertexID; vec4 state = vec4(0.0);\n"
    "  if (lw_SourceSize.x > 0) state = texelFetch(lw_Source, ivec2(id % lw_SourceSize.x, id / lw_SourceSize.x), 0);\n"
    "  vec4 pos = vec4(state.xy, 0.0, 1.0); float size = 1.0; vec4 color = vec4(1.0);\n"
    "  mainVertex(id, state, pos, size, color);\n"
    "  lw_State = state; lw_Color = color; lw_Data = lw_data;\n"
    "  gl_Position = size > 0.0 ? vec4(pos.xy * 2.0 - pos.w, pos.z * 2.0 - pos.w, pos.w) : vec4(2.0, 2.0, 2.0, 1.0);\n"
    "  gl_PointSize = max(size, 1.0); }\n";
static const char *geom_vs_default =
    "void mainVertex(int id, vec4 state, inout vec4 pos, inout float size, inout vec4 color) {}\n";
static const char *points_fs_default =
    "void mainImage(out vec4 c, in vec2 fc){ vec2 q = gl_PointCoord * 2.0 - 1.0; c = lw_Color * max(0.0, 1.0 - dot(q, q)); }\n";
static const char *geom_fs_default = "void mainImage(out vec4 c, in vec2 fc){ c = lw_Color; }\n";

/* A pass's program's sources, vertex and fragment (malloc'd), with the settings compiled in as
 * they are now */
static bool program_sources(struct lw_wallpaper *wp, struct pass *p, const char *file, const char *vfile, bool final,
                            char **vs_out, char **fs_out, char *err, size_t errlen) {
  bool geom = p->draw != DRAW_FULLSCREEN;
  char *user = file ? read_shader(wp, file, err, errlen) : strdup(p->draw == DRAW_POINTS ? points_fs_default : geom_fs_default);
  if (!user) return false;
  char *vuser = NULL;
  if (geom && !(vuser = vfile ? read_shader(wp, vfile, err, errlen) : strdup(geom_vs_default))) {
    free(user);
    return false;
  }
  size_t cap = strlen(preamble) + strlen(user) + (vuser ? strlen(vuser) : 0) + (wp->common ? strlen(wp->common) : 0) + 8192;
  char *src = malloc(cap), *vsrc = NULL;
  size_t n = write_preamble(src, cap);
  /* multisampled: what a pixel at a triangle's edge reads is taken inside the triangle */
  const char *varying = p->samples > 1 ? "centroid" : "";
  /* which stage: common code may hold what only one can compile (discard, lw_Color...) */
  n += (size_t)snprintf(src + n, cap - n, "#define LW_FRAGMENT 1\n#define LW_VARYING %s\n%s%sout vec4 lw_FragColor;\n", varying,
                        geom ? "#define LW_GEOMETRY 1\n" : "",
                        geom ? "LW_VARYING in vec4 lw_Color;\nLW_VARYING in vec4 lw_State;\nLW_VARYING in vec4 lw_Data;\n" : "");
  n += shared_decls(wp, src + n, cap - n);
  snprintf(src + n, cap - n,
           "#line 1 0\n%s\nvoid main(){ vec4 c = vec4(0.0, 0.0, 0.0, 1.0); mainImage(c, gl_FragCoord.xy%s); %s lw_FragColor = c; }\n",
           user, final && !geom ? " + lw_Shift" : "", final ? "c.a = 1.0;" : "");
  if (geom) {
    vsrc = malloc(cap);
    n = write_preamble(vsrc, cap);
    n += (size_t)snprintf(vsrc + n, cap - n, "#define LW_VERTEX 1\n#define LW_GEOMETRY 1\n#define LW_VARYING %s\n%s", varying, geom_vs_head);
    n += shared_decls(wp, vsrc + n, cap - n);
    snprintf(vsrc + n, cap - n, "#line 1 0\n%s\n%s", vuser, geom_vs_main);
  }
  if (!vsrc) { /* the fullscreen vertex shader, at the same language version */
    vsrc = malloc(256);
    snprintf(vsrc, 256, "#version %s es\n%s", use_gather() ? "310" : "300", strchr(lw_vs_fullscreen, '\n') + 1);
  }
  free(user);
  free(vuser);
  *vs_out = vsrc, *fs_out = src;
  return true;
}

static GLuint build_program(struct lw_wallpaper *wp, struct pass *p, const char *file, const char *vfile, bool final,
                            char *err, size_t errlen) {
  if (getenv("KINETIC_GL_DEBUG")) fprintf(stderr, "GL: pass %s\n", p->name); /* labels the driver's shader statistics that follow */
  char *vs, *fs, log[900] = "";
  if (!program_sources(wp, p, file, vfile, final, &vs, &fs, err, errlen)) return 0;
  GLuint prog = lw_gl_program(vs, fs, log, sizeof log);
  if (!prog) snprintf(err, errlen, "%s (source 1 = common.glsl): %s", p->draw != DRAW_FULLSCREEN ? (vfile ? vfile : "vertex") : file, log);
  free(vs);
  free(fs);
  return prog;
}

static void locate(struct lw_wallpaper *wp, struct pass *p) {
  GLuint g = p->prog;
#define L(field, name) p->field = glGetUniformLocation(g, name)
  L(u_res, "iResolution"); L(u_time, "iTime"); L(u_dt, "iTimeDelta"); L(u_frame, "iFrame");
  L(u_mouse, "iMouse"); L(u_date, "iDate"); L(u_chanres, "iChannelResolution"); L(u_pass, "iPass"); L(u_count, "iCount");
  L(u_bg, "uBackground"); L(u_fg, "uForeground"); L(u_accent, "uAccent"); L(u_pal, "uPalette");
  L(u_dark, "uDark"); L(u_ws, "uWorkspace"); L(u_focus, "uFocus"); L(u_batt, "uBattery");
  L(u_audio, "uAudio"); L(u_day, "uDayTime"); L(u_ptr, "uPointer"); L(u_weather, "uWeather"); L(u_weather2, "uWeather2"); L(u_sun, "uSun"); L(u_place, "uPlace"); L(u_theme_age, "uThemeAge");
  L(u_src, "lw_Source"); L(u_srcsize, "lw_SourceSize");
  L(u_sound, "uSound"); L(u_reverse, "uReverse"); L(u_epoch, "uEpoch");
  L(u_parallax, "uParallax"); L(u_shift, "lw_Shift"); L(u_screen, "iScreen");
#undef L
  glUseProgram(g);
  if (wp->uniforms_pass >= 0) {
    GLuint block = glGetUniformBlockIndex(g, "lw_FrameBlock");
    if (block != GL_INVALID_INDEX) glUniformBlockBinding(g, block, 0);
  }
  for (int i = 0; i < LW_MAX_CHANNELS; i++) {
    char name[16];
    snprintf(name, sizeof name, "iChannel%d", i);
    GLint loc = glGetUniformLocation(g, name);
    if (loc >= 0) glUniform1i(loc, i);
  }
  if (p->u_src >= 0) glUniform1i(p->u_src, LW_MAX_CHANNELS);
  GLint noise = glGetUniformLocation(g, "lw_Noise");
  if (noise >= 0) glUniform1i(noise, NOISE_UNIT);
  for (int i = 0; i < wp->info.nparams; i++) p->u_param[i] = glGetUniformLocation(g, wp->info.params[i].name);
  p->cache_valid = false;
}

static int param_index(struct lw_wallpaper *wp, const char *name) {
  for (int i = 0; i < wp->info.nparams; i++)
    if (!strcmp(wp->info.params[i].name, name)) return i;
  return -1;
}

static struct live read_live(struct lw_wallpaper *wp, const struct lw_toml *t, const char *table, const char *key, float def) {
  const struct lw_tval *v = lw_toml_get(t, table, key);
  struct live l = {def, -1};
  if (v && v->type == LW_T_STR) l.param = param_index(wp, v->s);
  else if (v && (v->type == LW_T_NUM || v->type == LW_T_BOOL)) l.v = (float)v->n;
  return l;
}

static float live(struct lw_wallpaper *wp, struct live l) { return l.param >= 0 ? wp->info.params[l.param].value[0] : l.v; }

enum { EV_WORKSPACE = 1, EV_THEME = 2, EV_CLICK = 4, EV_BEAT = 8, EV_POINTER = 16 };
static const char *event_names[] = {"workspace", "theme", "click", "beat", "pointer"};

/* Trims spaces at both ends, in place */
static char *trim(char *s) {
  while (*s == ' ' || *s == '\t') s++;
  size_t n = strlen(s);
  while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
  return s;
}

/* One condition of a `when` (see when_holds), already trimmed. */
static bool when_one(const struct lw_wallpaper_info *info, char *when) {
  if (!*when) return true;
  bool neg = *when == '!';
  const char *s = when + neg;
  size_t n = strcspn(s, "!=");
  char name[32];
  if (!n || n >= sizeof name) return true;
  memcpy(name, s, n);
  name[n] = 0;
  const char *nm = trim(name);
  const struct lw_param *p = NULL;
  for (int i = 0; i < info->nparams; i++)
    if (!strcmp(info->params[i].name, nm)) p = &info->params[i];
  if (!p) return true;
  const char *op = s + n;
  int v = (int)(p->value[0] + 0.5f);
  if (!*op) {
    bool on = p->type == LW_P_CHOICE ? v > 0 : p->value[0] != 0;
    return neg ? !on : on;
  }
  bool eq = op[0] == '=';
  const char *list = op + (eq ? 1 : 2);
  if (!eq && op[1] != '=') return true;
  char cur[32];
  if (p->type == LW_P_CHOICE) snprintf(cur, sizeof cur, "%s", v >= 0 && v < p->nopt ? p->options[v] : "");
  else snprintf(cur, sizeof cur, "%g", p->value[0]);
  bool hit = false;
  char alts[96];
  snprintf(alts, sizeof alts, "%s", list);
  for (char *save = NULL, *a = strtok_r(alts, "|", &save); a; a = strtok_r(NULL, "|", &save)) {
    a = trim(a);
    if (p->type == LW_P_CHOICE) {
      if (!strcmp(a, cur)) hit = true;
    } else if (*a) { /* a number, compared as one: only if all of it is a number */
      char *end;
      float x = strtof(a, &end);
      if (!*end && fabsf(x - p->value[0]) < 1e-4f) hit = true;
    }
  }
  return eq == hit;
}

/* A `when` condition against the parameters, the syntax the app shows settings by
 * (Model.paramShown): conditions joined by '&', all of which must hold, each "name=a|b",
 * "name!=a|b", "name" (on: a choice past its first option, or not zero) or "!name". One
 * that names no parameter, or does not parse, holds. */
static bool when_holds(const struct lw_wallpaper_info *info, const char *when) {
  if (!when || !*when) return true;
  char buf[96];
  snprintf(buf, sizeof buf, "%s", when);
  for (char *save = NULL, *part = strtok_r(buf, "&", &save); part; part = strtok_r(NULL, "&", &save))
    if (!when_one(info, trim(part))) return false;
  return true;
}

static int name_index(const char *s, const char **names, int n, int def) {
  for (int i = 0; s && i < n; i++)
    if (!strcmp(s, names[i])) return i;
  return def;
}

static bool setup_pass(struct lw_wallpaper *wp, const struct lw_toml *t, int idx, const char *table, bool final,
                       char *err, size_t errlen) {
  struct pass *p = &wp->pass[idx];
  snprintf(p->name, sizeof p->name, "%s", final ? "image" : lw_toml_str(t, table, "name", table));
  const struct lw_tval *sc = lw_toml_get(t, table, "scale");
  if (sc && sc->type == LW_T_ARR && sc->len == 2 && !final) { /* [across, up and down]: e.g. full rows, half as many columns */
    p->scale = lw_clampf((float)sc->arr[0].n, 0.02f, 2.0f);
    p->scale_y = lw_clampf((float)sc->arr[1].n, 0.02f, 2.0f);
  } else {
    p->scale = p->scale_y = lw_clampf((float)lw_toml_num(t, table, "scale", 1), 0.02f, 2.0f);
  }
  const char *fmt = lw_toml_str(t, table, "format", "rgba8");
  p->format = -1;
  for (int i = 0; i < NFORMATS; i++)
    if (!strcmp(fmt, formats[i].name)) p->format = i;
  if (p->format < 0) {
    snprintf(err, errlen, "[%s] format = \"%s\": expected rgba8, rg8, r8, rgba16f, rg16f, r16f, rgba32f, rg32f, r32f, r11g11b10f or rgb10a2", table, fmt);
    return false;
  }
  bool f32 = formats[p->format].kind == 2;
  p->nearest = f32 || !strcmp(lw_toml_str(t, table, "filter", "linear"), "nearest");
  p->repeat = !strcmp(lw_toml_str(t, table, "wrap", "clamp"), "repeat");
  const struct lw_tval *mm = lw_toml_get(t, table, "mipmap");
  p->mip_levels = mm && mm->type == LW_T_NUM ? (int)lw_clampf((float)mm->n, 1, 16) : 0;
  p->mipmap = !f32 && (p->mip_levels > 1 || lw_toml_bool(t, table, "mipmap", false));
  p->persist = !final && lw_toml_bool(t, table, "persist", false);
  const struct lw_tval *size = lw_toml_get(t, table, "size");
  if (!final && size && size->type == LW_T_ARR && size->len == 2) {
    p->fixed_w = (int)lw_clampf((float)size->arr[0].n, 1, 4096);
    p->fixed_h = (int)lw_clampf((float)size->arr[1].n, 1, 4096);
  }
  p->iterations = read_live(wp, t, table, "iterations", 1);
  p->every = read_live(wp, t, table, "every", 1);
  snprintf(p->when, sizeof p->when, "%s", final ? "" : lw_toml_str(t, table, "when", ""));
  p->events = 0;
  const struct lw_tval *ev = final ? NULL : lw_toml_get(t, table, "active_after");
  for (int i = 0; ev && ev->type == LW_T_ARR && i < ev->len; i++) {
    int e = ev->arr[i].type == LW_T_STR ? name_index(ev->arr[i].s, event_names, 5, -1) : -1;
    if (e < 0) {
      snprintf(err, errlen, "[%s] active_after: expected workspace, theme, click, beat or pointer", table);
      return false;
    }
    p->events |= 1 << e;
  }
  p->active_for = read_live(wp, t, table, "active_for", 2);
  p->scissor = -1;
  if (lw_toml_get(t, table, "scissor")) {
    p->scissor = (int)lw_toml_num(t, table, "scissor", -1);
    if (final || wp->uniforms_pass < 0 || p->scissor < 0 || p->scissor >= LW_FRAME_VEC4S) {
      snprintf(err, errlen, "[%s] scissor: the index of a rectangle in the uniforms buffer (0..%d)", table, LW_FRAME_VEC4S - 1);
      return false;
    }
    wp->wants_frame_cpu = true;
  }
  p->damage = p->scissor >= 0 ? p->scissor : DMG_ALL;
  const struct lw_tval *dm = lw_toml_get(t, table, "damage");
  if (dm) {
    if (dm->type == LW_T_NUM && dm->n >= 0 && dm->n < LW_FRAME_VEC4S && wp->uniforms_pass >= 0) p->damage = (int)dm->n;
    else if (dm->type == LW_T_STR && !strcmp(dm->s, "none")) p->damage = DMG_NONE;
    else if (dm->type == LW_T_STR && !strcmp(dm->s, "all")) p->damage = DMG_ALL;
    else {
      snprintf(err, errlen, "[%s] damage: \"all\", \"none\" or the index of a rectangle in the uniforms buffer", table);
      return false;
    }
    if (p->damage >= 0) wp->wants_frame_cpu = true;
  }
  p->interlace = p->scissor >= 0 && lw_toml_bool(t, table, "interlace", false);
  p->hz = final ? 0 : lw_clampf((float)lw_toml_num(t, table, "hz", 0), 0, 240);
  p->phase = (int)lw_clampf((float)lw_toml_num(t, table, "phase", idx), 0, 1000);
  p->slow = p->scissor >= 0 ? lw_clampf((float)lw_toml_num(t, table, "slow", 0), 0, 0.9f) : 0;
  { /* KINETIC_UNSCISSORED=mark,sparks: those passes draw all of their target (a reference for tests
     * that what they draw never reaches past their rectangle) */
    const char *u = getenv("KINETIC_UNSCISSORED");
    size_t n = strlen(p->name);
    for (const char *at = u; at && *at && !p->unscissored; at = strchr(at, ',') ? strchr(at, ',') + 1 : NULL)
      if (!strncmp(at, p->name, n) && (at[n] == ',' || !at[n])) p->unscissored = true;
  }
  p->moved = -1;
  if (!final && lw_toml_get(t, table, "moved")) {
    p->moved = (int)lw_toml_num(t, table, "moved", -1);
    if (wp->uniforms_pass < 0 || p->moved < 0 || p->moved >= LW_FRAME_VEC4S) {
      snprintf(err, errlen, "[%s] moved: the index of a place in the uniforms buffer (0..%d)", table, LW_FRAME_VEC4S - 1);
      return false;
    }
    wp->wants_frame_cpu = true;
  }
  p->last[2] = -1; /* none yet */
  p->src_pass = -1;
  if (!final) {
    const char *draw = lw_toml_str(t, table, "draw", "fullscreen");
    p->draw = name_index(draw, draw_names, 6, -1);
    if (p->draw < 0) {
      snprintf(err, errlen, "[%s] draw = \"%s\": expected fullscreen, points, lines, line_strip, triangles or triangle_strip",
               table, draw);
      return false;
    }
    p->blend = name_index(lw_toml_str(t, table, "blend", p->draw == DRAW_FULLSCREEN ? "none" : "add"), blend_names, 6, 1);
    p->depth = p->draw != DRAW_FULLSCREEN && lw_toml_bool(t, table, "depth", false);
    p->samples = p->draw != DRAW_FULLSCREEN ? (int)lw_clampf((float)lw_toml_num(t, table, "samples", 1), 1, 16) : 1;
    p->count = read_live(wp, t, table, "count", 0);
    p->fade = read_live(wp, t, table, "fade", 0);
    p->accumulate = p->draw != DRAW_FULLSCREEN || p->blend != BLEND_NONE;
    if (p->scissor >= 0 && !p->accumulate) {
      /* a ping-pong pair would keep two different pasts outside the rectangle */
      snprintf(err, errlen, "[%s] scissor: only for a buffer drawn onto one target (geometry, or blended)", table);
      return false;
    }
    p->checker = !p->accumulate && lw_toml_bool(t, table, "checker", false);
    p->slices = 0;
    if (!final && lw_toml_get(t, table, "slices")) {
      int n = (int)lw_toml_num(t, table, "slices", 0);
      if (p->accumulate || p->checker || n < 2 || n > 120 || p->every.param >= 0 || lw_toml_get(t, table, "iterations")) {
        snprintf(err, errlen, "[%s] slices: 2..120, for a fullscreen buffer drawn once a frame (not blended, no iterations, every a number)", table);
        return false;
      }
      p->slices = n;
      p->every.v = (float)n * fmaxf(1, p->every.v); /* a round: its bands, `every` frames apart */
    }
    if (p->checker && (lw_toml_get(t, table, "every") || lw_toml_get(t, table, "when") || lw_toml_get(t, table, "active_after"))) {
      /* its readers take the cells of this frame's parity as fresh: it must draw every frame */
      snprintf(err, errlen, "[%s] checker draws every frame: it cannot have every, when or active_after", table);
      return false;
    }
    if (p->checker && !wp->stencil_prog) {
      char log[256];
      wp->stencil_prog = lw_gl_program(lw_vs_fullscreen,
                                       "#version 300 es\nprecision mediump float;\nout vec4 c;\n"
                                       "void main(){ if ((((int(gl_FragCoord.x) >> 1) + (int(gl_FragCoord.y) >> 1)) & 1) != 0) discard; c = vec4(0.0); }\n",
                                       log, sizeof log);
      if (!wp->stencil_prog) {
        snprintf(err, errlen, "[%s] checker: %s", table, log);
        return false;
      }
    }
    if (p->accumulate && !wp->fade_prog) {
      char log[256];
      wp->fade_prog = lw_gl_program(lw_vs_fullscreen,
                                    "#version 300 es\nprecision mediump float;\nout vec4 c;\nvoid main(){ c = vec4(0.0); }\n",
                                    log, sizeof log);
    }
  }
  const char *shader = lw_toml_str(t, table, "shader", final ? "main.frag" : NULL);
  if (!shader && p->draw == DRAW_FULLSCREEN) {
    snprintf(err, errlen, "[%s] has no shader", table);
    return false;
  }
  snprintf(p->shader, sizeof p->shader, "%s", shader ? shader : "");
  snprintf(p->vertex, sizeof p->vertex, "%s", lw_toml_str(t, table, "vertex", ""));
  p->final = final;
  p->prog = build_program(wp, p, shader, p->vertex[0] ? p->vertex : NULL, final, err, errlen);
  if (!p->prog) return false;
  locate(wp, p);
  return true;
}

/* The new programs, built on the builder's thread: in, all together (one that did not build
 * keeps the one before, and says why); the next frame is drawn whole, every pass running */
static void respecialized(void *owner, int n, GLuint *prog, const char *const *err, double took) {
  struct lw_wallpaper *wp = owner;
  wp->building = false;
  int built = 0;
  GLuint old[LW_MAX_PASSES] = {0};
  for (int i = 0; i < n && i < wp->npass; i++) {
    struct pass *p = &wp->pass[i];
    if (!prog[i]) {
      lw_log("%s: %s did not build with these settings: %s", wp->info.id, p->name, err[i] ? err[i] : "");
      continue;
    }
    old[i] = p->prog;
    p->prog = prog[i];
    locate(wp, p);
    built++;
  }
  /* the programs before go a moment later, one a frame: right away, the driver would wait for
   * frames still drawing with them, and so would the frames after */
  for (int i = 0; i < wp->npass && i < LW_MAX_PASSES; i++)
    if (old[i] && wp->nold < LW_MAX_PASSES * 4) wp->old[wp->nold++] = old[i];
    else if (old[i]) lw_builder_discard(&old[i], 1);
  wp->old_at = wp->clock + 1.0;
  wp->rebuilt = true;
  wp->touched = wp->clock;
  lw_dbg("%s: %d programs built for its settings in %.0f ms, beside the drawing", wp->info.id, built, took * 1000);
  lw_engine_invalidate(NULL);
}

/* A specialized setting changed: every program again, with the new constants. On the builder's
 * thread where there is one (and the wallpaper is showing), so frames go on meanwhile; else
 * here. A program that does not build keeps the one before (and says why). */
static void respecialize(struct lw_wallpaper *wp) {
  wp->respecialize = false;
  if (lw_builder_on() && wp->frame > 0) {
    int n = wp->npass;
    char **vs = calloc((size_t)n, sizeof *vs), **fs = calloc((size_t)n, sizeof *fs);
    bool ok = vs && fs;
    for (int i = 0; ok && i < n; i++) {
      struct pass *p = &wp->pass[i];
      char err[512] = "";
      if (!program_sources(wp, p, p->shader[0] ? p->shader : NULL, p->vertex[0] ? p->vertex : NULL, p->final, &vs[i], &fs[i], err,
                           sizeof err))
        vs[i] = fs[i] = NULL; /* (not read: an empty source does not compile, and that one keeps its program) */
    }
    for (int i = 0; ok && i < n; i++)
      if (!vs[i]) vs[i] = strdup(""), fs[i] = strdup("");
    if (ok && lw_builder_submit(wp, n, vs, fs, respecialized)) {
      wp->building = true;
      return;
    }
    for (int i = 0; i < n; i++) free(vs ? vs[i] : NULL), free(fs ? fs[i] : NULL);
    free(vs);
    free(fs);
  }
  double t0 = lw_now();
  for (int i = 0; i < wp->npass; i++) {
    struct pass *p = &wp->pass[i];
    char err[1024] = "";
    GLuint np = build_program(wp, p, p->shader[0] ? p->shader : NULL, p->vertex[0] ? p->vertex : NULL, p->final, err, sizeof err);
    if (!np) {
      lw_log("%s: %s did not build with these settings: %s", wp->info.id, p->name, err);
      continue;
    }
    glDeleteProgram(p->prog);
    p->prog = np;
    locate(wp, p);
  }
  wp->rebuilt = true;
  lw_dbg("%s: programs rebuilt for its settings in %.0f ms", wp->info.id, (lw_now() - t0) * 1000);
}

/* Channels are resolved after every pass is known so buffers can reference each other freely. */
static bool setup_channels(struct lw_wallpaper *wp, const struct lw_toml *t, int idx, const char *table, char *err,
                           size_t errlen) {
  struct pass *p = &wp->pass[idx];
  const char *src = p->draw != DRAW_FULLSCREEN ? lw_toml_str(t, table, "source", NULL) : NULL;
  if (src) {
    for (int j = 0; j < wp->npass - 1; j++)
      if (!strcmp(wp->pass[j].name, src)) p->src_pass = j;
    if (p->src_pass < 0 || p->src_pass == idx) {
      snprintf(err, errlen, "[%s] source '%s' is not another buffer", table, src);
      return false;
    }
  } else if (p->draw != DRAW_FULLSCREEN && p->count.v <= 0 && p->count.param < 0) {
    snprintf(err, errlen, "[%s] draws %s but has neither a source buffer nor a count", table, draw_names[p->draw]);
    return false;
  }
  const struct lw_tval *ch = lw_toml_get(t, table, "channels");
  if (ch && ch->type == LW_T_ARR && ch->len > LW_MAX_CHANNELS) {
    snprintf(err, errlen, "[%s] reads %d channels: at most %d", table, ch->len, LW_MAX_CHANNELS);
    return false;
  }
  for (int c = 0; ch && ch->type == LW_T_ARR && c < ch->len && c < LW_MAX_CHANNELS; c++) {
    const char *s = ch->arr[c].type == LW_T_STR ? ch->arr[c].s : "";
    struct channel *k = &p->ch[c];
    if (!*s) continue;
    if (!strcmp(s, "@audio")) {
      k->kind = CH_AUDIO;
      continue;
    }
    if (!strcmp(s, "@background")) {
      k->kind = CH_BACKGROUND;
      continue;
    }
    if (!strcmp(s, "@logo")) {
      k->kind = CH_LOGO;
      continue;
    }
    int j;
    for (j = 0; j < wp->npass - 1; j++)
      if (!strcmp(wp->pass[j].name, s)) break;
    if (j < wp->npass - 1) {
      if (j == idx && (p->accumulate || p->checker || p->slices)) {
        snprintf(err, errlen, "[%s] cannot read itself: it draws onto its own target (use fade for trails)", table);
        return false;
      }
      k->kind = CH_PASS;
      k->pass = j;
      continue;
    }
    char path[LW_PATH + 128];
    snprintf(path, sizeof path, "%s/%s", wp->info.dir, s);
    k->tex = lw_gl_texture_file(path, &k->w, &k->h, true, 0);
    if (!k->tex) {
      snprintf(err, errlen, "[%s] channel %d: '%s' is not a buffer name or a readable image", table, c, s);
      return false;
    }
    k->kind = CH_TEXTURE;
  }
  return true;
}

static void fill_fbo(struct lw_wallpaper *wp) {
  glGenFramebuffers(1, &wp->fill.fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, wp->fill.fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, wp->fill.tex, 0);
}

static bool setup_fill(struct lw_wallpaper *wp, const struct lw_toml *t, char *err, size_t errlen) {
  const char *buf = lw_toml_str(t, "fill", "buffer", "");
  wp->fill.pass = -1;
  for (int j = 0; j < wp->npass - 1; j++)
    if (!strcmp(wp->pass[j].name, buf) && !wp->pass[j].accumulate) wp->fill.pass = j;
  if (wp->fill.pass < 0) {
    snprintf(err, errlen, "[fill] buffer '%s' is not a fullscreen buffer", buf);
    return false;
  }
  wp->fill.channel = (int)lw_clampf((float)lw_toml_num(t, "fill", "channel", 0), 0, 3);
  /* optional: only texels whose `valid` channel is non-zero belong to the picture */
  wp->fill.valid = (int)lw_clampf((float)lw_toml_num(t, "fill", "valid", -1), -1, 3);
  wp->fill.above = (float)lw_toml_num(t, "fill", "above", 0.5);
  wp->fill.full = (float)lw_toml_num(t, "fill", "full", 0.6);
  wp->fill.low = (float)lw_toml_num(t, "fill", "low", 0.3); /* run back to this fraction of the peak */
  wp->fill.settle = (float)lw_toml_num(t, "fill", "settle", 0);
  wp->fill.grace = (float)lw_toml_num(t, "fill", "grace", 5);
  wp->fill.ramp = lw_clampf((float)lw_toml_num(t, "fill", "ramp", 1), 0.05f, 60); /* seconds for uReverse to build */
  wp->fill.settle_min = (float)lw_toml_num(t, "fill", "settle_min", 0.1);
  wp->fill.empty = (float)lw_toml_num(t, "fill", "empty", 0);
  wp->fill.param = param_index(wp, "lw_on_full");
  const char *fs =
      "#version 300 es\nprecision highp float;\nuniform highp sampler2D t;\nuniform vec4 mask, vmask;\nuniform float above;\n"
      "out vec4 o;\nvoid main(){ ivec2 sz = textureSize(t, 0), cell = ivec2(gl_FragCoord.xy); float n = 0.0, v = 0.0;\n"
      "  for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {\n"
      "    vec4 s = texelFetch(t, ((cell * 4 + ivec2(x, y)) * sz + sz / 256) / 128, 0);\n"
      "    float ok = dot(vmask, vmask) > 0.0 ? step(1e-6, abs(dot(s, vmask))) : 1.0;\n"
      "    n += ok * step(above, dot(s, mask)); v += ok; }\n"
      "  o = vec4(n / 16.0, v / 16.0, 0.0, 1.0); }\n";
  char log[512] = "";
  wp->fill.prog = lw_gl_program(lw_vs_fullscreen, fs, log, sizeof log);
  if (!wp->fill.prog) {
    snprintf(err, errlen, "fill monitor: %s", log);
    return false;
  }
  wp->fill.u_mask = glGetUniformLocation(wp->fill.prog, "mask");
  wp->fill.u_vmask = glGetUniformLocation(wp->fill.prog, "vmask");
  wp->fill.u_above = glGetUniformLocation(wp->fill.prog, "above");
  glGenTextures(1, &wp->fill.tex);
  glActiveTexture(GL_TEXTURE0 + SCRATCH_UNIT);
  glBindTexture(GL_TEXTURE_2D, wp->fill.tex);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 32, 32);
  fill_fbo(wp);
  glGenBuffers(1, &wp->fill.pbo);
  glBindBuffer(GL_PIXEL_PACK_BUFFER, wp->fill.pbo);
  glBufferData(GL_PIXEL_PACK_BUFFER, 32 * 32 * 4, NULL, GL_STREAM_READ);
  glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  return true;
}

struct lw_wallpaper *lw_wallpaper_load(const char *id, char *err, size_t errlen) {
  char dir[LW_PATH];
  if (!lw_wallpaper_find(id, dir)) {
    snprintf(err, errlen, "no wallpaper named '%s'", id);
    return NULL;
  }
  struct lw_wallpaper *wp = calloc(1, sizeof *wp);
  struct lw_toml *t = read_manifest(dir, &wp->info, err, errlen);
  if (!t) {
    free(wp);
    return NULL;
  }
  const char *common = lw_toml_str(t, "", "common", NULL);
  bool ok = !common || (wp->common = read_shader(wp, common, err, errlen));
  int nb = wp->info.nbuffers;
  if (nb > LW_MAX_BUFFERS) { /* said, not cut short: a buffer left out would leave readers asking for it */
    snprintf(err, errlen, "%d buffers: at most %d", nb, LW_MAX_BUFFERS);
    ok = false;
    nb = wp->info.nbuffers = LW_MAX_BUFFERS;
  }
  wp->npass = nb + 1;
  wp->specialize = lw_toml_bool(t, "", "specialize", false);
  wp->every_fps = lw_clampf((float)lw_toml_num(t, "", "every_fps", 0), 0, 240);
  wp->uniforms_pass = -1; /* known before any shader is built: they all declare lw_Frame */
  wp->touched = -1e9;
  for (int k = 0; k < 4; k++) wp->hist_full[k] = true; /* what the target holds: not known */
  for (int i = 0; i < nb; i++) {
    char tb[32];
    snprintf(tb, sizeof tb, "buffer.%d", i);
    if (!lw_toml_bool(t, tb, "uniforms", false)) continue;
    const struct lw_tval *sz = lw_toml_get(t, tb, "size");
    int w = sz && sz->type == LW_T_ARR && sz->len == 2 ? (int)sz->arr[0].n : 0, h = sz && sz->type == LW_T_ARR && sz->len == 2 ? (int)sz->arr[1].n : 0;
    if (wp->uniforms_pass >= 0 || w < 1 || h < 1 || w * h > LW_FRAME_VEC4S || strcmp(lw_toml_str(t, tb, "format", ""), "rgba32f")) {
      snprintf(err, errlen, "[%s] uniforms: one such buffer, rgba32f, a fixed size of at most %d pixels", tb, LW_FRAME_VEC4S);
      ok = false;
    }
    wp->uniforms_pass = i;
  }
  char table[32];
  for (int i = 0; ok && i < nb; i++) {
    snprintf(table, sizeof table, "buffer.%d", i);
    ok = setup_pass(wp, t, i, table, false, err, errlen);
  }
  ok = ok && setup_pass(wp, t, nb, "image", true, err, errlen);
  for (int i = 0; ok && i < nb; i++) {
    snprintf(table, sizeof table, "buffer.%d", i);
    ok = setup_channels(wp, t, i, table, err, errlen);
  }
  ok = ok && setup_channels(wp, t, nb, "image", err, errlen);
  if (ok && wp->info.fill) ok = setup_fill(wp, t, err, errlen);
  wp->sound_param = param_index(wp, "lw_sound");
  lw_toml_free(t);
  if (!ok) {
    lw_wallpaper_free(wp);
    return NULL;
  }
  return wp;
}

static void save_state(struct lw_wallpaper *wp);
static void make_fbos(struct pass *p);

static void free_targets(struct pass *p) {
  if (p->fbo[0]) glDeleteFramebuffers(p->fbo[1] ? 2 : 1, p->fbo);
  if (p->tex[0]) glDeleteTextures(p->tex[1] ? 2 : 1, p->tex);
  if (p->depth_rb) glDeleteRenderbuffers(1, &p->depth_rb);
  p->fbo[0] = p->fbo[1] = p->tex[0] = p->tex[1] = p->depth_rb = 0;
}

void lw_wallpaper_free(struct lw_wallpaper *wp) {
  if (!wp) return;
  if (wp->logo_tex) glDeleteTextures(1, &wp->logo_tex);
  lw_builder_forget(wp);
  for (int i = 0; i < wp->nold; i++) glDeleteProgram(wp->old[i]);
  save_state(wp);
  for (int i = 0; i < wp->npass; i++) {
    struct pass *p = &wp->pass[i];
    if (p->prog) glDeleteProgram(p->prog);
    free_targets(p);
    for (int c = 0; c < LW_MAX_CHANNELS; c++)
      if (p->ch[c].kind == CH_TEXTURE && p->ch[c].tex) glDeleteTextures(1, &p->ch[c].tex);
  }
  for (int i = 0; i < LW_MAX_PASSES; i++)
    if (wp->prof_q[i]) glDeleteQueries(1, &wp->prof_q[i]);
  if (wp->fade_prog) glDeleteProgram(wp->fade_prog);
  if (wp->stencil_prog) glDeleteProgram(wp->stencil_prog);
  if (wp->frame_ubo) glDeleteBuffers(1, &wp->frame_ubo);
  for (int k = 0; k < 3; k++) {
    if (wp->frame_fence[k]) glDeleteSync(wp->frame_fence[k]);
    if (wp->frame_copy[k]) glDeleteBuffers(1, &wp->frame_copy[k]);
  }
  if (wp->fill.prog) {
    glDeleteProgram(wp->fill.prog);
    if (wp->fill.fbo) glDeleteFramebuffers(1, &wp->fill.fbo);
    glDeleteTextures(1, &wp->fill.tex);
    glDeleteBuffers(1, &wp->fill.pbo);
    if (wp->fill.fence) glDeleteSync(wp->fill.fence);
  }
  free(wp->common);
  free(wp);
}

/* The engine is moving to a fresh GL context that shares this one's textures,
 * renderbuffers, buffers and programs (wayland.c: renew_context). Framebuffers and
 * fences are not shared: let go of them while the old context is current, then
 * make the framebuffers again around the same textures once the new one is. The
 * simulation goes on where it was. */
void lw_wallpaper_leave_context(struct lw_wallpaper *wp) {
  for (int i = 0; i < wp->npass; i++) {
    struct pass *p = &wp->pass[i];
    if (p->fbo[0]) glDeleteFramebuffers(p->fbo[1] ? 2 : 1, p->fbo);
    p->fbo[0] = p->fbo[1] = 0;
  }
  if (wp->fill.fbo) glDeleteFramebuffers(1, &wp->fill.fbo);
  if (wp->fill.fence) glDeleteSync(wp->fill.fence); /* that reading is skipped */
  for (int k = 0; k < 3; k++) { /* and so are these: the next copies are read instead */
    if (wp->frame_fence[k]) glDeleteSync(wp->frame_fence[k]);
    wp->frame_fence[k] = 0;
  }
  wp->fill.fbo = 0;
  wp->fill.fence = 0;
}

void lw_wallpaper_join_context(struct lw_wallpaper *wp) {
  for (int i = 0; i < wp->npass; i++)
    if (wp->pass[i].tex[0]) make_fbos(&wp->pass[i]);
  if (wp->fill.tex) fill_fbo(wp);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

/* Whether the wallpaper moves with workspace switches (the engine pans its image,
 * or a shader reads uParallax) and is a pure function of time and view: no pass
 * carries state from frame to frame. Such a wallpaper can follow a switch while
 * paused without anything else stepping on. */
bool lw_wallpaper_follows(struct lw_wallpaper *wp) {
  bool moves = wp->info.parallax > 0;
  for (int i = 0; i < wp->npass; i++) {
    const struct pass *p = &wp->pass[i];
    if (p->tex[1] || p->accumulate || p->persist) return false;
    moves |= p->u_parallax >= 0;
  }
  return moves;
}

struct lw_wallpaper_info *lw_wallpaper_info(struct lw_wallpaper *wp) { return &wp->info; }

/* Does a parameter the wallpaper lets follow the weather say "live" right now? */
bool lw_wallpaper_wants_weather(struct lw_wallpaper *wp) {
  struct lw_wallpaper_info *info = &wp->info;
  for (int w = 0; w < info->nweather; w++)
    for (int i = 0; i < info->nparams; i++) {
      const struct lw_param *p = &info->params[i];
      if (p->type != LW_P_CHOICE || strcmp(p->name, info->weather[w])) continue;
      int v = (int)(p->value[0] + 0.5f);
      if (v >= 0 && v < p->nopt && !strcmp(p->options[v], "live")) return true;
    }
  return false;
}

/* a text setting as kept: at most LW_TEXT_MAX - 1 bytes, no control characters */
void lw_text_clean(char *dst, const char *src) {
  size_t n = 0;
  for (const unsigned char *s = (const unsigned char *)src; *s && n < LW_TEXT_MAX - 1; s++)
    if (*s >= 0x20 && *s != 0x7f) dst[n++] = (char)*s;
  dst[n] = 0;
}

bool lw_wallpaper_set_param(struct lw_wallpaper *wp, const char *name, const char *value) {
  for (int i = 0; i < wp->info.nparams; i++) {
    struct lw_param *p = &wp->info.params[i];
    if (strcmp(p->name, name)) continue;
    if (p->type == LW_P_COLOR) return lw_parse_hex(value, p->value);
    if (p->type == LW_P_TEXT) {
      char t[LW_TEXT_MAX];
      lw_text_clean(t, value);
      if (strcmp(t, p->text[0])) wp->touched = wp->clock;
      memcpy(p->text[0], t, sizeof t);
      return true;
    }
    float v = strtof(value, NULL);
    if (p->type == LW_P_BOOL && (!strcmp(value, "true") || !strcmp(value, "on"))) v = 1;
    if (p->type == LW_P_CHOICE)
      for (int o = 0; o < p->nopt; o++)
        if (!strcasecmp(value, p->options[o])) v = (float)o;
    if (p->type != LW_P_FLOAT) v = roundf(v);
    v = lw_clampf(v, p->min, p->max);
    if (p->restart && v != p->value[0]) wp->frame = 0; /* buffers reseed themselves on frame 0 */
    if (v != p->value[0]) wp->touched = wp->clock;
    if (specialized(wp, p) && v != p->value[0]) wp->respecialize = true;
    if (wp->specialize && (p->type == LW_P_FLOAT || p->type == LW_P_INT) && (v == 0) != (p->value[0] == 0)) wp->respecialize = true;
    p->value[0] = v;
    return true;
  }
  return false;
}

void lw_param_format(const struct lw_param *p, const float v[3], char out[32]) {
  if (p->type == LW_P_TEXT) /* (the first 31 bytes: whole, a text setting is p->text) */
    snprintf(out, 32, "%s", v == p->def ? p->text[1] : p->text[0]);
  else if (p->type == LW_P_COLOR)
    snprintf(out, 32, "#%02x%02x%02x", (int)(v[0] * 255 + 0.5f), (int)(v[1] * 255 + 0.5f), (int)(v[2] * 255 + 0.5f));
  else
    snprintf(out, 32, "%g", v[0]);
}

static bool float_targets(void) {
  static int cached = -1;
  if (cached < 0)
    cached = lw_gl_has_ext("GL_EXT_color_buffer_float") || lw_gl_has_ext("GL_EXT_color_buffer_half_float");
  return cached;
}

static bool float32_targets(void) {
  static int cached = -1;
  if (cached < 0) cached = lw_gl_has_ext("GL_EXT_color_buffer_float");
  return cached;
}

/* Multisampled render to texture (GL_EXT_multisampled_render_to_texture): the samples live
 * in tile memory only, so smooth edges cost little bandwidth on tiled GPUs. 0: not here. */
static PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC ms_attach;
static PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC ms_storage;
static int ms_max(void) {
  static int cached = -1;
  if (cached < 0) {
    cached = 0;
    if (lw_gl_has_ext("GL_EXT_multisampled_render_to_texture")) {
      ms_attach = (PFNGLFRAMEBUFFERTEXTURE2DMULTISAMPLEEXTPROC)eglGetProcAddress("glFramebufferTexture2DMultisampleEXT");
      ms_storage = (PFNGLRENDERBUFFERSTORAGEMULTISAMPLEEXTPROC)eglGetProcAddress("glRenderbufferStorageMultisampleEXT");
      GLint n = 0;
      glGetIntegerv(GL_MAX_SAMPLES_EXT, &n);
      if (ms_attach && ms_storage && n > 1) cached = n;
    }
  }
  return cached;
}

/* Framebuffers around a pass's textures (and depth). They belong to the GL context,
 * where the textures are shared: see lw_wallpaper_join_context. */
static void make_fbos(struct pass *p) {
  int ntex = p->tex[1] ? 2 : 1;
  glGenFramebuffers(ntex, p->fbo);
  for (int i = 0; i < ntex; i++) {
    glBindFramebuffer(GL_FRAMEBUFFER, p->fbo[i]);
    if (p->ms > 1) ms_attach(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p->tex[i], 0, p->ms);
    else glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, p->tex[i], 0);
    if (p->depth) glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, p->depth_rb);
    if (p->checker) glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, p->depth_rb);
  }
  if (ntex == 1) p->fbo[1] = 0;
}

static void ensure_targets(struct lw_wallpaper *wp, struct pass *p, int base_w, int base_h) {
  int w = p->fixed_w ? p->fixed_w : (int)(base_w * p->scale + 0.5f);
  int h = p->fixed_h ? p->fixed_h : (int)(base_h * p->scale_y + 0.5f);
  if (w < 1) w = 1;
  if (h < 1) h = 1;
  if (p->fbo[0] && p->w == w && p->h == h) return;
  free_targets(p);
  p->w = w;
  p->h = h;
  /* fall back gracefully where float targets are not renderable */
  int f = p->format, kind = formats[f].kind;
  if (kind == 2 && !float32_targets()) kind = 1, f -= 3;
  if (kind == 1 && !float_targets()) kind = 0, f = f >= 9 ? 0 : f - 3;
  GLenum ifmt = formats[f].ifmt;
  p->levels = 1;
  if (p->mipmap)
    for (int m = w > h ? w : h; m > 1; m >>= 1) p->levels++;
  if (p->mip_levels > 0 && p->levels > p->mip_levels) p->levels = p->mip_levels;
  p->kind = kind;
  p->fresh = true;
  p->unrun = true;
  p->fresh_stencil = p->checker;
  int ntex = p->accumulate || p->checker ? 1 : 2; /* accumulating and checker passes draw onto one target */
  glGenTextures(ntex, p->tex);
  if (ntex == 1) p->tex[1] = 0;
  p->ms = p->samples > 1 && !p->checker ? (ms_max() < p->samples ? ms_max() : p->samples) : 0;
  if (p->depth || p->checker) {
    glGenRenderbuffers(1, &p->depth_rb);
    glBindRenderbuffer(GL_RENDERBUFFER, p->depth_rb);
    GLenum dfmt = p->checker ? GL_DEPTH24_STENCIL8 : GL_DEPTH_COMPONENT24;
    if (p->ms > 1) ms_storage(GL_RENDERBUFFER, p->ms, dfmt, w, h);
    else glRenderbufferStorage(GL_RENDERBUFFER, dfmt, w, h);
  }
  glActiveTexture(GL_TEXTURE0 + SCRATCH_UNIT);
  for (int i = 0; i < ntex; i++) {
    glBindTexture(GL_TEXTURE_2D, p->tex[i]);
    glTexStorage2D(GL_TEXTURE_2D, p->levels, ifmt, w, h); /* immutable: no driver revalidation */
    GLint filter = p->nearest ? GL_NEAREST : GL_LINEAR, wrap = p->repeat ? GL_REPEAT : GL_CLAMP_TO_EDGE;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, p->mipmap ? GL_LINEAR_MIPMAP_LINEAR : filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
  }
  make_fbos(p);
  for (int i = 0; i < ntex; i++) {
    glBindFramebuffer(GL_FRAMEBUFFER, p->fbo[i]);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    if (p->mipmap) {
      glBindTexture(GL_TEXTURE_2D, p->tex[i]);
      glGenerateMipmap(GL_TEXTURE_2D);
    }
  }
  p->cur = 0;
  p->last_time = -1;
  wp->frame = 0; /* feedback shaders seed themselves on frame 0 */
}

static GLuint black_texture(void) {
  static GLuint tex;
  if (!tex) {
    uint8_t px[4] = {0, 0, 0, 255};
    tex = lw_gl_texture_rgba(px, 1, 1, false, false);
  }
  return tex;
}

/* Tiled GPUs (Adreno, Mali, Apple) otherwise load the old contents of a
 * target into tile memory before drawing: skip that when we overwrite it all. */
static void discard(GLuint fbo, bool depth_only) {
  static const GLenum fb_color[] = {GL_COLOR_ATTACHMENT0, GL_DEPTH_ATTACHMENT}, def_color[] = {GL_COLOR};
  if (fbo) glInvalidateFramebuffer(GL_FRAMEBUFFER, depth_only ? 1 : 1, depth_only ? fb_color + 1 : fb_color);
  else glInvalidateFramebuffer(GL_FRAMEBUFFER, 1, def_color);
}

struct frame_ctx {
  const struct lw_view *v;
  struct lw_sys *sys;
  float date[4], daytime;
  float sound[4];
  float screen[2]; /* the last pass's size */
};

/* @logo: the logo as blocks (logo.c), made again whenever the settings it comes from change
 * (logo: a choice of a shape by name, "text" or "image"; logoText; logoImage) */
static GLuint logo_texture(struct lw_wallpaper *wp) {
  const char *kind = "", *txt = "", *img = "";
  for (int i = 0; i < wp->info.nparams; i++) {
    const struct lw_param *p = &wp->info.params[i];
    int v = (int)(p->value[0] + 0.5f);
    if (!strcmp(p->name, "logo") && p->type == LW_P_CHOICE && v >= 0 && v < p->nopt) kind = p->options[v];
    else if (!strcmp(p->name, "logoText") && p->type == LW_P_TEXT) txt = p->text[0];
    else if (!strcmp(p->name, "logoImage") && p->type == LW_P_TEXT) img = p->text[0];
  }
  if (wp->logo_tex && !strcmp(kind, wp->logo_made[0]) && !strcmp(txt, wp->logo_made[1]) && !strcmp(img, wp->logo_made[2]))
    return wp->logo_tex;
  static uint8_t px[LW_LOGO_W * LW_LOGO_H * 4];
  char why[LW_PATH + 128];
  if (!lw_logo_build(kind, txt, img, px, why, sizeof why) && why[0]) lw_log("%s: the logo is Omarchy's: %s", wp->info.id, why);
  if (!wp->logo_tex) glGenTextures(1, &wp->logo_tex);
  glBindTexture(GL_TEXTURE_2D, wp->logo_tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, LW_LOGO_W, LW_LOGO_H, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  snprintf(wp->logo_made[0], LW_TEXT_MAX, "%s", kind);
  snprintf(wp->logo_made[1], LW_TEXT_MAX, "%s", txt);
  snprintf(wp->logo_made[2], LW_TEXT_MAX, "%s", img);
  return wp->logo_tex;
}

static void set_uniforms(struct lw_wallpaper *wp, struct pass *p, int w, int h, const struct frame_ctx *f, float dt,
                         int iter, int count) {
  const struct lw_view *v = f->v;
  struct lw_sys *sys = f->sys;
  float chanres[LW_MAX_CHANNELS * 3] = {0};
  for (int c = 0; c < LW_MAX_CHANNELS; c++) {
    struct channel *k = &p->ch[c];
    if (k->kind == CH_NONE) continue;
    GLuint tex = 0;
    int cw = 1, ch = 1;
    /* this channel's unit first: loading the background or making the black texture binds
     * a texture, which on any other unit would replace what a pass reads there */
    glActiveTexture(GL_TEXTURE0 + c);
    switch (k->kind) {
    case CH_TEXTURE: tex = k->tex, cw = k->w, ch = k->h; break;
    case CH_PASS: {
      struct pass *src = &wp->pass[k->pass];
      tex = src->tex[src->cur], cw = src->w, ch = src->h;
      break;
    }
    case CH_AUDIO: /* silent unless this wallpaper is listening (the last spectrum would stay otherwise) */
      tex = (wp->info.audio || lw_wallpaper_sound(wp) > 0) && sys->audio_running && sys->audio_tex ? sys->audio_tex : black_texture();
      cw = LW_AUDIO_BINS, ch = 2;
      break;
    case CH_BACKGROUND:
      if (!sys->bg_tex || sys->bg_stale) lw_background_refresh(sys);
      tex = sys->bg_tex, cw = sys->bg_w, ch = sys->bg_h;
      break;
    case CH_LOGO:
      tex = logo_texture(wp), cw = LW_LOGO_W, ch = LW_LOGO_H;
      break;
    default: continue;
    }
    glBindTexture(GL_TEXTURE_2D, tex);
    chanres[c * 3] = (float)cw, chanres[c * 3 + 1] = (float)ch, chanres[c * 3 + 2] = 1;
  }
  glUniform3f(p->u_res, (float)w, (float)h, 1.0f);
  glUniform1f(p->u_time, (float)v->time);
  glUniform1f(p->u_dt, dt);
  glUniform1i(p->u_frame, wp->frame);
  glUniform1i(p->u_pass, iter);
  glUniform1i(p->u_count, count);
  glUniform4f(p->u_mouse, v->mouse[0] * w, v->mouse[1] * h, v->mouse[2] * w, v->mouse[3] * h);
  glUniform4fv(p->u_date, 1, f->date);
  glUniform3fv(p->u_chanres, LW_MAX_CHANNELS, chanres);
  glUniform4fv(p->u_ws, 1, v->workspace);
  glUniform1f(p->u_focus, (float)(lw_now() - sys->focus_time));
  glUniform4f(p->u_batt, sys->battery, sys->charging, sys->on_battery, sys->has_battery);
  glUniform4fv(p->u_audio, 1, sys->audio);
  glUniform1f(p->u_day, f->daytime);
  glUniform4fv(p->u_weather, 1, sys->weather);
  glUniform4fv(p->u_weather2, 1, sys->weather + 4);
  glUniform4fv(p->u_sun, 1, sys->sun);
  glUniform4fv(p->u_place, 1, sys->place);
  glUniform1f(p->u_theme_age, sys->theme_t0 > 0 ? (float)(lw_now() - sys->theme_t0) : 1e6f);
  glUniform4fv(p->u_ptr, 1, v->pointer);
  glUniform4fv(p->u_sound, 1, f->sound);
  glUniform1f(p->u_reverse, wp->fill.rev_s);
  glUniform1f(p->u_epoch, wp->epoch);
  glUniform2fv(p->u_parallax, 1, v->parallax);
  glUniform2f(p->u_shift, v->parallax[0] * wp->info.parallax * w, v->parallax[1] * wp->info.parallax * h);
  glUniform2fv(p->u_screen, 1, f->screen);

  /* Theme and parameter uniforms are program state: upload only on change. */
  const struct lw_theme *th = &sys->theme;
  float tc[58];
  memcpy(tc, th->bg, 12), memcpy(tc + 3, th->fg, 12), memcpy(tc + 6, th->accent, 12);
  memcpy(tc + 9, th->palette, 192), tc[57] = th->dark;
  if (!p->cache_valid || memcmp(tc, p->theme_cache, sizeof tc)) {
    glUniform3fv(p->u_bg, 1, th->bg);
    glUniform3fv(p->u_fg, 1, th->fg);
    glUniform3fv(p->u_accent, 1, th->accent);
    glUniform3fv(p->u_pal, 16, &th->palette[0][0]);
    glUniform1f(p->u_dark, th->dark);
    memcpy(p->theme_cache, tc, sizeof tc);
  }
  for (int i = 0; i < wp->info.nparams; i++) {
    struct lw_param *pr = &wp->info.params[i];
    if (p->u_param[i] < 0 || (p->cache_valid && !memcmp(p->param_cache[i], pr->value, sizeof pr->value))) continue;
    if (pr->type == LW_P_COLOR) glUniform3fv(p->u_param[i], 1, pr->value);
    else glUniform1f(p->u_param[i], pr->value[0]);
    memcpy(p->param_cache[i], pr->value, sizeof pr->value);
  }
  p->cache_valid = true;
}

static void set_blend(int blend) {
  if (blend == BLEND_NONE) {
    glDisable(GL_BLEND);
    return;
  }
  glEnable(GL_BLEND);
  glBlendEquation(blend == BLEND_MAX ? GL_MAX : blend == BLEND_MIN ? GL_MIN : GL_FUNC_ADD);
  switch (blend) {
  case BLEND_ADD: glBlendFunc(GL_ONE, GL_ONE); break;
  case BLEND_ALPHA: glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break; /* premultiplied */
  case BLEND_MULTIPLY: glBlendFunc(GL_DST_COLOR, GL_ZERO); break;
  default: glBlendFunc(GL_ONE, GL_ONE); break;
  }
}

/* Accumulating passes draw onto one persistent target: cleared each frame, or
 * faded with a blend (no read pass) so whatever they draw leaves trails. */
/* Seconds since the last of a pass's events (active_after) */
static double since_event(const struct pass *p, const struct lw_view *v, const struct frame_ctx *f);

/* Whether a pass runs this frame: its `when` holds, and, if it waits for events, one came
 * less than `active_for` seconds ago (a little longer, so its last frame is drawn). A pass
 * that also has `every` runs every frame in that time, and every Nth frame the rest. */
static bool pass_active(struct lw_wallpaper *wp, const struct pass *p, const struct lw_view *v, const struct frame_ctx *f) {
  if (!when_holds(&wp->info, p->when)) return false;
  if (!p->events) return true;
  if (p->every.param >= 0 || p->every.v > 1 || p->hz > 0) return true; /* its rate is decided with `every` (or hz) */
  return since_event(p, v, f) <= live(wp, p->active_for) + 0.25;
}

static double since_event(const struct pass *p, const struct lw_view *v, const struct frame_ctx *f) {
  double since = 1e9;
  if (p->events & EV_WORKSPACE) since = fmin(since, v->workspace[1]);
  if (p->events & EV_THEME && f->sys->theme_t0 > 0) since = fmin(since, lw_now() - f->sys->theme_t0);
  if (p->events & EV_CLICK) since = fmin(since, v->pointer[3]);
  if (p->events & EV_BEAT) since = fmin(since, f->sound[1]);
  if (p->events & EV_POINTER) since = fmin(since, v->moved);
  return since;
}

static void set_uniforms(struct lw_wallpaper *wp, struct pass *p, int w, int h, const struct frame_ctx *f, float dt,
                         int iter, int count);

/* Something moves: a pass that waits for events (active_after) is within active_for of one */
bool lw_wallpaper_lively(struct lw_wallpaper *wp, const struct lw_view *v) {
  struct frame_ctx f = {v, &E.sys, {0}, 0, {0, 1e4f, 0, 0}, {0}};
  if (E.sys.kick_time > 0 && lw_wallpaper_sound(wp) > 0) f.sound[1] = (float)(lw_now() - E.sys.kick_time);
  for (int i = 0; i < wp->npass - 1; i++) {
    const struct pass *p = &wp->pass[i];
    if (p->events && when_holds(&wp->info, p->when) && since_event(p, v, &f) <= live(wp, p->active_for)) return true;
  }
  return false;
}

/* A checker pass draws the cells of a checkerboard of 2 x 2 pixel cells (GPUs shade pixels in
 * 2 x 2 groups: a checkerboard of single pixels would leave every group running) whose parity
 * matches the frame's (((x / 2 + y / 2 + frame) & 1) == 0), the stencil rejecting the rest
 * before they are shaded, and keeps the others from the frame before; lw_checker() puts the
 * two together. The first frame after its target is made draws everything, and marks the stencil. */
static void run_checker(struct lw_wallpaper *wp, struct pass *p, const struct frame_ctx *f, float dt) {
  glBindFramebuffer(GL_FRAMEBUFFER, p->fbo[0]);
  glViewport(0, 0, p->w, p->h);
  bool whole = p->fresh_stencil || wp->frame == 0; /* new, or started over: every cell (and the pattern again) */
  if (whole) { /* the pattern: 1 on the even cells, drawn once (the stencil outlives frames) */
    glClearStencil(0);
    glClear(GL_STENCIL_BUFFER_BIT);
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(GL_ALWAYS, 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
    glStencilMask(0xFF);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glUseProgram(wp->stencil_prog);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_STENCIL_TEST);
    p->fresh_stencil = false;
  } else {
    glEnable(GL_STENCIL_TEST);
    glStencilMask(0);
    glStencilFunc(GL_EQUAL, (wp->frame & 1) ? 0 : 1, 0xFF);
    glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
  }
  glUseProgram(p->prog);
  set_uniforms(wp, p, p->w, p->h, f, dt, 0, 0);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  glDisable(GL_STENCIL_TEST);
  glStencilMask(0xFF);
}

/* The uniforms buffer's pixels, copied into the uniform buffer the passes after it read as
 * lw_Frame: a read into a buffer object, all on the GPU (nothing waits for it) */
static void frame_uniforms(struct lw_wallpaper *wp, struct pass *p) {
  if (!wp->frame_ubo) {
    glGenBuffers(1, &wp->frame_ubo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, wp->frame_ubo);
    glBufferData(GL_PIXEL_PACK_BUFFER, LW_FRAME_VEC4S * 16, NULL, GL_DYNAMIC_COPY);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, p->fbo[p->cur]);
  glBindBuffer(GL_PIXEL_PACK_BUFFER, wp->frame_ubo);
  glReadPixels(0, 0, p->w, p->h, GL_RGBA, GL_FLOAT, 0);
  glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  glBindBufferBase(GL_UNIFORM_BUFFER, 0, wp->frame_ubo);
  if (!wp->wants_frame_cpu) return;
  int k = wp->frame_copy_next;
  wp->frame_copy_next = (k + 1) % 3;
  if (!wp->frame_copy[k]) {
    glGenBuffers(1, &wp->frame_copy[k]);
    glBindBuffer(GL_COPY_WRITE_BUFFER, wp->frame_copy[k]);
    glBufferData(GL_COPY_WRITE_BUFFER, LW_FRAME_VEC4S * 16, NULL, GL_STREAM_READ);
  }
  if (wp->frame_fence[k]) glDeleteSync(wp->frame_fence[k]); /* never read in time: overwritten */
  glBindBuffer(GL_COPY_READ_BUFFER, wp->frame_ubo);
  glBindBuffer(GL_COPY_WRITE_BUFFER, wp->frame_copy[k]);
  glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, LW_FRAME_VEC4S * 16);
  glBindBuffer(GL_COPY_READ_BUFFER, 0);
  glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
  wp->frame_fence[k] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
  wp->frame_copy_age[k] = wp->frame;
}

/* The newest copy of lw_Frame the GPU has finished, if any came in: never waits */
static void read_frame_cpu(struct lw_wallpaper *wp) {
  int best = -1;
  for (int k = 0; k < 3; k++) {
    if (!wp->frame_fence[k]) continue;
    GLenum r = glClientWaitSync(wp->frame_fence[k], 0, 0);
    if (r != GL_ALREADY_SIGNALED && r != GL_CONDITION_SATISFIED) continue;
    if (best < 0 || wp->frame_copy_age[k] > wp->frame_copy_age[best]) best = k;
  }
  if (best < 0) return;
  for (int k = 0; k < 3; k++) /* this one, and any older finished ones, are spent */
    if (wp->frame_fence[k] && wp->frame_copy_age[k] <= wp->frame_copy_age[best]) {
      glDeleteSync(wp->frame_fence[k]);
      wp->frame_fence[k] = 0;
      if (k != best) continue;
      glBindBuffer(GL_COPY_READ_BUFFER, wp->frame_copy[k]);
      void *m = glMapBufferRange(GL_COPY_READ_BUFFER, 0, LW_FRAME_VEC4S * 16, GL_MAP_READ_BIT);
      if (m) {
        memcpy(wp->frame_cpu, m, sizeof wp->frame_cpu);
        glUnmapBuffer(GL_COPY_READ_BUFFER);
        wp->frame_cpu_known = true;
      }
      glBindBuffer(GL_COPY_READ_BUFFER, 0);
    }
}

/* A scissor pass's rectangle in its target's pixels: false when it is empty (the pass sits
 * out); the whole target until a reading has come in */
static bool scissor_rect(const struct lw_wallpaper *wp, const struct pass *p, int r[4]) {
  r[0] = r[1] = 0, r[2] = p->w, r[3] = p->h;
  if (!wp->frame_cpu_known || p->unscissored) return true;
  const float *q = wp->frame_cpu[p->scissor];
  for (int i = 0; i < 4; i++)
    if (!isfinite(q[i])) return true;
  int x0 = (int)floorf(lw_clampf(q[0], 0, 1) * p->w) - 1, y0 = (int)floorf(lw_clampf(q[1], 0, 1) * p->h) - 1;
  int x1 = (int)ceilf(lw_clampf(q[2], 0, 1) * p->w) + 1, y1 = (int)ceilf(lw_clampf(q[3], 0, 1) * p->h) + 1;
  x0 = x0 < 0 ? 0 : x0, y0 = y0 < 0 ? 0 : y0, x1 = x1 > p->w ? p->w : x1, y1 = y1 > p->h ? p->h : y1;
  if (x1 <= x0 || y1 <= y0 || q[2] <= q[0] || q[3] <= q[1]) return false;
  r[0] = x0, r[1] = y0, r[2] = x1 - x0, r[3] = y1 - y0;
  return true;
}

static void run_accumulate(struct lw_wallpaper *wp, struct pass *p, const struct frame_ctx *f, float dt, const int *scis) {
  glBindFramebuffer(GL_FRAMEBUFFER, p->fbo[0]);
  glViewport(0, 0, p->w, p->h);
  if (scis) { /* only inside the rectangle: what is outside it stays */
    glEnable(GL_SCISSOR_TEST);
    glScissor(scis[0], scis[1], scis[2], scis[3]);
  }
  float fade = live(wp, p->fade);
  if (fade <= 0 || wp->frame == 0) {
    if (!scis) discard(p->fbo[0], false);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT | (p->depth ? GL_DEPTH_BUFFER_BIT : 0));
  } else {
    if (p->depth) glClear(GL_DEPTH_BUFFER_BIT);
    if (fade < 1) {
      glEnable(GL_BLEND);
      glBlendEquation(GL_FUNC_ADD);
      glBlendFunc(GL_ZERO, GL_CONSTANT_ALPHA);
      glBlendColor(0, 0, 0, powf(fade, fminf(dt, 0.25f) * 60.0f)); /* frame-rate independent */
      glUseProgram(wp->fade_prog);
      glDrawArrays(GL_TRIANGLES, 0, 3);
    }
  }
  int count = (int)live(wp, p->count);
  if (p->src_pass >= 0) {
    struct pass *src = &wp->pass[p->src_pass];
    int texels = src->w * src->h;
    count = count > 0 && count < texels ? count : texels;
  }
  glUseProgram(p->prog);
  set_uniforms(wp, p, p->w, p->h, f, dt, 0, count);
  if (p->draw != DRAW_FULLSCREEN) {
    glActiveTexture(GL_TEXTURE0 + LW_MAX_CHANNELS);
    if (p->src_pass >= 0) {
      struct pass *src = &wp->pass[p->src_pass];
      glBindTexture(GL_TEXTURE_2D, src->tex[src->cur]);
      glUniform2i(p->u_srcsize, src->w, src->h);
    } else {
      glBindTexture(GL_TEXTURE_2D, black_texture());
      glUniform2i(p->u_srcsize, 0, 0);
    }
  }
  set_blend(p->blend);
  if (p->depth) {
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
  }
  if (count > 0 || p->draw == DRAW_FULLSCREEN) glDrawArrays(draw_modes[p->draw], 0, p->draw == DRAW_FULLSCREEN ? 3 : count);
  if (p->depth) {
    glDisable(GL_DEPTH_TEST);
    discard(p->fbo[0], true); /* depth never needs to leave tile memory */
  }
  glDisable(GL_BLEND);
  if (scis) glDisable(GL_SCISSOR_TEST);
}

static void fill_monitor(struct lw_wallpaper *wp);


/* Persistent buffers: a header and the raw texels (RGBA, float or bytes). */
struct state_header {
  char magic[4];
  int w, h, kind, frame;
  float epoch;
  double saved; /* wall-clock seconds */
};

static void state_file(struct lw_wallpaper *wp, struct pass *p, char out[LW_PATH + 64]) {
  snprintf(out, LW_PATH + 64, "%s/%s.bin", wp->state, p->name);
}

static bool any_persist(struct lw_wallpaper *wp) {
  for (int i = 0; i < wp->npass - 1; i++)
    if (wp->pass[i].persist) return true;
  return false;
}

void lw_wallpaper_persist(struct lw_wallpaper *wp, const char *key) {
  if (!any_persist(wp)) return;
  char rel[160];
  snprintf(rel, sizeof rel, "%s/%s", wp->info.id, key);
  lw_dir_state(wp->state, rel);
}

static void save_state(struct lw_wallpaper *wp) {
  if (!wp->state[0] || wp->frame < 2) return;
  lw_mkdir_p(wp->state);
  for (int i = 0; i < wp->npass - 1; i++) {
    struct pass *p = &wp->pass[i];
    if (!p->persist || !p->fbo[0]) continue;
    size_t texel = p->kind ? 16 : 4, n = (size_t)p->w * p->h * texel;
    void *px = malloc(n);
    if (!px) continue;
    glBindFramebuffer(GL_FRAMEBUFFER, p->fbo[p->cur]);
    glReadPixels(0, 0, p->w, p->h, GL_RGBA, p->kind ? GL_FLOAT : GL_UNSIGNED_BYTE, px);
    struct state_header hd = {{'L', 'W', 'S', '1'}, p->w, p->h, p->kind, wp->frame, wp->epoch, (double)time(NULL)};
    char path[LW_PATH + 64], tmp[LW_PATH + 80];
    state_file(wp, p, path);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    bool ok = f && fwrite(&hd, sizeof hd, 1, f) == 1 && fwrite(px, n, 1, f) == 1;
    if (f) ok = fclose(f) == 0 && ok;
    if (ok) rename(tmp, path);
    else unlink(tmp);
    free(px);
    lw_dbg("%s: saved %s (%dx%d, frame %d)%s", wp->info.id, p->name, p->w, p->h, wp->frame, ok ? "" : " FAILED");
  }
  wp->last_save = lw_now();
}

static void forget_state(struct lw_wallpaper *wp) {
  if (!wp->state[0]) return;
  char path[LW_PATH + 64];
  for (int i = 0; i < wp->npass - 1; i++)
    if (wp->pass[i].persist) {
      state_file(wp, &wp->pass[i], path);
      unlink(path);
    }
}

/* After targets are (re)created: load what was saved, if it still fits. */
static void restore_state(struct lw_wallpaper *wp) {
  int frame = 0;
  for (int i = 0; i < wp->npass - 1; i++) {
    struct pass *p = &wp->pass[i];
    if (!p->persist || !p->fresh) continue;
    char path[LW_PATH + 64];
    state_file(wp, p, path);
    size_t len;
    char *data = lw_read_file(path, &len);
    if (!data) continue;
    struct state_header hd;
    size_t texel = p->kind ? 16 : 4, n = (size_t)p->w * p->h * texel;
    memcpy(&hd, data, len >= sizeof hd ? sizeof hd : 0);
    if (len == sizeof hd + n && !memcmp(hd.magic, "LWS1", 4) && hd.w == p->w && hd.h == p->h && hd.kind == p->kind) {
      /* repack RGBA into the texture's own component count */
      const char *fn = formats[p->format].name;
      int comps = !strcmp(fn, "r11g11b10f")              ? 3
                  : fn[1] == 'g' && fn[2] == 'b'          ? 4
                  : fn[1] == 'g'                          ? 2
                                                          : 1;
      size_t cs = p->kind ? 4 : 1;
      char *src = data + sizeof hd;
      for (size_t k = 0, m = (size_t)p->w * p->h; k < m; k++) memmove(src + k * cs * comps, src + k * cs * 4, cs * comps);
      GLenum fmt = comps == 4 ? GL_RGBA : comps == 3 ? GL_RGB : comps == 2 ? GL_RG : GL_RED;
      glActiveTexture(GL_TEXTURE0 + SCRATCH_UNIT);
      glBindTexture(GL_TEXTURE_2D, p->tex[p->cur]);
      glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, p->w, p->h, fmt, p->kind ? GL_FLOAT : GL_UNSIGNED_BYTE, src);
      glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
      if (p->mipmap) glGenerateMipmap(GL_TEXTURE_2D);
      if (hd.frame > frame) frame = hd.frame;
      wp->epoch = hd.epoch;
      wp->away = (float)fmax(0, (double)time(NULL) - hd.saved);
      lw_dbg("%s: restored %s (frame %d, away %.0fs)", wp->info.id, p->name, hd.frame, wp->away);
    }
    free(data);
  }
  if (frame) wp->frame = frame; /* past the seeding frames: shaders keep what was restored */
  for (int i = 0; i < wp->npass - 1; i++) wp->pass[i].fresh = false;
  wp->last_save = lw_now();
}

/* bench --passes: a timer query around each pass, waited for at once (only ever offscreen,
 * where stalling costs nothing that matters) */
#ifndef GL_TIME_ELAPSED_EXT
#define GL_TIME_ELAPSED_EXT 0x88BF
#endif
static void prof_begin(struct lw_wallpaper *wp, int i) {
  if (!wp->prof_q[i]) glGenQueries(1, &wp->prof_q[i]);
  glBeginQuery(GL_TIME_ELAPSED_EXT, wp->prof_q[i]);
}
static void prof_end(struct lw_wallpaper *wp, int i) {
  glEndQuery(GL_TIME_ELAPSED_EXT);
  GLuint ns = 0;
  glGetQueryObjectuiv(wp->prof_q[i], GL_QUERY_RESULT, &ns);
  wp->prof_ns[i] += ns;
  wp->prof_runs[i]++;
  if (i == wp->npass - 1 && wp->redraw_full) wp->prof_whole_ns += ns, wp->prof_whole++;
}

bool lw_wallpaper_profile(struct lw_wallpaper *wp, bool on) {
  if (on && !lw_gl_has_ext("GL_EXT_disjoint_timer_query")) return false;
  wp->profile = on;
  memset(wp->prof_ns, 0, sizeof wp->prof_ns);
  memset(wp->prof_runs, 0, sizeof wp->prof_runs);
  wp->prof_frames = wp->prof_whole = 0;
  wp->prof_whole_ns = 0;
  return true;
}

void lw_wallpaper_profile_report(struct lw_wallpaper *wp, FILE *out) {
  if (!wp->prof_frames) return;
  double total = 0;
  for (int i = 0; i < wp->npass; i++) total += wp->prof_ns[i];
  fprintf(out, "%-12s %9s %7s %9s\n", "pass", "ms/frame", "share", "ms/run");
  for (int i = 0; i < wp->npass; i++) {
    double per = wp->prof_ns[i] / 1e6 / wp->prof_frames;
    fprintf(out, "%-12s %9.4f %6.1f%% %9.4f  (%d of %d frames)\n", wp->pass[i].name, per, total > 0 ? wp->prof_ns[i] / total * 100 : 0,
            wp->prof_runs[i] ? wp->prof_ns[i] / 1e6 / wp->prof_runs[i] : 0, wp->prof_runs[i], wp->prof_frames);
  }
  fprintf(out, "%-12s %9.4f\n", "total", total / 1e6 / wp->prof_frames);
  int part = wp->prof_runs[wp->npass - 1] - wp->prof_whole;
  if (wp->prof_whole && part > 0) /* the picture drawn whole, and only where it changed */
    fprintf(out, "image drawn whole on %d frames, %.4f ms each; only where it changed on %d, %.4f ms each\n", wp->prof_whole,
            wp->prof_whole_ns / 1e6 / wp->prof_whole, part, (wp->prof_ns[wp->npass - 1] - wp->prof_whole_ns) / 1e6 / part);
}

/* ---------- partial redraws ----------
 * A wallpaper that says what of its picture changes (the image's `damage`, and each pass's)
 * is drawn only there: the swap chain's buffer still holds a frame `age` frames old, so what
 * changed since then is drawn again (scissored; the rest is never touched, so a tiled GPU
 * neither loads nor stores it), and the compositor is told what changed. Boxes: x0, y0, x1,
 * y1 in the target's GL pixels. */
static bool box_empty(const int b[4]) { return b[2] <= b[0] || b[3] <= b[1]; }
static long box_area(const int b[4]) { return box_empty(b) ? 0 : (long)(b[2] - b[0]) * (b[3] - b[1]); }
static void box_add(int b[4], const int a[4]) {
  if (box_empty(a)) return;
  if (box_empty(b)) { memcpy(b, a, 4 * sizeof *b); return; }
  b[0] = a[0] < b[0] ? a[0] : b[0], b[1] = a[1] < b[1] ? a[1] : b[1];
  b[2] = a[2] > b[2] ? a[2] : b[2], b[3] = a[3] > b[3] ? a[3] : b[3];
}
/* box c, where it runs into box b across all of its width (or height): only what is outside b */
static void box_trim(int c[4], const int b[4]) {
  if (c[0] >= b[0] && c[2] <= b[2]) {
    if (c[1] >= b[1] && c[1] < b[3]) c[1] = b[3];
    if (c[3] <= b[3] && c[3] > b[1]) c[3] = b[1];
  }
  if (c[1] >= b[1] && c[3] <= b[3]) {
    if (c[0] >= b[0] && c[0] < b[2]) c[0] = b[2];
    if (c[2] <= b[2] && c[2] > b[0]) c[2] = b[0];
  }
}
/* no part of a region drawn twice where a box can be cut down to what the others miss */
static void rg_trim(struct region *r) {
  for (int i = 0; i < r->n; i++)
    for (int j = 0; j < r->n; j++)
      if (i != j && !box_empty(r->b[j])) box_trim(r->b[i], r->b[j]);
  for (int i = 0; i < r->n;)
    if (box_empty(r->b[i])) memcpy(r->b[i], r->b[--r->n], sizeof r->b[i]);
    else i++;
}
/* a box into a region: one box with any it overlaps or nearly does (the two in one box a
 * quarter bigger at most), else apart; past RG_BOXES, into the one that grows least */
static void rg_add(struct region *r, const int a[4]) {
  if (box_empty(a)) return;
  int c[4];
  memcpy(c, a, sizeof c);
  for (bool merged = true; merged;) {
    merged = false;
    for (int i = 0; i < r->n; i++) {
      int u[4];
      memcpy(u, r->b[i], sizeof u);
      box_add(u, c);
      if (box_area(u) * 4 <= (box_area(r->b[i]) + box_area(c)) * 5) {
        memcpy(c, u, sizeof c);
        memcpy(r->b[i], r->b[--r->n], sizeof r->b[i]);
        merged = true;
        break;
      }
    }
  }
  if (r->n < RG_BOXES) {
    memcpy(r->b[r->n++], c, sizeof c);
    rg_trim(r);
    return;
  }
  int best = 0;
  long grow = -1;
  for (int i = 0; i < r->n; i++) {
    int u[4];
    memcpy(u, r->b[i], sizeof u);
    box_add(u, c);
    long g = box_area(u) - box_area(r->b[i]);
    if (grow < 0 || g < grow) grow = g, best = i;
  }
  box_add(r->b[best], c);
}
/* rectangle i of lw_Frame (uv: lo.xy, hi.xy), a pixel or two bigger, in the target's pixels;
 * false while no reading has come in */
static bool frame_box(const struct lw_wallpaper *wp, int i, int out[4]) {
  if (!wp->frame_cpu_known) return false;
  const float *q = wp->frame_cpu[i];
  for (int k = 0; k < 4; k++)
    if (!isfinite(q[k])) return false;
  int W = wp->target_w, H = wp->target_h;
  out[0] = (int)floorf(lw_clampf(q[0], 0, 1) * W) - 2, out[1] = (int)floorf(lw_clampf(q[1], 0, 1) * H) - 2;
  out[2] = (int)ceilf(lw_clampf(q[2], 0, 1) * W) + 2, out[3] = (int)ceilf(lw_clampf(q[3], 0, 1) * H) + 2;
  out[0] = out[0] < 0 ? 0 : out[0], out[1] = out[1] < 0 ? 0 : out[1];
  out[2] = out[2] > W ? W : out[2], out[3] = out[3] > H ? H : out[3];
  if (q[2] <= q[0] || q[3] <= q[1]) out[0] = out[1] = out[2] = out[3] = 0;
  return true;
}
/* What changed with pass p, which just ran (drawn: the part of its target it drew, in its
 * pixels, or NULL): its damage rectangle (only the part drawn, for a scissor pass) and, when
 * that rectangle moved, where it was */
static void add_damage(struct lw_wallpaper *wp, struct pass *p, const int *drawn) {
  if (p->damage == DMG_NONE) return;
  int cur[4];
  if (p->damage == DMG_ALL || !frame_box(wp, p->damage, cur)) {
    wp->frame_full = true;
    return;
  }
  int b[4] = {0, 0, 0, 0};
  if (drawn && p->damage == p->scissor && p->w > 0 && p->h > 0) { /* the part drawn, onto the picture */
    float sx = (float)wp->target_w / p->w, sy = (float)wp->target_h / p->h;
    b[0] = (int)floorf(drawn[0] * sx) - 1, b[1] = (int)floorf(drawn[1] * sy) - 1;
    b[2] = (int)ceilf((drawn[0] + drawn[2]) * sx) + 1, b[3] = (int)ceilf((drawn[1] + drawn[3]) * sy) + 1;
    b[0] = b[0] < 0 ? 0 : b[0], b[1] = b[1] < 0 ? 0 : b[1];
    b[2] = b[2] > wp->target_w ? wp->target_w : b[2], b[3] = b[3] > wp->target_h ? wp->target_h : b[3];
  } else {
    memcpy(b, cur, sizeof b);
  }
  rg_add(&wp->frame_rg, b);
  if (p->last[2] >= 0 && memcmp(p->last, cur, sizeof cur)) rg_add(&wp->frame_rg, p->last);
  memcpy(p->last, cur, sizeof cur);
}
/* What to draw this frame: what changed, and what changed in the frames since the target
 * last held this buffer */
static bool rg_hits(const struct region *g, const int b[4]) {
  for (int i = 0; i < g->n; i++) {
    const int *a = g->b[i];
    if (a[0] < b[2] && b[0] < a[2] && a[1] < b[3] && b[1] < a[3]) return true;
  }
  return false;
}

static void plan_redraw(struct lw_wallpaper *wp, const struct lw_view *v) {
  int age = v->age;
  for (int k = 0; k < 2; k++) {
    const int *x = v->extra[k];
    if (wp->frame_full || x[2] <= 0 || x[3] <= 0) continue;
    int e[4] = {x[0], x[1], x[0] + x[2], x[1] + x[3]};
    rg_add(&wp->frame_rg, e);
  }
  /* what is drawn over the picture (the bar's glass) changes when what is under it does: all
   * of it then (it bends what is under it) */
  const int *c = v->cover;
  int cb[4] = {c[0], c[1], c[0] + c[2], c[1] + c[3]};
  bool cover = c[2] > 0 && c[3] > 0;
  if (cover && !wp->frame_full && rg_hits(&wp->frame_rg, cb)) rg_add(&wp->frame_rg, cb);
  wp->redraw_full = wp->frame_full || age <= 0 || age > 4;
  wp->redraw_rg = wp->frame_rg;
  for (int k = 0; !wp->redraw_full && k < age - 1; k++) {
    if (wp->hist_full[k]) wp->redraw_full = true;
    else for (int i = 0; i < wp->hist_rg[k].n; i++) rg_add(&wp->redraw_rg, wp->hist_rg[k].b[i]);
  }
  /* drawn again wherever any of it is redrawn (else it would blend over itself): all of it */
  wp->cover_drawn = wp->redraw_full || (cover && rg_hits(&wp->redraw_rg, cb));
  if (cover && wp->cover_drawn && !wp->redraw_full) rg_add(&wp->redraw_rg, cb);
  for (int k = 3; k > 0; k--) {
    wp->hist_rg[k] = wp->hist_rg[k - 1];
    wp->hist_full[k] = wp->hist_full[k - 1];
  }
  wp->hist_rg[0] = wp->frame_rg;
  wp->hist_full[0] = wp->frame_full;
}

/* a region's boxes as x, y, w, h: how many (-1: all of it) */
static int rg_out(const struct region *g, bool full, int r[][4], int max) {
  if (full) return -1;
  int n = 0;
  for (int i = 0; i < g->n && n < max; i++, n++)
    r[n][0] = g->b[i][0], r[n][1] = g->b[i][1], r[n][2] = g->b[i][2] - g->b[i][0], r[n][3] = g->b[i][3] - g->b[i][1];
  return n;
}
int lw_wallpaper_damage(struct lw_wallpaper *wp, int r[][4], int max) { return rg_out(&wp->frame_rg, wp->frame_full, r, max); }
bool lw_wallpaper_cover_drawn(struct lw_wallpaper *wp) { return wp->cover_drawn; }
int lw_wallpaper_redrawn(struct lw_wallpaper *wp, int r[][4], int max) { return rg_out(&wp->redraw_rg, wp->redraw_full, r, max); }

void lw_wallpaper_render(struct lw_wallpaper *wp, GLuint target_fbo, int w, int h, int base_w, int base_h,
                         const struct lw_view *view, struct lw_sys *sys) {
  struct tm tm;
  double dsecs;
  lw_local_time(&tm, &dsecs);
  float secs = (float)dsecs;
  struct frame_ctx f = {view, sys, {tm.tm_year + 1900.0f, (float)tm.tm_mon, (float)tm.tm_mday, secs}, secs / 3600.0f,
                        {0, 1e4f, 0, 0}, {(float)w, (float)h}};
  float amount = lw_wallpaper_sound(wp);
  if (amount > 0 || wp->info.audio) {
    float a = amount > 0 ? amount : 1;
    f.sound[0] = sys->sound_energy * a;
    f.sound[1] = sys->kick_time > 0 ? (float)(lw_now() - sys->kick_time) : 1e4f;
    f.sound[2] = sys->kick_strength * a;
    f.sound[3] = (float)sys->kicks;
  }
  if (wp->fill.prog) { /* the reverse signal builds up over `ramp` seconds and falls four times as fast */
    float step = (float)fmin(view->dt, 0.25) / wp->fill.ramp; /* a linear ramp over `ramp` seconds */
    wp->fill.rev_s = lw_clampf(wp->fill.rev_s + (wp->fill.reversing ? step : -step * 4), 0, 1);
  }

  lw_sun_tick();
  if (wp->specialize && wp->hears != listens(wp)) wp->respecialize = true; /* the Sound setting changed */
  /* what changes this frame: all of it unless the wallpaper says, and whenever the picture
   * itself is new (a new size, a rebuild, a first frame, a setting just changed) */
  if (wp->respecialize && !wp->building) respecialize(wp); /* (on the builder's thread: rebuilt comes later) */
  if (wp->nold > 0 && view->time >= wp->old_at) lw_builder_discard(&wp->old[--wp->nold], 1);
  bool rebuilt = wp->rebuilt;
  wp->rebuilt = false;
  wp->frame_rg.n = 0;
  wp->cover_drawn = true; /* (drawn whole, unless plan_redraw says otherwise) */
  wp->frame_full = view->full || rebuilt || wp->frame == 0 || w != wp->target_w || h != wp->target_h ||
                   view->time - wp->touched < 0.5;
  wp->target_w = w, wp->target_h = h;
  if (wp->wants_frame_cpu) read_frame_cpu(wp);
  glDisable(GL_BLEND);
  glActiveTexture(GL_TEXTURE0 + NOISE_UNIT);
  glBindTexture(GL_TEXTURE_2D, noise_texture());
  if (wp->frame_ubo) glBindBufferBase(GL_UNIFORM_BUFFER, 0, wp->frame_ubo);
  bool fresh = false;
  for (int i = 0; i < wp->npass - 1; i++) {
    ensure_targets(wp, &wp->pass[i], base_w, base_h);
    fresh |= wp->pass[i].fresh;
  }
  if (fresh) {
    wp->frame_full = true;
    if (wp->state[0]) restore_state(wp);
    else for (int i = 0; i < wp->npass - 1; i++) wp->pass[i].fresh = false;
  }
  for (int i = 0; i < wp->npass - 1; i++) {
    struct pass *p = &wp->pass[i];
    /* every = N: update this pass on every Nth frame only (slow fields, costly sims); with
     * active_after, on every frame for active_for seconds after one of its events */
    int every = (int)lw_clampf(live(wp, p->every), 1, 120);
    if (every > 1 && wp->every_fps > 0 && view->fps > wp->every_fps * 1.25f)
      every = (int)lw_clampf(roundf(every * view->fps / wp->every_fps), 1, 240);
    if (p->hz > 0 && view->fps > p->hz * 1.25f && every < (int)roundf(view->fps / p->hz)) every = (int)roundf(view->fps / p->hz);
    if (every > 1 && p->events && since_event(p, view, &f) <= live(wp, p->active_for) + 0.25) every = 1;
    /* a setting changed: show it at once (a sliced field goes on a band at a time: all of it at
     * once is what slices are there to avoid; it has it within one round) */
    if (every > 1 && !p->slices && view->time - wp->touched < 0.5) every = 1;
    if (every > 1 && p->moved >= 0 && wp->frame_cpu_known) { /* what it draws moved: at once */
      const float *q = wp->frame_cpu[p->moved];
      for (int k = 0; k < 4 && every > 1; k++)
        if (!p->moved_known || !(fabsf(q[k] - p->moved_at[k]) < 0.75f)) every = 1;
    }
    /* slices: a band at a time, its N bands in turn, one at the pace of every_fps (faster frame
     * rates skip frames between bands rather than draw thinner ones: as many batches a second) */
    int bands = 0, band = 0;
    if (p->slices && wp->frame > 0 && every > 1 && !p->unrun) {
      int stride = every > p->slices ? (int)roundf((float)every / p->slices) : 1, f = wp->frame + p->phase;
      if (f % stride) continue;
      bands = p->slices, band = (f / stride) % bands;
    } else if (wp->frame > 0 && every > 1 && !p->unrun && (wp->frame + p->phase) % every)
      continue;
    /* passes that sit out: ruled out by the settings, or idle between events */
    if (!p->unrun && wp->frame > 0 && !pass_active(wp, p, view, &f)) continue;
    bool whole = p->unrun || wp->frame == 0; /* a new target: all of it, whatever its scissor */
    p->unrun = false;
    if (wp->profile) prof_begin(wp, i);
    float dt = p->last_time >= 0 ? (float)(view->time - p->last_time) : (float)view->dt;
    p->last_time = view->time;
    if (p->accumulate) {
      int scis[4];
      bool scissored = p->scissor >= 0 && !whole;
      if (scissored && !scissor_rect(wp, p, scis)) { /* nothing of it on screen: sits out */
        if (wp->profile) prof_end(wp, i);
        add_damage(wp, p, NULL); /* (where it was, if it moved away) */
        continue;
      }
      /* slow: the top of its rectangle every other time, the rest each time; interlaced (drawn
       * 45 times a second or more): the rest in bands, one a frame from the bottom up, as many as
       * keep each band drawn 60 times a second at least (two up to 150 fps, four at 240); the
       * slow top goes with the last band every other round */
      if (scissored && wp->frame > 2 && (p->slow > 0 || (p->interlace && view->fps >= 45))) {
        int n = p->interlace && view->fps >= 45 ? (int)lw_clampf(floorf(view->fps / 60), 2, 4) : 1;
        int f = wp->frame, k = f % n, round = f / n;
        int y0 = scis[1], top = scis[1] + scis[3], cut = y0 + (int)((1 - p->slow) * scis[3]); /* where the slow top starts */
        int a = y0 + (cut - y0) * k / n, b = y0 + (cut - y0) * (k + 1) / n;
        if (p->slow > 0 && k == n - 1 && (round & 1)) b = top;
        scis[1] = a, scis[3] = b - a;
        if (scis[3] <= 0) {
          if (wp->profile) prof_end(wp, i);
          continue;
        }
      }
      run_accumulate(wp, p, &f, dt, scissored ? scis : NULL);
      add_damage(wp, p, scissored ? scis : NULL);
    } else if (p->checker) {
      run_checker(wp, p, &f, dt);
      add_damage(wp, p, NULL);
    } else if (bands) { /* in place: this frame's band */
      int y0 = band * p->h / bands, y1 = (band + 1) * p->h / bands;
      glUseProgram(p->prog);
      glViewport(0, 0, p->w, p->h);
      glBindFramebuffer(GL_FRAMEBUFFER, p->fbo[p->cur]);
      glEnable(GL_SCISSOR_TEST);
      glScissor(0, y0, p->w, y1 - y0);
      set_uniforms(wp, p, p->w, p->h, &f, dt, 0, 0);
      if (y1 > y0) glDrawArrays(GL_TRIANGLES, 0, 3);
      glDisable(GL_SCISSOR_TEST);
      add_damage(wp, p, NULL);
    } else {
      int iters = (int)lw_clampf(live(wp, p->iterations), 1, 128);
      glUseProgram(p->prog);
      glViewport(0, 0, p->w, p->h);
      for (int k = 0; k < iters; k++) {
        glBindFramebuffer(GL_FRAMEBUFFER, p->fbo[1 - p->cur]);
        discard(p->fbo[1 - p->cur], false);
        set_uniforms(wp, p, p->w, p->h, &f, dt, k, 0);
        glDrawArrays(GL_TRIANGLES, 0, 3);
        p->cur = 1 - p->cur;
      }
      add_damage(wp, p, NULL);
    }
    if (p->mipmap) {
      glActiveTexture(GL_TEXTURE0 + SCRATCH_UNIT);
      glBindTexture(GL_TEXTURE_2D, p->tex[p->cur]);
      glGenerateMipmap(GL_TEXTURE_2D);
    }
    if (i == wp->uniforms_pass && p->kind > 0) frame_uniforms(wp, p);
    if (p->moved >= 0 && wp->frame_cpu_known) {
      memcpy(p->moved_at, wp->frame_cpu[p->moved], sizeof p->moved_at);
      p->moved_known = true;
    }
    if (wp->profile) prof_end(wp, i);
  }
  struct pass *img = &wp->pass[wp->npass - 1];
  add_damage(wp, img, NULL); /* what the picture itself changes (its own `damage`: all of it unless said) */
  plan_redraw(wp, view);
  static int trace = -1; /* KINETIC_DAMAGE_DEBUG=1: what each frame changed and drew */
  if (trace < 0) trace = getenv("KINETIC_DAMAGE_DEBUG") != NULL;
  if (trace)
  {
    fprintf(stderr, "damage: frame %d, age %d, changed", wp->frame, view->age);
    if (wp->frame_full) fprintf(stderr, " all");
    for (int i = 0; !wp->frame_full && i < wp->frame_rg.n; i++)
      fprintf(stderr, " %d,%d-%d,%d", wp->frame_rg.b[i][0], wp->frame_rg.b[i][1], wp->frame_rg.b[i][2], wp->frame_rg.b[i][3]);
    fprintf(stderr, ", drawn");
    if (wp->redraw_full) fprintf(stderr, " all");
    for (int i = 0; !wp->redraw_full && i < wp->redraw_rg.n; i++)
      fprintf(stderr, " %d,%d-%d,%d", wp->redraw_rg.b[i][0], wp->redraw_rg.b[i][1], wp->redraw_rg.b[i][2], wp->redraw_rg.b[i][3]);
    fprintf(stderr, "\n");
  }
  if (wp->profile) prof_begin(wp, wp->npass - 1);
  glBindFramebuffer(GL_FRAMEBUFFER, target_fbo);
  glViewport(0, 0, w, h);
  if (wp->redraw_full) discard(target_fbo, false);
  if (wp->redraw_full || wp->redraw_rg.n > 0) {
    glUseProgram(img->prog);
    set_uniforms(wp, img, w, h, &f, (float)view->dt, 0, 0);
    if (wp->redraw_full) glDrawArrays(GL_TRIANGLES, 0, 3);
    /* else only there, box by box: the rest of the target holds it already */
    static const GLenum fb_color[] = {GL_COLOR_ATTACHMENT0}, def_color[] = {GL_COLOR};
    for (int i = 0; !wp->redraw_full && i < wp->redraw_rg.n; i++) {
      const int *b = wp->redraw_rg.b[i];
      glInvalidateSubFramebuffer(GL_FRAMEBUFFER, 1, target_fbo ? fb_color : def_color, b[0], b[1], b[2] - b[0], b[3] - b[1]);
      glEnable(GL_SCISSOR_TEST);
      glScissor(b[0], b[1], b[2] - b[0], b[3] - b[1]);
      glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glDisable(GL_SCISSOR_TEST);
  }
  if (wp->profile) {
    prof_end(wp, wp->npass - 1);
    wp->prof_frames++;
  }
  if (wp->frame == 0) wp->fill.start = wp->fill.peak_time = view->time;
  wp->frame++;
  wp->clock = view->time;
  if (wp->fill.prog) fill_monitor(wp);
  if (wp->state[0] && lw_now() - wp->last_save > 300) save_state(wp); /* every five minutes */
  if (wp->away > 0 && wp->frame > 1) wp->away = 0;
}

float lw_wallpaper_coverage(struct lw_wallpaper *wp) { return wp->fill.prog ? wp->fill.coverage : -1; }

float lw_wallpaper_sound(struct lw_wallpaper *wp) {
  int i = wp->sound_param;
  if (i < 0) return 0;
  int mode = (int)wp->info.params[i].value[0]; /* global, off, on */
  bool on = mode == 2 || (mode == 0 && E.cfg.sound_react);
  return on ? E.cfg.sound_strength : 0;
}

void lw_wallpaper_restart(struct lw_wallpaper *wp) {
  forget_state(wp);
  wp->epoch += 1;
  wp->frame = 0;
  wp->fill.reversing = false;
  wp->fill.rev_s = 0;
  wp->fill.measured = 0;
  wp->fill.peak = 0;
  wp->fill.peak_time = wp->fill.start = wp->clock;
}

/* A random starting epoch: every load is a fresh roll (maps, seeds, soups), while
 * thumbnails and benchmarks, which never call this, stay deterministic. */
void lw_wallpaper_shuffle(struct lw_wallpaper *wp) {
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  unsigned x = (unsigned)ts.tv_nsec ^ (unsigned)ts.tv_sec * 2654435761u ^ (unsigned)getpid() * 40503u;
  x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15;
  wp->epoch = (float)(1 + x % 9999);
}

float lw_wallpaper_epoch(struct lw_wallpaper *wp) { return wp->epoch; }
void lw_wallpaper_set_epoch(struct lw_wallpaper *wp, float e) { wp->epoch = e; }

void lw_wallpaper_request_restart(struct lw_wallpaper *wp) { wp->fill.reset_pending = true; }

bool lw_wallpaper_take_reset(struct lw_wallpaper *wp) {
  bool r = wp->fill.reset_pending;
  wp->fill.reset_pending = false;
  return r;
}

/* Decide what to do with a fresh coverage reading. The screen counts as full
 * when coverage passes `full`, or when it has stopped spreading for `settle`
 * seconds while covering at least `settle_min` (a grown pattern rarely covers
 * every pixel: a finished coral is about a fifth of them). */
static void fill_act(struct lw_wallpaper *wp) {
  int mode = wp->fill.param >= 0 ? (int)wp->info.params[wp->fill.param].value[0] : 1; /* continue, restart, reverse */
  float c = wp->fill.coverage;
  double now = wp->clock; /* the wallpaper's clock: pauses and speed settings apply */
  if (wp->fill.measured++ == 0 || c > wp->fill.peak + 0.01f) wp->fill.peak = fmaxf(c, wp->fill.peak), wp->fill.peak_time = now;
  if (mode != 2) wp->fill.reversing = false;
  if (mode == 0 || now - wp->fill.start < wp->fill.grace) return; /* let a fresh start settle first */
  bool settled = wp->fill.settle > 0 && c >= wp->fill.settle_min && now - wp->fill.peak_time > wp->fill.settle;
  bool full = c >= wp->fill.full || settled;
  bool empty = wp->fill.empty > 0 && c <= wp->fill.empty && (wp->fill.measured > 4 || wp->fill.reversing);
  if (mode == 2 && !empty) {
    if (!wp->fill.reversing && full) {
      wp->fill.reversing = true;
      wp->fill.rev_since = now;
      wp->fill.rev_from = c;
      lw_dbg("%s: %.0f%% %s, running back", wp->info.id, c * 100, settled ? "and settled" : "full");
    } else if (wp->fill.reversing && c <= wp->fill.rev_from * wp->fill.low) {
      wp->fill.reversing = false;
      wp->fill.peak = c, wp->fill.peak_time = now; /* a new growth phase */
      lw_dbg("%s: down to %.0f%%, growing again", wp->info.id, c * 100);
    } else if (wp->fill.reversing && now - wp->fill.rev_since > 90) {
      wp->fill.reset_pending = true; /* it is not clearing: start over instead */
    }
    return;
  }
  if (full || empty) {
    lw_dbg("%s: %.0f%% %s, restarting", wp->info.id, c * 100, empty ? "(died out)" : "full");
    wp->fill.reset_pending = true;
  }
}

static void fill_monitor(struct lw_wallpaper *wp) {
  if (wp->fill.fence) { /* collect the last measurement, if the GPU has finished it */
    /* no flush: the frame that made the fence has been swapped (or finished) since, and a
     * flush here would cut this frame's work in two on a tiled GPU */
    if (glClientWaitSync(wp->fill.fence, 0, 0) == GL_TIMEOUT_EXPIRED) return;
    glDeleteSync(wp->fill.fence);
    wp->fill.fence = 0;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, wp->fill.pbo);
    const uint8_t *px = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, 32 * 32 * 4, GL_MAP_READ_BIT);
    if (px) {
      unsigned filled = 0, valid = 0;
      for (int i = 0; i < 32 * 32; i++) filled += px[i * 4], valid += px[i * 4 + 1];
      wp->fill.coverage = valid ? (float)filled / (float)valid : 0;
      glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
      glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
      lw_dbg("%s: coverage %.3f (frame %d, rev %.2f)", wp->info.id, wp->fill.coverage, wp->frame, wp->fill.rev_s);
      if (wp->frame > 30) fill_act(wp);
    } else {
      glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    }
    return;
  }
  if (wp->frame % 30) return; /* about once a second */
  struct pass *src = &wp->pass[wp->fill.pass];
  glBindFramebuffer(GL_FRAMEBUFFER, wp->fill.fbo);
  glViewport(0, 0, 32, 32);
  glUseProgram(wp->fill.prog);
  float mask[4] = {0}, vmask[4] = {0};
  mask[wp->fill.channel] = 1;
  if (wp->fill.valid >= 0) vmask[wp->fill.valid] = 1;
  glUniform4fv(wp->fill.u_mask, 1, mask);
  glUniform4fv(wp->fill.u_vmask, 1, vmask);
  glUniform1f(wp->fill.u_above, wp->fill.above);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, src->tex[src->cur]);
  glDrawArrays(GL_TRIANGLES, 0, 3);
  glBindBuffer(GL_PIXEL_PACK_BUFFER, wp->fill.pbo);
  glReadPixels(0, 0, 32, 32, GL_RGBA, GL_UNSIGNED_BYTE, 0);
  glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
  wp->fill.fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
}
