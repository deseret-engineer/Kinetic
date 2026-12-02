// The picture before the look, at the screen's size, for a look to read where it needs
// (main.frag): the sky and the sea worked out here, the mark from its pass, a transition's
// pieces, the glow, rain and snow, tone mapped (om_frame, common.glsl). Only when there is a
// look: a clean picture main.frag draws itself, and the engine skips this pass.
void mainImage(out vec4 o, in vec2 fc) {
  om_load();
  o = vec4(lw_dither(om_frame(fc / iResolution.xy), fc), 1.0);   // 8 bits a channel: dithered here, before they are cut
}
