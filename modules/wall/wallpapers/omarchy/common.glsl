// Shared by every pass and stage of the Omarchy wallpaper: the world right now (the time,
// the weather, the moon, each set by hand or live), the sky's colors, the transition a
// workspace switch (or a theme change, a beat, a click) sets off, where the mark is and how
// it is turned, and the camera. om_setup() works it all out once a frame (frame.frag); every
// other pass reads it back (om_load).
// World: y up, the sea at y = 0, the camera looking down -z at the mark. The mark is
// measured in blocks (15 across) from its center.
//
// What makes it cheap: the sky is drawn into its own buffer every few frames (it hardly
// moves), the mark is drawn as the 13 boxes it is made of rather than marched, everything
// shiny reads one small picture of the world around (env), and the last pass is little more
// than a few texture reads a pixel.

const float PI = 3.14159265;
const float BLOCK = 0.13;   // one block of the mark, in world units, at Size 1

// ---------- live: the world, or the settings ----------
// A reading of the weather counts once the engine has one; until then, the settings.
bool om_known() { return uWeather.w > 0.5; }
bool om_liveTime() { return live > 0.5 || timeMode < 0.5; }
bool om_liveMode(float mode) { return (live > 0.5 || mode > 0.5) && om_known(); }
float om_cover() { return om_liveMode(cloudMode) ? uWeather.x : clouds; }
float om_rainNow() { return om_liveMode(rainMode) ? uWeather.y : rain; }
float om_windNow() { return live > 0.5 && om_known() ? uWeather2.z * 2.0 : wind; }
float om_thunderNow() {
  if (om_liveMode(rainMode)) return uWeather.z;
  return storm > 0.5 ? smoothstep(0.7, 0.95, rain) : 0.0;
}
// Snow: asked for, or (auto) live rain below 1 °C
bool om_snowing() {
  if (precip > 1.5) return true;
  return precip < 0.5 && om_liveMode(rainMode) && uWeather2.w < 1.0;
}
// ---------- the real sky: where the sun, the moon and the stars are ----------
// The hour the sky is drawn for (local clock hours): live, now; a set hour, on a standard day
// laid over today's real one (6 is today's sunrise, 18 its sunset, the hours between spread
// evenly, the night's likewise), so a preset's hour means the same light in any season and
// anywhere, while the sun, the moon and the stars are where they really are at that time.
float om_skyHour() {
  if (om_liveTime()) return uDayTime;
  float day = clamp(uSun.y - uSun.x, 0.5, 23.5), h = mod(hour, 24.0);
  if (h >= 6.0 && h <= 18.0) return uSun.x + (h - 6.0) / 12.0 * day;
  return mod(uSun.y + mod(h - 18.0, 24.0) / 12.0 * (24.0 - day), 24.0);
}
// Days from J2000.0 (2000-01-01 12:00 UT) at local hour h of today, as whole days (exact in a
// float) and the rest, so that fast angles keep their precision (uPlace: the engine's place,
// today's date, the UTC offset)
const float DEG = PI / 180.0;
vec2 om_jday(float h) { return vec2(uPlace.z, (h - uPlace.w) / 24.0 - 0.5); }
// a + rate * days, in radians, the whole days' part reduced apart
float om_ang(float a, float rate, vec2 d) { return mod(a + mod(rate * d.x, 360.0) + rate * d.y, 360.0) * DEG; }
// local sidereal time (IAU's GMST, plus the longitude), radians
float om_lst(vec2 d) { return om_ang(280.46061837 + uPlace.y, 0.98564736629, d) + d.y * 360.0 * DEG; }
// Which way the view looks (Looking toward): its azimuth, radians from north through east. The
// frame pass works it out (om_setup) and every other pass reads it back (om_load); east until then.
float gHeading = 1.5707963;
// a direction given by how far east, north and up it goes, in the world: ahead (-z) is the
// heading, right (+x) a quarter turn clockwise from it
vec3 om_enuToWorld(float east, float north, float up) {
  float c = cos(gHeading), s = sin(gHeading);
  return vec3(c * east - s * north, up, -(s * east + c * north));
}
// and back: a world direction's azimuth (radians from north through east)
float om_azimuth(vec3 w) {
  float c = cos(gHeading), s = sin(gHeading);
  return atan(c * w.x - s * w.z, -s * w.x - c * w.z);
}
// A direction on the celestial sphere (unit vector, equator of date: x to the equinox, z to
// the pole) as the world sees it at sidereal time lst, up being up
vec3 om_eqToWorld(vec3 q, float lst) {
  float lat = uPlace.x * DEG, c = cos(lst), s = sin(lst);
  float hx = c * q.x + s * q.y, hy = c * q.y - s * q.x;                   // cos dec cos H, -cos dec sin H
  float north = q.z * cos(lat) - hx * sin(lat), up = q.z * sin(lat) + hx * cos(lat);
  return om_enuToWorld(hy, north, up);
}
vec3 om_eclToEq(float lon, float lat, float ecl) {
  vec3 v = vec3(cos(lat) * cos(lon), cos(lat) * sin(lon), sin(lat));
  return vec3(v.x, v.y * cos(ecl) - v.z * sin(ecl), v.y * sin(ecl) + v.z * cos(ecl));
}
// The sun and the moon at local hour h, from Paul Schlyter's "How to compute planetary
// positions" (the sun to about an arcminute; the moon to a few, with its twelve largest
// perturbations and the parallax that lowers it by up to a degree near the horizon). toSun,
// toMoon: world directions; returns the moon's lit fraction (0 new .. 1 full)
float om_sunMoon(float h, out vec3 toSun, out vec3 toMoon) {
  vec2 d = om_jday(h), ds = d + vec2(0.0, 1.5);                           // (Schlyter counts from 1999-12-31 0:00)
  float lst = om_lst(d), ecl = (23.4393 - 3.563e-7 * (ds.x + ds.y)) * DEG;
  // the sun
  float ws = (282.9404 + 4.70935e-5 * (ds.x + ds.y)) * DEG, es = 0.016709;
  float Ms = om_ang(356.0470, 0.9856002585, ds);
  float E = Ms + es * sin(Ms) * (1.0 + es * cos(Ms));
  float sv = atan(sqrt(1.0 - es * es) * sin(E), cos(E) - es);
  toSun = om_eqToWorld(om_eclToEq(sv + ws, 0.0, ecl), lst);
  // the moon
  float N = om_ang(125.1228, -0.0529538083, ds), wm = om_ang(318.0634, 0.1643573223, ds);
  float Mm = om_ang(115.3654, 13.0649929509, ds), em = 0.0549, inc = 5.1454 * DEG;
  E = Mm + em * sin(Mm) * (1.0 + em * cos(Mm));
  E -= (E - em * sin(E) - Mm) / (1.0 - em * cos(E));
  float xv = 60.2666 * (cos(E) - em), yv = 60.2666 * sqrt(1.0 - em * em) * sin(E);
  float v = atan(yv, xv), r = length(vec2(xv, yv)), vw = v + wm;
  vec3 hp = r * vec3(cos(N) * cos(vw) - sin(N) * sin(vw) * cos(inc), sin(N) * cos(vw) + cos(N) * sin(vw) * cos(inc), sin(vw) * sin(inc));
  float lon = atan(hp.y, hp.x), lat = atan(hp.z, length(hp.xy));
  float Ls = Ms + ws, Lm = Mm + wm + N, D = Lm - Ls, F = Lm - N;
  lon += (-1.274 * sin(Mm - 2.0 * D) + 0.658 * sin(2.0 * D) - 0.186 * sin(Ms) - 0.059 * sin(2.0 * Mm - 2.0 * D)
          - 0.057 * sin(Mm - 2.0 * D + Ms) + 0.053 * sin(Mm + 2.0 * D) + 0.046 * sin(2.0 * D - Ms) + 0.041 * sin(Mm - Ms)
          - 0.035 * sin(D) - 0.031 * sin(Mm + Ms) - 0.015 * sin(2.0 * F - 2.0 * D) + 0.011 * sin(Mm - 4.0 * D)) * DEG;
  lat += (-0.173 * sin(F - 2.0 * D) - 0.055 * sin(Mm - F - 2.0 * D) - 0.046 * sin(Mm + F - 2.0 * D)
          + 0.033 * sin(F + 2.0 * D) + 0.017 * sin(2.0 * Mm + F)) * DEG;
  r += -0.58 * cos(Mm - 2.0 * D) - 0.46 * cos(2.0 * D);
  // seen from where you are on the Earth's surface, not its center
  vec3 geo = om_eqToWorld(om_eclToEq(lon, lat, ecl), lst);
  toMoon = normalize(geo * r - vec3(0.0, 1.0, 0.0));
  return 0.5 - 0.5 * dot(toSun, toMoon);
}
// the celestial pole, in the world (the moon's north and the stars turn about it)
vec3 om_pole() { return om_enuToWorld(0.0, cos(uPlace.x * DEG), sin(uPlace.x * DEG)); }

// The heading to look toward (Looking toward): one way, or following the sky: the sun while it
// is up or near (sunrise ahead, across the day, sunset ahead), the moon at night while it is up
// (moonrise to moonset), where the sun is under the horizon otherwise; the one followed a little
// right of the mark, so the mark never hides it. sun, moon: their world directions now.
float om_headingFor(vec3 sun, vec3 moonDir) {
  int f = int(heading + 0.5);
  if (f > 0) return float(f) * 0.5 * PI - (f == 4 ? 2.0 * PI : 0.0);   // east, south, west, north
  // (turned toward each a little before it rises, so each rise is framed, the turns made in the dark)
  float day = smoothstep(-0.2, -0.03, sun.y);
  float m = (1.0 - day) * (moon > 1.5 ? 0.0 : smoothstep(-0.12, -0.02, moonDir.y));
  float as = om_azimuth(sun), am = om_azimuth(moonDir);
  vec2 v = vec2(sin(as), cos(as)) * (1.0 - m) + vec2(sin(am), cos(am)) * m;
  if (dot(v, v) < 1e-6) v = vec2(sin(as), cos(as));
  return atan(v.x, v.y) - 18.0 * DEG;
}

// by the Quality setting
int om_q(int low, int medium, int high, int ultra) {
  return quality < 0.5 ? low : quality < 1.5 ? medium : quality < 2.5 ? high : ultra;
}
// what sound moves (Sound moves): 1 glow, 2 the sea, 4 the equalizer, 8 the camera, 16 lightning;
// nothing while the wallpaper does not listen (lw_hears is compiled in: so is all of this)
bool om_snd(int bit) { return lw_hears && (int(soundMoves + 0.5) & bit) != 0; }
// whether transition mode m is playing: false outright (its code compiled away) unless the
// setting can choose it
bool om_mode(int m);

// ---------- Omarchy's mark ----------
// Its 15 x 15 blocks (Omarchy's icon.png), a row a number, bit x for column x; selects rather
// than an array, which some GPUs keep in slow memory when indexed per pixel.
bool om_block(ivec2 c) {
  if (c.x < 0 || c.y < 0 || c.x > 14 || c.y > 14) return false;
  int y = 14 - c.y, r = 0x5005;
  r = y == 7 ? 0x5007 : r;
  r = y == 1 || y == 13 ? 0x4081 : r;
  r = y == 0 ? 0x7FFF : r;
  r = y == 2 ? 0x58FD : r;
  r = y == 12 ? 0x5FFD : r;
  r = y == 14 ? 0x7EFF : r;
  return ((r >> c.x) & 1) != 0;
}
float om_rect(vec2 p, vec2 c, vec2 h) {
  vec2 q = abs(p - c) - h;
  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0);
}
// a rectangle at c, half size h, its corners rounded by rr: the distance to it, and which way it
// grows (when it is the nearest so far)
void om_rectG(vec2 p, vec2 c, vec2 h, float rr, inout float d, inout vec2 g) {
  vec2 s = p - c, q = abs(s) - (h - rr), m = max(q, 0.0);
  float dd = length(m) + min(max(q.x, q.y), 0.0) - rr;
  if (dd < d) {
    d = dd;
    g = max(q.x, q.y) > 0.0 ? sign(s) * m / max(length(m), 1e-6) : (q.x > q.y ? vec2(sign(s.x), 0.0) : vec2(0.0, sign(s.y)));
  }
}
// ---------- a logo of your own (Logo: a shape, your text or your image) ----------
// The engine draws it as blocks into channel 6 (@logo, 64 x 32, logo.c) of the passes that place
// or draw the mark (frame, outline, mark, mirror, sparks, cubes; never another pass: their slot 6
// holds something else): its cells (x < 32, y < 32, from the bottom: red where filled), the boxes
// they make (x 32.., rows 0..2: x0, y0, x1, y1 in cells), its filled cells in turn (x 32.., rows
// 4..19), and how big it is (63,31: columns, rows, boxes; 62,31: filled cells, low and high byte).
// It sits in the middle of Omarchy's 15 x 15 blocks, its long side as long, so everything sized
// for Omarchy's mark fits it. Compiled in only while Logo is not Omarchy's (logo is a constant).
const int OM_LOGO_BOXES = 96, OM_LOGO_BLOCKS = 512;
bool om_logoOwn() { return logo > 0.5; }
ivec4 om_logoAt(int x, int y) { return ivec4(texelFetch(iChannel6, ivec2(x, y), 0) * 255.0 + 0.5); }
ivec4 om_logoSize() {                                                      // columns, rows, boxes, filled cells
  ivec4 m = om_logoAt(63, 31), f = om_logoAt(62, 31);
  return ivec4(max(m.x, 1), max(m.y, 1), m.z, f.x + f.y * 256);
}
float om_logoCell(ivec4 s) { return 15.0 / float(max(s.x, s.y)); }    // a cell, in blocks
vec2 om_logoCorner(ivec4 s) { return (15.0 - vec2(s.xy) * om_logoCell(s)) * 0.5; }
bool om_logoFilled(ivec2 c, ivec4 s) { return c.x >= 0 && c.y >= 0 && c.x < s.x && c.y < s.y && om_logoAt(c.x, c.y).x > 127; }
vec2 om_logoHalf() { ivec4 s = om_logoSize(); return vec2(s.xy) * om_logoCell(s) * 0.5; }   // half its width and height, in blocks
// its outline (as om_mark2G): each filled cell a box, reaching half a cell into its filled
// neighbors so that rounded corners show only where the logo's own corners are; only the cells
// round this one are looked at, so past a cell away it says a cell (less than it is: safe to step by)
float om_logo2G(vec2 b, out vec2 g) {
  ivec4 s = om_logoSize();
  float cs = om_logoCell(s), rc = min(min(bevel * 0.45, 0.2) * 0.6 / cs, 0.45), d = 1e9;
  vec2 p = (b - om_logoCorner(s)) / cs;
  ivec2 ci = ivec2(floor(p));
  g = vec2(0.0, 1.0);
  for (int dy = -1; dy <= 1; dy++)
    for (int dx = -1; dx <= 1; dx++) {
      ivec2 c = ci + ivec2(dx, dy);
      if (!om_logoFilled(c, s)) continue;
      vec2 lo = vec2(c) - vec2(om_logoFilled(c - ivec2(1, 0), s) ? 0.5 : 0.0, om_logoFilled(c - ivec2(0, 1), s) ? 0.5 : 0.0);
      vec2 hi = vec2(c) + 1.0 + vec2(om_logoFilled(c + ivec2(1, 0), s) ? 0.5 : 0.0, om_logoFilled(c + ivec2(0, 1), s) ? 0.5 : 0.0);
      om_rectG(p, (lo + hi) * 0.5, (hi - lo) * 0.5, rc, d, g);
    }
  return min(d, 1.0) * cs;
}
// box i of its boxes, as om_markBox (blocks from the 15 x 15 square's corner)
void om_logoBox(int i, out vec2 c, out vec2 h) {
  ivec4 s = om_logoSize(), bx = om_logoAt(32 + i % 32, i / 32);
  float cs = om_logoCell(s);
  vec2 lo = om_logoCorner(s) + vec2(bx.xy) * cs, hi = om_logoCorner(s) + vec2(bx.zw) * cs;
  c = (lo + hi) * 0.5;
  h = (hi - lo) * 0.5;
}
// its n-th filled cell's center (blocks from the mark's center) and half its size, for the cubes
vec3 om_logoBlock(int n, out float half_) {
  ivec4 s = om_logoSize();
  float cs = om_logoCell(s);
  ivec2 c = om_logoAt(32 + n % 32, 4 + n / 32).xy;
  half_ = 0.47 * cs;
  return vec3(om_logoCorner(s) + (vec2(c) + 0.5) * cs - 7.5, 0.0);
}

// The mark's outline, in blocks from its bottom-left corner: its distance (negative inside) and
// gradient, the nearest of 13 rectangles' (checked block by block against the icon; only the
// outline pass works this out, everything else reads it from there). Its outer corners are rounded as its front and back edges are (Rounded edges), so
// no corner is sharper than a pixel; a piece that meets another along its side reaches into it,
// so that its own rounded corners stay hidden there.
float om_mark2G(vec2 b, out vec2 g) {
  if (om_logoOwn()) return om_logo2G(b, g);
  float d = 1e9, rr = min(bevel * 0.45, 0.2) * 0.6;
  g = vec2(0.0, 1.0);
  om_rectG(b, vec2(0.5, 7.5), vec2(0.5, 7.5), rr, d, g);      // the left side
  om_rectG(b, vec2(14.5, 7.5), vec2(0.5, 7.5), rr, d, g);     // the right side
  om_rectG(b, vec2(7.5, 14.5), vec2(7.5, 0.5), rr, d, g);     // the top
  om_rectG(b, vec2(4.0, 0.5), vec2(4.0, 0.5), rr, d, g);      // the bottom, left of its gap
  om_rectG(b, vec2(12.0, 0.5), vec2(3.0, 0.5), rr, d, g);     // and right of it
  om_rectG(b, vec2(7.5, 13.25), vec2(0.5, 1.25), rr, d, g);   // down from the top (into it)
  om_rectG(b, vec2(5.0, 12.5), vec2(3.0, 0.5), rr, d, g);     // inside: the top, left
  om_rectG(b, vec2(12.0, 12.5), vec2(1.0, 0.5), rr, d, g);    // and right
  om_rectG(b, vec2(2.5, 7.5), vec2(0.5, 5.5), rr, d, g);      // inside: the left
  om_rectG(b, vec2(12.5, 7.5), vec2(0.5, 5.5), rr, d, g);     // the right
  om_rectG(b, vec2(7.5, 2.5), vec2(5.5, 0.5), rr, d, g);      // the bottom
  om_rectG(b, vec2(7.5, 1.25), vec2(0.5, 0.75), rr, d, g);    // up from the bottom (into the bottom's left part)
  om_rectG(b, vec2(1.5, 7.5), vec2(1.0, 0.5), rr, d, g);      // the notch on the left (into both sides)
  return d;
}
// The same outline as 13 boxes that do not overlap, for drawing it: box i's center and half
// size, in blocks from the bottom-left corner (checked block by block against the icon)
void om_markBox(int i, out vec2 c, out vec2 h) {
  if (om_logoOwn()) { om_logoBox(i, c, h); return; }
  c = vec2(1.5, 7.5); h = vec2(0.5, 0.5);                         // 12: the notch on the left
  if (i == 0) { c = vec2(0.5, 7.5); h = vec2(0.5, 7.5); }         // the left side
  else if (i == 1) { c = vec2(14.5, 7.5); h = vec2(0.5, 7.5); }   // the right side
  else if (i == 2) { c = vec2(7.5, 14.5); h = vec2(6.5, 0.5); }   // the top, between them
  else if (i == 3) { c = vec2(4.5, 0.5); h = vec2(3.5, 0.5); }    // the bottom, left of its gap
  else if (i == 4) { c = vec2(11.5, 0.5); h = vec2(2.5, 0.5); }   // and right of it
  else if (i == 5) { c = vec2(7.5, 13.5); h = vec2(0.5, 0.5); }   // down from the top
  else if (i == 6) { c = vec2(5.0, 12.5); h = vec2(3.0, 0.5); }   // inside: the top, left
  else if (i == 7) { c = vec2(12.0, 12.5); h = vec2(1.0, 0.5); }  // and right
  else if (i == 8) { c = vec2(2.5, 7.5); h = vec2(0.5, 4.5); }    // inside: the left
  else if (i == 9) { c = vec2(12.5, 7.5); h = vec2(0.5, 4.5); }   // the right
  else if (i == 10) { c = vec2(7.5, 2.5); h = vec2(5.5, 0.5); }   // the bottom
  else if (i == 11) { c = vec2(7.5, 1.5); h = vec2(0.5, 0.5); }   // up from the bottom
}
// The n-th of its 95 filled blocks (counting rows from the bottom), for the cubes
ivec2 om_nthBlock(int n) {
  for (int y = 0; y < 15; y++)
    for (int x = 0; x < 15; x++)
      if (om_block(ivec2(x, y))) { if (n == 0) return ivec2(x, y); n--; }
  return ivec2(0, 14);
}

// a point on the mark's surface (blocks from its center), for particle id: a block found at
// random, a point on its front face mostly, some on its back and within
vec3 om_homeOn(int id) {
  float side = lw_rand(id, 41), half_ = thickness * 0.5;
  float z = side < 0.8 ? half_ : side < 0.9 ? -half_ : (lw_rand(id, 43) * 2.0 - 1.0) * half_;
  if (om_logoOwn()) {                                                      // your logo: a filled cell at random
    ivec4 s = om_logoSize();
    float cs = om_logoCell(s);
    int n = min(int(lw_rand(id, 101) * float(s.w)), max(s.w - 1, 0));
    vec2 c = vec2(om_logoAt(32 + n % 32, 4 + n / 32).xy);
    return vec3(om_logoCorner(s) + (c + vec2(lw_rand(id, 31), lw_rand(id, 37))) * cs - 7.5, z);
  }
  ivec2 c = ivec2(0, 14);
  for (int k = 0; k < 24; k++) {
    ivec2 t = min(ivec2(int(lw_rand(id, 101 + k) * 15.0), int(lw_rand(id, 211 + k) * 15.0)), ivec2(14));
    if (om_block(t)) { c = t; break; }
  }
  return vec3(vec2(c) + vec2(lw_rand(id, 31), lw_rand(id, 37)) - 7.5, z);
}

// The glint across the mark when the window focus changes (Glint on focus): every time, or now
// and then (one change in five, picked by when it came: the same all through its sweep)
bool om_glintOn() {
  if (focusGlint < 0.5 || uFocus >= 0.9) return false;
  return focusGlint > 1.5 || lw_hash(vec2(floor(iDate.w - uFocus + 0.5), 5.3)) < 0.2;
}

// The mark's color, linear, at b (blocks from its corner)
vec3 om_markColor(vec2 b) {
  vec3 c = colors < 0.5 ? uAccent
         : colors < 1.5 ? lw_palette(b.x / 15.0 * 0.5 + b.y / 15.0 * 0.3 + iTime * 0.01)
         : colors < 2.5 ? vec3(0.62, 0.808, 0.416)                       // Omarchy's green, #9ece6a
         : tint;
  return pow(max(c, vec3(0.0)), vec3(2.2));
}

// ---------- what this frame holds (om_setup) ----------
vec3 gC;            // the mark's center
mat3 gR;            // its rotation: blocks -> world
float gS;           // world units per block
vec3 gSun, gMoon, gSunCol, gMoonCol;
float gDay, gCover, gRain, gThunder, gOver, gFlash, gWind, gPhase;
bool gSnow;
vec3 gRo, gFw, gRt, gUp;     // the camera: where it is, ahead, right and up
float gFocal;                // its lens
vec3 gZen, gHor, gGrey;      // the sky's gradient: overhead, at the horizon, overcast
vec3 gGlowSky;               // the horizon's glow on the sun's side (dawn and dusk)
// the transition: gTrK 0..1 through it (or -1: none), gTrE out and back (0 -> amount -> 0),
// gTrAmp its amount (1, less for a beat), gTrMode 0 particles, 1 cubes, 2 turn, 3 flip, 4 dive,
// 5 glitch, gTrSign which way it turns
float gTrK, gTrE, gTrAmp, gTrSign;
int gTrMode;
vec2 gRing;                  // where the water was last struck (the mark diving)
float gRingAge;
vec3 gAmb, gDeep, gGlowCol;  // the sky's light, the deep water, the mark's glow
bool gHide;                  // the mark is away: in pieces (cubes)
float gDissolve;             // particles: how far it has come apart (0 whole .. 1 all particles)
float gKick;                 // the camera's kick with the beat (Sound moves: camera)
vec4 gMarkBox, gMirrorBox;   // where on screen the mark and its reflection can be (lo.xy, hi.xy)
vec3 gCRest;                 // (the frame pass) the mark's center, not diving nor jumping about

float om_fbm(vec2 p, int oct) {
  float a = 0.5, s = 0.0;
  for (int i = 0; i < 8; i++) {
    if (i >= oct) break;
    s += a * lw_noise(p);
    p = mat2(1.6, 1.2, -1.2, 1.6) * p + vec2(17.3, 9.1);
    a *= 0.5;
  }
  return s;
}

// Cheap math for the last pass, where every pixel counts: the GPU's transcendental unit is a
// fraction of its arithmetic, so the sea leans on multiplies.
// log2, from the float's own bits (within 0.09): no transcendental at all
float om_log2(float x) { return float(floatBitsToInt(x)) / 8388608.0 - 127.0; }
// x^(2^k) by squaring: a highlight's falloff without exp or pow
float om_pow64(float x) { x *= x; x *= x; x *= x; x *= x; x *= x; return x * x; }
// a soft bump of x = distance squared over its width squared (1 at 0, 0 from 4 on)
float om_bump(float x) { float k = max(1.0 - x * 0.25, 0.0); k *= k; return k * k; }

// The sky's gradient, once a frame: by the sun's height (day, the golden hour, dusk, the blue
// hour, night), or in the theme's colors, going gray when it is overcast
void om_skyColors() {
  float e = gSun.y;
  float dusk = exp(-e * e * 28.0) * smoothstep(-0.32, -0.03, e);        // the sun near the horizon, or just under it
  if (sky > 0.5 && sky < 1.5) {
    vec3 bg = pow(uBackground, vec3(2.2)), ac = pow(uAccent, vec3(2.2)), bl = pow(uPalette[4], vec3(2.2));
    gZen = mix(bg * 0.5, bl * 0.55, gDay);
    gHor = mix(bg * 1.2 + ac * 0.04, mix(bl, vec3(1.0), 0.45) * 0.7, gDay);
    gGlowSky = ac * dusk * 0.9;
  } else {
    gZen = mix(vec3(0.0012, 0.0022, 0.0075), vec3(0.040, 0.125, 0.40), gDay);
    gHor = mix(vec3(0.0050, 0.0085, 0.020), vec3(0.36, 0.52, 0.76), gDay);
    gHor = mix(gHor, vec3(0.62, 0.34, 0.30), dusk * 0.55);                // dusk's rose at the horizon all round
    gZen = mix(gZen, vec3(0.055, 0.065, 0.20), dusk * 0.5);               // and its violet overhead
    gGlowSky = vec3(1.0, 0.42, 0.12) * dusk * 1.4;                         // and the fire on the sun's side
  }
  gHor += gMoonCol * 0.04;                                                   // moonlight on the haze
  gGrey = vec3(lw_luma(mix(gHor, gZen, 0.4))) * mix(0.25, 0.85, gDay) * (gSnow ? 1.3 : 1.0);
}
// ... and in a direction (no sun disk, moon, stars or clouds)
vec3 om_skyBase(vec3 rd) {
  float y = clamp(rd.y, 0.0, 1.0), k = 1.0 - y;
  float hz = k * k * k;                                                       // the horizon's band
  vec3 c = mix(gZen, gHor, hz * k);
  float s = max(dot(rd, gSun), 0.0), s2 = s * s, s4 = s2 * s2;
  c += gGlowSky * s4 * hz + gSunCol * 0.02 * s4;                             // brighter and warmer toward the sun
  return mix(c, gGrey, gOver * 0.85);
}

// Lightning: now and then while it thunders, a double flash; with sound, on loud beats too
float om_flashNow() {
  float f = 0.0;
  if (gThunder > 0.0) {
    float slot = floor(iTime / 5.0);
    if (lw_hash(vec2(slot, 3.7)) < gThunder * 0.55) {
      float dt = iTime - slot * 5.0 - lw_hash(vec2(slot, 9.1)) * 3.5;
      f = dt < 0.0 ? 0.0 : exp(-dt * 9.0) + 0.8 * exp(-abs(dt - 0.22) * 25.0);
    }
  }
  if (om_snd(16) && uSound.z > 0.55) f = max(f, exp(-uSound.y * 10.0) * uSound.z);
  return f;
}

// The clouds' buffer holds every direction above the horizon, all the way round, as seen from
// the middle of the camera's circle at its height at rest: fixed to the world, so the camera
// turning or moving (a switch) never has it drawn again; it is drawn a band a frame (slices)
// Its layout: across, the direction all the way round; up, the square root of the height above
// the horizon, so the horizon gets more texels.
vec2 om_cloudUV(vec3 rd) {
  return vec2(atan(rd.z, rd.x) * (0.5 / PI) + 0.5, clamp(sqrt(max(rd.y, 0.0)), 0.002, 0.998));
}
vec3 om_cloudDir(vec2 uv) {
  float a = (uv.x - 0.5) * 2.0 * PI, y = uv.y * uv.y, h = sqrt(max(1.0 - y * y, 0.0));
  return vec3(cos(a) * h, y, sin(a) * h);
}
vec3 om_cloudEye() { return vec3(0.0, 0.2 + camHeight, 0.0); }

// The camera's ray through screen point uv, and where a world point lands on screen (xy in
// 0..1, z its distance ahead)
vec3 om_ray(vec2 uv) {
  vec2 q = (uv - 0.5) * vec2(iResolution.x / iResolution.y, 1.0);
  return normalize(gFw * gFocal + gRt * q.x + gUp * q.y);
}
vec3 om_project(vec3 w) {
  vec3 d = w - gRo;
  vec3 c = vec3(dot(d, gRt), dot(d, gUp), dot(d, gFw));
  float asp = iScreen.x / iScreen.y;                                     // (the screen's: the frame pass is 39 x 1)
  return vec3(c.x * gFocal / max(c.z, 1e-3) / asp + 0.5, c.y * gFocal / max(c.z, 1e-3) + 0.5, c.z);
}

// The transition: set off by a workspace switch, a theme change, a beat or a click, as
// chosen (Set off by), with the mode chosen, or one at random for each. Particles are quick:
// the mark fizzes apart where it is and comes straight back. Pace shapes how it goes out and
// back (gTrE); turns and flips go round Turns times, Direction's way.
float gTrAfter;   // (the frame pass) seconds since the last one ended (1e9: none yet)
int gTrLast;      // (the frame pass) and its mode
// out and back over the transition, 0 -> 1 -> 0
float om_trPace(float k) {
  int pace = int(transitionPace + 0.5);
  if (pace == 1) {                                                      // snappy: a burst, then it settles back
    if (k < 0.2) { float u = k / 0.2; return 1.0 - (1.0 - u) * (1.0 - u); }
    float u = 1.0 - (k - 0.2) / 0.8;
    return u * u * (3.0 - 2.0 * u);
  }
  if (pace == 2) return smoothstep(0.0, 0.2, k) * (1.0 - smoothstep(0.8, 1.0, k));   // steady: out, holding, back
  float e = sin(PI * k);                                                // smooth
  return e * e * (3.0 - 2.0 * e);
}
// how far round a turn or flip has gone, 0 -> 1
float om_trTurn(float k) {
  int pace = int(transitionPace + 0.5);
  if (pace == 1) return 1.0 - pow(1.0 - k, 6.0);
  if (pace == 2) return k * k * (3.0 - 2.0 * k);
  return 1.0 - pow(1.0 - k, 3.0);
}
// how deep a dive goes (Strength 1: right under, its top too)
float om_diveDepth() {
  if (om_logoOwn()) return (altitude + 2.0 * om_logoHalf().y * gS + 0.4) * transitionStrength;
  return (altitude + 15.0 * gS + 0.4) * transitionStrength;
}
void om_transition() {
  gTrK = -1.0; gTrE = 0.0; gTrAmp = 0.0; gTrMode = -1; gTrSign = 1.0; gTrAfter = 1e9; gTrLast = -1;
  if (transition > 6.5) return;                                         // off
  int on = int(transitionOn + 0.5);
  float since = 1e9, amp = 1.0, seed = 0.0;
  if ((on & 1) != 0 && iTime > 1.0 && uWorkspace.y < since) { since = uWorkspace.y; seed = uWorkspace.z; }
  if ((on & 2) != 0 && uThemeAge < iTime - 0.5 && uThemeAge < since) { since = uThemeAge; seed = 100.0 + floor((iTime - uThemeAge) * 0.5); }
  if ((on & 8) != 0 && uPointer.w < since) { since = uPointer.w; seed = 300.0 + floor((iTime - uPointer.w) * 4.0); }
  if ((on & 4) != 0 && uSound.z > 0.5 && uSound.y < since) { since = uSound.y; seed = 200.0 + uSound.w; amp = 0.45; }
  if (since > 1e8) return;
  int mode = transition > 5.5 ? min(int(lw_hash(vec2(seed, 7.1)) * 6.0), 5) : int(transition + 0.5);
  float len = max(transitionTime, 0.1) * (amp < 1.0 ? 0.45 : 1.0) * (mode == 0 ? 0.6 : 1.0);
  gTrLast = mode;
  if (since >= len) { gTrAfter = since - len; return; }
  gTrK = since / len;
  gTrAmp = amp;
  gTrMode = mode;
  int dir = int(transitionDirection + 0.5);
  gTrSign = dir == 1 ? 1.0 : dir == 2 ? -1.0 : (mod(seed, 2.0) < 0.5 ? 1.0 : -1.0);
  gTrE = om_trPace(gTrK) * amp;
}

// What this frame holds: the world, the sky's colors, the transition, the mark's place and
// turn, the camera
void om_setup() {
  float t = iTime;
  // the time, the sun, the moon
  // the sun and the moon where they really are at that hour, here, today; the view turned
  // toward them (or one way: Looking toward), easing there from where it looked last frame (at
  // most 6 degrees a second: the turn from the sun to the moon at dusk is a slow pan)
  gHeading = 0.5 * PI;
  gPhase = om_sunMoon(om_skyHour(), gSun, gMoon);
  float want = om_headingFor(gSun, gMoon);
  vec4 was = lw_Frame[45];
  float to = want;
  if (was.y > 0.5 && iFrame > 1 && int(heading + 0.5) == int(was.z + 0.5)) {
    float d = mod(want - was.x + PI, 2.0 * PI) - PI, most = 6.0 * DEG * max(iTimeDelta, 0.0);
    to = was.x + clamp(d, -most, most);
  }
  float as = om_azimuth(gSun), es = asin(clamp(gSun.y, -1.0, 1.0)), am = om_azimuth(gMoon), em = asin(clamp(gMoon.y, -1.0, 1.0));
  gHeading = mod(to, 2.0 * PI);
  gSun = om_enuToWorld(sin(as) * cos(es), cos(as) * cos(es), sin(es));
  gMoon = om_enuToWorld(sin(am) * cos(em), cos(am) * cos(em), sin(em));
  if (moon > 0.5) gPhase = 1.0;                                           // always full
  gDay = smoothstep(-0.1, 0.18, gSun.y);
  // the weather
  gCover = om_cover();
  gRain = om_rainNow();
  gThunder = om_thunderNow();
  gWind = om_windNow();
  gSnow = om_snowing() && gRain > 0.0;
  gOver = clamp(gCover * gCover * 0.8 + gRain * 0.7, 0.0, 1.0);
  gSunCol = mix(vec3(1.0, 0.95, 0.88), vec3(1.0, 0.45, 0.16), exp(-max(gSun.y, 0.0) * 6.0))
          * 3.0 * smoothstep(-0.05, 0.08, gSun.y) * (1.0 - 0.85 * gOver);
  float lit = moon > 1.5 ? 0.0 : 0.15 + 0.85 * gPhase;                     // a full moon lights the sea most
  gMoonCol = vec3(0.55, 0.62, 0.8) * 0.3 * lit * smoothstep(-0.05, 0.1, gMoon.y) * (1.0 - gDay) * (1.0 - 0.8 * gOver);
  gFlash = om_flashNow();
  om_skyColors();
  om_transition();

  // the mark: it bobs and rocks, a little turned (it is 3D)
  float yaw = sway * (0.3 * sin(t * 0.11) + 0.08 * sin(t * 0.37));       // facing you, rocking a little either way
  float pitch = sway * 0.05 * sin(t * 0.23), roll = sway * 0.03 * sin(t * 0.19 + 1.0);
  vec3 shift = vec3(0.0);
  vec2 ptr = (uPointer.xy - 0.5) * uPointer.z;
  if (pointerMode < 0.5) { yaw += ptr.x * 0.6; pitch -= ptr.y * 0.35; }                   // looks: it turns toward the pointer
  else if (pointerMode < 1.5) { shift = vec3(ptr.x * 3.2, ptr.y * 1.4, 0.0); yaw += ptr.x * 0.3; }   // follows: it floats after it
  if (gTrMode == 2 || gTrMode == 3) {                                                     // turn or flip: right round (a nod on a beat)
    float r = gTrAmp >= 1.0 ? 2.0 * PI * transitionTurns * om_trTurn(gTrK) : sin(PI * gTrK) * 0.6 * gTrAmp;
    if (gTrMode == 2) yaw += r * gTrSign; else pitch += r * gTrSign;
  }
  if (gTrMode == 5) {                                                                     // glitch: it jumps about
    float j = floor(t * 24.0);
    shift += (vec3(lw_hash(vec2(j, 1.0)), lw_hash(vec2(j, 2.0)), 0.0) - 0.5) * 0.5 * gTrE * transitionStrength * step(0.55, lw_hash(vec2(j, 3.0)));
  }
  float cy = cos(yaw), sy = sin(yaw), cp = cos(pitch), sp = sin(pitch), cr = cos(roll), sr = sin(roll);
  gR = mat3(cy, 0.0, -sy, 0.0, 1.0, 0.0, sy, 0.0, cy) * mat3(1.0, 0.0, 0.0, 0.0, cp, sp, 0.0, -sp, cp)
     * mat3(cr, sr, 0.0, -sr, cr, 0.0, 0.0, 0.0, 1.0);
  gS = BLOCK * logoSize;
  float rest = altitude + (om_logoOwn() ? om_logoHalf().y : 7.5) * gS;                   // its center's height, at rest
  gC = vec3(0.0, rest + 0.08 * sway * sin(t * 0.6), 0.0) + shift;
  gCRest = gC;
  if (gTrMode == 4) gC.y -= gTrE * om_diveDepth();                                       // dive: under the sea and back up

  // where the water was last struck: the mark diving in
  gRingAge = 1e4;
  gRing = vec2(0.0);
  if (gTrMode == 4 && gTrK > 0.18 && gTrAmp >= 1.0 && transitionStrength > 0.45) { gRing = gC.xz; gRingAge = (gTrK - 0.18) * transitionTime; }

  // the camera, low over the water so the sea mirrors the mark below it. It holds still (the
  // sky is drawn every few frames, for a camera that has not moved), and circles the mark as
  // workspaces slide (with Kinetic's motion on: the sky is drawn every frame then)
  float around = uParallax.x * orbit * 0.4;
  vec3 target = vec3(0.0, rest * 0.6, 0.0);
  gRo = target + vec3(sin(around), 0.0, cos(around)) * 7.5;
  gRo.y = clamp(0.2 + camHeight + uParallax.y * orbit * 0.3, 0.12, 4.0);
  gFw = normalize(target - gRo);
  gRt = normalize(cross(gFw, vec3(0.0, 1.0, 0.0)));
  gUp = cross(gRt, gFw);
  gFocal = lens;
  // the beat's kick: the picture zooms a little (om_frame), as a lens would, without moving
  // the camera the sky was drawn for
  gKick = om_snd(8) ? 0.05 * exp(-uSound.y * 7.0) * uSound.z : 0.0;

  // where on screen the mark and its reflection can be: its box's corners, projected (the
  // last pass reads their buffers only there)
  vec3 hb = vec3(7.7, 7.7, thickness * 0.5 + (om_snd(4) ? 2.6 : 0.1));
  if (om_logoOwn()) hb.xy = om_logoHalf() + 0.2;
  vec2 lo = vec2(1e9), hi = vec2(-1e9), mlo = vec2(1e9), mhi = vec2(-1e9);
  bool near = false;
  for (int k = 0; k < 8; k++) {
    vec3 c = vec3((k & 1) != 0 ? hb.x : -hb.x, (k & 2) != 0 ? hb.y : -hb.y, (k & 4) != 0 ? hb.z : -hb.z);
    vec3 w = gC + gR * (c * gS);
    vec3 sp = om_project(w), mp = om_project(vec3(w.x, -w.y, w.z));
    near = near || sp.z < 0.05 || mp.z < 0.05;
    lo = min(lo, sp.xy); hi = max(hi, sp.xy);
    mlo = min(mlo, mp.xy); mhi = max(mhi, mp.xy);
  }
  gMarkBox = near ? vec4(-1.0, -1.0, 2.0, 2.0) : vec4(lo - 0.01, hi + 0.01);
  gMirrorBox = near ? vec4(-1.0, -1.0, 2.0, 2.0) : vec4(mlo - 0.02, mhi + 0.02);
}

// the sea's own color, deep down: dark blue-green, or the theme's
vec3 om_deep() {
  vec3 d = vec3(0.0035, 0.018, 0.028);
  if (sky > 0.5 && sky < 1.5) d = pow(mix(uBackground, uPalette[4], 0.35), vec3(2.2)) * 0.22;
  return d * (0.2 + 0.8 * gDay) * (1.0 - 0.4 * gOver) + gMoonCol * 0.01;
}

// ---------- what this frame holds, worked out once ----------
// om_setup() is a few hundred operations, the same for every pixel. The frame pass
// (frame.frag, uniforms = true) runs it for 20 pixels; the engine copies them, on the GPU, into
// the uniforms every pass after reads (lw_Frame): no work and no texture reads per pixel.
const int OM_FRAME = 46;   // 24 values, the equalizer's 15 columns, the sea's and the picture's rectangles, where the
                           // mark is, where the camera looks, the particles' and the cubes' rectangles
// Where the mark (or its reflection) can be all through a turn, flip, dive or glitch, whatever
// its turn: the box round the sphere it turns in, from its center at rest down as far as a dive
// goes, with a glitch's jumps and tears (the engine reads it a frame or two late: it holds
// still meanwhile). b: where it is now, for when the box would reach behind
// the camera.
vec4 om_trBox(bool mirror, vec4 b) {
  vec2 half_ = om_logoOwn() ? om_logoHalf() + 0.2 : vec2(7.7);
  float r = length(vec3(half_, thickness * 0.5 + (om_snd(4) ? 2.6 : 0.1))) * gS;
  if (gTrMode == 5) r += 0.3 * transitionStrength;
  float low = gTrMode == 4 ? om_diveDepth() : 0.0;
  vec2 lo = vec2(1e9), hi = vec2(-1e9);
  for (int k = 0; k < 8; k++) {
    vec3 w = gCRest + vec3((k & 1) != 0 ? r : -r, (k & 2) != 0 ? r : -r - low, (k & 4) != 0 ? r : -r);
    if (mirror) w.y = -w.y;
    vec3 sp = om_project(w);
    if (sp.z < 0.05) return vec4(0.0, 0.0, 1.0, 1.0);
    lo = min(lo, sp.xy); hi = max(hi, sp.xy);
  }
  if (gTrMode == 5 && glitchOn > 0.5) { lo.x -= 0.08 * transitionStrength; hi.x += 0.08 * transitionStrength; }   // torn rows
  return vec4(min(lo, b.xy), max(hi, b.zw));
}
vec4 om_pack(int i) {
  if (i == 0) return vec4(gSun, gDay);
  if (i == 1) return vec4(gMoon, gPhase);
  if (i == 2) return vec4(gSunCol, gCover);
  if (i == 3) return vec4(gMoonCol, gRain);
  if (i == 4) return vec4(gZen, gThunder);
  if (i == 5) return vec4(gHor, gOver);
  if (i == 6) return vec4(gGrey, gFlash);
  if (i == 7) return vec4(gC, gS);
  if (i == 8) return vec4(gR[0], gWind);
  if (i == 9) return vec4(gR[1], gTrK);
  if (i == 10) return vec4(gR[2], gTrE);
  if (i == 11) return vec4(gRo, gFocal);
  if (i == 12) return vec4(gFw, gTrAmp);
  if (i == 13) return vec4(gRt, float(gTrMode));
  if (i == 14) return vec4(gUp, gTrSign);
  if (i == 15) return vec4(gRing, gRingAge, gSnow ? 1.0 : 0.0);
  if (i == 16) return vec4(om_skyBase(vec3(0.0, 1.0, 0.0)) * 0.6 + gHor * 0.4, gKick);
  if (i == 17) return vec4(om_deep(), 0.0);
  if (i == 18) return vec4(om_markColor(vec2(7.5)), 0.0);
  if (i == 19) return vec4(gGlowSky, 0.0);
  if (i == 20) return gMarkBox;
  if (i == 21) return gMirrorBox;
  // the rectangles the engine draws the mark's passes in (scissor): it reads them a frame or
  // two late, so with room to move; while a transition plays, where it can be all through it
  if (i == 22 || i == 23) {
    vec4 b = i == 22 ? gMarkBox : gMirrorBox;
    float room = pointerMode > 0.5 && pointerMode < 1.5 ? 0.12 : 0.04;
    if (gTrK >= 0.0 && gTrMode >= 2) b = om_trBox(i == 23, b);           // (particles leave it where it is)
    return vec4(b.xy - room, b.zw + room);
  }
  // the particles' and the cubes' rectangles (their passes' scissors): while one plays, and a
  // moment after (their last frames clear what they drew); none otherwise: they sit out
  if (i == 43) {
    bool on = (gTrMode == 0 && gTrK >= 0.0) || (gTrLast == 0 && gTrAfter < 0.15);
    if (!on) return vec4(0.0);
    // the mark and its reflection where they are, wider by the particles' spread (a block and
    // a bit of its 15, at Strength 1) and a point's size
    vec2 m = (gMarkBox.zw - gMarkBox.xy) * 0.1 * transitionStrength + 0.03, r = (gMirrorBox.zw - gMirrorBox.xy) * 0.1 * transitionStrength + 0.03;
    return vec4(min(gMarkBox.xy - m, gMirrorBox.xy - r), max(gMarkBox.zw + m, gMirrorBox.zw + r));
  }
  if (i == 45) return vec4(gHeading, 1.0, heading, 0.0);                  // which way it looks (for the next frame, and the other passes)
  if (i == 44) return (gTrMode == 1 && gTrK >= 0.0) || (gTrLast == 1 && gTrAfter < 0.15) ? vec4(0.0, 0.0, 1.0, 1.0) : vec4(0.0);
  // the sea's rectangle (its pass's scissor): the rows below the horizon, and a few over it;
  // the whole screen while the camera may move (a transition, a switch's slide just now)
  if (i == 39) {
    float asp = iScreen.x / iScreen.y, top = 1.0;
    if (gUp.y > 0.05) top = max(-(gFw.y * gFocal - gRt.y * asp * 0.5), -(gFw.y * gFocal + gRt.y * asp * 0.5)) / gUp.y + 0.51;
    return vec4(0.0, 0.0, 1.0, clamp(top + (gTrK >= 0.0 || uWorkspace.y < 3.0 ? 0.08 : 0.0), 0.0, 1.0));
  }
  // what of the picture changes by itself, every frame, apart from its passes (the engine
  // draws only that and what they changed): nothing, but all of it while the cubes fly or a
  // glitch tears the picture, lightning flashes, the beat kicks, rain or snow falls in front or
  // on the glass, the workspace lights bob, a look is on, or the theme fades in (the mark, the
  // particles and the sea draw only where they are: their passes' rectangles)
  if (i == 40) {
    bool all = (gTrK >= 0.0 && (gTrMode == 1 || (gTrMode == 5 && glitchOn < 0.5))) || gFlash > 0.0 || gThunder > 0.0 ||
               lw_hears || om_rainNow() > 0.0 || workspaceLights > 0.5 || effect > 0.5 || uThemeAge < 3.0;
    if (all) return vec4(0.0, 0.0, 1.0, 1.0);
    if (gTrK >= 0.0 && gTrMode == 5) {                                   // the glitch on the mark: it and its reflection
      vec2 r = vec2(0.08, 0.02) * transitionStrength + 0.02;
      return vec4(min(gMarkBox.xy, gMirrorBox.xy) - r, max(gMarkBox.zw, gMirrorBox.zw) + r);
    }
    return vec4(0.0);
  }
  // where the mark is on screen, in pixels: two opposite corners of its front, which any move,
  // turn or tilt shifts (its passes draw again once they have moved most of a pixel: moved =
  // 41); and, while it changes in place (a glint crossing it, sound, bubbles in the battery's
  // liquid), the time, so that they draw every frame it can
  if (i == 41) {
    float z = thickness * 0.5;
    vec2 hl = om_logoOwn() ? om_logoHalf() : vec2(7.5);
    vec3 a = om_project(gC + gR * (vec3(hl, z) * gS)), b = om_project(gC + gR * (vec3(-hl, z) * gS));
    vec4 at = vec4(a.xy, b.xy) * iScreen.xyxy;
    bool changing = (om_glintOn()) || lw_hears || (batteryFill > 0.5 && uBattery.y > 0.5) || gTrK >= 0.0 ||
                    uThemeAge < 3.0;
    return changing ? at + iTime * 100.0 : at;
  }
  // where the camera looks, in pixels: a point far off on the horizon ahead and one on the
  // clouds' layer, which any turn or move of the camera shifts (the sky's and the heavens'
  // passes draw again once they have moved most of a pixel: moved = 42)
  if (i == 42) {
    vec3 ahead = normalize(vec3(gFw.x, 0.0, gFw.z));
    vec3 a = om_project(gRo + ahead * 2000.0), b = om_project(gRo + ahead * 90.0 + gRt * 30.0 + vec3(0.0, 60.0, 0.0));
    return vec4(a.xy, b.xy) * iScreen.xyxy;
  }
  return vec4(0.0);
}
void om_load() {
  vec4 v;
  gHeading = lw_Frame[45].x;
  v = lw_Frame[0]; gSun = v.xyz; gDay = v.w;
  v = lw_Frame[1]; gMoon = v.xyz; gPhase = v.w;
  v = lw_Frame[2]; gSunCol = v.xyz; gCover = v.w;
  v = lw_Frame[3]; gMoonCol = v.xyz; gRain = v.w;
  v = lw_Frame[4]; gZen = v.xyz; gThunder = v.w;
  v = lw_Frame[5]; gHor = v.xyz; gOver = v.w;
  v = lw_Frame[6]; gGrey = v.xyz; gFlash = v.w;
  v = lw_Frame[7]; gC = v.xyz; gS = v.w;
  vec4 r0 = lw_Frame[8], r1 = lw_Frame[9], r2 = lw_Frame[10];
  gR = mat3(r0.xyz, r1.xyz, r2.xyz); gWind = r0.w; gTrK = r1.w; gTrE = r2.w;
  v = lw_Frame[11]; gRo = v.xyz; gFocal = v.w;
  v = lw_Frame[12]; gFw = v.xyz; gTrAmp = v.w;
  v = lw_Frame[13]; gRt = v.xyz; gTrMode = int(floor(v.w + 0.5));
  v = lw_Frame[14]; gUp = v.xyz; gTrSign = v.w;
  v = lw_Frame[15]; gRing = v.xy; gRingAge = v.z; gSnow = v.w > 0.5;
  v = lw_Frame[16]; gAmb = v.xyz; gKick = v.w;
  gDeep = lw_Frame[17].xyz;
  gGlowCol = lw_Frame[18].xyz;
  gGlowSky = lw_Frame[19].xyz;
  gMarkBox = lw_Frame[20];
  gMirrorBox = lw_Frame[21];
  // what the settings rule out, as constants (the settings are compiled in): its code goes
  if (transition > 6.5) { gTrMode = -1; gTrE = 0.0; }
  bool liveWeather = live > 0.5 || rainMode > 0.5;
  if (lw_off_rain && !liveWeather) { gRain = 0.0; gSnow = false; gThunder = 0.0; }
  if (lw_off_clouds && !(live > 0.5 || cloudMode > 0.5)) gCover = 0.0;
  if (!om_snd(8)) gKick = 0.0;
  if (lw_off_rain && !liveWeather && !om_snd(16)) gFlash = 0.0;              // no storm can come: no lightning
  if (transition < 3.5 || (transition > 4.5 && transition < 5.5)) gRingAge = 1e4;   // nothing dives
  // the transition: in cubes, the mark is away; in particles, it comes apart
  gHide = om_mode(1) && gTrE > 0.002;
  gDissolve = om_mode(0) ? gTrE : 0.0;
}
bool om_mode(int m) { return (transition > 5.5 || abs(transition - float(m)) < 0.5) && gTrMode == m; }

// ====================================================================================
// The channels, the same in every pass that reads them:
// 0 what this frame holds (frame.frag), 1 the mark's outline as distances (the mark's passes)
// or the sky (sky.frag: the passes that draw the scene), 2 the clouds (clouds.frag), 3 your
// Omarchy background, 4 the small waves (waves.frag), 5 the mark (mark.frag), 6 what the sea
// mirrors of it (mirror.frag), 7 the glow, 8 the particles, 9 the cubes, 10 the scene a
// quarter size (bloom.frag), 11 the world around (env.frag) in the mark's passes, or the
// picture before a look (picture.frag) in the last.
// ====================================================================================

// ---------- the sky ----------
// Your Omarchy background as the sky: far away, its bottom on the horizon, filling the view
// as the camera first sees it (and mirrored at the sides, past where it ends)
vec3 om_backdrop(vec3 rd) {
  float fwd = max(-rd.z, 0.12);
  vec2 s = vec2(rd.x, max(rd.y, 0.0)) / fwd;
  vec2 tex = iChannelResolution[3].xy;
  float w = 0.75;
  vec2 uv = vec2(0.5 + s.x / (2.0 * w), s.y / (2.0 * w) * tex.x / max(tex.y, 1.0));
  uv.x = 1.0 - abs(1.0 - mod(uv.x, 2.0));
  uv.y = clamp(uv.y, 0.0, 0.999);
  vec3 c = pow(textureLod(iChannel3, uv, 0.0).rgb, vec3(2.2));       // (textures are bottom up, like the screen)
  return mix(c * mix(0.35, 1.0, gDay), vec3(lw_luma(c)) * 0.4, gOver * 0.6);
}
// The moon as it is: a ball lit by the sun from where the sun really is (so its phase, and the
// side it is lit from), its own face on it (moon.jpg: NASA's map, the near side toward us, its
// north toward the celestial pole) where the pass has it (textured; else an even gray), shaded
// as the moon's dust is (Lommel-Seeliger: a full moon looks flat), the rest faint with
// earthshine. Its size: its own (a quarter of a degree across, half), times Sun and moon size.
// Alpha: how much of the pixel it covers.
const float OM_MOON_R = 0.004530, OM_SUN_R = 0.004653;                     // their radii, radians
vec4 om_moonDisk(vec3 rd, bool textured) {
  if (moon > 1.5) return vec4(0.0);
  float R = OM_MOON_R * moonSize, cd = dot(rd, gMoon);
  float fade = (1.0 - gDay * 0.85) * (1.0 - gOver * 0.9);
  vec3 halo = vec3(0.5, 0.6, 0.8) * 0.05 * (0.2 + 0.8 * gPhase) * exp((cd - 1.0) * 900.0 / moonSize) * fade;
  if (cd < cos(R * 1.05)) return vec4(halo, 0.0);
  vec3 ny = normalize(om_pole() - gMoon * dot(om_pole(), gMoon)), nx = cross(gMoon, ny);
  vec2 p = vec2(dot(rd, nx), dot(rd, ny)) / R;                            // on its face, in its radii
  float r = length(p), px = 1.0 / (gFocal * iResolution.y * R);          // (a pixel, in its radii)
  float cover = smoothstep(1.0 + px, 1.0 - px, r);
  if (cover <= 0.0) return vec4(halo, 0.0);
  float z = sqrt(max(1.0 - r * r, 0.0));
  vec3 n = nx * p.x + ny * p.y - gMoon * z;                               // its surface, facing us
  vec3 toSun = moon > 0.5 ? -gMoon : gSun;
  float mu0 = dot(n, toSun), lit = mu0 > 0.0 ? 2.0 * mu0 / (mu0 + max(z, 0.05)) : 0.0;
  vec3 albedo = vec3(0.62, 0.6, 0.57);
  if (textured) {
    vec2 uv = vec2(atan(p.x, z) / (2.0 * PI) + 0.5, asin(clamp(p.y, -1.0, 1.0)) / PI + 0.5);
    albedo = pow(textureLod(iChannel4, uv, 0.0).rgb, vec3(2.2)) * 1.6;
  }
  vec3 c = albedo * (lit * 1.5 * vec3(1.0, 0.98, 0.94) + 0.03 * (1.0 - gPhase));    // lit, and earthshine
  float up = smoothstep(0.0, 0.22, gMoon.y);                              // (low, through more air: dimmer, and orange)
  c *= mix(vec3(0.95, 0.55, 0.3), vec3(1.0), up) * (0.5 + 0.5 * up);
  return vec4(c * fade + halo, cover);                                    // (the glow is in the air, in front of it too)
}
// The Milky Way: a soft band along the real galactic plane (its pole and center turned with
// the stars), brightest toward the center, its clouds of light and dark lanes fixed to the sky
vec3 om_milkyWay(vec3 rd) {
  float vis = stars * smoothstep(-0.02, -0.2, gSun.y) * (1.0 - gOver) * smoothstep(0.0, 0.12, rd.y);
  if (vis < 0.01) return vec3(0.0);
  float lst = om_lst(om_jday(om_skyHour()));
  vec3 gp = om_eqToWorld(vec3(-0.8676, -0.1981, 0.4560), lst);           // galactic north pole (J2000: 192.86, +27.13)
  vec3 gc = om_eqToWorld(vec3(-0.0549, -0.8734, -0.4838), lst);          // the galactic center (266.41, -28.94)
  float b = dot(rd, gp), band = exp(-b * b * 22.0);
  if (band < 0.01) return vec3(0.0);
  float l = atan(dot(rd, cross(gp, gc)), dot(rd, gc));
  vec2 u = vec2(l * 3.2, b * 9.0);
  float n = om_fbm(u, 4), lanes = smoothstep(0.35, 0.75, om_fbm(u * 2.1 + 5.0, 3));
  float core = 0.45 + 0.55 * pow(0.5 + 0.5 * cos(l), 2.0);
  return vec3(0.55, 0.6, 0.8) * band * n * n * (1.0 - 0.6 * lanes) * 0.06 * core * vis
         * clamp(1.0 - 2.5 * lw_luma(gMoonCol), 0.35, 1.0);                // a bright moon washes it out
}
// the clouds along a ray, from their buffer: one read
vec4 om_clouds(vec3 rd) {
  if (rd.y < 0.005 || gCover < 0.01) return vec4(0.0);
  return textureLod(iChannel2, om_cloudUV(rd), 0.0);
}
// lightning's bolt, somewhere ahead
vec3 om_bolt(vec3 rd) {
  if (gFlash < 0.05 || rd.y < 0.0 || rd.y > 0.3) return vec3(0.0);
  float slot = floor(iTime / 5.0);
  float u = atan(rd.x, -rd.z) - (lw_hash(vec2(slot, 5.3)) - 0.5) * 1.4;
  float x = (lw_noise(vec2(rd.y * 25.0, slot)) - 0.5) * 0.06 + (lw_noise(vec2(rd.y * 90.0, slot + 3.0)) - 0.5) * 0.015;
  float d = abs(u - x);
  return vec3(0.8, 0.85, 1.0) * gFlash * (exp(-d * 900.0) * 6.0 + exp(-d * 60.0) * 0.4) * smoothstep(0.3, 0.22, rd.y);
}
// The sky in a direction without its clouds: the gradient (or your background), the sun's
// wide glow; with its lights, the sun's close glow and the moon, and seen directly (crisp) the
// sun's disk and the stars. (What the sea mirrors leaves the lights out: om_sea works out the
// sun's and the moon's reflections itself, spread by the waves into a path.)
vec3 om_heavens(vec3 rd, bool crisp, bool lights) {
  vec3 c = sky > 1.5 ? om_backdrop(rd) : om_skyBase(rd);
  float sd = max(dot(rd, gSun), 0.0);
  float s8 = sd * sd; s8 *= s8; s8 *= s8;
  c += gSunCol * s8 * 0.03;                                                  // the sun's glow, wide
  if (!lights) return c;
  c += gSunCol * (exp((sd - 1.0) * 380.0) * 0.25 + exp((sd - 1.0) * 4000.0) * 0.6);   // and close
  if (crisp && sky < 1.5) {
    float r = sqrt(max(2.0 - 2.0 * sd, 0.0)) / (OM_SUN_R * moonSize);      // from the sun's center, in its radii
    c += gSunCol * smoothstep(1.0, 0.85, r) * (0.55 + 0.45 * sqrt(max(1.0 - r * r, 0.0))) * 14.0 * (1.0 - gOver);
    c += om_milkyWay(rd);
  }
  return c;
}
// ... and with them. Alpha: how open it is.
vec4 om_skyFull(vec3 rd, bool crisp) {
  vec4 cl = om_clouds(rd);
  return vec4(mix(om_heavens(rd, crisp, true) + om_moonDisk(rd, false).rgb, cl.rgb, cl.a), 1.0 - cl.a * 0.85);
}

// ---------- the world around: a small picture of every direction (env.frag) ----------
// Octahedral: the directions folded onto a square, up in the middle, down in the corners;
// a few adds and a division either way, so shiny things read it for a pixel's cost
vec2 om_octUV(vec3 d) {
  d /= abs(d.x) + abs(d.y) + abs(d.z);
  vec2 p = d.xz;
  if (d.y < 0.0) p = (1.0 - abs(p.yx)) * vec2(p.x >= 0.0 ? 1.0 : -1.0, p.y >= 0.0 ? 1.0 : -1.0);
  return p * 0.5 + 0.5;
}
vec3 om_octDir(vec2 uv) {
  vec2 p = uv * 2.0 - 1.0;
  vec3 d = vec3(p.x, 1.0 - abs(p.x) - abs(p.y), p.y);
  if (d.y < 0.0) d.xz = (1.0 - abs(d.zx)) * vec2(d.x >= 0.0 ? 1.0 : -1.0, d.z >= 0.0 ? 1.0 : -1.0);
  return normalize(d);
}
vec3 om_env(vec3 d, float lod) { return textureLod(iChannel11, om_octUV(d), lod).rgb; }

// ---------- the mark ----------
// The sound's spectrum at column x of the mark (blocks from its corner), low notes left
// (the frame pass reads the spectrum once a frame for its 15 columns: lw_Frame[24..38])
float om_eq(float x) {
  if (!om_snd(4)) return 0.0;
  float c = clamp(x - 0.5, 0.0, 14.0), a = floor(c);
  float lo = lw_Frame[24 + int(a)].x, hi = lw_Frame[24 + int(min(a + 1.0, 14.0))].x;
  return mix(lo, hi, c - a);
}
float om_halfDepth(float x) { return thickness * 0.5 + om_eq(x) * 2.5; }
// In 3D, in blocks from its center: `thickness` deep (more where the equalizer pushes it
// out), its edges rounded by `bevel`; d2 is the outline's distance at p.xy.
float om_extrude(vec3 p, float d2) {
  float r = bevel * 0.45;
  vec2 w = vec2(d2 + r, abs(p.z) - max(om_halfDepth(p.x + 7.5) - r, 0.02));
  return min(max(w.x, w.y), 0.0) + length(max(w, 0.0)) - r;
}
// from the outline's texture (channel 1: distance, and its gradient): one read
vec4 om_outline(vec2 xy) { return textureLod(iChannel1, (xy + 8.5) / 17.0, 0.0); }
float om_markFast(vec3 p) { return om_extrude(p, (om_outline(p.xy).r - 0.5) * 16.0); }
// its normal at a point on it: the outline's gradient, and how the extrusion and its rounding
// bend it (the side, the face, or the rounded edge between)
vec3 om_markNormalAt(vec3 p, vec4 s) {
  vec2 g = s.gb / max(length(s.gb), 1e-4);
  float r = bevel * 0.45;
  vec2 w = vec2((s.r - 0.5) * 16.0 + r, abs(p.z) - max(om_halfDepth(p.x + 7.5) - r, 0.02));
  if (w.x > 0.0 && w.y > 0.0) return normalize(vec3(g * w.x, sign(p.z) * w.y));
  return w.x > w.y ? vec3(g, 0.0) : vec3(0.0, 0.0, sign(p.z));
}
vec3 om_markNormal(vec3 p) { return om_markNormalAt(p, om_outline(p.xy)); }
// The particles' dissolve: a field over the mark; where it is under the transition's
// threshold the mark has turned to particles (sparks.vert uses the same field)
float om_fizz(vec3 o) { return lw_noise(o.xy * 0.55 + o.z * 0.31) * 0.6 + lw_noise(o.xy * 1.7 - o.z * 0.43 + 9.0) * 0.4; }
float om_fizzAt() { return gDissolve * 1.25 - 0.12; }

// ---------- the workspace lights ----------
// A small light floating on the water for each of Omarchy's ten workspaces, in an arc in front
// of the mark; the one you are on glows, and the light slides along them as you switch.
vec3 om_buoy(int i) {
  float x = (float(i) - 4.5) * 0.42;
  return vec3(x, 0.03 + 0.012 * sin(iTime * 1.3 + float(i) * 0.9), 2.4 - x * x * 0.12);
}
// how lit light i is: the workspace you are on, and the light sliding along as you switch
float om_buoyLit(int i) {
  float travel = uWorkspace.z - uWorkspace.x;                    // how far the switch has still to go
  float at = uWorkspace.z - travel - 1.0;                         // where it is now, 0..9
  return max(exp(-pow((float(i) - at) * 1.6, 2.0)), float(i) == uWorkspace.z - 1.0 ? 1.0 : 0.0);
}
// what a ray sees of the lights: the nearest it passes, as a small glowing bead with a soft
// halo (only the two lights near where the ray crosses their row are looked at)
vec4 om_buoys(vec3 ro, vec3 rd) {
  if (workspaceLights < 0.5 || rd.y > 0.05) return vec4(0.0);
  float t = (0.03 - ro.y) / rd.y;
  if (t <= 0.0) return vec4(0.0);
  vec3 p = ro + rd * t;
  if (abs(p.z - 2.1) > 0.8 || abs(p.x) > 2.2) return vec4(0.0);
  int i0 = clamp(int(floor(p.x / 0.42 + 4.5)), 0, 9), i1 = min(i0 + 1, 9);
  vec4 o = vec4(0.0);
  for (int k = 0; k < 2; k++) {
    int i = k == 0 ? i0 : i1;
    vec3 c = om_buoy(i), oc = ro - c;
    float b = dot(oc, rd), d2 = dot(oc, oc) - b * b;                // how close the ray passes
    float l = om_buoyLit(i);
    float core = smoothstep(0.0009, 0.0005, d2), halo = exp(-d2 * 900.0) * 0.6;
    o.rgb += gGlowCol * (core * (0.25 + 3.5 * l) + halo * l) + vec3(0.6, 0.7, 0.9) * core * 0.04;
    o.a = max(o.a, core);
  }
  return o;
}

// Exposure (a night's longer), filmic tone mapping (Jim Hejl and Richard Burgess-Dawson's
// fit: a toe, a soft shoulder and the display's gamma in one), contrast. In half precision,
// which this GPU works through twice as fast (the light capped where the curve is flat anyway,
// so its squares stay in range); the last pass is bound by its texture reads, and this costs
// less than looking each channel up in a baked curve.
vec3 om_tone(vec3 c) {
  mediump vec3 x = clamp(c * (exposure * mix(1.7, 1.0, gDay)) - 0.004, 0.0, 16.0);   // (the curve is 0.988 there; in half floats, more overflowed: the sun's disc came out cyan)
  mediump vec3 y = (x * (6.2 * x + 0.5)) / (x * (6.2 * x + 1.7) + 0.06);
  return clamp((y - 0.5) * contrast + 0.5, 0.0, 1.0);
}
// The sea's pass finishes the sea (om_seaFinal): this turns it back into light (glw: the glow and
// vignette it was finished with), for what lays
// something over it or blends it (a transition, rain, the mark's edges): the curve solved for its
// input (a quadratic), the very top of it coming back as the top
vec3 om_untone(vec3 y, vec4 glw) {
  vec3 f = clamp((y / max(glw.a, 0.05) - 0.5) / contrast + 0.5, 0.0, 0.995);
  vec3 a = 6.2 * (1.0 - f), b = 0.5 - 1.7 * f;
  vec3 x = (sqrt(b * b + 0.24 * a * f) - b) / (2.0 * a);
  return max((x + 0.004) / (exposure * mix(1.7, 1.0, gDay)) - glw.rgb, 0.0);
}

// ---------- the mark, shaded ----------
// At o (blocks from its center) with its normal nl (in its own frame), seen along rd (world),
// at screen point suv. What it reflects comes from the world around (channel 11), what glass
// shows through it from the sky behind it on screen (channel 2), bent by its faces: one read
// each, however busy the sky.
float gSpecK = 2400.0;   // how sharp a highlight on a rounded edge may be at this pixel (om_markFragment)
vec3 om_shadeMark(vec3 o, vec3 nl, vec3 rd, bool full, vec2 suv) {
  vec3 n = gR * nl;
  vec2 b = o.xy + 7.5;
  vec3 base = om_markColor(b);
  // (seen edge on, short of grazing: where a rounded edge turns away it is thinner than a
  // pixel, and a mirror-bright rim there would break into dots)
  float m = min(1.0 - max(dot(n, -rd), 0.0), 0.75), m2 = m * m;
  float F = 0.04 + 0.96 * m2 * m2 * m;
  // the block lines on its faces, its rounded edges (the normal leaning between a face and a
  // side; not where two sides meet, a corner as sharp as the outline's)
  vec2 inCell = abs(fract(b) - 0.5);
  if (om_logoOwn()) { ivec4 s = om_logoSize(); inCell = abs(fract((b - om_logoCorner(s)) / om_logoCell(s)) - 0.5); }
  float line = blockLines * smoothstep(0.43, 0.49, max(inCell.x, inCell.y)) * step(0.7, abs(nl.z));
  float edge = smoothstep(0.02, 0.2, 1.0 - max(length(nl.xy), abs(nl.z)));
  vec3 rr = reflect(rd, n);
  vec3 env = om_env(rr, 0.0);
  float sr = max(dot(rr, gSun), 0.0), mr = max(dot(rr, gMoon), 0.0);
  // the sun's and the moon's highlights: sharp, so only edges catch them. Where the surface
  // curves (a rounded edge), as wide as the turn across one pixel there and as much dimmer
  // (gSpecK), or a highlight narrower than a pixel would break into dots along the edge
  float k = 1.0 - max(max(abs(nl.x), abs(nl.y)), abs(nl.z)) > 0.002 ? gSpecK : 2400.0;
  vec3 spec = (gSunCol * exp2((sr - 1.0) * k) * 6.0 + gMoonCol * exp2((mr - 1.0) * k) * 12.0) * (k / 2400.0);
  float glowNow = glow * (om_snd(1) ? 1.0 + 2.0 * uSound.x : 1.0);
  vec3 light = base * glowNow;
  vec3 c;
  if (material < 0.5) {                                                       // glass: the world through it, tinted
    // the scene behind it, shifted where its faces lean (flat faces hardly, the rounded edges a
    // lot: the horizon bends through them), blue a little more than red
    vec2 off = vec2(dot(n, gRt) * iScreen.y / iScreen.x, dot(n, gUp)) * (0.035 + 0.008 * thickness);
    vec3 through;
    if (dispersion > 0.01 && full) {
      float k = 0.18 * dispersion;
      through = vec3(textureLod(iChannel2, suv - off * (1.0 - k), 0.0).r, textureLod(iChannel2, suv - off, 0.0).g,
                     textureLod(iChannel2, suv - off * (1.0 + k), 0.0).b);
    } else through = textureLod(iChannel2, suv - off, 0.0).rgb;
    // tinted by the glass, most where the light crosses most of it (seen edge on), and darker at
    // the rounded edges, where it bends back inside
    through *= mix(vec3(1.0), base * 1.25, 0.5 + 0.5 * m) * (1.0 - 0.75 * edge);
    // the battery: the glass holds a liquid up to the charge, bubbles rising while it charges
    if (batteryFill > 0.5 && uBattery.w > 0.5) {
      float level = uBattery.x * 15.0 + 0.2 * sin(b.x * 1.7 + iTime * 1.5) + 0.12 * sin(b.x * 3.1 - iTime * 2.3);
      if (om_logoOwn()) level += (7.5 - om_logoHalf().y) * (1.0 - 2.0 * uBattery.x);   // (over your logo's height)
      float inside = smoothstep(level + 0.05, level - 0.05, b.y);
      vec3 liquid = base * (0.35 + 0.3 * glowNow) + through * 0.6;
      if (uBattery.y > 0.5) {
        vec2 bc = vec2(b.x * 3.0, b.y * 3.0 - iTime * 2.5);
        liquid += vec3(step(0.93, lw_hash(floor(bc))) * smoothstep(0.35, 0.15, length(fract(bc) - 0.5))) * 0.6 * inside;
      }
      through = mix(through, liquid, inside * 0.6) + base * exp(-abs(b.y - level) * 12.0) * step(0.5, abs(nl.z));
    }
    c = mix(through, env * 1.3, min(F + 0.04, 1.0)) + spec + light * (0.03 + 0.6 * edge + 0.6 * line);
  } else if (material < 1.5) {                                                // chrome: the world in it, tinted
    c = env * mix(base, vec3(1.0), 0.25 + 0.75 * F) + spec * 1.5 + light * edge * 0.3;
    c *= 1.0 - line * 0.5;
  } else if (material < 2.5) {                                                // neon: it glows, all of it, brightest along its edges and lines
    float gn = glowNow * 1.3 / (1.0 + glowNow);                               // (easing off: at 3 it glows, never a blur)
    c = base * gn * (2.6 + 1.2 * abs(nl.z) + 7.0 * edge + 4.0 * line) + env * F * 0.25 + spec * 0.4;
  } else if (material < 3.5) {                                                // solid: lit like painted metal
    float diff = max(dot(n, gSun), 0.0), dm = max(dot(n, gMoon), 0.0);
    c = base * (gAmb * 0.8 + diff * gSunCol * 0.7 + dm * gMoonCol * 2.0) + env * F * 0.5 + spec * 0.6 + light * edge * 0.3;
    c *= 1.0 - line * 0.5;
  } else {                                                                    // hologram: light in lines, flickering
    float scan = 0.55 + 0.45 * sin(o.y * 18.0 - iTime * 6.0);
    float flick = 0.85 + 0.15 * step(0.8, lw_hash(vec2(floor(iTime * 15.0), 2.0)));
    c = light * (0.4 + 3.0 * edge + 2.0 * line) * scan * flick + env * F * 0.2;
  }
  c += base * om_eq(b.x) * 4.0 * glowNow;                                     // the equalizer: lit with the sound
  if (om_glintOn()) {                                     // a glint when the window focus changes
    float sweep = (b.x + b.y) - (uFocus / 0.9 * 40.0 - 5.0);
    c += vec3(0.8) * exp(-sweep * sweep * 0.5) * (1.0 - uFocus / 0.9);
  }
  return c + gFlash * 0.5 * (base + 0.3);
}

// The mark as boxes (mark.vert, mirror.vert): vertex id of 13 boxes x 36, each face two
// triangles, each box a pixel and a half bigger all round, so that the pixels its edges
// partly cover are drawn too (om_markFragment smooths them). Faces turned away from the camera
// are dropped here, so the shading runs once a pixel. mirror: what the flat sea mirrors (the
// camera under the water, looking up). lw_Color: the point on the box, in blocks from the
// mark's center.
void om_markVertex(int id, bool mirror, inout vec4 pos, inout float pt, inout vec4 color) {
  pt = 0.0;
  if (id / 36 >= (om_logoOwn() ? om_logoSize().z : 13)) return;          // (room is made for a logo's boxes: past its own)
  om_load();
  if (gHide) return;
  int box = id / 36, v = id - box * 36, face = v / 6, corner = v - face * 6;
  int ci = corner == 3 ? 0 : corner == 4 ? 2 : corner == 5 ? 3 : corner;  // two triangles: corners 0 1 2, then 0 2 3
  vec3 n = face == 0 ? vec3(1.0, 0.0, 0.0) : face == 1 ? vec3(-1.0, 0.0, 0.0) : face == 2 ? vec3(0.0, 1.0, 0.0)
         : face == 3 ? vec3(0.0, -1.0, 0.0) : face == 4 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 0.0, -1.0);
  vec3 u = abs(n.x) > 0.5 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), w3 = cross(n, u);
  vec2 sq = ci == 0 ? vec2(-1.0, -1.0) : ci == 1 ? vec2(1.0, -1.0) : ci == 2 ? vec2(1.0, 1.0) : vec2(-1.0, 1.0);
  vec2 bc, bh;
  om_markBox(box, bc, bh);
  vec3 cam = mirror ? vec3(gRo.x, -gRo.y, gRo.z) : gRo;
  float px = length(gC + gR * (vec3(bc - 7.5, 0.0) * gS) - cam) / (iResolution.y * gFocal * gS);   // a pixel there, in blocks
  float e = 0.01 + 1.5 * px, hz = thickness * 0.5 + (om_snd(4) ? 2.6 : 0.0) + e;
  vec3 o = vec3(bc - 7.5, 0.0) + (n + u * sq.x + w3 * sq.y) * vec3(bh + e, hz);
  vec3 w = gC + gR * (o * gS);
  if (dot(gR * n, w - cam) > 0.0) return;                                 // turned away
  if (mirror) w.y = -w.y;
  vec3 d = w - gRo;
  pos = lw_perspective(vec3(dot(d, gRt), dot(d, gUp), dot(d, gFw)), 2.0 * gFocal, iResolution.x / iResolution.y);
  color = vec4(o, 1.0);
#ifdef LW_VERTEX
  lw_data = vec4(n, e);   // its face, and how far out of the mark's own it lies
#endif
  pt = 1.0;
}
#if defined(LW_FRAGMENT) && defined(LW_GEOMETRY)
// ... and its pixels (o: the point on the box, lw_Color): from the box onto the rounded mark (on
// its flat faces it is already there: one step), then shaded. Smooth edges from one ray a
// pixel: a ray that misses the mark covers its pixel by how near it passes (against the pixel's
// size there), and is shaded where it passed nearest. The mark's buffer has no alpha, so its
// edge pixels are mixed with what is behind them here (the sky, or the sea's last frame) and
// it is never quite black (its color says it is there); its reflection's buffer keeps the
// coverage as alpha (premultiplied).
void om_markFragment(out vec4 c, bool mirror, vec3 o) {
  om_load();
  vec3 cam = mirror ? vec3(gRo.x, -gRo.y, gRo.z) : gRo;
  vec3 camO = (cam - gC) * gR / gS;
  vec3 d = normalize(o - camO);
  // from the drawn box, a pixel and a half out, straight to its face's own plane: on a flat
  // face the first step lands on the mark
  float t = lw_Data.w / max(dot(-d, lw_Data.xyz), 0.25), h = 1.0, hMin = 1e9, tMin = t;
  int steps = om_q(4, 6, 8, 12);
  vec4 sMin = vec4(0.0);                                                  // the outline where it passed nearest: the normal comes from the same read
  for (int k = 0; k < 12; k++) {
    if (k >= steps) break;
    vec3 at = o + d * t;
    vec4 sk = om_outline(at.xy);
    h = om_extrude(at, (sk.r - 0.5) * 16.0);
    if (h < hMin) { hMin = h; tMin = t; sMin = sk; }
    if (h < 0.005) break;
    t += h;
  }
  vec3 p = o + d * tMin;
  float px = length(p - camO) / (iResolution.y * gFocal);               // a pixel here, in blocks
  float cov = clamp(1.5 - hMin / px, 0.0, 1.0);                           // (whole within half a pixel)
  float r = bevel * 0.45;                                                 // a rounded edge turns 90 degrees over r: about px / r a pixel
  gSpecK = clamp(r * r / (8.0 * px * px), 30.0, 2400.0);
  bool hit = cov >= 1.0;
  if (cov <= 0.0) discard;                                                // not on the mark, nor near enough
  gl_FragDepth = hit ? gl_FragCoord.z : 1.0;                              // an edge gives way to any of the mark behind it
  vec3 wp = gC + gR * (p * gS);
  if (wp.y < 0.0) discard;                                                // under the water: the sea hides it (and it mirrors nothing)
  float glowEdge = 0.0;
  if (gDissolve > 0.002) {                                                // particles: it fizzes apart where the field is under the threshold
    float f = om_fizz(p), at = om_fizzAt();
    if (f < at) discard;
    glowEdge = smoothstep(at + 0.07, at, f);
  }
  vec3 rd = gR * d;
  vec2 suv = gl_FragCoord.xy / iResolution.xy;
  vec3 col = om_shadeMark(p, om_markNormalAt(p, sMin), rd, !mirror, suv);
  col += om_markColor(p.xy + 7.5) * glowEdge * (2.0 + 3.0 * glow);
  if (mirror) { c = vec4(col * cov, cov); return; }
  if (cov < 1.0) {                                                        // an edge: what is behind it, sky or sea
    vec2 q = (suv - 0.5) * vec2(iScreen.x / iScreen.y, 1.0);
    bool sea = gFw.y * gFocal + gRt.y * q.x + gUp.y * q.y < 0.0;
    col = mix(sea ? om_untone(textureLod(iChannel3, suv, 0.0).rgb, textureLod(iChannel7, suv, 0.0)) : textureLod(iChannel2, suv, 0.0).rgb, col, cov);
  }
  c = vec4(max(col, vec3(1e-4)), 1.0);
}
#endif

// ---------- the sea ----------
// rain on the sea: rings where drops land
vec2 om_drops(vec2 xz) {
  vec2 g = vec2(0.0), p = xz * 3.0;
  for (int k = 0; k < 2; k++) {
    vec2 id = floor(p), f = fract(p) - 0.5;
    float h = lw_hash(id + float(k) * 13.1);
    float tt = fract(iTime * 1.3 + h * 7.0);
    vec2 d = f - (lw_hash2(id + 4.2) - 0.5) * 0.5;
    float r = length(d), rad = tt * 0.45;
    g += d / max(r, 1e-3) * sin((r - rad) * 45.0) * smoothstep(0.06, 0.0, abs(r - rad)) * (1.0 - tt) * step(h, gRain + 0.05);
    p = p * 1.7 + 3.1;
  }
  return g * 0.5;
}
// rings spreading from where the water was struck
vec2 om_ring(vec2 xz, vec2 at, float age, float strength) {
  if (age > 6.0) return vec2(0.0);
  vec2 d = xz - at;
  float r = length(d), rad = age * 2.2;
  return d / max(r, 1e-3) * sin((r - rad) * 10.0) * smoothstep(0.7, 0.0, abs(r - rad)) * exp(-age * 0.7) * strength;
}
// the air toward the horizon in rd's direction: what the far sea fades into (om_skyBase just
// above the horizon, its parts that are the same for every pixel worked out once)
vec3 om_haze(vec3 rd) {
  float k = gOver * 0.85, s = max(dot(rd, gSun), 0.0), s2 = s * s;
  return mix(gHor * 0.94 + gZen * 0.06, gGrey, k) + (gGlowSky * 0.89 + gSunCol * 0.02) * (1.0 - k) * s2 * s2;
}

// The glitter of a light at L (its radius R) on the sea: wherever the water's facets finer
// than a pixel (their slopes spread by s) turn the reflected ray r onto it. Up and down, a facet
// tilted by a turns the ray by 2a; across, by 2a times the ray's height, so a low light's path
// is a narrow column and a high one's wider, reaching from under it toward the horizon as far
// as the slopes allow. Spread wider, it is fainter.
float om_glitter(vec3 r, vec3 L, float R, float s) {
  if (dot(r, L) < 0.8) return 0.0;                                         // (a light behind you)
  vec2 w = 2.0 * s * vec2(max(r.y, 0.02), 1.0);
  w = sqrt(w * w + R * R * 0.06);                                         // (its image the water mirrors: the sky's buffer has it)
  float dx = dot(r - L, gRt) / w.x;
  if (abs(dx) >= 2.0) return 0.0;
  float dy = (r.y - L.y) / w.y;
  return om_bump(dx * dx + dy * dy) * clamp(0.07 / s, 0.4, 3.0);
}

// The sea at distance t along rd: its waves (the swell, the small waves and finer ones, from
// the waves' tile: reads, no wave math), what it mirrors where each wave-bent ray lands (the
// sky's buffer holds what flat water mirrors below the horizon, the mirror pass the mark), the
// water itself, the sun's and the moon's glitter, the mark's light under it
vec3 om_sea(vec2 uv0, vec3 rd, float t, bool rainHere) {
  vec3 p = gRo + rd * t;
  float lod = clamp(om_log2(t * t * 0.0128 / max(gRo.y, 0.05)), 0.0, 7.0);   // (a 128-texel tile; t / -rd.y is t^2 / the camera's height)
  vec2 g = textureLod(iChannel4, p.xz / 48.0, max(lod - 2.0, 0.0)).zw * (0.5 + 0.5 * min(gWind, 1.5))
         + textureLod(iChannel4, p.xz / 12.0, lod).xy * (0.22 + 0.2 * gWind);
  if (quality > 0.5) g += textureLod(iChannel4, mat2(0.8, 0.6, -0.6, 0.8) * p.xz / 5.1 + 0.37, lod + 1.2).xy * 0.12;
  if (quality > 2.5) g += textureLod(iChannel4, mat2(0.6, -0.8, 0.8, 0.6) * p.xz / 2.3 + 0.71, lod + 2.4).xy * 0.05;
  g *= waves * (om_snd(2) ? 1.0 + 1.8 * uAudio.x : 1.0) * max(1.0 - lod * 0.07, 0.45);  // calmer far off, where it is finer than a pixel
  if (rainHere && gRain > 0.01 && !gSnow && t < 30.0) g += om_drops(p.xz) * smoothstep(30.0, 5.0, t);
  if (clickRipples > 0.5 && uPointer.w < 6.0) {                             // a click: rings from where it landed
    vec2 cq = (abs(iMouse.zw) - 0.5 * iScreen) / iScreen.y;
    vec3 cd = normalize(gFw * gFocal + gRt * cq.x + gUp * cq.y);
    if (cd.y < -0.001) g += om_ring(p.xz, gRo.xz + cd.xz * (-gRo.y / cd.y), uPointer.w, 0.25);
  }
  if (gRingAge < 6.0) g += om_ring(p.xz, gRing, gRingAge, 0.4);             // the mark diving in
  // the normal: the slopes are small, so (1 - |g|^2 / 2) is its length's inverse closely enough
  vec3 n = vec3(-g.x, 1.0, -g.y) * (1.0 - 0.5 * dot(g, g));
  vec3 r = reflect(rd, n);
  r.y = abs(r.y);
  float m = 1.0 - max(dot(n, -rd), 0.0), m2 = m * m;
  float F = 0.02 + 0.98 * m2 * m2 * m;
  // where the bent ray's flat-water twin is on screen: the sky's buffer and the mirror pass hold
  // what flat water mirrors there
  vec3 dm = vec3(r.x, -r.y, r.z);
  float fz = max(dot(dm, gFw), 1e-3);
  vec2 ruv = vec2(dot(dm, gRt) / (iScreen.x / iScreen.y), dot(dm, gUp)) * (gFocal / fz) + 0.5;
  ruv = clamp(uv0 + (ruv - uv0) * 0.65, vec2(0.001), vec2(0.999));          // (flat water mirrors at the pixel itself: a calmer bend)
  vec3 refl = textureLod(iChannel1, ruv, 0.0).rgb;
  if (all(greaterThan(ruv, gMirrorBox.xy)) && all(lessThan(ruv, gMirrorBox.zw))) {
    vec4 mir = textureLod(iChannel6, ruv, 0.0);                             // (its alpha: how much of the pixel it covers)
    float f = min(ruv.y * 33.0, 1.0);                                       // (fading out where it would run off the screen)
    refl = refl * (1.0 - mir.a * f) + mir.rgb * f;
  }
  // the water itself: dark, a little of the sky's light in it, and light through the crests
  // facing the sun
  vec3 c = mix(gDeep * (0.5 + gAmb * 2.0), refl, F);
  // the sun's and the moon's reflections: a glint wherever a wave's face catches it, and, far
  // off where the waves are finer than a pixel, their faint sum: a column of light toward you
  // (it spreads up and down, not across). Only worked out near that column (most of the sea
  // is not), the width across first.
  // The glints follow the waves' faces, steeper than the mirror's (the ripples on them are),
  // and the slopes finer than a pixel spread each (about as steep near and far, so the path
  // runs on; far off, a little more: the waves themselves)
  float ws = waves * (0.5 + 0.5 * min(gWind, 1.5));
  float s = length(vec2(0.012 + 0.08 * ws, 0.25 * ws * clamp(lod * 0.2, 0.0, 1.0)));
  vec2 gg = g * 3.0;
  vec3 rg = reflect(rd, vec3(-gg.x, 1.0, -gg.y) * (1.0 - 0.5 * dot(gg, gg)));
  rg.y = abs(rg.y);
  if (gSunCol.r > 0.01) {
    c += om_glitter(rg, gSun, OM_SUN_R * moonSize, s) * gSunCol * (0.3 + F);
    c += gSunCol * vec3(0.02, 0.07, 0.07) * (clamp(dot(g, gSun.xz) * 8.0, 0.0, 1.0) * gDay);   // light through the crests
  }
  if (gMoonCol.b > 0.002) c += om_glitter(rg, gMoon, OM_MOON_R * moonSize, s) * gMoonCol * (0.3 + F) * 2.5;
  if (workspaceLights > 0.5 && abs(p.z - 2.3) < 1.4 && abs(p.x) < 2.6) {   // the lights' reflections: streaks toward you
    for (int i = 0; i < 10; i++) {
      float l = om_buoyLit(i);
      vec2 q = p.xz - om_buoy(i).xz;
      c += gGlowCol * (0.05 + l) * 0.5 * exp(-q.x * q.x * 260.0 - q.y * q.y * 6.0) * (0.3 + F);
    }
  }
  return c;
}

// What falls between us and everything: rain or snow veils it a little (how much, toward
// what), lightning lights it
float om_veilK() {
  bool rainSea = rainOn < 0.5 || rainOn > 1.5;
  return gSnow ? gRain * 0.25 : rainSea ? gRain * 0.2 : 0.0;
}
vec3 om_veilTo(vec3 haze) { return gSnow ? gGrey * 1.2 : haze; }

// The sea through screen point uv, fogged and veiled: below the horizon the water, above it
// the haze it fades into (the rows the sea's pass draws over the horizon)
vec3 om_seaAt(vec2 uv) {
  vec2 q = (uv - 0.5) * vec2(iScreen.x / iScreen.y, 1.0);
  vec3 rd = normalize(gFw * gFocal + gRt * q.x + gUp * q.y);
  vec3 haze = om_haze(rd);
  float k = om_veilK();
  if (rd.y >= -1e-4) return k > 0.0 ? mix(haze, om_veilTo(haze), k) : haze;
  float tw = -gRo.y / rd.y;
  vec3 col = om_sea(uv, rd, tw, rainOn < 0.5 || rainOn > 1.5);
  col = mix(haze, col, exp2(tw * (-1.442695 * (0.002 + fog * 0.006 + gRain * 0.03))));
  return k > 0.0 ? mix(col, om_veilTo(haze), k) : col;
}

// the workspace lights in front of what is seen through uv
vec3 om_lights(vec3 col, vec2 uv) {
  if (workspaceLights < 0.5) return col;
  vec2 q = (uv - 0.5) * vec2(iScreen.x / iScreen.y, 1.0);
  vec4 b = om_buoys(gRo, normalize(gFw * gFocal + gRt * q.x + gUp * q.y));
  return col * (1.0 - b.a) + b.rgb;
}

// What the camera sees through screen point uv, in light: the mark (from its pass: black where
// it is not), the sea (worked out here: the small passes; the picture reads its pass, om_scene)
// or the sky (from its buffer); the workspace lights in front. Alpha, for the small passes (not
// detail): how much open sky, for the god rays.
vec4 om_view(vec2 uv, vec3 mark, bool detail) {
  vec2 q = (uv - 0.5) * vec2(iScreen.x / iScreen.y, 1.0);
  float up = gFw.y * gFocal + gRt.y * q.x + gUp.y * q.y;                  // the ray's height: sky or sea
  float isSky = 0.0, k = om_veilK();
  vec3 col;
  if (mark.r + mark.g + mark.b > 0.0) {
    col = mark;
    if (k > 0.0) col = mix(col, om_veilTo(gHor), k);
  } else if (up < 0.0) col = detail ? textureLod(iChannel3, uv, 0.0).rgb : om_seaAt(uv);   // (veiled there; the picture reads its pass in om_scene)
  else {
    col = textureLod(iChannel1, uv, 0.0).rgb;
    vec3 rd = vec3(0.0, 1.0, 0.0);
    if (!detail || gFlash > 0.05) rd = normalize(gFw * gFocal + gRt * q.x + gUp * q.y);
    if (!detail) isSky = 1.0 - om_clouds(rd).a * 0.85;
    if (gFlash > 0.05) col += om_bolt(rd) + gFlash * vec3(0.6, 0.65, 0.9) * gCover;   // lightning lights the clouds from inside
    if (k > 0.0) col = mix(col, om_veilTo(gHor), k);
  }
  col = om_lights(col, uv);
  if (gFlash > 0.0) col += gFlash * 0.06 * vec3(0.8, 0.85, 1.0);
  return vec4(col, isSky);
}

// ====================================================================================
// The picture before the look (picture.frag, or main.frag itself when the look is clean).
// ====================================================================================

// ---------- rain on the window (Rain on Glass's drops) ----------
vec4 om_sliding(vec2 uv, float t, float scale, float amount) {
  float cellAsp = iResolution.x / (2.0 * iResolution.y);
  vec2 g = uv * scale * vec2(2.0, 1.0);
  float n = lw_hash(vec2(floor(g.x), scale));
  g.y += t * (0.18 + 0.3 * n) + n * 10.0;
  vec2 id = floor(g), f = fract(g) - 0.5;
  float h = lw_hash(id + scale * 3.1);
  if (h < 1.0 - 0.65 * amount) return vec4(0.0);
  float tt = t * 0.9 + h * 6.2831;
  float x = (h - 0.675) * 0.9 + 0.05 * sin(g.y * 5.0 + h * 9.0);
  float y = -sin(tt + sin(tt + sin(tt) * 0.5)) * 0.38;                   // sticks, then slips
  vec2 dp = (f - vec2(x, y)) * vec2(cellAsp, 1.0);
  dp.y *= dp.y > 0.0 ? 0.75 : 1.0;
  float r = 0.07 + 0.05 * fract(h * 17.0);
  float drop = smoothstep(r, r * 0.55, length(dp));
  float trail = smoothstep(r * 0.7, r * 0.3, abs(f.x - x) * cellAsp) * smoothstep(y, y + 0.05, f.y) * smoothstep(0.5, y, f.y);
  return vec4(dp / r * drop, drop, trail);
}
vec3 om_beads(vec2 uv, float t, float amount) {
  vec2 g = uv * vec2(iResolution.x / iResolution.y, 1.0) * 26.0;
  vec2 id = floor(g);
  float h = lw_hash(id);
  vec2 c = lw_hash2(id + 2.0) * 0.6 + 0.2;
  float life = fract(t * 0.04 + h * 5.0);
  float r = (0.1 + 0.16 * fract(h * 31.0)) * smoothstep(0.0, 0.1, life) * smoothstep(1.0, 0.7, life);
  vec2 dp = fract(g) - c;
  float drop = smoothstep(r, r * 0.5, length(dp)) * step(1.0 - 0.55 * amount, h);
  return vec3(dp / max(r, 1e-3) * drop, drop);
}
// rain falling in front: three layers of streaks, slanted by the wind
float om_streaks(vec2 uv, float amount, float windNow) {
  float asp = iResolution.x / iResolution.y, s = 0.0;
  for (int l = 0; l < 3; l++) {
    float fl = float(l), cols = 70.0 + fl * 50.0;
    vec2 p = vec2(uv.x * asp * cols, uv.y * cols * 0.07);
    p.x += p.y * windNow * 0.25 * cols / 70.0;
    p.y += iTime * (2.2 + fl * 0.7);
    vec2 id = floor(p), f = fract(p);
    float on = step(1.0 - amount * 0.4, lw_hash(id + fl * 17.0));
    s += on * smoothstep(0.12, 0.0, abs(f.x - 0.5)) * smoothstep(0.0, 0.4, f.y) * smoothstep(1.0, 0.7, f.y) * (0.6 - fl * 0.15);
  }
  return s;
}
// snow falling: three layers of flakes drifting down and with the wind
float om_snow(vec2 uv, float amount, float windNow) {
  float asp = iResolution.x / iResolution.y, s = 0.0;
  for (int l = 0; l < 3; l++) {
    float fl = float(l), n = 14.0 + fl * 12.0;
    vec2 p = vec2(uv.x * asp, uv.y) * n;
    p += vec2(iTime * windNow * (0.3 + fl * 0.2) + sin(iTime * 0.7 + p.y * 0.4) * 0.3, iTime * (0.6 + fl * 0.35));
    vec2 id = floor(p), f = fract(p) - 0.5 - (lw_hash2(id + fl * 9.0) - 0.5) * 0.6;
    float on = step(1.0 - amount * 0.7, lw_hash(id + fl * 3.3));
    s += on * smoothstep(0.09 - fl * 0.02, 0.0, length(f)) * (1.0 - fl * 0.25);
  }
  return s;
}

// ---------- the picture, before the look ----------
// the scene at screen point uv: the mark from its pass (the pixel, sharp), the rest from the
// sky's buffer and the sea worked out here
// done: it is open sea, which its pass finished (glow, tone, grade, vignette: om_seaFinal), and
// nothing is laid over it (plain); otherwise in light, the sea turned back into it
// The glitch's tear: how far screen row y slides sideways now. Rows are counted from the water
// line under the mark both ways, so a row of its reflection tears as the row of the mark it
// mirrors does.
float om_waterLine() { return om_project(vec3(gC.x, 0.0, gC.z)).y; }
float om_tear(float y, float g) {
  float row = floor(abs(y - om_waterLine()) * 40.0), j = floor(iTime * 20.0);
  return (lw_hash(vec2(row, j)) - 0.5) * 0.12 * g * step(0.7, lw_hash(vec2(row * 0.37, j)));
}
// the mark's pass, at screen point p (black where it is not)
vec3 om_markAt(vec2 p) {
  bool inside = all(greaterThan(p, gMarkBox.xy)) && all(lessThan(p, gMarkBox.zw));
  return inside ? texelFetch(iChannel5, ivec2(clamp(p, vec2(0.0), vec2(0.9999)) * iChannelResolution[5].xy), 0).rgb : vec3(0.0);
}
vec3 om_scene(vec2 uv, bool plain, out bool done) {
  uv = clamp(uv, vec2(0.0), vec2(0.9999));
  done = false;
  vec3 m = om_markAt(uv);
  vec2 q = (uv - 0.5) * vec2(iScreen.x / iScreen.y, 1.0);
  bool below = gFw.y * gFocal + gRt.y * q.x + gUp.y * q.y < 0.0;
  if (om_mode(5) && glitchOn > 0.5 && gTrE > 0.01) {                    // glitch on the mark alone: its rows torn sideways,
    float g = gTrE * transitionStrength;                                // its colors pulled apart
    vec2 muv = uv + vec2(om_tear(uv.y, g), 0.0), d = vec2(0.012 * g, 0.0);
    vec3 mr = om_markAt(muv + d), mg = om_markAt(muv), mb = om_markAt(muv - d);
    m = vec3(0.0);
    if (mr.r + mr.g + mr.b + mg.r + mg.g + mg.b + mb.r + mb.g + mb.b > 0.0) {
      vec3 bg = below ? om_lights(om_untone(textureLod(iChannel3, uv, 0.0).rgb, texture(iChannel7, uv)), uv) : om_view(uv, vec3(0.0), true).rgb;
      return vec3(mr.r + mr.g + mr.b > 0.0 ? mr.r : bg.r, mg.r + mg.g + mg.b > 0.0 ? mg.g : bg.g, mb.r + mb.g + mb.b > 0.0 ? mb.b : bg.b);
    }
    // ... and in the water, where its reflection is: the same rows torn, mirrored
    // (fading out toward its box's edges, so no edge of the box shows in the water)
    vec4 rb = gMirrorBox + vec4(-0.08, -0.02, 0.08, 0.02) * transitionStrength;
    vec2 e = min(uv - rb.xy, rb.zw - uv);
    float w = smoothstep(0.0, 0.04, e.x) * smoothstep(0.0, 0.03, e.y);
    if (below && w > 0.0) {
      vec4 glw = texture(iChannel7, uv);
      vec3 s = vec3(textureLod(iChannel3, muv + d, 0.0).r, textureLod(iChannel3, muv, 0.0).g, textureLod(iChannel3, muv - d, 0.0).b);
      if (w < 1.0) s = mix(textureLod(iChannel3, uv, 0.0).rgb, s, w);
      return om_lights(om_untone(s, glw), uv);
    }
  }
  if (m.r + m.g + m.b <= 0.0 && below) {
    vec3 s = textureLod(iChannel3, uv, 0.0).rgb;
    done = plain;
    return plain ? s : om_lights(om_untone(s, texture(iChannel7, uv)), uv);
  }
  return om_view(uv, m, true).rgb;
}
// The sea finished, for its pass to keep: in light (om_seaAt), lightning, the glow over it, tone
// mapped, graded and vignetted as om_frame does the rest. The picture shows open sea, with
// nothing laid over it, as it is: one read where all of that was a pixel's work.
vec3 om_seaFinal(vec2 uv) {
  vec3 col = om_seaAt(uv);
  if (gFlash > 0.0) col += gFlash * 0.06 * vec3(0.8, 0.85, 1.0);
  vec4 glw = textureLod(iChannel7, uv, 0.0);
  col = om_tone(col + glw.rgb);
  if (!lw_off_saturation) col = mix(vec3(lw_luma(col)), col, 1.0 + saturation);
  return col * glw.a;
}
vec3 om_frame(vec2 uv) {
  if (gKick > 0.0) uv = 0.5 + (uv - 0.5) / (1.0 + gKick);                // the beat's kick: a lens's zoom
  float r = lw_off_rain && !(live > 0.5 || rainMode > 0.5) ? 0.0 : om_rainNow();
  bool snow = om_snowing() && r > 0.0;
  bool onWindow = rainOn > 0.5 && !snow, inFront = rainOn < 0.5 || rainOn > 1.5 || snow;
  vec2 off = vec2(0.0);
  float lod = 0.0, drops = 0.0;
  if (onWindow && r > 0.01) {
    float t = iTime * (0.6 + 0.5 * r);
    vec4 a = om_sliding(uv, t, 5.0, r), b = om_sliding(uv * 1.37 + 3.1, t * 1.15, 8.0, r);
    vec3 s = om_beads(uv, t, r);
    off = a.xy + b.xy * 0.7 + s.xy * 0.5;
    drops = clamp(a.z + b.z + s.z, 0.0, 1.0);
    float clear = clamp(drops + 0.6 * max(a.w, b.w), 0.0, 1.0);
    lod = mix(mist * 4.5 * smoothstep(0.0, 0.5, r), 0.0, clear);          // fogged glass, cleared by drops and trails
  }
  vec2 suv = uv - off * 0.045;
  bool tear = om_mode(5) && gTrE > 0.01 && glitchOn < 0.5;
  if (tear) suv.x += om_tear(suv.y, gTrE * transitionStrength);        // glitch: rows torn sideways (the water's as their reflections)
  // open sea with nothing over it (no transition, no rain in front or on the glass, no lights)
  // comes finished from its pass
  bool plain = !(onWindow && r > 0.01) && !(inFront && r > 0.01) && !(om_mode(5) && gTrE > 0.01) &&
               !(om_mode(1) && gTrE > 0.002) && !(om_mode(0) && gTrE > 0.002) && workspaceLights < 0.5, done;
  vec3 col = om_scene(suv, plain, done);
  if (done) return col;
  vec4 glw = texture(iChannel7, suv);                                     // bloom, god rays, the mark's light on the water; the vignette
  if (tear) {                                                           // ... and its colors pulled apart (the bloom's copy is enough)
    vec2 d = vec2(0.012 * gTrE * transitionStrength, 0.0);
    col = vec3(textureLod(iChannel10, suv + d, 0.0).r, col.g, textureLod(iChannel10, suv - d, 0.0).b);
  }
  if (lod > 0.05) col = mix(col, textureLod(iChannel10, suv, max(lod - 2.0, 0.0)).rgb, smoothstep(0.0, 2.0, lod));
  if (om_mode(1) && gTrE > 0.002) { vec4 cb = texture(iChannel9, suv); col = mix(col, cb.rgb, cb.a); }
  vec4 sr = lw_Frame[43];                                               // the particles: only inside their pass's rectangle
  if (om_mode(0) && gTrE > 0.002 && all(greaterThan(suv, sr.xy)) && all(lessThan(suv, sr.zw)))
    col += texture(iChannel8, suv).rgb + textureLod(iChannel8, suv, 2.0).rgb * 0.6 * bloom;
  col += glw.rgb;
  vec3 light = r > 0.01 ? textureLod(iChannel10, uv, 4.0).rgb : vec3(0.0);
  if (inFront && r > 0.01) {
    if (snow) col += om_snow(uv, r, om_windNow()) * (light * 0.6 + 0.08);
    else col += om_streaks(uv, r, om_windNow()) * (light * 0.5 + 0.015);
  }
  if (onWindow) col += drops * 0.05 * smoothstep(0.2, 0.9, off.y - off.x) * (lw_luma(light) + 0.1);
  col = om_tone(col);
  if (!lw_off_saturation) col = mix(vec3(lw_luma(col)), col, 1.0 + saturation);
  return col * glw.a;
}
