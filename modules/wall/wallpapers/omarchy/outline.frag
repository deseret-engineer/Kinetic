// The mark's outline as distances, in blocks (16 texels a block, over blocks -1..16), stored
// as 0.5 + distance / 16, with its gradient: the mark's passes step onto its rounded surface
// with one read a step, and take its normal from the same read. It never changes: drawn
// once (a new or resized buffer is drawn at once), then every two seconds.
void mainImage(out vec4 o, in vec2 fc) {
  vec2 g;
  float d = om_mark2G(fc / iResolution.xy * 17.0 - 1.0, g);
  o = vec4(0.5 + d / 16.0, g, 1.0);
}
