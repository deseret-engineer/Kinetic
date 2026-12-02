// The picture a quarter of the size, in linear light (the scene's view with the mark from its
// pass), its alpha how much open sky. Its smaller copies (mipmaps) are the bloom, the blur of
// a fogged window and where the god rays come from: far cheaper than the full picture's.
void mainImage(out vec4 o, in vec2 fc) {
  om_load();
  vec2 uv = fc / iResolution.xy;
  o = om_view(uv, vec3(0.0), false);
  // the mark's buffer only where the mark is (outside, it keeps whatever was drawn there
  // before): each pixel here the average of the 4 x 4 of it it covers (four filtered reads),
  // so a thin bright line (a neon tube, a lit edge) blooms as a line, never in blocks, laid
  // over the scene by how much of the block is the mark
  if (all(greaterThan(uv, gMarkBox.xy)) && all(lessThan(uv, gMarkBox.zw))) {
    vec2 d = 1.0 / iChannelResolution[5].xy;
    vec3 sum = vec3(0.0);
    float n = 0.0;
    for (int k = 0; k < 4; k++) {
      vec3 t = textureLod(iChannel5, uv + vec2((k & 1) != 0 ? d.x : -d.x, (k & 2) != 0 ? d.y : -d.y), 0.0).rgb;
      sum += t;
      n += t.r + t.g + t.b > 0.0 ? 1.0 : 0.0;
    }
    if (n > 0.0) o.rgb = mix(o.rgb, sum / n, n * 0.25);
  }
}
