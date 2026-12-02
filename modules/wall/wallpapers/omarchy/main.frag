// The last step. Clean: the picture itself (om_frame), drawn right here. A look: through an old
// CRT, printed in halftone dots (one screen or CMYK's four), dithered, in pixels, in ASCII or
// off a worn VHS tape, each adjustable, reading the picture (picture.frag, channel 11) where it
// needs. Then film grain. The look setting is compiled in (specialize), so this shader holds
// one of the two, never both.

// a fresh random value for this pixel each frame: interleaved gradient noise (Jorge Jimenez),
// moved every frame (a few operations: this pass has more to wait on in its texture reads)
float om_grain(vec2 fc) {
  fc += floor(fract(iTime * vec2(7.31, 3.17)) * 256.0);
  return fract(52.9829189 * fract(dot(fc, vec2(0.06711056, 0.00583715))));
}

// ---------- ordered thresholds ----------
// an 8 x 8 ordered threshold (Bayer), from the bits: no table
float om_bayer(ivec2 p) {
  int x = p.x & 7, z = (p.x ^ p.y) & 7;
  int v = ((z & 1) << 5) | ((x & 1) << 4) | ((z & 2) << 2) | ((x & 2) << 1) | ((z & 4) >> 1) | ((x & 4) >> 2);
  return (float(v) + 0.5) / 64.0;
}

// ---------- colors for the looks ----------
// the nearest of the theme's 16 colors
vec3 om_nearest(vec3 c) {
  vec3 best = uBackground;
  float bd = dot(c - best, c - best);
  for (int i = 0; i < 16; i++) {
    vec3 d = c - uPalette[i];
    float e = dot(d, d);
    if (e < bd) { bd = e; best = uPalette[i]; }
  }
  return best;
}
// the color a look draws with for a source color, and what it draws on, by the Colors setting
// (original, theme, ink & paper, mono); cov: how much of the cell it covers. t: the cell's
// ordered threshold, so that between two theme colors neighbors take turns (a gradient
// stays a gradient rather than snapping to one color an area)
void om_inks(vec3 src, float t, out vec3 ink_, out vec3 ground, out float cov) {
  float l = lw_luma(src);
  if (palette < 0.5) { ink_ = src / max(max(max(src.r, src.g), src.b), 0.05); ground = src * 0.12; cov = l; }
  else if (palette < 1.5) {
    vec3 hue = src / max(max(max(src.r, src.g), src.b), 0.05);            // its color at full strength: the dot's size carries how bright
    ink_ = om_nearest(mix(src * 1.15, hue, 0.5) + (t - 0.5) * 0.16);
    ground = uBackground; cov = uDark > 0.5 ? l : 1.0 - l;
  }
  else if (palette < 2.5) { ink_ = ink; ground = paper; cov = 1.0 - l; }
  else { ink_ = uForeground; ground = uBackground; cov = uDark > 0.5 ? l : 1.0 - l; }
  cov = clamp(pow(clamp(cov, 0.0, 1.0), dotContrast), 0.0, 1.0);
}

// ---------- halftone dots: the cell a pixel falls in, and how much of it is inked ----------
// how far a pixel is out of a dot of radius r, by the shape (circle, square, diamond, line,
// cross, ring), d its offset from the dot's center in pixels
float om_dotDist(vec2 d, float r, float cs) {
  if (dotShape < 0.5) return length(d) - r;
  if (dotShape < 1.5) return max(abs(d.x), abs(d.y)) - r * 0.886;
  if (dotShape < 2.5) return (abs(d.x) + abs(d.y)) * 0.7071 - r * 0.886;
  if (dotShape < 3.5) return abs(d.y) - r * r / cs * 1.6;                 // lines: thicker where darker
  if (dotShape < 4.5) return min(abs(d.x), abs(d.y)) - r * 0.35 + max(max(abs(d.x), abs(d.y)) - cs * 0.5, 0.0);
  return abs(length(d) - r * 0.75) - r * 0.3;
}
// one screen of dots at angle ang: the dot this pixel falls in (its center on screen), and the
// pixel's offset from that center
vec2 om_dotCell(vec2 fc, float cs, float ang, out vec2 centerUV) {
  mat2 rot = mat2(cos(ang), sin(ang), -sin(ang), cos(ang));
  vec2 g = rot * fc / cs, ctr;
  if (dotGrid > 0.5) {                                                    // hexagonal: two square lattices, the nearer
    vec2 s = vec2(1.0, 1.7320508);
    vec2 a = mod(g, s) - s * 0.5, b = mod(g - s * 0.5, s) - s * 0.5;
    ctr = dot(a, a) < dot(b, b) ? g - a : g - b;
  } else ctr = floor(g) + 0.5;
  centerUV = clamp((transpose(rot) * (ctr * cs)) / iResolution.xy, vec2(0.0), vec2(1.0));
  return (g - ctr) * cs;
}
float om_dotMask(vec2 d, float cov, float cs) {
  if (cov < 0.01 && dotMin < 0.01) return 0.0;
  float r = mix(dotMin, 1.0, sqrt(cov)) * cs * (dotGrid > 0.5 ? 0.6 : 0.71);
  float aa = 0.6 + dotSoft * cs * 0.25;
  return 1.0 - smoothstep(-aa, aa, om_dotDist(d, r, cs));
}
// CMYK: the four screens' angles and inks
float om_cmykAngle(int i) { return i == 0 ? 15.0 : i == 1 ? 75.0 : i == 2 ? 0.0 : 45.0; }
vec3 om_cmykInk(int i) { return i == 0 ? vec3(0.0, 0.62, 0.89) : i == 1 ? vec3(0.89, 0.0, 0.5) : i == 2 ? vec3(1.0, 0.92, 0.0) : vec3(0.08); }

// ---------- dithering, ASCII ----------
float om_threshold(ivec2 p) {
  if (ditherPattern < 0.5) return om_bayer(p);
  if (ditherPattern < 1.5) return lw_hash(vec2(p));
  return fract(float(p.x + p.y) * 0.25 + 0.125);                          // lines
}
// glyphs of 5 x 5 dots, by how much ink they hold: " .:-+=%#*@"
int om_glyph(int i) {
  int g = 0;
  g = i == 1 ? 0x400000 : g; g = i == 2 ? 0x20080 : g; g = i == 3 ? 0x3800 : g; g = i == 4 ? 0x23880 : g;
  g = i == 5 ? 0x701c0 : g; g = i == 6 ? 0x19d1173 : g; g = i == 7 ? 0xafabea : g; g = i == 8 ? 0x1577dd5 : g;
  g = i == 9 ? 0xeed7ae : g;
  return g;
}

// ---------- the CRT's glass and phosphors ----------
vec3 om_phosphors(vec2 px) {
  if (crtMask < 0.5) {                                                    // aperture grille: red, green, blue stripes
    int k = int(mod(px.x, 3.0));
    return k == 0 ? vec3(1.0, 0.25, 0.25) : k == 1 ? vec3(0.25, 1.0, 0.25) : vec3(0.25, 0.25, 1.0);
  }
  if (crtMask < 1.5) {                                                    // shadow mask: dots, every other row shifted
    int k = int(mod(px.x + 1.5 * floor(mod(px.y, 2.0)), 3.0));
    return (k == 0 ? vec3(1.0, 0.3, 0.3) : k == 1 ? vec3(0.3, 1.0, 0.3) : vec3(0.3, 0.3, 1.0)) * (0.75 + 0.25 * step(0.5, fract(px.y * 0.5)));
  }
  if (crtMask < 2.5) {                                                    // slot mask: stripes, broken every few rows
    int k = int(mod(px.x, 3.0));
    float slot = step(0.25, fract((px.y + 2.0 * floor(px.x / 3.0)) / 4.0));
    return (k == 0 ? vec3(1.0, 0.25, 0.25) : k == 1 ? vec3(0.25, 1.0, 0.25) : vec3(0.25, 0.25, 1.0)) * (0.55 + 0.45 * slot);
  }
  return vec3(1.0);
}

// The look, on the picture (picture.frag, channel 0). A look first says where it needs to see
// the picture (up to four points: a dot's center, each color of a CRT's fringe...), reads it
// there, and puts the pieces together.
void mainImage(out vec4 o, in vec2 fc) {
  om_load();
  vec2 res = iResolution.xy, uv = fc / res;
  if (effect < 0.5) {                                                     // clean: the picture, here
    vec3 col = om_frame(uv);
    col += (om_grain(fc) - 0.5) * (grain * 0.12 + 1.0 / 255.0);           // film grain, and the dither that keeps gradients from banding
    o = vec4(col, 1.0);
    return;
  }
  int look = int(effect + 0.5);                                           // 1 crt, 2 dots, 3 dither, 4 pixel, 5 ascii, 6 vhs
  float cs = max(cell, 2.0) * (look == 5 ? 1.5 : 1.0);                    // (a character needs room: half again as big)
  // where to look (named, not an array: an array indexed in a loop lands in slow memory)
  vec2 a0 = uv, a1 = uv, a2 = uv, a3 = uv;
  vec2 d0 = vec2(0.0), d1 = vec2(0.0), d2 = vec2(0.0), d3 = vec2(0.0);   // the dots' offsets from their centers
  int n = 1;
  vec2 crt = vec2(0.0);
  float edge = 1.0, band = 0.0;
  bool cmyk = look == 2 && palette > 3.5;
  if (look == 1) {                                                        // CRT: the glass bulges; color fringes
    vec2 c = uv * 2.0 - 1.0;
    c *= 1.0 + crtCurve * 0.18 * dot(c, c);
    crt = c;
    vec2 w = c * 0.5 + 0.5, e = smoothstep(vec2(0.0), vec2(0.012), w) * smoothstep(vec2(0.0), vec2(0.012), 1.0 - w);
    edge = e.x * e.y;
    a0 = w;
    if (aberration > 0.01) { vec2 d = (w - 0.5) * aberration * 0.012; a1 = w + d; a2 = w - d; n = 3; }
  } else if (look == 2) {                                                 // dots: the dot's center (one screen, or CMYK's four)
    if (cmyk) {
      d0 = om_dotCell(fc, cs, radians(15.0 + dotAngle), a0);
      d1 = om_dotCell(fc, cs, radians(75.0 + dotAngle), a1);
      d2 = om_dotCell(fc, cs, radians(dotAngle), a2);
      d3 = om_dotCell(fc, cs, radians(45.0 + dotAngle), a3);
      n = 4;
    } else d0 = om_dotCell(fc, cs, radians(dotAngle), a0);
  } else if (look == 3) {                                                 // dither: a pixel a quarter of a cell
    float ps = max(floor(cell * 0.25), 1.0);
    a0 = (floor(fc / ps) + 0.5) * ps / res;
  } else if (look == 4 || look == 5) {                                    // pixels, characters: the cell's center
    a0 = (floor(fc / cs) + 0.5) * cs / res;
  } else if (look == 6) {                                                 // VHS: it wobbles, a band rolls, color smears right
    vec2 w = uv;
    w.x += (lw_noise(vec2(uv.y * 40.0, iTime * 3.0)) - 0.5) * 0.003 * (1.0 + vhsTracking * 2.0);
    float b = fract(uv.y - iTime * 0.12);
    band = smoothstep(0.0, 0.025, b) * smoothstep(0.07, 0.025, b) * vhsTracking;
    w.x += band * (lw_hash(vec2(floor(uv.y * 200.0), floor(iTime * 30.0))) - 0.5) * 0.03;
    a0 = w;
    a1 = w + vec2(0.003 + aberration * 0.006, 0.0);
    n = 2;
  }
  bool mixIn = effectMix < 0.999;
  int mixAt = n;                                                          // the clean picture, to mix the look into
  if (mixIn) {
    if (n == 1) a1 = uv; else if (n == 2) a2 = uv; else if (n == 3) a3 = uv;
    n = min(n + 1, 4);
  }
  // look there
  vec3 g0 = vec3(0.0), g1 = vec3(0.0), g2 = vec3(0.0), g3 = vec3(0.0);
  for (int i = 0; i < 4; i++) {
    if (i >= n) break;
    vec3 v = textureLod(iChannel11, i == 0 ? a0 : i == 1 ? a1 : i == 2 ? a2 : a3, 0.0).rgb;
    if (i == 0) g0 = v; else if (i == 1) g1 = v; else if (i == 2) g2 = v; else g3 = v;
  }
  vec3 clean = mixAt == 1 ? g1 : mixAt == 2 ? g2 : g3;

  // put it together
  vec3 col = g0;
  if (look == 1) {
    if (edge <= 0.0) col = vec3(0.0);
    else {
      if (aberration > 0.01) col = vec3(g1.r, g0.g, g2.b);
      float y = a0.y * res.y / max(crtLines, 1.0);
      col *= mix(1.0, 0.3 + 0.7 * pow(sin(PI * fract(y)), 1.5), crtScan);
      col *= mix(vec3(1.0), om_phosphors(a0 * res), crtMaskStrength);
      col *= (1.0 + 0.55 * crtMaskStrength + 0.35 * crtScan) * (1.0 + 0.012 * sin(iTime * 110.0));
      col *= edge * (1.0 - 0.25 * dot(crt, crt));
    }
  } else if (look == 2) {
    if (cmyk) {                                                           // CMYK on paper: four screens, as print does
      col = paper;
      for (int i = 0; i < 4; i++) {
        vec3 s = i == 0 ? g0 : i == 1 ? g1 : i == 2 ? g2 : g3;
        float k = 1.0 - max(max(s.r, s.g), s.b);
        float cov = i == 3 ? k : (1.0 - (i == 0 ? s.r : i == 1 ? s.g : s.b) - k) / max(1.0 - k, 1e-3);
        cov = clamp(pow(clamp(cov, 0.0, 1.0), dotContrast), 0.0, 1.0);
        col *= mix(vec3(1.0), om_cmykInk(i), om_dotMask(i == 0 ? d0 : i == 1 ? d1 : i == 2 ? d2 : d3, cov, cs));
      }
    } else {
      vec3 ink_, ground;
      float cov;
      om_inks(g0, om_bayer(ivec2(floor((fc - d0) / cs + 0.5))), ink_, ground, cov);
      col = mix(ground, ink_, om_dotMask(d0, cov, cs));
    }
  } else if (look == 3) {
    float ps = max(floor(cell * 0.25), 1.0);
    float t = om_threshold(ivec2(floor(fc / ps))), l = lw_luma(g0);
    if (palette < 0.5 || palette > 3.5) { float lv = max(levels - 1.0, 1.0); col = floor(g0 * lv + t) / lv; }
    else if (palette < 1.5) col = om_nearest(g0 + (t - 0.5) / max(levels - 1.0, 1.0));
    else {
      bool on = pow(l, dotContrast) > t;
      col = palette < 2.5 ? (on ? paper : ink) : (on == (uDark > 0.5) ? uForeground : uBackground);
    }
  } else if (look == 4) {                                                // pixels: the picture in big pixels, its own colors or a palette's
    float t = om_bayer(ivec2(floor(fc / cs)));                            // (with a palette, neighbors take turns between two colors)
    if (palette < 1.5 && palette > 0.5) col = om_nearest(g0 + (t - 0.5) * 0.12);
    else if (palette > 1.5 && palette < 2.5) col = pow(lw_luma(g0), dotContrast) > t ? paper : ink;
    else if (palette > 2.5 && palette < 3.5) col = (pow(lw_luma(g0), dotContrast) > t) == (uDark > 0.5) ? uForeground : uBackground;
    vec2 f = fract(fc / cs) - 0.5;                                        // each pixel a little raised: lit at its top, a shade at its foot
    col *= 1.0 + (cs >= 8.0 ? 0.04 * smoothstep(0.38, 0.5, f.y) - 0.06 * smoothstep(-0.38, -0.5, f.y) : 0.0);
  } else if (look == 5) {
    vec3 ink_, ground;
    float cov;
    om_inks(g0, om_bayer(ivec2(floor(fc / cs))), ink_, ground, cov);
    int ch = int(clamp(sqrt(cov), 0.0, 0.999) * 10.0);                    // (lifted: a dark scene still has its characters)
    if (palette < 0.5) ground = g0 * 0.3;
    vec2 gc = fract(fc / cs) * 6.0;
    ivec2 gp = ivec2(gc) - ivec2(0, 1);                                   // a 5 x 5 glyph in a 6 x 6 cell
    gp.y = 4 - gp.y;
    bool on = gp.x >= 0 && gp.x < 5 && gp.y >= 0 && gp.y < 5 && ((om_glyph(ch) >> (gp.y * 5 + gp.x)) & 1) != 0;
    vec2 e = abs(fract(gc) - 0.5);                                        // each of its dots square, a hair apart
    float inked = on ? smoothstep(0.5, 0.5 - 6.0 / cs, max(e.x, e.y) + 0.06) : 0.0;
    col = mix(ground, palette < 0.5 ? ink_ * (0.45 + 1.1 * lw_luma(g0)) : ink_, inked);
  } else if (look == 6) {
    col = vec3(lw_luma(g0)) + (g1 - vec3(lw_luma(g1))) * 0.9;
    col += band * 0.25 + (lw_hash(fc * 0.37 + floor(iTime * 30.0)) - 0.5) * 0.06;
    col = mix(vec3(lw_luma(col)), col, 0.8);
  }
  if (mixIn) col = mix(clean, col, effectMix);
  col += (om_grain(fc) - 0.5) * (grain * 0.12 + 1.0 / 255.0);
  o = vec4(col, 1.0);
}
