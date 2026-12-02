// A star: a core about a pixel across (wherever the star falls between pixels), wider for the
// bright ones, and for those a soft glow around it. lw_Color.a: the point's size in pixels
// (5 for the faint ones, to 15 for the brightest), which says how bright it is.
void mainImage(out vec4 c, in vec2 fc) {
  float sc = max(iResolution.y / 1200.0, 0.5), big = (lw_Color.a / sc - 5.0) / 10.0;
  vec2 d = (gl_PointCoord - 0.5) * lw_Color.a / sc;                         // (pixels from its center, at 1200 high)
  float r2 = dot(d, d);
  c = vec4(lw_Color.rgb * (exp(-r2 * 1.6 / (1.0 + 1.5 * big)) + 0.06 * big * exp(-r2 * 0.12)), 1.0);
}
