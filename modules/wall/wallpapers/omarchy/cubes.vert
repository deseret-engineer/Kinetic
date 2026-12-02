// The mark in pieces (On a switch: cubes): each of its 95 blocks (each cell of your logo) a cube that tumbles off and
// comes back. 36 vertices a block (two triangles a face); the second half of the vertices
// draws the first half's reflection in the sea. Worked out from the transition's progress
// alone, so the pass costs nothing between transitions (the engine skips it: its rectangle is empty then).
vec3 om_turn(vec3 v, vec3 axis, float a) {                                 // Rodrigues' rotation
  return v * cos(a) + cross(axis, v) * sin(a) + axis * dot(axis, v) * (1.0 - cos(a));
}
void mainVertex(int id, vec4 s, inout vec4 pos, inout float pt, inout vec4 color) {
  int nb = om_logoOwn() ? OM_LOGO_BLOCKS : 95;                            // (room is made for a logo's cells: past its own)
  if (id >= nb * 72) { pt = 0.0; return; }
  om_load();
  if (gTrMode != 1 || gTrE <= 0.002) { pt = 0.0; return; }
  int blk = (id / 36) % nb;
  bool mirror = id >= nb * 36;
  if (om_logoOwn() && blk >= om_logoSize().w) { pt = 0.0; return; }
  int v = id % 36, face = v / 6, corner = v - face * 6;
  int ci = corner == 3 ? 0 : corner == 4 ? 2 : corner == 5 ? 3 : corner;  // two triangles: corners 0 1 2, then 0 2 3
  vec3 n = face == 0 ? vec3(1.0, 0.0, 0.0) : face == 1 ? vec3(-1.0, 0.0, 0.0) : face == 2 ? vec3(0.0, 1.0, 0.0)
         : face == 3 ? vec3(0.0, -1.0, 0.0) : face == 4 ? vec3(0.0, 0.0, 1.0) : vec3(0.0, 0.0, -1.0);
  vec3 u = abs(n.x) > 0.5 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0), w3 = cross(n, u);
  vec2 sq = ci == 0 ? vec2(-1.0, -1.0) : ci == 1 ? vec2(1.0, -1.0) : ci == 2 ? vec2(1.0, 1.0) : vec2(-1.0, 1.0);
  float half_ = 0.47;
  vec3 center;
  if (om_logoOwn()) center = om_logoBlock(blk, half_);
  else center = vec3(vec2(om_nthBlock(blk)) + 0.5 - 7.5, 0.0);
  vec3 corner3 = (n + u * sq.x + w3 * sq.y) * vec3(half_, half_, thickness * 0.5);
  float r1 = lw_rand(blk, 11), r2 = lw_rand(blk, 13), r3 = lw_rand(blk, 17);
  float f = smoothstep(r1 * 0.35, r1 * 0.35 + 0.45, gTrE);
  vec3 axis = normalize(vec3(r2 - 0.5, r3 - 0.5, r1 - 0.5) + 0.01);
  float ang = f * (2.0 + 5.0 * r2) * PI;
  vec3 dir = normalize(center + vec3(0.0, 2.0, (r3 - 0.5) * 6.0));
  vec3 lp = center + om_turn(corner3, axis, ang) + (dir * f * (4.0 + 6.0 * r1) + vec3(0.0, f * f * 3.0 * r2, 0.0)) * transitionStrength;
  vec3 wp = gC + gR * (lp * gS), wn = gR * om_turn(n, axis, ang);
  if (mirror) { wp.y = -wp.y; wn.y = -wn.y; }
  vec3 d = wp - gRo;
  pos = lw_perspective(vec3(dot(d, gRt), dot(d, gUp), dot(d, gFw)), 2.0 * gFocal, iResolution.x / iResolution.y);
  color = vec4(wp, mirror ? 1.0 : 0.0);                                    // for cubes.frag: where, and whether a reflection
  lw_data = vec4(wn, f);
  pt = 1.0;
}
