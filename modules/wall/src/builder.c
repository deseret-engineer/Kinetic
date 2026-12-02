/* builder.c: programs compiled and linked away from the drawing thread.
 *
 * A wallpaper whose settings are compiled in (specialize) needs new programs whenever one of
 * them changes: hundreds of milliseconds of the driver's compiler on a big wallpaper. Built
 * here, on a thread with its own GL context in the drawing context's share group, the frames
 * keep coming meanwhile with the programs before; the new ones go in together once every one
 * of them is finished (the driver's own compile too: GL_KHR_parallel_shader_compile), handed
 * back through an eventfd in the engine's loop. Without the thread (offscreen: thumbnails,
 * bench, tests) programs are built in place, as before. */
#include "lw.h"

#include <EGL/egl.h>
#include <malloc.h>
#include <EGL/eglext.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

#ifndef GL_COMPLETION_STATUS_KHR
#define GL_COMPLETION_STATUS_KHR 0x91B1
#endif

struct lw_build {
  _Atomic(void *) owner; /* who asked; NULL once it is gone (what was built is thrown away) */
  lw_build_done done;
  int n;
  char **vs, **fs;
  GLuint *prog;
  char **err;
  double t0, took;
  struct lw_build *next;
};

static pthread_t thread;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static struct lw_build *queue, *running, *finished;
static bool started, stopping, parallel, trim;
static GLuint *dead; /* programs to delete here: deleting one can take the drawing thread milliseconds */
static int ndead, capdead;
static int efd = -1;
static GLuint warm_fbo, warm_tex, warm_vao, warm_ubo; /* where each new program draws once */
static void warm(const GLuint *prog, int n);
static EGLDisplay dpy;
static EGLContext ctx = EGL_NO_CONTEXT;

static void drop(struct lw_build *b) {
  for (int i = 0; i < b->n; i++) {
    if (b->prog[i]) glDeleteProgram(b->prog[i]); /* (on the drawing thread: the same share group) */
    free(b->vs[i]);
    free(b->fs[i]);
    free(b->err[i]);
  }
  free(b->vs);
  free(b->fs);
  free(b->prog);
  free(b->err);
  free(b);
}

static void *work(void *arg) {
  (void)arg;
  if (!eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) return NULL;
  /* the driver compiles on threads of its own, as many as it likes; this one waits for them */
  if (parallel) {
    void (*max_threads)(GLuint) = (void (*)(GLuint))eglGetProcAddress("glMaxShaderCompilerThreadsKHR");
    if (max_threads) max_threads(0xFFFFFFFFu);
  }
  pthread_mutex_lock(&mu);
  for (;;) {
    while (!queue && !trim && !ndead && !stopping) pthread_cond_wait(&cv, &mu);
    if (stopping) break;
    if (ndead) {
      GLuint *list = dead;
      int n = ndead;
      dead = NULL, ndead = capdead = 0;
      pthread_mutex_unlock(&mu);
      for (int i = 0; i < n; i++) glDeleteProgram(list[i]);
      glFlush();
      free(list);
      pthread_mutex_lock(&mu);
      continue;
    }
    if (trim) {
      trim = false;
      pthread_mutex_unlock(&mu);
#ifdef __GLIBC__
      malloc_trim(0);
#endif
      pthread_mutex_lock(&mu);
      continue;
    }
    struct lw_build *b = queue;
    queue = b->next;
    b->next = NULL;
    running = b;
    pthread_mutex_unlock(&mu);
    for (int i = 0; i < b->n && atomic_load(&b->owner); i++) {
      b->err[i] = calloc(1, 1024);
      b->prog[i] = b->err[i] ? lw_gl_program(b->vs[i], b->fs[i], b->err[i], 1024) : 0;
    }
    /* finished by the driver as well before the drawing thread takes them: a program still
     * compiling would make its first draw wait for it */
    for (int i = 0; parallel && i < b->n; i++) {
      GLint done = 0;
      for (int k = 0; b->prog[i] && k < 5000; k++) {
        glGetProgramiv(b->prog[i], GL_COMPLETION_STATUS_KHR, &done);
        if (done) break;
        nanosleep(&(struct timespec){0, 2000000}, NULL);
      }
    }
    if (atomic_load(&b->owner)) warm(b->prog, b->n);
    glFinish();
    b->took = lw_now() - b->t0;
    pthread_mutex_lock(&mu);
    running = NULL;
    b->next = finished;
    finished = b;
    uint64_t one = 1;
    if (write(efd, &one, sizeof one) < 0) { /* the counter cannot overflow: read on every wake */
    }
  }
  pthread_mutex_unlock(&mu);
  if (warm_fbo) {
    glDeleteFramebuffers(1, &warm_fbo);
    glDeleteTextures(1, &warm_tex);
    glDeleteVertexArrays(1, &warm_vao);
    glDeleteBuffers(1, &warm_ubo);
    warm_fbo = 0;
  }
  eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  return NULL;
}

/* One draw with each new program, into a pixel: the driver finishes its compile for drawing
 * here (from its cache too, which it otherwise leaves to the first draw), not on the drawing
 * thread. Nothing is read: the result is thrown away. */
static void warm(const GLuint *prog, int n) {
  if (!warm_fbo) {
    glGenTextures(1, &warm_tex);
    glBindTexture(GL_TEXTURE_2D, warm_tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
    glGenFramebuffers(1, &warm_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, warm_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, warm_tex, 0);
    glGenVertexArrays(1, &warm_vao);
    glGenBuffers(1, &warm_ubo); /* the uniform block a program may read (lw_FrameBlock): zeros */
    glBindBuffer(GL_UNIFORM_BUFFER, warm_ubo);
    static const float zero[64 * 4];
    glBufferData(GL_UNIFORM_BUFFER, sizeof zero, zero, GL_STATIC_DRAW);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, warm_fbo);
  glViewport(0, 0, 1, 1);
  glBindVertexArray(warm_vao);
  glBindBufferBase(GL_UNIFORM_BUFFER, 0, warm_ubo);
  for (int i = 0; i < n; i++) {
    if (!prog[i]) continue;
    glUseProgram(prog[i]);
    glDrawArrays(GL_TRIANGLES, 0, 3);
  }
  glUseProgram(0);
}

/* the loop: hand what is finished to whoever asked (in the order asked) */
static void on_done(void *data, uint32_t ev) {
  (void)data, (void)ev;
  uint64_t n;
  if (read(efd, &n, sizeof n) < 0) {
  }
  pthread_mutex_lock(&mu);
  struct lw_build *list = finished, *rev = NULL;
  finished = NULL;
  pthread_mutex_unlock(&mu);
  while (list) { /* finished is newest first */
    struct lw_build *next = list->next;
    list->next = rev;
    rev = list;
    list = next;
  }
  for (struct lw_build *b = rev, *next; b; b = next) {
    next = b->next;
    void *owner = atomic_load(&b->owner);
    if (owner) {
      b->done(owner, b->n, b->prog, (const char *const *)b->err, b->took);
      memset(b->prog, 0, sizeof *b->prog * (size_t)b->n); /* the owner has them now */
    }
    drop(b);
  }
}

bool lw_builder_start(void *display, void *config, void *share) {
  if (started) return true;
  dpy = display;
  const char *exts = eglQueryString(dpy, EGL_EXTENSIONS);
  if (!exts || !strstr(exts, "EGL_KHR_surfaceless_context")) return false;
  static const EGLint attrs[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE};
  ctx = eglCreateContext(dpy, (EGLConfig)config, (EGLContext)share, attrs);
  if (ctx == EGL_NO_CONTEXT) return false;
  parallel = lw_gl_has_ext("GL_KHR_parallel_shader_compile");
  efd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  if (efd < 0 || pthread_create(&thread, NULL, work, NULL)) {
    if (efd >= 0) close(efd);
    efd = -1;
    eglDestroyContext(dpy, ctx);
    ctx = EGL_NO_CONTEXT;
    return false;
  }
  lw_loop_add(efd, on_done, NULL);
  started = true;
  return true;
}

void lw_builder_stop(void) {
  if (!started) return;
  pthread_mutex_lock(&mu);
  stopping = true;
  for (struct lw_build *b = queue; b; b = b->next) atomic_store(&b->owner, NULL);
  if (running) atomic_store(&running->owner, NULL);
  pthread_cond_signal(&cv);
  pthread_mutex_unlock(&mu);
  pthread_join(thread, NULL);
  while (queue) {
    struct lw_build *b = queue;
    queue = b->next;
    drop(b);
  }
  while (finished) {
    struct lw_build *b = finished;
    finished = b->next;
    drop(b);
  }
  for (int i = 0; i < ndead; i++) glDeleteProgram(dead[i]); /* (the drawing context is current: the same share group) */
  free(dead);
  dead = NULL, ndead = capdead = 0;
  eglDestroyContext(dpy, ctx);
  ctx = EGL_NO_CONTEXT;
  started = false;
}

bool lw_builder_on(void) { return started; }

/* programs no longer drawn with: deleted on the builder's thread (here without one) */
void lw_builder_discard(const GLuint *prog, int n) {
  int i = 0;
  pthread_mutex_lock(&mu);
  for (; started && i < n; i++) {
    if (!prog[i]) continue;
    if (ndead == capdead) {
      int cap = capdead ? capdead * 2 : 32;
      GLuint *grown = realloc(dead, sizeof *dead * (size_t)cap);
      if (!grown) break;
      dead = grown, capdead = cap;
    }
    dead[ndead++] = prog[i];
  }
  if (started) pthread_cond_signal(&cv);
  pthread_mutex_unlock(&mu);
  for (; i < n; i++) /* no thread (or no room): here */
    if (prog[i]) glDeleteProgram(prog[i]);
}

/* what malloc holds free, back to the system, on the builder's thread (false: no thread) */
bool lw_builder_trim(void) {
  if (!started) return false;
  pthread_mutex_lock(&mu);
  trim = true;
  pthread_cond_signal(&cv);
  pthread_mutex_unlock(&mu);
  return true;
}

/* n programs from their sources (taken: freed here), for owner; done is called on the loop
 * with them, all built or not, unless lw_builder_forget(owner) came first */
bool lw_builder_submit(void *owner, int n, char **vs, char **fs, lw_build_done done) {
  struct lw_build *b = calloc(1, sizeof *b);
  if (!b || !started) {
    free(b);
    return false;
  }
  b->n = n;
  b->vs = vs, b->fs = fs;
  b->prog = calloc((size_t)n, sizeof *b->prog);
  b->err = calloc((size_t)n, sizeof *b->err);
  if (!b->prog || !b->err) {
    free(b->prog);
    free(b->err);
    free(b);
    return false;
  }
  b->done = done;
  b->t0 = lw_now();
  atomic_store(&b->owner, owner);
  pthread_mutex_lock(&mu);
  struct lw_build **at = &queue;
  while (*at) at = &(*at)->next;
  *at = b;
  pthread_cond_signal(&cv);
  pthread_mutex_unlock(&mu);
  return true;
}

/* owner is going: nothing it asked for comes back to it */
void lw_builder_forget(void *owner) {
  if (!started) return;
  pthread_mutex_lock(&mu);
  for (struct lw_build *b = queue; b; b = b->next)
    if (atomic_load(&b->owner) == owner) atomic_store(&b->owner, NULL);
  if (running && atomic_load(&running->owner) == owner) atomic_store(&running->owner, NULL);
  for (struct lw_build *b = finished; b; b = b->next)
    if (atomic_load(&b->owner) == owner) atomic_store(&b->owner, NULL);
  pthread_mutex_unlock(&mu);
}
