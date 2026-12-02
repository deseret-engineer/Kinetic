/* Context renewal: the engine moves to a fresh GL context that shares the old
 * one's objects whenever the driver's memory has grown (wayland.c, renew_context).
 * A wallpaper must not notice: a run renewed halfway has to end on exactly the
 * picture of a run that was not. Covers ping-pong buffers, accumulating and depth
 * passes, mipmapped buffers, the fill monitor and the bar glass.
 * And specializing (specialize = true): settings changed halfway, which rebuilds the
 * programs in place, end on exactly the picture of a run that had them from the start
 * (and not on the picture of a run that never changed them).
 * And partial redraws (a wallpaper that says what of its picture changes, `damage`): drawn
 * only there, onto two targets taken in turn (a swap chain's: each holds the frame before
 * last), a run ends on the picture of a run drawn whole every frame, through a workspace
 * switch and its transition, at 60 fps (the sea interlaced).
 * Build and run: tests/run.sh (offscreen, on the GPU) */
#include "../modules/wall/src/lw.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

#define W 480
#define H 300
#define FRAMES 120

static void renew(struct lw_wallpaper *wp, GLuint *fbo, GLuint tex) {
  EGLDisplay d = eglGetCurrentDisplay();
  EGLContext old = eglGetCurrentContext();
  const EGLint attrs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
  lw_wallpaper_leave_context(wp);
  lw_lens_leave_context();
  glDeleteFramebuffers(1, fbo);
  EGLContext fresh = eglCreateContext(d, EGL_NO_CONFIG_KHR, old, attrs);
  if (fresh == EGL_NO_CONTEXT || !eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, fresh)) {
    fprintf(stderr, "context test: no shared context (EGL error 0x%x)\n", eglGetError());
    exit(1);
  }
  eglDestroyContext(d, old);
  lw_wallpaper_join_context(wp);
  glGenFramebuffers(1, fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, *fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
}

/* Settings for the specializing test: set before the first frame, at `at`, or never (-1) */
static const char *spec_set[][2] = {{"effect", "dots"}, {"dotGrid", "hex"}, {"transition", "cubes"}, {"workspaceLights", "false"}};
static int spec_at = -2; /* -2: not this test */

/* A setting moved and moved back: the wallpaper runs every pass at full rate for a moment after
 * any change, so the run that had its settings from the start is touched at the same frame too */
static void touch_now(struct lw_wallpaper *wp) {
  lw_wallpaper_set_param(wp, "stars", "0.5");
  lw_wallpaper_set_param(wp, "stars", "0.8");
}

static void specialize_now(struct lw_wallpaper *wp) {
  for (size_t k = 0; k < sizeof spec_set / sizeof spec_set[0]; k++)
    if (!lw_wallpaper_set_param(wp, spec_set[k][0], spec_set[k][1])) {
      fprintf(stderr, "context test: no setting %s\n", spec_set[k][0]);
      exit(1);
    }
}

/* FRAMES frames of `id`, renewed after half of them or not; the last frame's pixels */
static uint8_t *run(const char *id, bool renewed) {
  char err[2048];
  struct lw_wallpaper *wp = lw_wallpaper_load(id, err, sizeof err);
  if (!wp) {
    fprintf(stderr, "context test: %s: %s\n", id, err);
    exit(1);
  }
  lw_wallpaper_set_param(wp, "sun", "1"); /* terrain's sun follows the clock otherwise */
  lw_wallpaper_set_param(wp, "timeMode", "set"); /* omarchy's too */
  if (spec_at == 0) specialize_now(wp);
  GLuint tex, fbo;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
  struct lw_view v = {0};
  v.workspace[0] = v.workspace[2] = 1;
  v.workspace[1] = v.pointer[3] = 1e4f;
  for (int i = 0; i < FRAMES; i++) {
    if (renewed && i == FRAMES / 2) renew(wp, &fbo, tex);
    if (spec_at > 0 && i == spec_at) specialize_now(wp);
    if (spec_at >= 0 && i == FRAMES / 2) touch_now(wp);
    v.time += 1 / 30.0;
    v.dt = 1 / 30.0;
    lw_wallpaper_render(wp, fbo, W, H, W, H, &v, &E.sys);
    lw_lens_draw_offscreen(fbo, W, H);
    if (i % 8 == 0) glFinish(); /* lets the fill monitor read back, as swaps do */
  }
  uint8_t *px = malloc((size_t)W * H * 4);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px);
  GLenum glerr = glGetError();
  if (glerr) {
    fprintf(stderr, "context test: %s%s raised GL error 0x%x\n", id, renewed ? " (renewed)" : "", glerr);
    exit(1);
  }
  lw_wallpaper_free(wp);
  glDeleteFramebuffers(1, &fbo);
  glDeleteTextures(1, &tex);
  return px;
}

/* FRAMES frames of omarchy at 60 fps onto two targets in turn: drawn only where it changed
 * (partial), or whole; a workspace switch halfway. The last frame's pixels. */
static int partial_frames;
/* omarchy through a switch, drawn only where it changed or whole every frame (and its passes
 * unscissored: see main): the view slides
 * (as Kinetic's motion makes it), the transition plays and ends; what the screen holds,
 * read at three moments into shots (during the transition, near its end, after) */
#define SHOTS 3
static const int shot_at[SHOTS] = {FRAMES + 20, FRAMES + 50, FRAMES * 4 - 1};
static void run_partial(bool partial, const char *transition, const char *glitch_on, const char *logo, uint8_t *shots[SHOTS]) {
  char err[2048];
  struct lw_wallpaper *wp = lw_wallpaper_load("omarchy", err, sizeof err);
  if (!wp) {
    fprintf(stderr, "context test: omarchy: %s\n", err);
    exit(1);
  }
  lw_wallpaper_set_param(wp, "timeMode", "set");
  lw_wallpaper_set_param(wp, "grain", "0"); /* (the dither stays: a pixel or two of difference) */
  lw_wallpaper_set_param(wp, "transition", transition);
  lw_wallpaper_set_param(wp, "glitchOn", glitch_on);
  lw_wallpaper_set_param(wp, "logo", logo); /* (a logo of your own: text, drawn from @logo) */
  lw_wallpaper_set_param(wp, "logoText", "OM");
  GLuint tex[2], fbo[2];
  glGenTextures(2, tex);
  glGenFramebuffers(2, fbo);
  for (int k = 0; k < 2; k++) {
    glBindTexture(GL_TEXTURE_2D, tex[k]);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo[k]);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex[k], 0);
  }
  struct lw_view v = {0};
  v.workspace[0] = v.workspace[2] = 1;
  v.workspace[1] = v.pointer[3] = v.moved = 1e4f;
  v.fps = 60;
  /* the bar's glass along the top: drawn again only when the engine says what is under it was
   * (drawn only where it changed), every frame (whole) */
  char out[256], *lens[] = {"lens", "offscreen", "24", "0.6", "0.2", "8,6,464,30,15", "bevel=6"};
  lw_lens_command(7, lens, out, sizeof out);
  v.cover[0] = 6, v.cover[1] = H - 38, v.cover[2] = 468, v.cover[3] = 34;
  int switched = FRAMES, shot = 0; /* (two seconds in: none plays in a wallpaper's first second) */
  for (int i = 0; i < FRAMES * 4; i++) {
    if (i == switched) v.workspace[1] = 0, v.workspace[2] = 2; /* a switch: the view slides, the transition plays, and ends */
    v.time += 1 / 60.0;
    v.dt = 1 / 60.0;
    v.workspace[1] += 1 / 60.0f;
    float k = i < switched ? 0 : fminf(1, (i - switched) / 20.0f);
    k = k * k * (3 - 2 * k);
    v.workspace[0] = 1 + k;
    v.parallax[0] = 0.25f * k;
    v.full = i >= switched && i < switched + 20; /* (as the engine draws a slide: all of it) */
    v.age = partial && i >= 2 ? 2 : 0;
    lw_wallpaper_render(wp, fbo[i & 1], W, H, W, H, &v, &E.sys);
    if (!partial || lw_wallpaper_cover_drawn(wp)) lw_lens_draw_offscreen(fbo[i & 1], W, H);
    int r[4][4];
    if (lw_wallpaper_redrawn(wp, r, 4) >= 0) partial_frames++;
    if (i % 8 == 0) glFinish();
    if (shot < SHOTS && i == shot_at[shot]) {
      shots[shot] = malloc((size_t)W * H * 4);
      glBindFramebuffer(GL_FRAMEBUFFER, fbo[i & 1]);
      glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, shots[shot++]);
    }
    if (!partial && getenv("KINETIC_TEST_SHOTS") && shot == 1 && i == shot_at[0]) {
      char path[256];
      snprintf(path, sizeof path, "%s/kinetic-shot-%s-%s-%s.ppm", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", transition, glitch_on, logo);
      FILE *f = fopen(path, "wb");
      if (f) {
        fprintf(f, "P6 %d %d 255\n", W, H);
        for (int y = 0; y < H; y++)
          for (int x = 0; x < W; x++) fwrite(shots[0] + ((size_t)(H - 1 - y) * W + x) * 4, 1, 3, f);
        fclose(f);
      }
    }
  }
  lw_wallpaper_free(wp);
  glDeleteFramebuffers(2, fbo);
  glDeleteTextures(2, tex);
}

int main(void) {
  /* one place and moment for every run: omarchy's sun, moon and stars are the real ones, and its
   * time is live (a run started around a minute's turn would otherwise see two skies) */
  setenv("KINETIC_PLACE", "40,0,1", 1);
  setenv("KINETIC_DATE", "2027-11-17T22:20", 1);
  if (!lw_offscreen_init()) return 1;
  char out[128];
  char *lens[] = {"lens", "offscreen", "12", "2.5", "0.2", "8,6,300,30,15;20,250,120,36,18", "bevel=10,spec=0.3"};
  lw_lens_command(7, lens, out, sizeof out);
  if (strncmp(out, "ok", 2)) return fprintf(stderr, "context test: lens: %s", out), 1;
  /* deterministic ones: ping-pong (smoke, fluid), points onto one target with
   * mipmaps (galaxy), a fill monitor (reaction), depth (terrain) */
  const char *ids[] = {"smoke", "fluid", "galaxy", "reaction", "terrain"};
  int n = (int)(sizeof ids / sizeof ids[0]);
  for (int i = 0; i < n; i++) {
    uint8_t *a = run(ids[i], false), *b = run(ids[i], true);
    if (memcmp(a, b, (size_t)W * H * 4)) {
      fprintf(stderr, "context test: %s looks different after the context was renewed\n", ids[i]);
      return 1;
    }
    free(a);
    free(b);
  }
  /* specializing: omarchy compiles its choices in */
  spec_at = 0;
  uint8_t *from_start = run("omarchy", false);
  spec_at = FRAMES / 2;
  uint8_t *halfway = run("omarchy", true); /* renewed at the same frame, too */
  spec_at = -1;
  uint8_t *never = run("omarchy", false);
  if (memcmp(from_start, halfway, (size_t)W * H * 4)) {
    fprintf(stderr, "context test: omarchy looks different when its settings change halfway (programs rebuilt in place)\n");
    return 1;
  }
  if (!memcmp(from_start, never, (size_t)W * H * 4)) {
    fprintf(stderr, "context test: omarchy's settings changed nothing\n");
    return 1;
  }
  free(from_start);
  free(halfway);
  free(never);
  /* partial redraws: the same picture as drawn whole, but for the dither (a level or two) */
  /* each transition (and the glitch on the logo alone), drawn only where it changed against
   * drawn whole, at each moment */
  static const char *modes[][3] = {{"particles", "everything", "omarchy"}, {"cubes", "everything", "omarchy"},
                                   {"turn", "everything", "omarchy"}, {"flip", "everything", "omarchy"},
                                   {"dive", "everything", "omarchy"}, {"glitch", "everything", "omarchy"},
                                   {"glitch", "the logo", "omarchy"}, {"particles", "everything", "text"},
                                   {"cubes", "everything", "text"}, {"turn", "everything", "text"}, {"glitch", "the logo", "text"}};
  for (size_t m = 0; m < sizeof modes / sizeof modes[0]; m++) {
    uint8_t *whole[SHOTS], *part[SHOTS];
    /* the reference: drawn whole, and the mark's, its reflection's, the particles' and the
     * cubes' passes all over their targets: nothing of theirs may reach past their rectangles */
    setenv("KINETIC_UNSCISSORED", "mark,mirror,sparks,cubes", 1);
    run_partial(false, modes[m][0], modes[m][1], modes[m][2], whole);
    unsetenv("KINETIC_UNSCISSORED");
    partial_frames = 0;
    run_partial(true, modes[m][0], modes[m][1], modes[m][2], part);
    if (partial_frames < FRAMES / 2) {
      fprintf(stderr, "context test: omarchy (%s) was drawn only where it changed on %d frames of %d\n", modes[m][0], partial_frames,
              FRAMES * 4);
      return 1;
    }
    for (int k = 0; k < SHOTS; k++) {
      int off = 0, worst = 0;
      for (size_t q = 0; q < (size_t)W * H * 4; q++) {
        int d = abs(whole[k][q] - part[k][q]);
        off += d > 4;
        worst = d > worst ? d : worst;
      }
      if (off) {
        fprintf(stderr, "context test: omarchy (%s on %s, logo %s) drawn only where it changed differs from drawn whole at frame %d: "
                        "%d values (up to %d)\n", modes[m][0], modes[m][1], modes[m][2], shot_at[k], off, worst);
        char path[256];
        snprintf(path, sizeof path, "%s/kinetic-partial-%s-%d.ppm", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", modes[m][0], k);
        FILE *f = getenv("KINETIC_TEST_DUMP") ? fopen(path, "wb") : NULL;
        if (f) { /* whole above, partial below */
          fprintf(f, "P6 %d %d 255\n", W, H * 2);
          for (int y = 0; y < H * 2; y++)
            for (int x = 0; x < W; x++) {
              const uint8_t *px = (y < H ? whole[k] : part[k]) + ((size_t)(H - 1 - y % H) * W + x) * 4;
              fwrite(px, 1, 3, f);
            }
          fclose(f);
          fprintf(stderr, "  (both in %s)\n", path);
        }
        return 1;
      }
      free(whole[k]);
      free(part[k]);
    }
  }
  printf("a renewed GL context changes nothing: %d wallpapers, with the bar glass; nor do programs rebuilt for new settings, "
         "nor drawing only what changed (through each transition, Omarchy's mark and a logo of text)\n", n);
  return 0;
}
