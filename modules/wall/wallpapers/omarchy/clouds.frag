// The clouds, for every direction above the horizon (om_cloudUV), a band a frame: the sky
// and everything shiny read them instead of working them out per pixel, so they can afford
// detail and light. The layer is 60 units up, drifting with the wind, its shapes warped so
// they tear and curl; lit through toward the sun (thin edges glow, a silver lining when the
// sun is behind), gray and low in the rain.
vec4 om_cloudLayer(vec3 ro, vec3 rd, int oct) {
  if (rd.y < 0.01 || gCover < 0.01) return vec4(0.0);
  vec2 p = (ro.xz + rd.xz * ((60.0 - ro.y) / rd.y)) * 0.006 + vec2(1.0, 0.35) * iTime * 0.004 * (0.3 + gWind);
  vec2 q = vec2(om_fbm(p * 0.7 + vec2(3.1, 1.7), 3), om_fbm(p * 0.7 + vec2(8.3, 2.8), 3));
  p += (q - 0.5) * 0.9;
  float n = om_fbm(p, oct);
  float lo = 0.6 - gCover * 0.52, hi = 0.92 - gCover * 0.4;
  float dens = smoothstep(lo, hi, n);
  if (dens <= 0.0) return vec4(0.0);
  vec2 toSun = normalize(gSun.xz + vec2(1e-4)) * 0.05;
  float ahead = om_fbm(p + toSun, max(oct - 2, 3));
  float lit = clamp(0.55 + (n - ahead) * 3.0, 0.0, 1.0);                     // thinner toward the sun: brighter
  float sd = max(dot(rd, gSun), 0.0), sd2 = sd * sd, sd8 = sd2 * sd2; sd8 *= sd8;
  float silver = sd8 * (1.0 - dens) * 3.0;                                    // the sun behind: bright edges
  vec3 amb = om_skyBase(vec3(rd.x, 0.45, rd.z)) * 0.75 + gHor * 0.25;
  vec3 col = amb * (0.85 - 0.35 * dens) + gSunCol * (lit * 0.3 + silver * 0.25) + gMoonCol * (lit * 0.9 + silver);
  col = mix(col, vec3(lw_luma(col)) * 0.5, gRain * 0.7);                     // rain clouds: gray and dark
  float far = smoothstep(0.01, 0.16, rd.y);
  col = mix(om_haze(rd), col, 0.35 + 0.65 * far);                            // the far ones fade into the haze
  return vec4(col, min(dens * (0.8 + 0.35 * gCover), 1.0) * far);
}

// Volumetric clouds (Volumetric clouds on): a layer with depth, marched through from below.
// Its density is 3D value noise (two slices of the engine's 2D noise), heaped like cumulus
// (flat bottoms, rounded tops) and frayed at the edges by finer noise; each step is lit by how
// much cloud lies between it and the sun (or the moon), scattered mostly forward (a silver
// lining toward the light), darker at the edges of thick cloud (the "powder" effect), over the
// sky's own light from above. Costly for each texel, but this buffer is drawn a band a frame
// (slices), so it never makes a costly frame.
const float OM_VC_BASE = 40.0;
float om_vcTop() { return OM_VC_BASE + 22.0 + 40.0 * gCover; }
float om_n3(vec3 p) {
  float z = floor(p.z), f = fract(p.z);
  f = f * f * (3.0 - 2.0 * f);
  return mix(lw_noise(p.xy + vec2(37.0, 17.0) * z), lw_noise(p.xy + vec2(37.0, 17.0) * (z + 1.0)), f);
}
vec3 om_vcDrift() { return vec3(1.0, 0.0, 0.35) * iTime * (0.3 + gWind) * 1.6; }
float om_vcDensity(vec3 p, bool fine) {
  float top = om_vcTop(), h = (p.y - OM_VC_BASE) / (top - OM_VC_BASE);
  if (h <= 0.0 || h >= 1.0) return 0.0;
  vec3 q = (p + om_vcDrift()) * vec3(0.024, 0.04, 0.024);
  float b = om_n3(q) * 0.58 + om_n3(q * 2.13 + vec3(3.1, 1.3, 7.7)) * 0.29;
  b += fine ? om_n3(q * 4.37 + vec3(9.4, 2.2, 5.1)) * 0.13 : 0.065;           // (toward the light: the broad shapes are enough)
  float cover = clamp(gCover, 0.0, 1.0);
  float lo = 1.0 - cover * 0.82 + h * h * 0.35;                         // the threshold rises with height: rounded tops
  float d = clamp((b - lo * 0.62 - 0.12) / 0.18, 0.0, 1.0) * smoothstep(0.0, 0.06, h);   // flat bottoms
  if (fine && d > 0.0 && d < 1.0) d = max(d - (om_n3(q * 4.1 + vec3(4.0, 8.0, 1.0)) - 0.3) * 0.55 * (1.0 - d), 0.0);
  return d;
}
vec4 om_cloudVolume(vec3 ro, vec3 rd) {
  if (rd.y < 0.01 || gCover < 0.01) return vec4(0.0);
  float top = om_vcTop(), t0 = (OM_VC_BASE - ro.y) / rd.y, t1 = min((top - ro.y) / rd.y, t0 + 260.0);
  if (t0 > 4000.0) return vec4(0.0);
  int n = om_q(10, 14, 20, 28);
  float dt = (t1 - t0) / float(n), t = t0 + dt * lw_hash(gl_FragCoord.xy);
  bool byMoon = gSun.y < -0.05;
  vec3 L = normalize(byMoon ? gMoon : gSun), lc = byMoon ? gMoonCol * 1.6 : gSunCol;
  float c = dot(rd, L), g = 0.5;
  float phase = 0.6 * (1.0 - g * g) / pow(1.0 + g * g - 2.0 * g * c, 1.5) + 0.4;   // forward mostly: a silver lining toward the light
  vec3 above = om_skyBase(vec3(rd.x, 0.45, rd.z)) * 0.75 + gHor * 0.25;
  float T = 1.0, sigma = 0.11, depth = 0.0, got = 0.0;
  vec3 col = vec3(0.0);
  for (int i = 0; i < 28; i++) {
    if (i >= n || T < 0.03) break;
    vec3 p = ro + rd * t;
    float d = om_vcDensity(p, true);
    if (d > 0.002) {
      float tl = 0.0, s = 3.0, at = 1.5;
      for (int k = 0; k < 3; k++) { tl += om_vcDensity(p + L * at, false) * s; at += s * 1.5; s *= 2.2; }
      float h = clamp((p.y - OM_VC_BASE) / (top - OM_VC_BASE), 0.0, 1.0);
      float sun = exp(-sigma * tl) * (1.0 - 0.55 * exp(-sigma * tl * 3.0 - d * 2.0));   // through to the light; darker edges where thick
      vec3 S = lc * sun * phase * 0.55 + above * (0.45 + 0.55 * h) * (1.0 - 0.3 * d);
      float a = 1.0 - exp(-sigma * d * dt);
      col += T * S * a;
      depth += T * a * t;
      got += T * a;
      T *= 1.0 - a;
    }
    t += dt;
  }
  float alpha = 1.0 - T;
  if (alpha < 0.002) return vec4(0.0);
  col /= alpha;
  col = mix(col, vec3(lw_luma(col)) * 0.5, gRain * 0.7);                  // rain clouds: gray and dark
  float dist = depth / max(got, 1e-4);
  col = mix(om_haze(rd), col, exp(-dist * 0.0004) * (0.35 + 0.65 * smoothstep(0.01, 0.16, rd.y)));   // the far ones fade into the haze
  return vec4(col, alpha * smoothstep(0.01, 0.1, rd.y));
}

void mainImage(out vec4 o, in vec2 fc) {
  om_load();
  vec3 rd = om_cloudDir(fc / iResolution.xy);
  o = volumetricClouds > 0.5 ? om_cloudVolume(om_cloudEye(), rd) : om_cloudLayer(om_cloudEye(), rd, om_q(5, 6, 7, 8));
}
