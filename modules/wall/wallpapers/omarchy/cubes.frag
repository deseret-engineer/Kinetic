// A cube of the mark in flight: the mark's color, lit by the sun and the sky, its edges
// glowing, hot while it flies; its reflection darker, and only below the water.
void mainImage(out vec4 c, in vec2 fc) {
  om_load();
  vec3 wp = lw_Color.xyz, n = normalize(lw_Data.xyz);
  bool mirror = lw_Color.w > 0.5;
  if ((wp.y < 0.0) != mirror) discard;
  vec3 v = normalize(wp - gRo), r = reflect(v, n);
  vec3 base = om_markColor(vec2(7.5));
  float F = 0.04 + 0.96 * pow(1.0 - max(dot(n, -v), 0.0), 5.0);
  vec3 amb = om_skyBase(vec3(0.0, 1.0, 0.0)) * 0.8;
  vec3 col = base * (amb + max(dot(n, gSun), 0.0) * gSunCol * 0.8) + om_skyBase(r) * F
           + gSunCol * pow(max(dot(r, gSun), 0.0), 80.0) + base * glow * (0.3 + 0.9 * lw_Data.w);
  c = mirror ? vec4(col * 0.45, 0.65) : vec4(col, 1.0);
}
