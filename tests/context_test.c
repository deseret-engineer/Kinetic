/* Context renewal: the engine moves to a fresh GL context that shares the old
 * one's objects whenever the driver's memory has grown (wayland.c, renew_context).
 * A wallpaper must not notice: a run renewed halfway has to end on exactly the
 * picture of a run that was not. Covers ping-pong buffers, accumulating and depth
 * passes, mipmapped buffers, the fill monitor and the bar glass.
 * Build and run: tests/run.sh (offscreen, on the GPU) */
#include "../modules/wall/src/lw.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <stdio.h>
#include <stdlib.h>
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

/* FRAMES frames of `id`, renewed after half of them or not; the last frame's pixels */
static uint8_t *run(const char *id, bool renewed) {
  char err[2048];
  struct lw_wallpaper *wp = lw_wallpaper_load(id, err, sizeof err);
  if (!wp) {
    fprintf(stderr, "context test: %s: %s\n", id, err);
    exit(1);
  }
  lw_wallpaper_set_param(wp, "sun", "1"); /* terrain's sun follows the clock otherwise */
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

int main(void) {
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
  printf("a renewed GL context changes nothing: %d wallpapers, with the bar glass\n", n);
  return 0;
}
