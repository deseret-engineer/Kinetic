// The mark, drawn as its 13 boxes (om_markVertex): its faces toward the camera only.
void mainVertex(int id, vec4 s, inout vec4 pos, inout float pt, inout vec4 color) { om_markVertex(id, false, pos, pt, color); }
