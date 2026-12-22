"""Generate the six-output-shaft gravity and FK kernel from model.json."""
import json
import os
from pathlib import Path

import casadi as ca
import numpy as np

HERE = Path(__file__).resolve().parent


def rotate(axis, angle):
    axis = ca.DM(axis)
    skew = ca.skew(axis / ca.norm_2(axis))
    return ca.DM.eye(3) + ca.sin(angle)*skew + (1-ca.cos(angle))*(skew@skew)


def build(model):
    branch = model["branch_sign"]
    mount = np.asarray(model["serial_to_base_rotation"])
    if branch not in (-1, 1):
        raise ValueError("branch_sign must be +1 or -1")
    if not np.allclose(mount.T@mount, np.eye(3)) or not np.isclose(np.linalg.det(mount), 1):
        raise ValueError("serial_to_base_rotation must be a proper rotation")
    mount = ca.DM(mount)
    q = ca.SX.sym("q", 6)
    gravity = ca.SX.sym("gravity", 3)
    elbows, centers, offsets, lengths = [], [], [], []
    mass_moment = ca.SX.zeros(3)
    for i, leg in enumerate(model["legs"]):
        pivot = ca.DM(leg["pivot"])
        rot = rotate(leg["axis"], q[i])
        elbow = pivot + rot@ca.DM(leg["elbow_from_pivot"])
        offset = mount@ca.DM(model["platform_anchors_serial"][i])
        elbows.append(elbow)
        offsets.append(offset)
        centers.append(elbow-offset)
        lengths.append(leg["rod_length_m"])
        mass_moment += leg["upper_mass_kg"]*(pivot + rot@ca.DM(leg["upper_com_from_pivot"]))

    # Trilateration; the fixed sign selects one physical assembly mode.
    # Lower bounds only regularize rejected poses, and do not expand the valid domain.
    c1, c2, c3 = centers
    delta = c2-c1
    d = ca.sqrt(ca.fmax(ca.dot(delta, delta), 1e-24))
    ex = delta/d
    u = ca.dot(ex, c3-c1)
    transverse = c3-c1-u*ex
    v = ca.sqrt(ca.fmax(ca.dot(transverse, transverse), 1e-24))
    ey = transverse/v
    x = (lengths[0]**2-lengths[1]**2+d*d)/(2*d)
    y = (lengths[0]**2-lengths[2]**2+u*u+v*v-2*u*x)/(2*v)
    height_sq = lengths[0]**2-x*x-y*y
    height = ca.sqrt(ca.fmax(height_sq, 1e-24))
    p = c1 + x*ex + y*ey + branch*height*ca.cross(ex, ey)
    directions = []
    transmissions = []
    for i, leg in enumerate(model["legs"]):
        end = p+offsets[i]
        direction = (end-elbows[i])/lengths[i]
        directions.append(direction.T)
        velocity = ca.jacobian(elbows[i], q)[:, i]
        transmissions.append(ca.fabs(ca.dot(direction, velocity))/ca.norm_2(velocity))
        fraction = leg["rod_com_fraction"]
        mass_moment += leg["rod_pair_mass_kg"]*((1-fraction)*elbows[i]+fraction*end)

    # Each revolute axis/pivot is specified at the common CAD reference pose.
    orientation = mount
    translation = p
    for i, body in enumerate(model["wrist"]):
        if i:
            rot = rotate(body["axis"], q[2+i])
            pivot = ca.DM(body["pivot_home"])
            translation += orientation@(pivot-rot@pivot)
            orientation = orientation@rot
        mass_moment += body["mass_kg"]*(translation+orientation@ca.DM(body["com_home"]))
    tool = translation+orientation@ca.DM(model["tool_origin_home"])
    tool_rot = orientation@ca.DM(model["tool_rotation_home"])
    potential = -ca.dot(gravity, mass_moment)
    tau = ca.gradient(potential, q)
    det_a = ca.fabs(ca.det(ca.vertcat(*directions)))
    min_b = ca.mmin(ca.vertcat(*transmissions))
    ok = ca.logic_and(ca.logic_and(d>1e-7, v>1e-7), height_sq>1e-12)
    ok = ca.logic_and(ok, ca.logic_and(det_a>1e-5, min_b>1e-5))
    def guarded(value):
        return ca.densify(ca.if_else(ok, value, 0))
    margin = ca.vertcat(height_sq, det_a, min_b)
    return ca.Function("controller_eval", [q, gravity],
                       [ok,guarded(p),guarded(tool),guarded(tool_rot),guarded(tau),guarded(potential),margin],
                       ["q","g"],["ok","platform_m","tool_m","tool_R","tau_Nm","U_J","margins"])


if __name__ == "__main__":
    os.chdir(HERE)
    function = build(json.loads((HERE/"model.json").read_text(encoding="utf-8")))
    function.generate("controller.c", {"with_header": True})
