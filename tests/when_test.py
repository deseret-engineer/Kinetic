#!/usr/bin/env python3
"""`when` conditions mean the same in the engine (wallpaper.c when_holds: which passes run) and
in the app (Model.js paramShown: which settings show): the engine's own functions are compiled
here, next to a small stand-in for its types, and both answer the same conditions."""
import json, os, subprocess, sys, tempfile
os.chdir(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
S = tempfile.mkdtemp()
src = open("modules/wall/src/wallpaper.c").read()
def grab(sig):
    i = src.index(sig); j = src.index("\n}\n", i) + 3
    return src[i:j]
body = grab("static char *trim(char *s) {") + grab("static bool when_one(") + grab("static bool when_holds(")
h = """#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include <stdbool.h>
enum { LW_P_FLOAT, LW_P_INT, LW_P_BOOL, LW_P_CHOICE, LW_P_BITS, LW_P_COLOR };
struct lw_param { char name[32]; int type; float value[3]; int nopt; char options[12][32]; };
struct lw_wallpaper_info { int nparams; struct lw_param params[8]; };
"""
main = """
int main(int argc, char **argv) {
  struct lw_wallpaper_info info = {4, {
    {"effect", LW_P_CHOICE, {2}, 3, {"none", "crt", "dots"}},
    {"live", LW_P_BOOL, {0}, 0, {""}},
    {"cell", LW_P_FLOAT, {8}, 0, {""}},
    {"mode", LW_P_CHOICE, {0}, 2, {"set", "live"}}}};
  for (int i = 1; i < argc; i++) printf("%s\\n", when_holds(&info, argv[i]) ? "true" : "false");
}
"""
open(S + "/when2.c", "w").write(h + body + main)
cases = ["", "effect=dots", "effect=crt|dots", "effect=none", "effect!=none", "effect!=crt|dots", "effect", "mode", "!live", "live",
         "!live&effect=dots", "!live&effect=crt", "cell=8", "cell!=8|9", "nosuch=1", "==", " !live & effect = dots ", "effect=none | dots",
         "cell=8.0", "cell!=8.0", "cell=8x", "live=on", "!live & effect=none", "cell=08", "! live", "effect = crt|", "cell=|8"]
subprocess.run(["gcc", "-O1", "-Wall", "-Werror", "-o", S + "/when2", S + "/when2.c", "-lm"], check=True)
c = subprocess.run([S + "/when2"] + cases, capture_output=True, text=True)
js = """
const m = require("./tests/load")("shell/kinetic/Model.js")
const ps = [{ name: "effect", type: "choice", options: ["none", "crt", "dots"], value: "dots" },
            { name: "live", type: "bool", value: 0 }, { name: "cell", type: "float", value: 8 },
            { name: "mode", type: "choice", options: ["set", "live"], value: 0 }]
for (const w of JSON.parse(process.argv[1])) console.log(String(m.paramShown({ when: w }, ps)))
"""
j = subprocess.run(["node", "-e", js, json.dumps(cases)], capture_output=True, text=True)
co, jo = c.stdout.split(), j.stdout.split()
bad = [(cs, a, b) for cs, a, b in zip(cases, co, jo) if a != b]
if bad or not (len(jo) == len(cases) == len(co)):
    sys.exit("when: the engine and the app disagree: %r %s %s" % (bad, c.stderr[-300:], j.stderr[-300:]))
expect = {"effect=none": "false", "!live&effect=dots": "true", "cell=8x": "false", " !live & effect = dots ": "true", "nosuch=1": "true"}
for cs, a in zip(cases, co):
    if cs in expect and expect[cs] != a:
        sys.exit("when: %r is %s, expected %s" % (cs, a, expect[cs]))
print("when: the engine and the app read %d conditions alike" % len(cases))
