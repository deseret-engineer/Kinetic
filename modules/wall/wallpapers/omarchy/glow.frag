// Everything soft that the picture adds, together, at an eighth of the size, so the full-size
// composite reads it once: the bloom (the bright parts, wide), the god rays (the sun's light
// streaming through gaps in the clouds and past the mark, toward the camera), and the mark's
// own light on the water under it. Alpha: the vignette.
// iChannel0: what this frame holds (frame.frag), 1: the scene a quarter size (bloom.frag).
void mainImage(out vec4 o, in vec2 fc) {
  om_load();
  vec2 uv = fc / iResolution.xy;
  // the wide parts from smaller copies, each read four times around (a tent: no blocks)
  vec2 t2 = 2.0 / iChannelResolution[1].xy, t4 = 8.0 / iChannelResolution[1].xy;
  vec3 b = textureLod(iChannel1, uv, 0.0).rgb * 0.3
         + (textureLod(iChannel1, uv + t2 * vec2(0.5, 0.5), 2.0).rgb + textureLod(iChannel1, uv + t2 * vec2(-0.5, 0.5), 2.0).rgb
          + textureLod(iChannel1, uv + t2 * vec2(0.5, -0.5), 2.0).rgb + textureLod(iChannel1, uv - t2 * 0.5, 2.0).rgb) * 0.1
         + (textureLod(iChannel1, uv + t4 * vec2(0.5, 0.5), 4.0).rgb + textureLod(iChannel1, uv + t4 * vec2(-0.5, 0.5), 4.0).rgb
          + textureLod(iChannel1, uv + t4 * vec2(0.5, -0.5), 4.0).rgb + textureLod(iChannel1, uv - t4 * 0.5, 4.0).rgb) * 0.075;
  // what is brighter than the threshold blooms, by its brightness (its own hue: a threshold taken
  // off each channel would leave a yellow glow red at its rim)
  float L = max(max(b.r, b.g), b.b);
  vec3 glowc = (b * (max(L - 0.45, 0.0) / max(L, 1e-4)) * 0.7 + b * 0.05) * bloom;
  if (godRays > 0.0) {
    vec3 src = gSun.y > -0.05 ? gSun : gMoon;
    vec3 col = gSun.y > -0.05 ? gSunCol : gMoonCol * 3.0;
    vec3 s = om_project(gRo + src * 1000.0);
    if (s.z > 0.0 && dot(col, col) > 1e-4) {
      // march from this pixel toward the sun's place on screen, gathering open sky
      vec2 step_ = (s.xy - uv) / 24.0;
      vec2 at = uv;
      float sum = 0.0, wgt = 1.0;
      at += step_ * lw_hash(fc + fract(iTime));                    // a jitter, so few steps leave no bands
      for (int i = 0; i < 24; i++) {
        vec4 c = textureLod(iChannel1, at, 1.0);
        sum += c.a * smoothstep(0.2, 1.6, lw_luma(c.rgb)) * wgt;
        wgt *= 0.955;
        at += step_;
      }
      float fall = exp(-length((uv - s.xy) * vec2(iResolution.x / iResolution.y, 1.0)) * 1.8);
      glowc += col * sum / 24.0 * godRays * 0.9 * fall * (1.0 - gOver * 0.6);
    }
  }
  // the mark's light on the water under it: a soft pool, strongest for neon and holograms
  float strength = glow * (material > 1.5 && material < 2.5 || material > 3.5 ? 0.12 : 0.04);
  vec3 rd = om_ray(uv);
  if (strength > 0.0 && rd.y < 0.0) {
    vec2 e = (gRo + rd * (-gRo.y / rd.y)).xz - gC.xz;
    float glowNow = om_snd(1) ? 1.0 + 2.0 * uSound.x : 1.0;
    vec3 soft = mix(vec3(lw_luma(gGlowCol)), gGlowCol, 0.7);                  // (a little paler than the mark: light spread on water)
    glowc += soft * strength * glowNow * exp(-dot(e, e) * 0.12) / (1.0 + max(gC.y, 0.0));
  }
  vec2 v = uv - 0.5;                                              // and the vignette, for the picture to darken by
  o = vec4(glowc, 1.0 - vignette * 1.2 * dot(v, v));
}
