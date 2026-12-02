// The mark: from the box its pixel is on onto its rounded surface, then shaded (glass, chrome,
// neon, solid or a hologram; om_markFragment). Alpha: how far away it is (0: not here).
void mainImage(out vec4 o, in vec2 fc) { om_markFragment(o, false, lw_Color.xyz); }
