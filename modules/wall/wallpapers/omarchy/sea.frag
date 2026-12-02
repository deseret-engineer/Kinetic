// The sea, for the picture to read: the water, its waves, what it mirrors, the sun's and the
// moon's glitter, fogged toward the horizon, finished as the picture would (om_seaFinal). Full
// rows, 2 columns in 5: seen this low the waves are long across and fine up and down, and the
// picture reads it smoothed.
// Drawn 45 times a second or more, half of it a frame (interlace): none of it is more than a
// frame old, which water this slow never shows.
void mainImage(out vec4 o, in vec2 fc) {
  om_load();
  o = vec4(om_seaFinal(fc / iResolution.xy), 1.0);
}
