// The sea's pass draws only below the horizon (and two rows over it): a quad from the bottom
// of the screen up to where the horizon crosses its left or right edge, whichever is higher.
// (The engine draws it only inside its rectangle, lw_Frame[39]; at 45 fps and more half of
// that a frame, the lower and the upper half taking turns: interlace.)
void mainVertex(int id, vec4 s, inout vec4 pos, inout float size, inout vec4 color) {
  om_load();
  float asp = iScreen.x / iScreen.y, top = 1.0;
  if (gUp.y > 0.05) {
    float l = -(gFw.y * gFocal - gRt.y * asp * 0.5) / gUp.y, r = -(gFw.y * gFocal + gRt.y * asp * 0.5) / gUp.y;
    top = clamp(max(l, r) + 0.5 + 2.0 / iScreen.y, 0.0, 1.0);
  }
  int c = id == 3 ? 0 : id == 4 ? 2 : id == 5 ? 3 : id;
  pos = vec4(c == 1 || c == 2 ? 1.0 : 0.0, c >= 2 ? top : 0.0, 0.0, 1.0);
}
