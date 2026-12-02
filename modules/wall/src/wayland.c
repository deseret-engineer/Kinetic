/* Wayland backend: one layer-shell surface per output, drawn with GLES 3.
 *
 * What keeps this cheap:
 *  - Frames are driven by the compositor's frame callbacks, so nothing is drawn
 *    for an output that is off, locked, or hidden behind a fullscreen window.
 *  - Reduced-resolution rendering goes straight to the swapchain and the
 *    compositor upscales it through wp_viewporter: no extra blit pass.
 *  - A GPU timer query, on one frame in four, feeds a controller that trims the
 *    render resolution whenever a wallpaper exceeds its per-frame GPU budget.
 *  - Memory a GPU driver keeps per frame is handed back by renewing the GL
 *    context (renew_context), with nothing recompiled and nothing lost.
 */
#include "lw.h"
#include <time.h>
#include <EGL/eglext.h>
#include <errno.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-egl.h>
#include "cursor-shape-v1-protocol.h"
#include "fractional-scale-v1-protocol.h"
#include "viewporter-protocol.h"
#include "wlr-layer-shell-unstable-v1-protocol.h"

#ifndef GL_TIME_ELAPSED_EXT
#define GL_TIME_ELAPSED_EXT 0x88BF
#endif

static struct wl_display *display;
static struct wl_registry *registry;
static struct wl_compositor *compositor;
static struct zwlr_layer_shell_v1 *layer_shell;
static struct wp_viewporter *viewporter;
static struct wp_fractional_scale_manager_v1 *frac_manager;
static struct wp_cursor_shape_manager_v1 *cursor_manager;
static struct wl_seat *seat;
static struct wl_pointer *pointer;
static struct lw_output *pointer_output;

static EGLDisplay egl_display = EGL_NO_DISPLAY;
static EGLConfig egl_config;
static EGLContext egl_context = EGL_NO_CONTEXT;
static const EGLint egl_context_attrs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
static EGLSurface current_surface = EGL_NO_SURFACE;
static bool have_timer_query, checked_ext;
/* partial redraws: how old the back buffer's picture is, and telling the compositor what changed */
static bool have_buffer_age;
static PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC swap_with_damage;
static float rate(struct lw_output *o);

static void create_surface(struct lw_output *o);
static void destroy_surface(struct lw_output *o);
static void watch_arm(double seconds);
static char display_name[64];

struct wl_display *lw_wl_display(void) { return display; }
const char *lw_wl_display_name(void) { return display_name; }

static void make_current(struct lw_output *o) {
  EGLSurface s = o && o->egl ? o->egl : EGL_NO_SURFACE;
  if (s == current_surface && s != EGL_NO_SURFACE) return;
  eglMakeCurrent(egl_display, s, s, egl_context);
  current_surface = s;
  if (!checked_ext) {
    checked_ext = true;
    have_timer_query = lw_gl_has_ext("GL_EXT_disjoint_timer_query");
    /* new programs for changed settings are built on a thread of its own, the frames going on */
    if (!getenv("KINETIC_BUILD_INLINE") && !lw_builder_start(egl_display, egl_config, egl_context))
      lw_log("GL: programs for changed settings are built while drawing waits (no second context)");
    const char *ext = eglQueryString(egl_display, EGL_EXTENSIONS);
    have_buffer_age = ext && strstr(ext, "EGL_EXT_buffer_age");
    if (ext && strstr(ext, "EGL_KHR_swap_buffers_with_damage"))
      swap_with_damage = (PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC)eglGetProcAddress("eglSwapBuffersWithDamageKHR");
    else if (ext && strstr(ext, "EGL_EXT_swap_buffers_with_damage"))
      swap_with_damage = (PFNEGLSWAPBUFFERSWITHDAMAGEKHRPROC)eglGetProcAddress("eglSwapBuffersWithDamageEXT");
    E.gl_ready = true;
    lw_dbg("GL: %s / %s, timer query: %d", glGetString(GL_RENDERER), glGetString(GL_VERSION), have_timer_query);
  }
}

/* ---------- sizing ---------- */
void lw_wl_resize(struct lw_output *o) {
  if (!o->configured || !o->surface || o->lw <= 0 || o->lh <= 0) return;
  double scale = o->frac_scale > 0 ? o->frac_scale : (o->int_scale > 0 ? o->int_scale : 1);
  double q = E.cfg.render_scale;
  if (o->wp) q *= lw_wallpaper_info(o->wp)->scale;
  if (E.sys.on_battery && !strcmp(E.cfg.battery_mode, "throttle")) q *= E.cfg.battery_scale;
  if (q > 1) q = 1;
  int base_w = (int)fmax(1, round(o->lw * scale * q)), base_h = (int)fmax(1, round(o->lh * scale * q));
  int bw = (int)fmax(1, round(base_w * o->adaptive)), bh = (int)fmax(1, round(base_h * o->adaptive));
  o->base_w = base_w;
  o->base_h = base_h;
  if (o->window && bw == o->bw && bh == o->bh) return;
  o->bw = bw;
  o->bh = bh;
  if (!o->window) {
    o->window = wl_egl_window_create(o->surface, bw, bh);
    o->egl = eglCreateWindowSurface(egl_display, egl_config, (EGLNativeWindowType)o->window, NULL);
    make_current(o);
    eglSwapInterval(egl_display, 0); /* never block in swap: frame callbacks pace us */
  } else {
    wl_egl_window_resize(o->window, bw, bh, 0, 0);
  }
  wp_viewport_set_destination(o->viewport, o->lw, o->lh);
  struct wl_region *r = wl_compositor_create_region(compositor);
  wl_region_add(r, 0, 0, o->lw, o->lh);
  wl_surface_set_opaque_region(o->surface, r);
  wl_region_destroy(r);
  o->dirty = true;
}

void lw_wl_update_input(struct lw_output *o) {
  if (!o->surface) return;
  bool wants = E.cfg.pointer && o->wp && lw_wallpaper_info(o->wp)->pointer;
  if (wants) {
    wl_surface_set_input_region(o->surface, NULL);
  } else {
    struct wl_region *r = wl_compositor_create_region(compositor);
    wl_surface_set_input_region(o->surface, r);
    wl_region_destroy(r);
  }
}

/* ---------- wallpaper swap ---------- */
static void drop_snapshot(struct lw_output *o) {
  if (o->snap_tex) glDeleteTextures(1, &o->snap_tex);
  o->snap_tex = 0;
}

static void take_snapshot(struct lw_output *o) {
  drop_snapshot(o);
  o->snap_w = o->bw;
  o->snap_h = o->bh;
  glGenTextures(1, &o->snap_tex);
  glBindTexture(GL_TEXTURE_2D, o->snap_tex);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, o->bw, o->bh, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  GLuint fbo; /* only while it is drawn: the texture is what the crossfade reads */
  glGenFramebuffers(1, &fbo);
  glBindFramebuffer(GL_FRAMEBUFFER, fbo);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, o->snap_tex, 0);
  struct lw_view v = o->view;
  v.dt = 0;
  v.age = 0; /* a texture of its own: all of it */
  lw_wallpaper_render(o->wp, fbo, o->bw, o->bh, o->base_w, o->base_h, &v, &E.sys);
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  glDeleteFramebuffers(1, &fbo);
  o->snap_t0 = lw_now();
}

bool lw_wl_output_load(struct lw_output *o, const char *id, bool crossfade, char *err, size_t errlen) {
  if (!o->configured || !o->egl) {
    snprintf(err, errlen, "output %s is not ready", o->name);
    return false;
  }
  make_current(o);
  struct lw_wallpaper *wp = lw_wallpaper_load(id, err, errlen);
  if (!wp) return false;
  bool same = o->wp && !strcmp(o->wp_id, lw_wallpaper_info(wp)->id);
  if (same) lw_wallpaper_set_epoch(wp, lw_wallpaper_epoch(o->wp)); /* a reload keeps the same map / seed */
  else lw_wallpaper_shuffle(wp);
  lw_wallpaper_persist(wp, o->name);
  lw_engine_apply_params(wp);
  if (crossfade && o->wp && o->first_frame_done && E.cfg.transition_ms > 0) take_snapshot(o);
  lw_wallpaper_free(o->wp);
  o->wp = wp;
  snprintf(o->wp_id, sizeof o->wp_id, "%s", lw_wallpaper_info(wp)->id);
  if (!same) {
    o->view.time = 0;
    o->adaptive = 1;
    o->gpu_ms = 0;
  }
  lw_wl_resize(o);
  lw_wl_update_input(o);
  o->dirty = true;
  return true;
}

/* ---------- context renewal ---------- */
/* Some GL drivers keep a little memory for every batch of work they submit until
 * the context that submitted it is destroyed. Mesa's freedreno (Snapdragon's
 * Adreno) keeps about 100 bytes a batch: a few kilobytes a frame for a wallpaper
 * with several passes, gigabytes after a few days. So the engine watches its heap,
 * and once it has grown by RENEW_BYTES since the context was made, it moves to a
 * fresh context that shares every texture, renderbuffer, buffer and program with
 * the old one, and destroys the old one, which gives the driver's memory back.
 * Only what a context cannot share is made again: framebuffers (around the same
 * textures, so simulations go on where they were), timer queries and fences.
 * Drivers that keep nothing never get here. */
#define RENEW_BYTES ((size_t)24 << 20)
#define RENEW_EVERY 10.0 /* seconds between looks at the heap */

static size_t renew_base;
static double renew_looked;
static int renewals;
static bool renew_broken;

static size_t heap_bytes(void) {
#ifdef __GLIBC__
  struct mallinfo2 m = mallinfo2(); /* every arena, in use */
  return m.uordblks + m.hblkhd;
#else
  return 0; /* no way to tell: never renew */
#endif
}

static void renew_context(struct lw_output *o, size_t grown) {
  double t0 = lw_now();
  /* in the old context: what only it holds */
  for (struct lw_output *p = E.outputs; p; p = p->next) {
    if (p->wp) lw_wallpaper_leave_context(p->wp);
    if (p->query) glDeleteQueries(1, &p->query);
    p->query = 0;
    p->query_pending = false;
  }
  lw_lens_leave_context();
  EGLContext fresh = eglCreateContext(egl_display, egl_config, egl_context, egl_context_attrs);
  if (fresh == EGL_NO_CONTEXT || !eglMakeCurrent(egl_display, o->egl, o->egl, fresh)) {
    /* stay on the old one: what was let go comes back on the next frame */
    lw_log("GL: could not renew the context (EGL error 0x%x); its driver's memory keeps growing", eglGetError());
    if (fresh != EGL_NO_CONTEXT) eglDestroyContext(egl_display, fresh);
    eglMakeCurrent(egl_display, o->egl, o->egl, egl_context);
    for (struct lw_output *p = E.outputs; p; p = p->next)
      if (p->wp) lw_wallpaper_join_context(p->wp);
    renew_broken = true;
    return;
  }
  eglDestroyContext(egl_display, egl_context);
  egl_context = fresh;
  current_surface = o->egl;
  eglSwapInterval(egl_display, 0);
  for (struct lw_output *p = E.outputs; p; p = p->next)
    if (p->wp) lw_wallpaper_join_context(p->wp);
  /* and to the system, not just back to malloc: on the builder's thread, the frames going on */
  if (!lw_builder_trim()) {
#ifdef __GLIBC__
    malloc_trim(0);
#endif
  }
  renew_base = heap_bytes();
  renewals++;
  double ms = (lw_now() - t0) * 1000;
  if (renewals == 1)
    lw_log("GL: the driver keeps memory for every frame until its context goes (%zu MB since this one was made); "
           "renewing the context each time it does (%.1f ms)", grown >> 20, ms);
  else
    lw_dbg("GL: renewed the context (%d so far): %zu MB given back, %.1f ms", renewals, grown >> 20, ms);
}

static void renew_check(struct lw_output *o, double now) {
  if (renew_broken || now - renew_looked < RENEW_EVERY) return;
  renew_looked = now;
  size_t heap = heap_bytes();
  if (!renew_base || heap < renew_base) renew_base = heap;
  else if (heap - renew_base > RENEW_BYTES) renew_context(o, heap - renew_base);
}

/* ---------- drawing ---------- */
static void frame_done(void *data, struct wl_callback *cb, uint32_t time) {
  struct lw_output *o = data;
  wl_callback_destroy(cb);
  o->frame_cb = NULL;
  lw_wl_schedule(o);
}

static const struct wl_callback_listener frame_listener = {frame_done};

/* The GPU's clock against its top one, over the last second or so (the process's DRM
 * fdinfo: cycles over busy time), or 0 where the driver does not tell. A GPU with little to
 * do runs slowly, so its frames take longer: the time a frame takes says how busy the clock
 * is kept, not what the frame costs. Measured against the top clock it does. */
static float clock_ratio(double now) {
  static struct lw_gpu_counters last;
  static double last_t;
  static float ratio;
  if (now - last_t < 0.9) return ratio;
  struct lw_gpu_counters c;
  if (!lw_gpu_counters(&c) || c.cycles <= 0 || c.maxfreq <= 0) return ratio = 0;
  if (last_t > 0 && c.busy_ns > last.busy_ns + 1e6 && c.cycles > last.cycles)
    ratio = lw_clampf((float)((c.cycles - last.cycles) / ((c.busy_ns - last.busy_ns) * 1e-9) / c.maxfreq), 0.05f, 1);
  last = c, last_t = now;
  return ratio;
}

static void adapt(struct lw_output *o, double now) {
  struct lw_wallpaper_info *info = lw_wallpaper_info(o->wp);
  if (!E.cfg.adaptive || !info->adaptive || !have_timer_query || o->gpu_ms <= 0) return;
  float ratio = clock_ratio(now);
  if (now - o->last_adapt < 1.0 || o->frames < 20) return;
  /* what a frame costs at the GPU's top clock; where the clock is not told, the time it took,
   * trimmed for only while frames are also late (a GPU that keeps up is not over budget) */
  float cost = ratio > 0 ? o->gpu_ms * ratio : o->gpu_ms;
  bool late = ratio > 0 || (o->fps > 0 && o->m_fps > 0 && o->m_fps < o->fps * 0.9f);
  float budget = E.cfg.gpu_budget_ms, before = o->adaptive;
  if (cost > budget * 1.15f && late && o->adaptive > 0.4f) {
    /* fragment cost follows pixel count, so scale each axis by the square root */
    o->adaptive = fmaxf(0.4f, o->adaptive * lw_clampf(sqrtf(budget / cost), 0.7f, 0.95f));
  } else if (cost < budget * 0.55f && o->adaptive < 1.0f) {
    o->adaptive = fminf(1.0f, o->adaptive * 1.1f);
  }
  if (o->adaptive != before) {
    o->last_adapt = now;
    lw_dbg("%s: gpu %.2fms (%.2fms at full clock), adaptive scale %.2f -> %.2f", o->name, o->gpu_ms, cost, before, o->adaptive);
    lw_wl_resize(o);
  }
}

static double cpu_seconds(void) {
  struct timespec ts;
  clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts);
  return ts.tv_sec + ts.tv_nsec * 1e-9;
}

/* Frame rate, average and worst frame interval, and the daemon's CPU use,
 * over half-second windows. */
static void update_stats(struct lw_output *o, double now, struct lw_wallpaper_info *info) {
  (void)info;
  if (o->st_t0 <= 0 || now - o->st_t0 > 2.0) { /* first frame, or resuming from a pause */
    o->st_t0 = now, o->st_cpu0 = cpu_seconds(), o->st_frames = 0, o->st_max_dt = 0, o->st_partial = 0;
    memset(o->st_full_why, 0, sizeof o->st_full_why);
    return;
  }
  double dt = now - o->last_render;
  if (o->last_render > 0 && dt > o->st_max_dt && dt < 2.0) o->st_max_dt = dt;
  o->st_frames++;
  double span = now - o->st_t0;
  if (span < 0.5) return;
  double cpu = cpu_seconds();
  o->m_fps = (float)(o->st_frames / span);
  o->m_frame_ms = (float)(span * 1000 / o->st_frames);
  o->m_max_ms = (float)(o->st_max_dt * 1000);
  o->m_cpu = (float)((cpu - o->st_cpu0) / span * 100);
  o->m_partial = (float)o->st_partial / o->st_frames;
  memcpy(o->m_full_why, o->st_full_why, sizeof o->m_full_why);
  o->st_t0 = now, o->st_cpu0 = cpu, o->st_frames = 0, o->st_max_dt = 0, o->st_partial = 0;
  memset(o->st_full_why, 0, sizeof o->st_full_why);
}

/* KINETIC_CPU_DEBUG=1: the drawing thread's CPU time a frame, by phase, every 5 s (and the
 * whole process's, whose other threads are the driver's and the build thread) */
static double thread_cpu(void) {
  struct timespec ts;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
  return ts.tv_sec + ts.tv_nsec * 1e-9;
}
static struct { int on, frames; double t0, proc0, idle0, ph[5], last_end; } cpu_dbg = {-1};
static void cpu_mark(int phase, double *at) {
  double t = thread_cpu();
  cpu_dbg.ph[phase] += t - *at;
  *at = t;
}

void lw_wl_render(struct lw_output *o) {
  if (!o->configured || !o->wp || !o->egl || !E.enabled) return;
  struct lw_wallpaper_info *info = lw_wallpaper_info(o->wp);
  double now = lw_now();
  double dt = o->last_render > 0 ? now - o->last_render : 0;
  double maxdt = o->fps > 0 ? fmax(0.1, 1.5 / o->fps) : 0.1;
  if (dt > maxdt) dt = maxdt; /* time does not jump across a pause */
  double wall_dt = dt;
  dt *= o->paused ? 0 : E.cfg.time_scale; /* drawn while paused only to follow a slide: the scene holds still */
  /* Sound makes every wallpaper's clock surge: louder is faster, and an onset
   * (a beat, a notification sound) gives a short kick. */
  float react = lw_wallpaper_sound(o->wp);
  if (react > 0) {
    float since = (float)(now - E.sys.kick_time);
    dt *= 1 + react * (0.9f * E.sys.sound_energy + 1.6f * E.sys.kick_strength * expf(-since * 4));
  }
  if (cpu_dbg.on < 0) cpu_dbg.on = getenv("KINETIC_CPU_DEBUG") != NULL;
  double ct = cpu_dbg.on ? thread_cpu() : 0;
  if (cpu_dbg.on && cpu_dbg.last_end > 0) cpu_dbg.ph[4] += ct - cpu_dbg.last_end; /* between frames: the loop, Wayland, timers */
  make_current(o);
  renew_check(o, now);
  lw_engine_tick();

  struct lw_view *v = &o->view;
  v->time += dt;
  v->dt = dt;
  bool moving = lw_motion_step(o, now, (float)wall_dt);
  float kp = 1 - expf(-(float)wall_dt * 12), target = o->ptr_inside ? 1.0f : 0.0f;
  o->ptr_sx += (o->ptr_x - o->ptr_sx) * kp;
  o->ptr_sy += (o->ptr_y - o->ptr_sy) * kp;
  o->ptr_presence += (target - o->ptr_presence) * (1 - expf(-(float)wall_dt * 5));
  v->mouse[0] = o->ptr_x;
  v->mouse[1] = o->ptr_y;
  v->mouse[2] = o->ptr_down ? o->ptr_x : -o->ptr_x;
  v->mouse[3] = o->ptr_down ? o->ptr_y : -o->ptr_y;
  v->pointer[0] = o->ptr_sx;
  v->pointer[1] = o->ptr_sy;
  v->pointer[2] = o->ptr_presence;
  v->pointer[3] = o->ptr_click > 0 ? (float)(now - o->ptr_click) : 1e4f;
  /* the pointer moving, or coming or going: what follows it is still on its way */
  if (fabsf(o->ptr_x - o->ptr_sx) + fabsf(o->ptr_y - o->ptr_sy) > 0.0015f || fabsf(target - o->ptr_presence) > 0.01f)
    o->ptr_moved = now;
  v->moved = o->ptr_moved > 0 ? (float)(now - o->ptr_moved) : 1e4f;
  /* the rate it really draws at: no faster than the display, nor than it keeps up with (the
   * sea's bands and every pass's pace in seconds go by it) */
  v->fps = rate(o);
  if (o->refresh_mhz > 0) v->fps = fminf(v->fps, o->refresh_mhz / 1000.0f);
  if (o->m_fps > 1 && o->m_fps < v->fps * 0.8f) v->fps = o->m_fps;
  /* counted within the monitor's block (1-10 on every monitor), so a reaction to a
   * switch reads the same on each; how far a wallpaper moves is uParallax's job */
  float base = lw_motion_origin(o->ws_id) - 1;
  v->workspace[0] = o->ws_smooth - base;
  v->workspace[1] = (float)(now - o->ws_t0);
  v->workspace[2] = (float)o->ws_id - base;
  v->workspace[3] = (float)o->ws_windows;

  if (have_timer_query) {
    if (!o->query) glGenQueries(1, &o->query);
    if (o->query_pending) {
      GLuint ready = 0;
      glGetQueryObjectuiv(o->query, GL_QUERY_RESULT_AVAILABLE, &ready);
      if (ready) {
        GLuint ns = 0;
        glGetQueryObjectuiv(o->query, GL_QUERY_RESULT, &ns);
        float ms = ns * 1e-6f; /* one frame in four is timed: smoothed over about a quarter second at 30 fps */
        o->gpu_ms = o->gpu_ms > 0 ? o->gpu_ms * 0.55f + ms * 0.45f : ms;
        o->query_pending = false;
      }
    }
  }
  /* A timer query makes a tiled GPU's driver bracket every batch of the frame, so
   * only one frame in four is timed: enough for the controller, which acts once a second. */
  bool timing = have_timer_query && !o->query_pending && (o->frames & 3) == 0;
  if (timing) glBeginQuery(GL_TIME_ELAPSED_EXT, o->query);

  /* the fps monitor's text (the figures of the frames before) */
  char text[256] = "";
  if (strcmp(E.cfg.fps_monitor, "off"))
    snprintf(text, sizeof text, "%s\n%.0f FPS  (CAP %g)\nFRAME %.2f MS  WORST %.2f\nGPU %.2f MS  CPU %.1f%%\n%dx%d  SCALE %.2f",
             info->title, o->m_fps, o->fps, o->m_frame_ms, o->m_max_ms, o->gpu_ms, o->m_cpu, o->bw, o->bh,
             (double)o->bw / fmax(1, o->lw * (o->frac_scale > 0 ? o->frac_scale : o->int_scale > 0 ? o->int_scale : 1)));

  /* Drawn only where it changed (a wallpaper that says what changes), over what the back
   * buffer still holds: all of it while the screen moves as a whole (a slide, a crossfade, a
   * theme fading in) or the fps monitor comes or goes; where the bar's glass is and the fps
   * monitor's panel, every frame */
  EGLint age = 0;
  if (have_buffer_age && !eglQuerySurface(egl_display, o->egl, EGL_BUFFER_AGE_EXT, &age)) age = 0;
  v->age = age;
  bool lens_changed = lw_lens_serial() != o->drawn_lens;
  v->full = moving || o->snap_tex || E.sys.theme_animating || E.cfg.dim != o->drawn_dim ||
            strcmp(E.cfg.fps_monitor, o->drawn_monitor) || lens_changed;
  o->drawn_dim = E.cfg.dim;
  o->drawn_lens = lw_lens_serial();
  snprintf(o->drawn_monitor, sizeof o->drawn_monitor, "%s", E.cfg.fps_monitor);
  /* the bar's glass: drawn again (and the picture under it) only when what is under it changed */
  if (!lw_lens_bounds(o, v->cover)) v->cover[2] = 0;
  v->extra[0][2] = v->extra[1][2] = 0;
  if (text[0]) lw_overlay_box(text, E.cfg.fps_monitor, o->bw, o->bh, v->extra[1]);
  if (cpu_dbg.on) cpu_mark(0, &ct);
  lw_wallpaper_render(o->wp, 0, o->bw, o->bh, o->base_w, o->base_h, v, &E.sys);
  if (cpu_dbg.on) cpu_mark(1, &ct);
  int redrawn[4][4];
  int nred = lw_wallpaper_redrawn(o->wp, redrawn, 4);
  o->m_age = age;
  if (nred >= 0) o->st_partial++;
  else o->st_full_why[age <= 0 || age > 4 ? 0 : lens_changed ? 2 : v->full ? 1 : 3]++; /* (stats) */
  if (lw_wallpaper_take_reset(o->wp)) { /* the screen filled up: crossfade into a fresh start */
    if (E.cfg.transition_ms > 0) take_snapshot(o);
    lw_wallpaper_restart(o->wp);
  }

  if (E.cfg.dim > 0) { /* only what was drawn: the rest is dimmed already */
    if (nred < 0) lw_gl_dim(E.cfg.dim);
    for (int i = 0; i < nred; i++) {
      glEnable(GL_SCISSOR_TEST);
      glScissor(redrawn[i][0], redrawn[i][1], redrawn[i][2], redrawn[i][3]);
      lw_gl_dim(E.cfg.dim);
    }
    glDisable(GL_SCISSOR_TEST);
  }
  bool fading = false;
  if (o->snap_tex) {
    float t = (float)((now - o->snap_t0) * 1000.0 / (E.cfg.transition_ms > 0 ? E.cfg.transition_ms : 1));
    if (t >= 1) {
      drop_snapshot(o);
    } else {
      t = t * t * (3 - 2 * t);
      lw_gl_blit(o->snap_tex, 1 - t, false, false, 0, 0);
      fading = true;
    }
  }
  if (lw_wallpaper_cover_drawn(o->wp)) lw_lens_draw(o);
  if (timing) {
    glEndQuery(GL_TIME_ELAPSED_EXT);
    o->query_pending = true;
  }

  update_stats(o, now, info);
  if (text[0]) lw_overlay_draw(text, E.cfg.fps_monitor, o->bw, o->bh);

  o->frame_cb = wl_surface_frame(o->surface);
  wl_callback_add_listener(o->frame_cb, &frame_listener, o);
  int dmg[4][4];
  if (cpu_dbg.on) cpu_mark(2, &ct);
  int ndmg = swap_with_damage && !o->snap_tex ? lw_wallpaper_damage(o->wp, dmg, 4) : -1;
  if (ndmg >= 0) {
    /* the compositor redraws only what changed (nothing: a rectangle of none) */
    EGLint rects[16] = {0};
    for (int i = 0; i < ndmg; i++)
      for (int k = 0; k < 4; k++) rects[i * 4 + k] = dmg[i][k];
    swap_with_damage(egl_display, o->egl, rects, ndmg > 0 ? ndmg : 1);
  } else {
    eglSwapBuffers(egl_display, o->egl);
  }

  if (cpu_dbg.on) {
    cpu_mark(3, &ct);
    cpu_dbg.last_end = ct;
    cpu_dbg.frames++;
    double w = lw_now(), proc = cpu_seconds();
    if (cpu_dbg.t0 <= 0) cpu_dbg.t0 = w, cpu_dbg.proc0 = proc, cpu_dbg.frames = 0, memset(cpu_dbg.ph, 0, sizeof cpu_dbg.ph);
    else if (w - cpu_dbg.t0 >= 5 && cpu_dbg.frames > 0) {
      double f = cpu_dbg.frames, span = w - cpu_dbg.t0, mine = 0;
      for (int k = 0; k < 5; k++) mine += cpu_dbg.ph[k];
      lw_log("cpu: %.0f fps; drawing thread %.3f ms a frame (setup %.3f, passes %.3f, glass and monitor %.3f, swap %.3f, between "
             "frames %.3f), %.2f%% of a core; the process %.2f%%",
             f / span, mine / f * 1000, cpu_dbg.ph[0] / f * 1000, cpu_dbg.ph[1] / f * 1000, cpu_dbg.ph[2] / f * 1000,
             cpu_dbg.ph[3] / f * 1000, cpu_dbg.ph[4] / f * 1000, mine / span * 100, (proc - cpu_dbg.proc0) / span * 100);
      cpu_dbg.t0 = w, cpu_dbg.proc0 = proc, cpu_dbg.frames = 0, memset(cpu_dbg.ph, 0, sizeof cpu_dbg.ph);
    }
  }
  o->last_render = now;
  o->frames++;
  o->dirty = false;
  o->due = 0;
  bool pointer_moving = info->pointer && (fabsf(o->ptr_x - o->ptr_sx) + fabsf(o->ptr_y - o->ptr_sy) > 0.0015f ||
                                          fabsf(target - o->ptr_presence) > 0.01f);
  /* weather easing in: only a wallpaper that does not redraw on its own needs the frames */
  bool weather_wait = E.sys.weather_easing && o->fps <= 0 && lw_wallpaper_wants_weather(o->wp);
  o->busy = fading || E.sys.theme_animating || weather_wait || pointer_moving || moving;
  if (!o->first_frame_done) {
    o->first_frame_done = true;
    o->closed_n = 0;
    lw_log("%s: showing %s (%dx%d%s), %.1f s after the engine started", o->name, info->id, o->bw, o->bh,
           o->paused ? ", paused" : "", now - E.started);
    lw_shell_check(0.2); /* now it is on screen: is anything over it, is the shell's background to go? */
  }
  adapt(o, now);
}

/* A paused wallpaper still follows a workspace slide (its scene frozen), unless
 * it is hidden behind a fullscreen window. Only wallpapers that move with
 * workspaces and keep no state between frames: a simulation would step on. */
bool lw_wl_drawable(const struct lw_output *o) {
  if (!o->paused || !o->first_frame_done) return true; /* paused from the start: one frame, so it is not blank */
  bool hidden = !o->pause_reason || !strcmp(o->pause_reason, "fullscreen") || !strcmp(o->pause_reason, "disabled");
  if (hidden) return false;
  return lw_motion_moving(o) && lw_wallpaper_follows(o->wp);
}

/* The rate to draw at now: the wallpaper's (0: on demand), 60 while it slides with the
 * workspaces or follows the pointer, fps_active while it says something moves */
static float rate(struct lw_output *o) {
  if (o->busy || lw_motion_moving(o)) return fmaxf(o->fps, 60);
  if (o->paused) return 0;
  if (o->fps_active > o->fps && o->wp && lw_wallpaper_lively(o->wp, &o->view)) return o->fps_active;
  return o->fps;
}

void lw_wl_schedule(struct lw_output *o) {
  if (!o->configured || !o->wp || !E.enabled || o->frame_cb || !lw_wl_drawable(o)) return;
  bool animate = (o->fps > 0 && !o->paused) || o->busy || lw_motion_moving(o);
  if (!animate && !o->dirty) {
    o->due = 0;
    return;
  }
  float fps = rate(o);
  if (fps <= 0 || o->last_render <= 0) {
    lw_wl_render(o);
    return;
  }
  /* due, or nearly: within a quarter of a frame, or half the display's refresh period (a frame
   * callback a little early must not wait for a timer and miss the refresh it came for) */
  double due = o->last_render + 1.0 / fps, now = lw_now();
  double slack = 0.25 / fps;
  if (o->refresh_mhz > 0) slack = fmax(slack, 500.0 / o->refresh_mhz);
  if (now >= due - slack) {
    lw_wl_render(o);
  } else if (o->due != due) {
    o->due = due;
    lw_engine_arm_timer();
  }
}

/* ---------- layer surface ---------- */
static void layer_configure(void *data, struct zwlr_layer_surface_v1 *ls, uint32_t serial, uint32_t w, uint32_t h) {
  struct lw_output *o = data;
  zwlr_layer_surface_v1_ack_configure(ls, serial);
  if (!w || !h) return;
  bool first = !o->configured;
  o->lw = (int)w;
  o->lh = (int)h;
  o->configured = true;
  lw_wl_resize(o);
  if (first || !o->wp)
    lw_engine_apply();
  lw_engine_invalidate(o);
}

/* The compositor took the layer away (an output being reconfigured, say). If the
 * output is still there, a new one is made shortly; a few times in a row at most. */
static void layer_closed(void *data, struct zwlr_layer_surface_v1 *ls) {
  struct lw_output *o = data;
  destroy_surface(o);
  if (o->closed_n++ < 3) {
    lw_log("%s: the compositor closed Kinetic's layer; making a new one", o->name);
    watch_arm(0.5);
  } else {
    lw_log("%s: the compositor keeps closing Kinetic's layer; leaving this output alone", o->name);
  }
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {layer_configure, layer_closed};

static void frac_scale(void *data, struct wp_fractional_scale_v1 *f, uint32_t scale120) {
  struct lw_output *o = data;
  o->frac_scale = scale120 / 120.0;
  lw_wl_resize(o);
  lw_engine_invalidate(o);
}

static const struct wp_fractional_scale_v1_listener frac_listener = {frac_scale};

static void create_surface(struct lw_output *o) {
  if (o->surface || !layer_shell || !compositor) return;
  uint32_t layer = !strcmp(E.cfg.layer, "bottom") ? ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM : ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
  o->surface = wl_compositor_create_surface(compositor);
  o->layer = zwlr_layer_shell_v1_get_layer_surface(layer_shell, o->surface, o->wl, layer, "kinetic-wall");
  zwlr_layer_surface_v1_set_size(o->layer, 0, 0);
  zwlr_layer_surface_v1_set_anchor(o->layer, 15);
  zwlr_layer_surface_v1_set_exclusive_zone(o->layer, -1);
  zwlr_layer_surface_v1_set_keyboard_interactivity(o->layer, 0);
  zwlr_layer_surface_v1_add_listener(o->layer, &layer_listener, o);
  o->viewport = wp_viewporter_get_viewport(viewporter, o->surface);
  if (frac_manager) {
    o->frac = wp_fractional_scale_manager_v1_get_fractional_scale(frac_manager, o->surface);
    wp_fractional_scale_v1_add_listener(o->frac, &frac_listener, o);
  }
  o->adaptive = 1;
  lw_wl_update_input(o);
  wl_surface_commit(o->surface);
  o->mapped = true;
  o->shown_t0 = lw_now();
  watch_arm(5);
}

static void destroy_surface(struct lw_output *o) {
  if (!o->surface) return;
  if (egl_context != EGL_NO_CONTEXT) {
    eglMakeCurrent(egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, egl_context);
    current_surface = EGL_NO_SURFACE;
    lw_wallpaper_free(o->wp);
    drop_snapshot(o);
    if (o->query) glDeleteQueries(1, &o->query);
  }
  o->wp = NULL;
  o->wp_id[0] = 0;
  o->query = 0;
  o->query_pending = false;
  if (o->frame_cb) wl_callback_destroy(o->frame_cb);
  if (o->egl) eglDestroySurface(egl_display, o->egl);
  if (o->window) wl_egl_window_destroy(o->window);
  if (o->frac) wp_fractional_scale_v1_destroy(o->frac);
  if (o->viewport) wp_viewport_destroy(o->viewport);
  if (o->layer) zwlr_layer_surface_v1_destroy(o->layer);
  wl_surface_destroy(o->surface);
  o->frame_cb = NULL, o->egl = NULL, o->window = NULL, o->frac = NULL, o->viewport = NULL, o->layer = NULL, o->surface = NULL;
  o->configured = o->mapped = o->first_frame_done = o->busy = false;
  o->due = o->last_render = 0;
  if (pointer_output == o) pointer_output = NULL;
}

int lw_wl_level(void) { return !strcmp(E.cfg.layer, "bottom") ? 1 : 0; }

/* A layer joins the end of its level's list (the top) when it changes level, so a
 * hop to the next level and back puts it over what mapped after it, without a new
 * surface and without dropping the wallpaper. Both commits reach Hyprland together. */
bool lw_wl_raise(struct lw_output *o) {
  if (!o->layer || !o->configured || zwlr_layer_surface_v1_get_version(o->layer) < 2) return false;
  uint32_t mine = lw_wl_level() ? ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM : ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
  uint32_t hop = mine == ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND ? ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM : ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND;
  zwlr_layer_surface_v1_set_layer(o->layer, hop);
  wl_surface_commit(o->surface);
  zwlr_layer_surface_v1_set_layer(o->layer, mine);
  wl_surface_commit(o->surface);
  wl_display_flush(display);
  return true;
}

void lw_wl_remap(struct lw_output *o) {
  lw_log("%s: making Kinetic's layer afresh", o->name);
  destroy_surface(o);
  if (E.enabled) create_surface(o);
}

/* One timer for what the compositor may leave undone: a layer it closed on an
 * output that is still there, or a layer with no first frame a few seconds on
 * (never configured, or no wallpaper would load). Bounded, and every step logged. */
static int watch_fd = -1, remade;

static void watch_fire(void *data, uint32_t ev) {
  uint64_t n;
  if (read(watch_fd, &n, sizeof n) < 0 || !E.enabled) return;
  double now = lw_now();
  for (struct lw_output *o = E.outputs; o; o = o->next) {
    if (!o->surface) {
      if (o->closed_n > 0 && o->closed_n <= 3) create_surface(o);
      continue;
    }
    if (o->first_frame_done || now - o->shown_t0 < 4.5) continue;
    if (!o->configured) {
      lw_log("%s: the compositor has not configured Kinetic's layer after %.0f s", o->name, now - o->shown_t0);
      if (remade++ < 3) lw_wl_remap(o);
    } else if (!o->wp) {
      lw_log("%s: no wallpaper would load (%s); showing Omarchy's background instead", o->name,
             E.last_error[0] ? E.last_error : "no error given");
      char err[512];
      if (!lw_wl_output_load(o, "still", false, err, sizeof err)) lw_log("%s: still: %s", o->name, err);
    } else {
      lw_log("%s: %s is loaded but no frame has been drawn yet (%s)", o->name, o->wp_id,
             o->paused ? o->pause_reason : o->frame_cb ? "waiting for the compositor's frame callback" : "not scheduled");
      lw_engine_invalidate(o);
    }
  }
}

static void watch_arm(double seconds) {
  if (watch_fd < 0) {
    watch_fd = lw_debounce_fd();
    lw_loop_add(watch_fd, watch_fire, NULL);
  }
  lw_debounce_arm(watch_fd, seconds);
}

void lw_wl_map_all(bool on) {
  for (struct lw_output *o = E.outputs; o; o = o->next) {
    if (on)
      create_surface(o);
    else
      destroy_surface(o);
  }
}

/* ---------- outputs ---------- */
static void out_geometry(void *d, struct wl_output *w, int32_t x, int32_t y, int32_t pw, int32_t ph, int32_t sub,
                         const char *make, const char *model, int32_t tr) {}
static void out_mode(void *d, struct wl_output *w, uint32_t flags, int32_t width, int32_t height, int32_t refresh) {
  struct lw_output *o = d;
  if (flags & WL_OUTPUT_MODE_CURRENT) o->refresh_mhz = refresh;
}
static void out_done(void *d, struct wl_output *w) {
  struct lw_output *o = d;
  if (E.enabled) create_surface(o);
}
static void out_scale(void *d, struct wl_output *w, int32_t scale) {
  struct lw_output *o = d;
  o->int_scale = scale;
  if (o->frac_scale <= 0) lw_wl_resize(o);
}
static void out_name(void *d, struct wl_output *w, const char *name) {
  struct lw_output *o = d;
  snprintf(o->name, sizeof o->name, "%s", name);
}
static void out_desc(void *d, struct wl_output *w, const char *desc) {}

static const struct wl_output_listener output_listener = {out_geometry, out_mode, out_done, out_scale, out_name, out_desc};

/* ---------- pointer ---------- */
static struct lw_output *output_for(struct wl_surface *s) {
  for (struct lw_output *o = E.outputs; o; o = o->next)
    if (o->surface == s) return o;
  return NULL;
}

static void ptr_move(struct lw_output *o, wl_fixed_t x, wl_fixed_t y) {
  if (!o || o->lw <= 0) return;
  o->ptr_x = lw_clampf((float)(wl_fixed_to_double(x) / o->lw), 0, 1);
  o->ptr_y = lw_clampf(1.0f - (float)(wl_fixed_to_double(y) / o->lh), 0, 1);
  lw_engine_invalidate(o);
}

static void ptr_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y) {
  pointer_output = output_for(s);
  if (cursor_manager) {
    struct wp_cursor_shape_device_v1 *dev = wp_cursor_shape_manager_v1_get_pointer(cursor_manager, p);
    wp_cursor_shape_device_v1_set_shape(dev, serial, WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
    wp_cursor_shape_device_v1_destroy(dev);
  }
  if (!pointer_output) return;
  pointer_output->ptr_inside = true;
  ptr_move(pointer_output, x, y);
}
static void ptr_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s) {
  if (pointer_output) {
    pointer_output->ptr_inside = pointer_output->ptr_down = false;
    lw_engine_invalidate(pointer_output);
  }
  pointer_output = NULL;
}
static void ptr_motion(void *d, struct wl_pointer *p, uint32_t time, wl_fixed_t x, wl_fixed_t y) {
  ptr_move(pointer_output, x, y);
}
static void ptr_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t time, uint32_t button, uint32_t state) {
  if (!pointer_output) return;
  pointer_output->ptr_down = state == WL_POINTER_BUTTON_STATE_PRESSED;
  if (pointer_output->ptr_down) pointer_output->ptr_click = lw_now();
  lw_engine_invalidate(pointer_output);
}
static void ptr_axis(void *d, struct wl_pointer *p, uint32_t time, uint32_t axis, wl_fixed_t v) {}
static void ptr_frame(void *d, struct wl_pointer *p) {}
static void ptr_axis_source(void *d, struct wl_pointer *p, uint32_t s) {}
static void ptr_axis_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) {}
static void ptr_axis_discrete(void *d, struct wl_pointer *p, uint32_t a, int32_t v) {}

static const struct wl_pointer_listener pointer_listener = {
    ptr_enter, ptr_leave, ptr_motion, ptr_button, ptr_axis, ptr_frame, ptr_axis_source, ptr_axis_stop, ptr_axis_discrete};

static void seat_caps(void *d, struct wl_seat *s, uint32_t caps) {
  if ((caps & WL_SEAT_CAPABILITY_POINTER) && !pointer && E.cfg.pointer) {
    pointer = wl_seat_get_pointer(s);
    wl_pointer_add_listener(pointer, &pointer_listener, NULL);
  } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && pointer) {
    wl_pointer_destroy(pointer);
    pointer = NULL;
  }
}
static void seat_name(void *d, struct wl_seat *s, const char *name) {}
static const struct wl_seat_listener seat_listener = {seat_caps, seat_name};

/* ---------- registry ---------- */
static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t version) {
  if (!strcmp(iface, wl_compositor_interface.name)) {
    compositor = wl_registry_bind(r, name, &wl_compositor_interface, 4);
  } else if (!strcmp(iface, zwlr_layer_shell_v1_interface.name)) {
    layer_shell = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, version < 4 ? version : 4);
  } else if (!strcmp(iface, wp_viewporter_interface.name)) {
    viewporter = wl_registry_bind(r, name, &wp_viewporter_interface, 1);
  } else if (!strcmp(iface, wp_fractional_scale_manager_v1_interface.name)) {
    frac_manager = wl_registry_bind(r, name, &wp_fractional_scale_manager_v1_interface, 1);
  } else if (!strcmp(iface, wp_cursor_shape_manager_v1_interface.name)) {
    cursor_manager = wl_registry_bind(r, name, &wp_cursor_shape_manager_v1_interface, 1);
  } else if (!strcmp(iface, wl_seat_interface.name) && !seat) {
    seat = wl_registry_bind(r, name, &wl_seat_interface, version < 5 ? version : 5);
    wl_seat_add_listener(seat, &seat_listener, NULL);
  } else if (!strcmp(iface, wl_output_interface.name) && version >= 4) {
    struct lw_output *o = calloc(1, sizeof *o);
    o->global = name;
    o->int_scale = 1;
    o->adaptive = 1;
    o->ws_id = 1;
    o->ws_smooth = 1;
    o->ptr_x = o->ptr_y = o->ptr_sx = o->ptr_sy = 0.5f;
    o->wl = wl_registry_bind(r, name, &wl_output_interface, 4);
    wl_output_add_listener(o->wl, &output_listener, o);
    struct lw_output **tail = &E.outputs;
    while (*tail) tail = &(*tail)->next;
    *tail = o;
  }
}

static void reg_remove(void *d, struct wl_registry *r, uint32_t name) {
  for (struct lw_output **p = &E.outputs; *p; p = &(*p)->next) {
    struct lw_output *o = *p;
    if (o->global != name) continue;
    destroy_surface(o);
    wl_output_destroy(o->wl);
    *p = o->next;
    free(o);
    lw_engine_arm_timer();
    return;
  }
}

static const struct wl_registry_listener registry_listener = {reg_global, reg_remove};

/* Under uwsm the service starts once the compositor is up and its variables are
 * exported, but a session started another way may get here first: wait for the
 * display a little (about 20 s, backing off) before giving up to systemd's restart. */
static struct wl_display *connect_display(void) {
  double waited = 0, step = 0.1;
  for (int attempt = 0;; attempt++) {
    const char *name = getenv("WAYLAND_DISPLAY");
    struct wl_display *d = wl_display_connect(NULL);
    if (d) {
      snprintf(display_name, sizeof display_name, "%s", name ? name : "wayland-0");
      if (attempt) lw_log("connected to Wayland display %s after %.1f s", display_name, waited);
      return d;
    }
    int err = errno;
    if (waited >= 20) {
      lw_log("cannot connect to Wayland display %s (%s), gave up after %.0f s", name ? name : "(WAYLAND_DISPLAY is not set)",
             strerror(err), waited);
      return NULL;
    }
    if (!attempt)
      lw_log("Wayland display %s is not there yet (%s); waiting for the compositor", name ? name : "(WAYLAND_DISPLAY is not set)",
             strerror(err));
    struct timespec ts = {(time_t)step, (long)((step - (time_t)step) * 1e9)};
    nanosleep(&ts, NULL);
    waited += step;
    step = fmin(step * 2, 2);
  }
}

bool lw_wl_init(void) {
  display = connect_display();
  if (!display) return false;
  egl_display = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, display, NULL);
  if (egl_display == EGL_NO_DISPLAY || !eglInitialize(egl_display, NULL, NULL) || !eglBindAPI(EGL_OPENGL_ES_API)) {
    lw_log("EGL initialization failed");
    return false;
  }
  const EGLint cfg[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8,
                        EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 0, EGL_DEPTH_SIZE, 0, EGL_STENCIL_SIZE, 0,
                        EGL_NONE};
  EGLint n = 0;
  if (!eglChooseConfig(egl_display, cfg, &egl_config, 1, &n) || n < 1) {
    lw_log("no usable EGL config");
    return false;
  }
  egl_context = eglCreateContext(egl_display, egl_config, EGL_NO_CONTEXT, egl_context_attrs);
  if (egl_context == EGL_NO_CONTEXT) {
    lw_log("cannot create a GLES 3 context");
    return false;
  }
  registry = wl_display_get_registry(display);
  wl_registry_add_listener(registry, &registry_listener, NULL);
  wl_display_roundtrip(display);
  if (!compositor || !layer_shell || !viewporter) {
    lw_log("compositor lacks wl_compositor, wlr-layer-shell or wp_viewporter");
    return false;
  }
  wl_display_roundtrip(display); /* output names and modes; surfaces are created on wl_output.done */
  int outputs = 0;
  for (struct lw_output *o = E.outputs; o; o = o->next) outputs++;
  if (!outputs) lw_log("the compositor lists no outputs yet; Kinetic's layers come as outputs appear");
  return true;
}

void lw_wl_fini(void) {
  if (!display) return;
  lw_builder_stop();
  for (struct lw_output *o = E.outputs; o; o = o->next) destroy_surface(o);
  if (egl_context != EGL_NO_CONTEXT) {
    eglMakeCurrent(egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(egl_display, egl_context);
  }
  wl_display_flush(display);
  eglTerminate(egl_display);
  wl_display_disconnect(display);
  display = NULL;
}
