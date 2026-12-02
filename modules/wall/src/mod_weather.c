/* Weather module: the weather now, for wallpapers that follow it live (uWeather).
 *
 * A wallpaper names the choice parameters that can follow the weather (wallpaper.toml:
 * `weather = ["cloudMode", "rainMode"]`, each with an option "live"). While a wallpaper
 * that shows has any of them on "live", the engine runs kinetic-wall-weather (beside
 * this binary, else on PATH) when what it has is older than 20 minutes, then every 20
 * minutes. That helper asks the network for the weather at Omarchy's weather location
 * and writes ~/.local/state/kinetic/wall/weather.json, which this module watches: the
 * weather reaches the shaders whoever wrote the file. Otherwise nothing goes on the
 * network. Changes ease in over half a minute, so a new reading never jumps.
 *
 * uWeather: cloud cover, rain, thunder (0..1), and 1 while the reading is fresh (under
 * three hours old), else 0: the wallpaper falls back to its own settings. uWeather2:
 * sunrise and sunset (local hours, there), wind (0..1, a gale at 1) and temperature (°C).
 *
 * The sun (uSun, every wallpaper, always): sunrise and sunset where you are today, and how
 * high the sun climbs, worked out here from the date and a place, with no network. The place,
 * best first: the coordinates set as Omarchy's weather location, the ones the helper last found
 * for it (place.json: a name looked up, or where geo.omarchy.org places your network), your time
 * zone's (tzdata's zone1970.tab, through its links), the UTC offset's longitude. While a
 * wallpaper that follows the sun (`sun = true`) shows and Omarchy's location has no coordinates,
 * the helper is asked for the place alone (kinetic-wall-weather --place) when what it found is
 * missing or a week old: at most every six hours, the time zone's place until then. */
#include "lw.h"
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define EVERY (20 * 60)   /* seconds between readings while followed */
#define RETRY (5 * 60)    /* after a failed one */
#define STALE (3 * 3600)  /* older than this, a reading no longer counts */

static int ino = -1, timer = -1;
static bool active, fetching;
static time_t written; /* when weather.json was last written (0: never) */
static time_t tried;   /* when the helper last ran: no more often than RETRY, however often a pause ends */

static void file_path(char out[LW_PATH]) { lw_dir_state(out, "weather.json"); }

/* kinetic-wall-weather: beside this binary, else on PATH */
static const char *helper(char path[LW_PATH + 32]) {
  char exe[LW_PATH];
  ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
  if (n > 0) {
    exe[n] = 0;
    char *slash = strrchr(exe, '/');
    if (slash) {
      *slash = 0;
      snprintf(path, LW_PATH + 32, "%s/kinetic-wall-weather", exe);
      if (!access(path, X_OK)) return path;
    }
  }
  return "kinetic-wall-weather";
}

/* A number from the reading, kept in range; anything else (missing, NaN, not a number): def */
static float field(const char *obj, const char *key, float lo, float hi, float def) {
  const char *v = lw_json_get(obj, key);
  if (!v) return def;
  char *end;
  float f = strtof(v, &end);
  return end != v && isfinite(f) ? lw_clampf(f, lo, hi) : def;
}

static void load(void) {
  char path[LW_PATH];
  file_path(path);
  struct stat st;
  size_t len;
  char *s = stat(path, &st) == 0 ? lw_read_file(path, &len) : NULL;
  if (!s) return;
  const char *o = s;
  while (*o == ' ' || *o == '\n' || *o == '\t' || *o == '\r') o++;
  if (*o == '{') {
    struct lw_sys *y = &E.sys;
    written = st.st_mtime;
    y->weather_to[0] = field(o, "clouds", 0, 1, 0);
    y->weather_to[1] = field(o, "rain", 0, 1, 0);
    y->weather_to[2] = field(o, "thunder", 0, 1, 0);
    y->weather_to[3] = difftime(time(NULL), written) < STALE ? 1 : 0;
    y->weather_to[4] = field(o, "sunrise", 0, 24, 6);
    y->weather_to[5] = field(o, "sunset", 0, 24, 18);
    y->weather_to[6] = field(o, "wind", 0, 1, 0.3f);
    y->weather_to[7] = field(o, "temperature", -60, 60, 15);
    if (y->weather[3] == 0) memcpy(y->weather, y->weather_to, sizeof y->weather); /* the first reading: no easing in */
    lw_dbg("weather: clouds %.2f, rain %.2f, thunder %.0f", y->weather_to[0], y->weather_to[1], y->weather_to[2]);
    lw_engine_invalidate(NULL);
  }
  free(s);
}

static void done(void *data, int status, const char *out) {
  fetching = false;
  if (status != 0) {
    lw_log("weather: no reading (%s); trying again in %d minutes", out && *out ? out : "the helper failed", RETRY / 60);
    if (active) lw_debounce_arm(timer, RETRY);
  }
  /* a reading arrives through the file's watch */
}

static void fetch(void) {
  if (fetching) return;
  fetching = true;
  tried = time(NULL);
  char path[LW_PATH + 32];
  const char *bin = helper(path);
  char *argv[] = {(char *)bin, NULL};
  lw_dbg("weather: asking %s", bin);
  lw_run(argv, 40, done, NULL);
}

/* Fetch now if the reading is old (and the last try was not just now), and come back when
 * the next one is due. The timer is armed before the fetch: a helper that fails at once
 * re-arms it for the retry, and that wins. */
static void schedule(void) {
  time_t now = time(NULL);
  double age = written ? difftime(now, written) : 1e9, wait = tried ? RETRY - difftime(now, tried) : 0;
  if (age >= EVERY && wait <= 0) {
    lw_debounce_arm(timer, EVERY);
    fetch();
  } else {
    lw_debounce_arm(timer, fmax(1, fmax(EVERY - age, wait)) + 1);
  }
}

/* A reading too old to count no longer does (the wallpaper's own settings until a new one) */
static void check_stale(void) {
  struct lw_sys *y = &E.sys;
  if (written && difftime(time(NULL), written) >= STALE && y->weather_to[3] > 0) {
    y->weather_to[3] = 0;
    lw_engine_invalidate(NULL);
  }
}

void lw_weather_set_active(bool on) {
  if (on == active || timer < 0) return;
  active = on;
  lw_dbg("weather: %s", on ? "following it live" : "not followed");
  if (on) {
    check_stale();
    schedule();
  } else {
    lw_debounce_arm(timer, 0); /* disarmed */
  }
}

/* ---------- the sun ---------- */
#define PLACE_EVERY (7 * 86400) /* the helper's place is asked for again after a week */
#define PLACE_RETRY (6 * 3600)  /* and not more often than this */
static bool sun_wanted, place_dirty = true, placing;
static int sun_yday = -1, place_rank, omarchy_wd = -1;
static long sun_off = LONG_MIN;
static time_t place_tried, place_written;

static void omarchy_settings(char out[LW_PATH]) {
  const char *st = getenv("XDG_STATE_HOME"), *home = getenv("HOME");
  if (st && *st == '/') snprintf(out, LW_PATH, "%s/omarchy/settings", st);
  else snprintf(out, LW_PATH, "%s/.local/state/omarchy/settings", home ? home : "");
}

/* "latitude" and "longitude" from a JSON file, when both are numbers in range */
static bool coords(const char *path, double *lat, double *lon, time_t *mtime) {
  struct stat st;
  size_t len;
  char *s = stat(path, &st) == 0 && st.st_size < 65536 ? lw_read_file(path, &len) : NULL;
  if (!s) return false;
  const char *o = s;
  while (*o && *o != '{') o++;
  bool ok = false;
  const char *a = *o ? lw_json_get(o, "latitude") : NULL, *b = *o ? lw_json_get(o, "longitude") : NULL;
  if (a && b) {
    char *ea, *eb;
    double la = strtod(a, &ea), lo = strtod(b, &eb);
    ok = ea != a && eb != b && isfinite(la) && isfinite(lo) && fabs(la) <= 90 && fabs(lo) <= 180;
    if (ok) *lat = la, *lon = lo;
  }
  if (ok && mtime) *mtime = st.st_mtime;
  free(s);
  return ok;
}

/* degrees from ISO 6709 digits: DD(D)MM or DD(D)MMSS */
static double dms(const char *d, int n, int deg) {
  if (n != deg + 2 && n != deg + 4) return -1;
  double v = 0, part = 0, scale[3] = {1, 1 / 60.0, 1 / 3600.0};
  for (int i = 0, k = 0, w = deg; i < n; k++, w = 2) {
    part = 0;
    for (int j = 0; j < w; j++, i++) {
      if (d[i] < '0' || d[i] > '9') return -1;
      part = part * 10 + (d[i] - '0');
    }
    v += part * scale[k];
  }
  return v;
}

/* your time zone's place: tzdata's zone1970.tab, through tzdata.zi's links (US/Mountain is
 * America/Denver) */
static bool zone_place(double *lat, double *lon) {
  char name[LW_PATH] = "";
  const char *tz = getenv("TZ");
  if (tz && *tz) snprintf(name, sizeof name, "%s", tz + (*tz == ':'));
  else {
    ssize_t n = readlink("/etc/localtime", name, sizeof name - 1);
    if (n <= 0) return false;
    name[n] = 0;
  }
  const char *z = strstr(name, "zoneinfo/");
  char zone[128];
  snprintf(zone, sizeof zone, "%s", z ? z + 9 : name);
  if (!*zone || *zone == '/') return false;
  size_t len;
  char *zi = lw_read_file("/usr/share/zoneinfo/tzdata.zi", &len);
  for (int hop = 0; zi && hop < 3; hop++) {
    bool linked = false;
    for (char *line = zi; line && *line && !linked;) {
      char *nl = strchr(line, '\n');
      char target[128], link[128];
      if (line[0] == 'L' && line[1] == ' ' && sscanf(line, "L %127s %127s", target, link) == 2 && !strcmp(link, zone)) {
        snprintf(zone, sizeof zone, "%s", target);
        linked = true;
      }
      line = nl ? nl + 1 : NULL;
    }
    if (!linked) break;
  }
  free(zi);
  char *tab = lw_read_file("/usr/share/zoneinfo/zone1970.tab", &len);
  bool ok = false;
  for (char *line = tab; line && *line && !ok;) {
    char *nl = strchr(line, '\n');
    if (nl) *nl = 0;
    char codes[64], pos[32], tzn[128];
    if (*line != '#' && sscanf(line, "%63s %31s %127s", codes, pos, tzn) == 3 && !strcmp(tzn, zone)) {
      const char *p2 = pos + 1;
      while (*p2 && *p2 != '+' && *p2 != '-') p2++;
      double a = *p2 ? dms(pos + 1, (int)(p2 - pos - 1), 2) : -1, b = *p2 ? dms(p2 + 1, (int)strlen(p2 + 1), 3) : -1;
      if (a >= 0 && b >= 0) {
        *lat = pos[0] == '-' ? -a : a;
        *lon = *p2 == '-' ? -b : b;
        ok = true;
      }
    }
    line = nl ? nl + 1 : NULL;
  }
  free(tab);
  return ok;
}

static void load_place(void) {
  char dir[LW_PATH], path[LW_PATH + 32];
  double lat = 0, lon = 0;
  struct lw_sys *y = &E.sys;
  omarchy_settings(dir);
  snprintf(path, sizeof path, "%s/weather.json", dir);
  place_written = 0;
  if (lw_fixed_place(&lat, &lon, NULL)) {
    place_rank = 3, y->sun_from = "KINETIC_PLACE";
  } else if (coords(path, &lat, &lon, NULL)) {
    place_rank = 3, y->sun_from = "omarchy";
  } else {
    lw_dir_state(path, "place.json");
    if (coords(path, &lat, &lon, &place_written)) {
      place_rank = 2, y->sun_from = "weather location";
    } else if (zone_place(&lat, &lon)) {
      place_rank = 1, y->sun_from = "time zone";
    } else {
      time_t now = time(NULL);
      struct tm tm;
      localtime_r(&now, &tm);
      lat = 40, lon = tm.tm_gmtoff / 240.0; /* 15 degrees an hour */
      place_rank = 0, y->sun_from = "utc offset";
    }
  }
  y->sun_lat = lat, y->sun_lon = lon;
  lw_dbg("sun: at %.2f, %.2f (%s)", lat, lon, y->sun_from);
}

/* The sun today, from NOAA Global Monitoring Laboratory's "General Solar Position Calculations"
 * (public domain): the equation of time and the declination for the fractional year at local
 * noon, and the hour angle of sunrise (the sun's center 0.833 degrees under the horizon, for
 * refraction and its radius): within a minute or two */
static void sun_compute(const struct tm *tm) {
  struct lw_sys *y = &E.sys;
  double lat = fmax(-89.9, fmin(89.9, y->sun_lat)) * M_PI / 180, g = 2 * M_PI / 365 * tm->tm_yday;
  double eqt = 229.18 * (0.000075 + 0.001868 * cos(g) - 0.032077 * sin(g) - 0.014615 * cos(2 * g) - 0.040849 * sin(2 * g));
  double dec = 0.006918 - 0.399912 * cos(g) + 0.070257 * sin(g) - 0.006758 * cos(2 * g) + 0.000907 * sin(2 * g) -
               0.002697 * cos(3 * g) + 0.00148 * sin(3 * g);
  double noon = fmod((720 - 4 * y->sun_lon - eqt) / 60 + tm->tm_gmtoff / 3600.0 + 48, 24); /* local clock hours */
  double c = cos(90.833 * M_PI / 180) / (cos(lat) * cos(dec)) - tan(lat) * tan(dec);   /* the hour angle at sunrise */
  double half = c >= 1 ? 0 : c <= -1 ? 12 : acos(c) * 12 / M_PI;                        /* polar night, polar day */
  y->sun[0] = (float)(noon - half);
  y->sun[1] = (float)(noon + half);
  y->sun[2] = (float)(sin(lat) * sin(dec) + cos(lat) * cos(dec));
  y->sun[3] = (float)(sin(lat) * sin(dec) - cos(lat) * cos(dec));
  lw_dbg("sun: rises %.2f, sets %.2f, %.0f degrees high at noon", y->sun[0], y->sun[1], asin(y->sun[2]) * 180 / M_PI);
}

static void place_done(void *data, int status, const char *out) {
  placing = false;
  if (status != 0) lw_log("sun: no place from the helper (%s); the %s's for now", out && *out ? out : "it failed", E.sys.sun_from);
  /* a place arrives through the file's watch */
}

/* Ask the helper for the place when nothing better than the time zone is known, or what it
 * found is a week old (not while it is out for the weather: that run writes the place too) */
static void place_check(void) {
  if (!sun_wanted || place_rank >= 3 || placing || fetching) return;
  time_t now = time(NULL);
  bool stale = place_rank < 2 || difftime(now, place_written) > PLACE_EVERY;
  if (!stale || (place_tried && difftime(now, place_tried) < PLACE_RETRY)) return;
  place_tried = now;
  placing = true;
  char path[LW_PATH + 32];
  char *argv[] = {(char *)helper(path), "--place", NULL};
  lw_dbg("sun: asking %s for the place", argv[0]);
  lw_run(argv, 30, place_done, NULL);
}

void lw_sun_set_wanted(bool on) {
  if (on == sun_wanted) return;
  sun_wanted = on;
  if (on && !place_dirty) place_check(); /* (else the next frame reads the place first, then checks) */
}

/* Once a frame (every render, the offscreen ones too): the place when it changed, the sun
 * when the day, the UTC offset or the place did */
void lw_sun_tick(void) {
  struct tm tm;
  lw_local_time(&tm, NULL);
  bool moved = place_dirty;
  if (place_dirty) {
    place_dirty = false;
    load_place();
  }
  if (moved || tm.tm_yday != sun_yday || tm.tm_gmtoff != sun_off) {
    sun_yday = tm.tm_yday;
    sun_off = tm.tm_gmtoff;
    sun_compute(&tm);
    /* uPlace: whole days from 2000-01-01 to today's local date (exact in a float for ages) */
    struct tm day = {.tm_year = tm.tm_year, .tm_mon = tm.tm_mon, .tm_mday = tm.tm_mday};
    E.sys.place[0] = (float)E.sys.sun_lat, E.sys.place[1] = (float)E.sys.sun_lon;
    E.sys.place[2] = (float)((timegm(&day) - 946684800) / 86400), E.sys.place[3] = (float)(tm.tm_gmtoff / 3600.0);
    place_check();
  }
}

static void on_timer(void *data, uint32_t ev) {
  uint64_t n;
  if (read(timer, &n, sizeof n) < 0) return;
  if (!active) return;
  check_stale();
  schedule();
}

static void on_inotify(void *data, uint32_t ev) {
  char buf[4096] __attribute__((aligned(__alignof__(struct inotify_event))));
  ssize_t n;
  bool ours = false;
  while ((n = read(ino, buf, sizeof buf)) > 0)
    for (char *p = buf; p < buf + n;) {
      struct inotify_event *e = (struct inotify_event *)p;
      if (e->len && e->wd == omarchy_wd && !strcmp(e->name, "weather.json")) place_dirty = true; /* Omarchy's location */
      else if (e->len && !strcmp(e->name, "weather.json")) ours = true;
      else if (e->len && !strcmp(e->name, "place.json")) place_dirty = true;
      p += sizeof *e + e->len;
    }
  if (ours) load();
  if (place_dirty) lw_engine_invalidate(NULL);
}

/* Once a frame, from inside rendering: ease toward the latest reading (about half a minute).
 * It must not ask for a frame itself (that would render again from inside this one): it
 * says it is still easing, and the outputs that follow the weather keep drawing (wayland.c). */
void lw_weather_tick(double dt) {
  struct lw_sys *y = &E.sys;
  float k = 1 - expf(-(float)dt / 8.0f);
  bool moving = false;
  for (int i = 0; i < 8; i++) {
    float d = y->weather_to[i] - y->weather[i];
    if (fabsf(d) < 1e-4f) {
      y->weather[i] = y->weather_to[i];
      continue;
    }
    y->weather[i] += i == 3 ? d : d * k; /* "known" switches at once */
    moving = true;
  }
  y->weather_easing = moving;
}

static bool start(void) {
  char dir[LW_PATH];
  lw_dir_state(dir, "");
  lw_mkdir_p(dir);
  load();
  timer = lw_debounce_fd();
  ino = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
  if (ino < 0 || inotify_add_watch(ino, dir, IN_CLOSE_WRITE | IN_MOVED_TO) < 0) {
    lw_log("weather: cannot watch %s; live weather comes in only when the engine starts", dir);
    if (ino >= 0) close(ino);
    ino = -1;
  } else {
    lw_loop_add(ino, on_inotify, NULL);
    char od[LW_PATH];
    omarchy_settings(od); /* Omarchy's weather location changing moves the sun */
    omarchy_wd = inotify_add_watch(ino, od, IN_CLOSE_WRITE | IN_MOVED_TO);
  }
  if (timer >= 0) lw_loop_add(timer, on_timer, NULL);
  return true;
}

static void stop(void) {
  if (ino >= 0) close(ino);
  if (timer >= 0) close(timer);
  ino = timer = -1;
}

struct lw_module lw_mod_weather = {"weather", start, stop, false};
