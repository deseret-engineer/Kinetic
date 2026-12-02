// The stars: the Yale Bright Star Catalog's 9096 (stars.png, packed by tools/stars.py), each
// where it really is at this hour and place (its J2000 place brought forward to today), as
// big and bright as its magnitude, as warm as its color (B-V), fading and a little unsteady
// low in the sky, gone by day, behind cloud and in a bright moon's light. Even ids draw a
// star, odd ids its reflection in flat water (the sea bends it with its waves). Drawn with the
// heavens (moved, every): the sky turns a quarter of a degree a minute.
void mainVertex(int id, vec4 s, inout vec4 pos, inout float pt, inout vec4 color) {
  pt = 0.0;
  if (sky > 1.5) return;                                                  // (on your background: none)
  int k = id / 2;
  ivec2 res = ivec2(iChannelResolution[1].xy);
  int row = k / 128, x = (k % 128) * 2;
  if (row >= res.y) return;
  ivec2 at = ivec2(x, res.y - 1 - row);                                   // (pictures load bottom up)
  vec3 a = floor(texelFetch(iChannel1, at, 0).rgb * 255.0 + 0.5);
  vec3 b = floor(texelFetch(iChannel1, at + ivec2(1, 0), 0).rgb * 255.0 + 0.5);
  if (b.g > 254.5) return;                                                // (no star in this slot)
  float mag = b.g / 25.0 - 2.0, bv = b.b / 100.0 - 0.5;
  om_load();
  // (a bright moon lights the air: the faint ones drown in it first)
  float vis = stars * smoothstep(-0.02, -0.2, gSun.y) * (1.0 - gOver) * clamp(1.0 - 2.5 * lw_luma(gMoonCol) * clamp((mag - 1.0) / 4.0, 0.0, 1.0), 0.3, 1.0);
  if (vis < 0.01) return;
  float ra = (a.r * 256.0 + a.g) / 65535.0 * 2.0 * PI;
  float dec = ((a.b * 256.0 + b.r) / 65535.0 * 180.0 - 90.0) * DEG;
  // precession from J2000 to today (its yearly terms: enough for a quarter of a century or so)
  float yrs = uPlace.z / 365.25;
  ra += (3.075 + 1.336 * sin(ra) * tan(clamp(dec, -1.5, 1.5))) * yrs * 15.0 / 3600.0 * DEG;
  dec += 20.04 * cos(ra) * yrs / 3600.0 * DEG;
  vec3 w = om_eqToWorld(vec3(cos(dec) * cos(ra), cos(dec) * sin(ra), sin(dec)), om_lst(om_jday(om_skyHour())));
  if (w.y < 0.0) return;                                                  // under the horizon
  bool mirror = (id & 1) == 1;
  if (mirror) w.y = -w.y;
  vec3 c = vec3(dot(w, gRt), dot(w, gUp), dot(w, gFw));
  if (c.z < 0.05) return;
  float asp = iScreen.x / iScreen.y;
  pos = vec4(c.x * gFocal / c.z / asp + 0.5, c.y * gFocal / c.z + 0.5, 0.0, 1.0);
  if (any(lessThan(pos.xy, vec2(-0.01))) || any(greaterThan(pos.xy, vec2(1.01)))) return;
  float alt = abs(w.y);
  float low = 1.0 - smoothstep(0.0, 0.35, alt);                           // through more air: dimmer, unsteady
  float tw = 1.0 + 0.3 * low * sin(iTime * (2.0 + 3.0 * lw_rand(k, 7)) + lw_rand(k, 9) * 40.0);
  float bright = 0.4 * pow(2.512, (4.0 - mag) * 0.8);                     // (a magnitude: 2.512 times)
  bright = bright / (1.0 + bright * 0.2) * smoothstep(0.0, 0.06, alt) * (1.0 - 0.4 * low) * tw;    // (the brightest: not blinding)
  float big = clamp((3.5 - mag) / 4.5, 0.0, 1.0);                         // (0 to magnitude 3.5, 1 at -1: wider, and a glow)
  pt = (5.0 + 10.0 * big) * max(iResolution.y / 1200.0, 0.5);
  // its color from B-V: blue-white hot stars, yellow like the sun, orange and red cool ones
  vec3 hue = bv < 0.6 ? mix(vec3(0.62, 0.74, 1.0), vec3(1.0, 0.96, 0.88), smoothstep(-0.3, 0.6, bv))
                      : mix(vec3(1.0, 0.96, 0.88), vec3(1.0, 0.66, 0.42), smoothstep(0.6, 1.7, bv));
  color = vec4(hue * bright * vis * (mirror ? 0.9 : 1.0), pt);
}
