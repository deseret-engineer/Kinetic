// The sea's waves, as a tile that repeats: xy the small waves (the tile 12 units wide, the sum
// of 24 waves that each fit it a whole number of times, so it has no seam), zw the swell (the
// same tile read 48 units wide: 6 long waves). Long waves run faster, as in deep water. The
// slope per world unit; mipmapped, so the far sea reads a smoother copy and does not shimmer.
void mainImage(out vec4 o, in vec2 fc) {
  vec2 uv = fc / iResolution.xy;
  vec2 g = vec2(0.0), s = vec2(0.0);
  for (int i = 0; i < 24; i++) {
    float ang = 0.6 + (lw_rand(i, 3) - 0.5) * 2.8;                    // mostly with the wind
    float k = 3.0 + floor(pow(lw_rand(i, 5), 1.6) * 34.0);              // more short waves than long ones
    vec2 n = floor(vec2(cos(ang), sin(ang)) * k + 0.5);
    if (n.x == 0.0 && n.y == 0.0) n = vec2(k, 0.0);
    vec2 kv = n * 6.2831853 / 12.0;
    float kl = length(kv), w = sqrt(9.81 * kl);
    float a = (0.016 + 0.022 * lw_rand(i, 7)) / kl;                      // steepness about the same for each
    g += kv * a * cos(dot(n, uv) * 6.2831853 - w * iTime + lw_rand(i, 9) * 6.2831853);
  }
  for (int i = 0; i < 6; i++) {
    float ang = 0.55 + (lw_rand(i, 13) - 0.5) * 0.9;                   // the swell: with the wind
    float k = 2.0 + floor(lw_rand(i, 15) * 6.0);
    vec2 n = floor(vec2(cos(ang), sin(ang)) * k + 0.5);
    vec2 kv = n * 6.2831853 / 48.0;
    float kl = max(length(kv), 1e-3), w = sqrt(9.81 * kl);
    float a = (0.005 + 0.005 * lw_rand(i, 17)) / kl;                     // gentle: it rolls, it does not wobble the reflections
    s += kv * a * cos(dot(n, uv) * 6.2831853 - w * iTime + lw_rand(i, 19) * 6.2831853);
  }
  o = vec4(g, s);
}
