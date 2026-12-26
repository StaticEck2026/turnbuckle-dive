"""see.py OUT.png NAME [NAME...]: contact sheets of animations, for authoring (-n frames, -y yaw)"""
import sys, argparse
import numpy as np
from anim import frame
from preview import render, sheet
import moves
ap = argparse.ArgumentParser()
ap.add_argument("out"); ap.add_argument("names", nargs="+"); ap.add_argument("-n", type=int, default=8)
ap.add_argument("-y", type=float, default=70); ap.add_argument("-s", type=int, default=190); ap.add_argument("-v", default="silas"); ap.add_argument("-a", default="buck")
o = ap.parse_args()
ims, lab = [], []
for n in o.names:
    d = moves.PAIR.get(n) or moves.SINGLE[n]
    a, v = (d["a"], d["v"]) if "a" in d else (d["track"], None)
    end = max(a.end, v.end if v else 0)
    for i in range(o.n):
        t = end * i / (o.n - 1)
        A, V = frame(a, v, t, d.get("lead", "a"))
        who = [(o.a, A)] + ([(o.v, V)] if V else [])
        ctr = (0, 150, 60) if v else (0, 190, 0)
        ims.append(render(who, o.s, o.s, yaw=o.y, dist=1500 if v else 1150, at=ctr, pitch=12, scale=310))
        lab.append("%s %d" % (n, t))
sheet(ims, o.n, o.out, lab)
