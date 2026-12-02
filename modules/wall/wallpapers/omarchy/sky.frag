// The sky as the scene reads it: the heavens (heavens.frag) with the clouds laid over them,
// above the horizon as the camera sees it, below it as flat water mirrors it, for the sea to
// read where each wave bends its reflection. The clouds drift slowly, so this is drawn every
// 24th frame, and at once when the camera has moved or while the theme changes.
void mainImage(out vec4 o, in vec2 fc) {
  om_load();
  vec3 rd = om_ray(fc / iResolution.xy);
  vec4 cl = om_clouds(vec3(rd.x, abs(rd.y), rd.z));
  o = vec4(mix(texelFetch(iChannel1, ivec2(fc), 0).rgb, cl.rgb, cl.a), 1.0);
}
