// The world around, in every direction, small (octahedral: om_octUV): what the mark reflects
// and shows through it. Above, the sky and its clouds; below, the sea as it looks from up
// there, mirroring the sky more toward the horizon. Mipmapped: frosted reads take a blurrier
// copy. Drawn every few frames.
void mainImage(out vec4 o, in vec2 fc) {
  om_load();
  vec3 d = om_octDir(fc / iResolution.xy);
  if (d.y >= 0.0) { o = vec4(om_skyFull(d, false).rgb, 1.0); return; }
  vec3 r = vec3(d.x, -d.y, d.z);
  float m = 1.0 + d.y, m2 = m * m, F = 0.02 + 0.98 * m2 * m2 * m;
  vec3 sea = mix(gDeep * (0.5 + gAmb * 2.0), om_skyBase(r), F);
  float sr = max(dot(r, gSun), 0.0);
  sea += gSunCol * exp2((sr - 1.0) * 60.0) * 0.3;
  o = vec4(mix(sea, om_haze(d), exp(d.y * 14.0)), 1.0);
}
