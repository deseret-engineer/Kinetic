// What this frame holds (om_setup: the world, the sky's colors, the transition, the mark, the
// camera), worked out once, for 24 pixels, then the equalizer's 15 columns (the spectrum,
// channel 0, log spaced: silent unless React to sound listens), then where the sea is and what
// of the picture changes by itself (for the engine). Every other pass reads it back (om_load)
// instead of working it all out for each of its pixels.
void mainImage(out vec4 o, in vec2 fc) {
  int i = int(fc.x);
  if (i >= 24 && i < 39) {
    float f = 0.012 * pow(30.0, float(i - 24) / 14.0);
    o = vec4(om_snd(4) ? textureLod(iChannel0, vec2(f, 0.25), 0.0).r : 0.0, 0.0, 0.0, 1.0);
    return;
  }
  om_setup();
  o = om_pack(i);
}
