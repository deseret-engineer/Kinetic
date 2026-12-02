/* Offscreen tools: thumbnails, validation and benchmarking on a surfaceless
 * EGL context, so none of them touch the running desktop. */
#include "lw.h"
#include <EGL/eglext.h>
#include <GLES2/gl2ext.h>
#include <math.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>

static EGLDisplay dpy = EGL_NO_DISPLAY;

/* KINETIC_GL_DEBUG=1: the driver's own messages on stderr (with Mesa's freedreno and
 * FD_MESA_DEBUG=shaderdb, each shader's instruction and register counts: what to trim) */
static void GL_APIENTRY gl_message(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei len, const GLchar *msg,
                                   const void *user) {
  (void)source, (void)type, (void)id, (void)severity, (void)user;
  fprintf(stderr, "GL: %.*s\n", (int)len, msg);
}

bool lw_offscreen_init(void) {
  if (dpy != EGL_NO_DISPLAY) return true;
  dpy = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
  if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, NULL, NULL) || !eglBindAPI(EGL_OPENGL_ES_API)) {
    lw_log("offscreen: surfaceless EGL is unavailable");
    return false;
  }
  const EGLint attrs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
  EGLContext ctx = eglCreateContext(dpy, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, attrs);
  if (ctx == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) {
    lw_log("offscreen: cannot create a GLES 3 context");
    return false;
  }
  if (getenv("KINETIC_GL_DEBUG")) {
    PFNGLDEBUGMESSAGECALLBACKKHRPROC cb = (PFNGLDEBUGMESSAGECALLBACKKHRPROC)eglGetProcAddress("glDebugMessageCallbackKHR");
    if (cb) {
      glEnable(GL_DEBUG_OUTPUT_KHR);
      cb(gl_message, NULL);
    }
  }
  struct lw_theme t;
  lw_theme_load(&t);
  E.sys.theme = E.sys.theme_to = t;
  lw_power_refresh();
  E.sys.focus_time = lw_now() - 1e4; /* no window has just been focused: no reaction to it in a still */
  return true;
}

static void fake_audio(double t) {
  uint8_t tex[LW_AUDIO_BINS * 2];
  for (int i = 0; i < LW_AUDIO_BINS; i++) {
    float x = i / (float)LW_AUDIO_BINS;
    float v = expf(-x * 3.2f) * (0.62f + 0.38f * sinf(i * 0.37f + (float)t * 3) * sinf(i * 0.093f - (float)t * 1.7f));
    tex[i] = (uint8_t)(lw_clampf(v + 0.08f, 0, 1) * 255);
    tex[LW_AUDIO_BINS + i] = (uint8_t)(128 + 90 * sinf(i * 0.11f + (float)t * 9) * sinf(i * 0.023f));
  }
  if (!E.sys.audio_tex) {
    glGenTextures(1, &E.sys.audio_tex);
    glBindTexture(GL_TEXTURE_2D, E.sys.audio_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, LW_AUDIO_BINS, 2, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  }
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glBindTexture(GL_TEXTURE_2D, E.sys.audio_tex);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, LW_AUDIO_BINS, 2, GL_RED, GL_UNSIGNED_BYTE, tex);
  E.sys.audio[0] = 0.62f + 0.25f * sinf((float)t * 5);
  E.sys.audio[1] = 0.5f, E.sys.audio[2] = 0.35f, E.sys.audio[3] = 0.5f;
}

static GLuint make_target(int w, int h, GLuint *tex) {
  GLuint fbo;
  glGenTextures(1, tex);
  glBindTexture(GL_TEXTURE_2D, *tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
  return fbo;
}

float lw_thumb_parallax[2];
float lw_thumb_switch = -1;

static struct lw_view default_view(void) {
  struct lw_view v = {0};
  v.parallax[0] = lw_thumb_parallax[0];
  v.parallax[1] = lw_thumb_parallax[1];
  v.mouse[0] = v.mouse[1] = 0.5f;
  v.mouse[2] = v.mouse[3] = -0.5f;
  v.pointer[0] = v.pointer[1] = 0.5f;
  v.pointer[3] = 1e4f;
  v.workspace[0] = v.workspace[2] = 1;
  v.workspace[1] = 1e4f;
  v.moved = 1e4f;
  return v;
}

int lw_cmd_validate(const char *id) {
  if (!lw_offscreen_init()) return 2;
  char err[2048] = "";
  struct lw_wallpaper *wp = lw_wallpaper_load(id, err, sizeof err);
  if (!wp) {
    fprintf(stderr, "%s: FAILED\n%s\n", id, err);
    return 1;
  }
  GLuint tex, fbo = make_target(64, 64, &tex);
  struct lw_view v = default_view();
  lw_wallpaper_render(wp, fbo, 64, 64, 64, 64, &v, &E.sys);
  GLenum glerr = glGetError();
  struct lw_wallpaper_info *info = lw_wallpaper_info(wp);
  printf("%s: ok (%d buffer%s, %d param%s%s%s%s)%s\n", info->id, info->nbuffers, info->nbuffers == 1 ? "" : "s",
         info->nparams, info->nparams == 1 ? "" : "s", info->audio ? ", audio" : "", info->pointer ? ", pointer" : "",
         info->background ? ", uses background" : "", glerr ? " [GL error raised]" : "");
  lw_wallpaper_free(wp);
  return glerr ? 1 : 0;
}

int lw_cmd_thumbnail(const char *id, const char *out, int w, int h, double t) {
  if (!lw_offscreen_init()) return 2;
  char err[2048] = "";
  struct lw_wallpaper *wp = lw_wallpaper_load(id, err, sizeof err);
  if (!wp) {
    fprintf(stderr, "%s: %s\n", id, err);
    return 1;
  }
  struct lw_wallpaper_info *info = lw_wallpaper_info(wp);
  if (t < 0) t = info->preview_time;
  GLuint tex, fbo = make_target(w, h, &tex);
  struct lw_view v = default_view();
  /* feedback wallpapers need history: simulate the last few seconds */
  int steps = info->nbuffers ? (int)(info->preview_warmup * 60) + 1 : 1;
  if (lw_thumb_switch >= 0 && steps < 8) steps = 8;
  for (int i = steps - 1; i >= 0; i--) {
    v.time = t - i / 60.0;
    if (v.time < 0) v.time = 0;
    if (lw_thumb_switch >= 0) { /* a switch to workspace 2, lw_thumb_switch seconds before the picture */
      double since = lw_thumb_switch - i / 60.0;
      v.workspace[1] = since >= 0 ? (float)since : 1e4f;
      v.workspace[2] = since >= 0 ? 2 : 1;
      v.workspace[0] = since >= 0 ? 1 + (float)fmin(since / 0.4, 1) : 1;
    }
    v.dt = 1 / 60.0;
    if (info->audio) fake_audio(v.time);
    lw_wallpaper_render(wp, fbo, w, h, w, h, &v, &E.sys);
    if (lw_wallpaper_take_reset(wp)) lw_wallpaper_restart(wp);
    if (i % 30 == 0) glFinish(); /* stay in step with the GPU, like a paced display would */
  }
  lw_lens_draw_offscreen(fbo, w, h);
  uint8_t *px = malloc((size_t)w * h * 4);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
  bool ok = lw_image_save_png(out, px, w, h, true);
  free(px);
  lw_wallpaper_free(wp);
  if (!ok) fprintf(stderr, "cannot write %s\n", out);
  return ok ? 0 : 1;
}

/* GPU cost, offscreen. Unpaced (fps 0): frames back to back, the GPU at full clock: ms a
 * frame. Paced (fps > 0): a frame every 1/fps s for `seconds`, as on a display, so the
 * GPU's frequency scaling settles where it would: the share of the time the GPU is busy
 * with it (what nvtop and the like show) and the clock it ran at, from the process's DRM
 * fdinfo. */
/* --events: what happens on a desktop, over and over every four seconds: a workspace switch (the
 * view sliding for a third of a second, as Kinetic's motion does), the pointer moving for a
 * second, and a click */
static double now_t(double t0) { return lw_now() - t0; }

static void fake_events(struct lw_view *v, double t) {
  double c = fmod(t, 4.0);
  int n = (int)(t / 4.0);
  float ws = (n & 1) ? 2.0f : 1.0f, prev = (n & 1) ? 1.0f : 2.0f;
  float k = n > 0 ? (float)fmin(1, c / 0.35) : 1;
  k = k * k * (3 - 2 * k);
  v->workspace[2] = ws;
  v->workspace[1] = n > 0 ? (float)c : 1e4f;
  v->workspace[0] = prev + (ws - prev) * k;
  v->parallax[0] = (v->workspace[0] - 1) * 0.25f;
  v->full = n > 0 && c < 0.35;
  if (c >= 2 && c < 3) {
    float a = (float)(c * 2 * M_PI);
    v->pointer[0] = 0.5f + 0.2f * cosf(a), v->pointer[1] = 0.5f + 0.2f * sinf(a), v->pointer[2] = 1;
    v->moved = 0;
  } else {
    v->moved = c >= 3 ? (float)(c - 3) : n > 0 ? (float)(c + 1) : 1e4f;
  }
  v->pointer[3] = c >= 3 ? (float)(c - 3) : n > 0 ? (float)(c + 1) : 1e4f;
}

static int cmp_float(const void *a, const void *b) {
  float x = *(const float *)a, y = *(const float *)b;
  return (x > y) - (x < y);
}

int lw_cmd_bench(const char *id, int w, int h, double seconds, float scale, float pace, bool passes, bool events) {
  if (!lw_offscreen_init()) return 2;
  char err[2048] = "";
  struct lw_wallpaper *wp = lw_wallpaper_load(id, err, sizeof err);
  if (!wp) {
    fprintf(stderr, "%s: %s\n", id, err);
    return 1;
  }
  struct lw_wallpaper_info *info = lw_wallpaper_info(wp);
  float q = scale > 0 ? scale : info->scale;
  int rw = (int)fmax(1, round(w * q)), rh = (int)fmax(1, round(h * q));
  /* two targets taken in turn, as a display's swap chain: each holds the frame before last
   * (buffer age 2), so a wallpaper drawn only where it changes is measured doing that */
  GLuint tex, tex2, fbos[2] = {make_target(rw, rh, &tex), make_target(rw, rh, &tex2)}, fbo = fbos[0];
  long drawn = 0;
  struct lw_view v = default_view();
  v.fps = pace; /* drawn at that rate (unpaced: as if on demand) */
  uint8_t px[4];
  double step = pace > 0 ? 1.0 / pace : 1 / 60.0;
  for (int i = 0; i < 10; i++) { /* warm up: shader variants, buffer allocation */
    v.time += step;
    v.age = drawn >= 2 ? 2 : 0;
    fbo = fbos[drawn++ & 1];
    lw_wallpaper_render(wp, fbo, rw, rh, rw, rh, &v, &E.sys);
  }
  glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
  if (pace > 0) { /* a second at the pace first: the clock settles */
    double t0 = lw_now();
    for (int i = 1; lw_now() - t0 < 1.0; i++) {
      v.time += step;
      v.age = drawn >= 2 ? 2 : 0;
    fbo = fbos[drawn++ & 1];
    lw_wallpaper_render(wp, fbo, rw, rh, rw, rh, &v, &E.sys);
      glFinish();
      double wait = t0 + i * step - lw_now();
      if (wait > 0) nanosleep(&(struct timespec){(time_t)wait, (long)((wait - (time_t)wait) * 1e9)}, NULL);
    }
  }
  bool nowait = getenv("KINETIC_BENCH_NOWAIT") != NULL;
  struct lw_gpu_counters g0, g1;
  bool counted = lw_gpu_counters(&g0);
  struct timespec c0, c1; /* the CPU it takes, every thread of the process (the driver's too) */
  clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c0);
  double t0 = lw_now(), now;
  int frames = 0;
  do {
    v.time += step;
    v.dt = step;
    if (info->audio) fake_audio(v.time);
    if (events) fake_events(&v, now_t(t0));
    v.age = drawn >= 2 ? 2 : 0;
    fbo = fbos[drawn++ & 1];
    lw_wallpaper_render(wp, fbo, rw, rh, rw, rh, &v, &E.sys);
    frames++;
    if (pace > 0) {
      if (nowait) glFlush(); /* KINETIC_BENCH_NOWAIT: never waiting on the GPU (a wait makes some drivers raise its clock) */
      else glFinish(); /* as a display's swap would: one frame at a time */
      double wait = t0 + frames * step - lw_now();
      if (wait > 0) nanosleep(&(struct timespec){(time_t)wait, (long)((wait - (time_t)wait) * 1e9)}, NULL);
    } else if (frames % 8 == 0)
      glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px); /* force the GPU to finish */
    now = lw_now();
  } while (now - t0 < seconds);
  glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
  double span = lw_now() - t0, ms = span * 1000 / frames;
  clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &c1);
  counted = counted && lw_gpu_counters(&g1);
  double cpu = ((double)(c1.tv_sec - c0.tv_sec) * 1e3 + (c1.tv_nsec - c0.tv_nsec) / 1e6) / frames;
  double busy = counted ? (g1.busy_ns - g0.busy_ns) * 1e-9 / span : 0;
  double cyc = counted ? (g1.cycles - g0.cycles) / frames : 0;
  double mhz = counted && g1.busy_ns > g0.busy_ns ? (g1.cycles - g0.cycles) / ((g1.busy_ns - g0.busy_ns) * 1e-9) / 1e6 : 0;
  double full = cyc > 0 && g1.maxfreq > 0 ? cyc / g1.maxfreq * 1000 : 0; /* ms a frame at full clock */
  if (pace > 0) {
    printf("%-14s %4dx%-4d (scale %.2f)  at %g fps: GPU busy %5.2f%%", info->id, rw, rh, q, pace, busy * 100);
    if (mhz > 0) printf(" at %.0f MHz (%.3f ms a frame at full clock)", mhz, full);
    printf("  CPU %.2f%% of a core\n", cpu * pace / 10.0);
  } else {
    float fps = info->fps > 0 ? info->fps : 60;
    printf("%-14s %4dx%-4d (scale %.2f)  %6.3f ms/frame  %5.2f%% GPU duty at %g fps  (CPU %.3f ms/frame, %.2f%% of a core",
           info->id, rw, rh, q, ms, ms * fps / 10.0, fps, cpu, cpu * fps / 10.0);
    if (mhz > 0) printf("; GPU at %.0f MHz", mhz);
    printf(")\n");
  }
  if (events && pace > 0) { /* then the same again, each frame timed (which brackets the GPU's work: apart from the above) */
    GLuint q[2];
    glGenQueries(2, q);
    int cap = (int)(seconds * pace) + 16, nf = 0;
    float *ms = malloc(sizeof *ms * (size_t)cap);
    double s0 = lw_now();
    for (int i = 0; ms && nf < cap && lw_now() - s0 < seconds; i++) {
      v.time += step;
      v.dt = step;
      fake_events(&v, lw_now() - s0);
      v.age = drawn >= 2 ? 2 : 0;
      fbo = fbos[drawn++ & 1];
      glBeginQuery(GL_TIME_ELAPSED_EXT, q[i & 1]);
      lw_wallpaper_render(wp, fbo, rw, rh, rw, rh, &v, &E.sys);
      glEndQuery(GL_TIME_ELAPSED_EXT);
      glFinish();
      GLuint ns = 0;
      glGetQueryObjectuiv(q[i & 1], GL_QUERY_RESULT, &ns);
      ms[nf++] = ns * 1e-6f;
      double wait = s0 + (i + 1) * step - lw_now();
      if (wait > 0) nanosleep(&(struct timespec){(time_t)wait, (long)((wait - (time_t)wait) * 1e9)}, NULL);
    }
    if (nf > 0) {
      qsort(ms, (size_t)nf, sizeof *ms, cmp_float);
      int over = 0;
      for (int i = 0; i < nf; i++) over += ms[i] > 1000.0f / pace * 0.5f;
      printf("each frame on the GPU (at its clock then): median %.3f ms, 99%% under %.3f, worst %.3f; %d of %d over half a frame (%.2f ms)\n",
             ms[nf / 2], ms[(int)(nf * 0.99)], ms[nf - 1], over, nf, 500.0f / pace);
    }
    free(ms);
    glDeleteQueries(2, q);
  }
  if (passes) { /* then each pass on its own: a frame at a time, timed (which stalls, so apart from the above) */
    if (!lw_wallpaper_profile(wp, true)) {
      fprintf(stderr, "%s: no timer queries here (GL_EXT_disjoint_timer_query)\n", id);
    } else {
      int nprof = events ? (int)(8 * (pace > 0 ? pace : 60)) : 240; /* with events: two of their rounds */
      for (int i = 0; i < nprof; i++) {
        v.time += step;
        v.dt = step;
        if (events) fake_events(&v, i * step);
        v.age = drawn >= 2 ? 2 : 0;
    fbo = fbos[drawn++ & 1];
    lw_wallpaper_render(wp, fbo, rw, rh, rw, rh, &v, &E.sys);
      }
      lw_wallpaper_profile_report(wp, stdout);
      lw_wallpaper_profile(wp, false);
    }
  }
  lw_wallpaper_free(wp);
  return 0;
}
