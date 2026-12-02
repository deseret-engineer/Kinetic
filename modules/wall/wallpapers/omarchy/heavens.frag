// The sky without its clouds, for the camera as it is: the gradient (or your background), the
// sun, the moon in its phase, the stars and the Milky Way above the horizon; below it, what
// flat water mirrors of the gradient, the sun and the moon (the waves would only blur the
// stars). It changes with the hour: drawn every 96 frames (and at once when the camera has
// moved, the theme changes or a setting does). sky.frag lays the clouds over it.
void mainImage(out vec4 o, in vec2 fc) {
  om_load();
  vec3 rd = om_ray(fc / iResolution.xy);
  o = vec4(om_heavens(vec3(rd.x, abs(rd.y), rd.z), rd.y >= 0.0, rd.y >= 0.0), 1.0);
}
