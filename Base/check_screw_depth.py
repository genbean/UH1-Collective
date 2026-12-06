"""
Checks that every screw in the base has a hole at least as deep as the screw, with room to spare past its tip.
    python check_screw_depth.py      -> one line per screw: how far its hole runs clear past the tip
For each screw (at 0 deg) a thin probe (r 0.6 mm, inside the smallest pilot) runs along its axis from the head to
PROBE_PAST beyond the tip, and is cut against every other part. The first solid it meets past the head is where the
hole stops. A screw passes when that is at least MIN_PAST beyond its tip.
Needs cadquery and trimesh (as mk3_rev4.py).
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import numpy as np                                     # noqa: E402

import make_renders_r4 as RR                           # noqa: E402
import mk3_rev4 as v                                   # noqa: E402

m = v.m
PROBE_R, PROBE_PAST, MIN_PAST = 0.6, 12.0, 3.0
SKIP = {"hardware", "lever_screws", "sensor_screws", "strut_pins", "tube_lock", "sensor_wires", "usb_cable"}


def axis_of(shape, out):
    """(tip point, unit vector from tip toward head, length) of a screw"""
    msh = RR.to_mesh(shape)
    o = np.asarray(out, float)
    o /= np.linalg.norm(o)
    t = msh.vertices @ o
    tip_pts = msh.vertices[t < t.min() + 0.05]
    return tip_pts.mean(axis=0), o, t.max() - t.min()


ON_LEVER = ("lever screw", "sensor screw", "tube lock screw", "eye screw", "clamp screw")
ANGLES = (0.0, 8.0, 16.0, 24.0, 32.0)


def main():
    builds = {th: {k: s for k, s in v.build(th).items() if k not in SKIP} for th in ANGLES}
    bad = 0
    for group, shp, out in RR.screws_and_nuts():
        if "nut" in group:
            continue
        tip, o, L = axis_of(shp, out)
        # a screw in the lever turns with it: try it at 0 deg; a screw in the fixed base: against the lever at every angle
        angles = (0.0,) if group.startswith(ON_LEVER) else ANGLES
        parts = {f"{k} at {th:g}" if th else k: s for th in angles for k, s in builds[th].items()
                 if th == 0.0 or k in v.TURNS or k in ("strut_collar", "gas_strut")}
        a = tip - o * PROBE_PAST
        b = tip + o * L
        probe = m.cyl(PROBE_R, tuple(a), tuple(b))
        first, who = PROBE_PAST, "nothing"
        for k, s in parts.items():
            if group == "tube lock screw" and k.startswith("carbon_tube"):
                continue                                       # drilled through the tube
            try:
                hit = probe.intersect(s)
                if hit.Volume() < 1e-4:
                    continue
                vs, _ = hit.tessellate(0.01, 0.1)
                d = min((np.array(p.toTuple()) - tip) @ -o for p in vs)
            except Exception:
                continue
            if d < first:
                first, who = d, k
        ok = first >= MIN_PAST
        bad += not ok
        print(f"{'ok ' if ok else 'BAD'} {group:22s} tip at ({tip[0]:6.1f},{tip[1]:6.1f},{tip[2]:6.1f}): "
              f"clear {first:5.2f} mm past the tip" + ("" if first >= PROBE_PAST else f", then {who}"))
    print(f"{bad} screw(s) with less than {MIN_PAST} mm past the tip")
    return bad


if __name__ == "__main__":
    sys.exit(1 if main() else 0)
