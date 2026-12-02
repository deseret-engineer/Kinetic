// The sky without its clouds, for the camera as it is: the gradient (or your background), the
// sun, the moon as it is (moon.jpg on it), the stars (the starfield pass: the real ones) and
// the Milky Way above the horizon; below it, what flat water mirrors of the gradient, the moon
// and the stars (the sun's glare and both paths of light the sea works out itself). It
// changes with the hour: drawn every 96 frames (and at once when the camera has moved, the
// theme changes or a setting does). sky.frag lays the clouds over it.
void mainImage(out vec4 o, in vec2 fc) {
  om_load();
  vec3 rd = om_ray(fc / iResolution.xy);
  bool above = rd.y >= 0.0;
  vec3 c = om_heavens(vec3(rd.x, abs(rd.y), rd.z), above, above);
  vec4 m = om_moonDisk(vec3(rd.x, abs(rd.y), rd.z), true);                 // (below: its reflection, upside down)
  vec3 st = texelFetch(iChannel5, ivec2(fc), 0).rgb;                      // the stars (and their reflections), at this pixel
  o = vec4(c + m.rgb + st * (1.0 - m.a), 1.0);                            // (none through the moon)
}
