// The mark fizzing into particles (On a switch: particles), quickly and in place: where the
// dissolve field (om_fizz) falls under the transition's threshold, the mark's surface is gone
// (mark.frag) and its particles shimmer where it was, a little off its face; as the threshold
// comes back they fall back in and the mark is whole again. Odd ids draw the even ones'
// reflection in the sea. Worked out from the transition's progress alone, so the pass costs
// nothing between transitions (the engine skips it: its rectangle is empty then).
void mainVertex(int id, vec4 s, inout vec4 pos, inout float pt, inout vec4 color) {
  om_load();
  pt = 0.0;
  if (gTrMode != 0 || gTrE <= 0.002) return;
  int k = id / 2;
  bool mirror = (id & 1) == 1;
  vec3 h = om_homeOn(k);
  float at = om_fizzAt(), f = om_fizz(h);
  if (f >= at) return;                                                       // still whole there
  float gone = clamp((at - f) / 0.3, 0.0, 1.0);                              // how far along it is here
  vec3 rnd = vec3(lw_rand(k, 1), lw_rand(k, 2), lw_rand(k, 3)) - 0.5;
  vec3 shiver = sin(iTime * vec3(23.0, 19.0, 29.0) + rnd * 60.0) * 0.06;
  vec3 lp = h + (rnd * 0.5 + vec3(0.0, 0.0, 0.35 * sign(h.z + 1e-3))) * gone * transitionStrength + shiver;
  vec3 w = gC + gR * (lp * gS);
  if (w.y < 0.0) return;                                                     // under the water: not seen, nor mirrored
  if (mirror) w.y = -w.y;
  vec3 sp = om_project(w);
  if (sp.z < 0.1) return;
  pos = vec4(sp.xy, 0.0, 1.0);
  // the mark's own color, glowing, brightest as it comes apart; as bright together whatever
  // their number (they add up)
  vec3 c = om_markColor(h.xy + 7.5) * (1.2 + 1.5 * glow) * (0.7 + rnd.z);
  float a = (1.0 - 0.5 * gone) * smoothstep(0.0, 0.08, at - f) * min(32768.0 / max(particleCount, 1.0), 2.0);
  color = vec4(c * a * (mirror ? 0.4 : 1.0), 1.0);
  pt = particleSize * iResolution.y * 0.0025 * 7.5 / sp.z;
}
