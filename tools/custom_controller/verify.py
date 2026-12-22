"""Check geometry and virtual work independently with NumPy; optionally load compiled C."""
import argparse
import json
from pathlib import Path

import casadi as ca
import numpy as np
from generate import HERE, build


def rotation(axis, angle):
    axis = np.array(axis) / np.linalg.norm(axis)
    skew = np.cross(axis, np.eye(3)).T
    return np.eye(3) + np.sin(angle)*skew + (1-np.cos(angle))*(skew@skew)


def mechanics(model, q, g, p):
    mount = np.array(model["serial_to_base_rotation"])
    rows, rhs, errors = [], [], []
    tau = np.zeros(6)
    translated_mass = sum(body["mass_kg"] for body in model["wrist"])
    for i, leg in enumerate(model["legs"]):
        axis = np.array(leg["axis"])
        rot = rotation(axis, q[i])
        lever = rot@leg["elbow_from_pivot"]
        elbow = leg["pivot"] + lever
        end = p + mount@model["platform_anchors_serial"][i]
        rod = end-elbow
        errors.append(abs(np.linalg.norm(rod)-leg["rod_length_m"]))
        elbow_vel = np.cross(axis, lever)
        rows.append(rod)
        rhs.append(rod@elbow_vel)
        rod_mass = leg["rod_pair_mass_kg"]
        fraction = leg["rod_com_fraction"]
        translated_mass += fraction*rod_mass
        moment = leg["upper_mass_kg"]*(rot@leg["upper_com_from_pivot"])
        tau[i] = -g@(np.cross(axis, moment)+(1-fraction)*rod_mass*elbow_vel)
    jac = np.linalg.solve(rows, np.diag(rhs))
    tau[:3] -= jac.T@(translated_mass*g)
    offset = p.copy()
    pivots, axes = [], []
    for i, body in enumerate(model["wrist"]):
        if i:
            pivot = np.array(body["pivot_home"])
            pivots.append(offset+mount@pivot)
            axes.append(mount@body["axis"])
            new_mount = mount@rotation(body["axis"], q[i+2])
            offset += (mount-new_mount)@pivot
            mount = new_mount
        com = offset+mount@body["com_home"]
        for j, (pivot, axis) in enumerate(zip(pivots, axes)):
            tau[3+j] -= axis@np.cross(com-pivot, body["mass_kg"]*g)
    return max(errors), tau, offset+mount@model["tool_origin_home"], mount@model["tool_rotation_home"]


def run(library=None):
    model = json.loads((HERE/"model.json").read_text(encoding="utf-8"))
    compiled_sign = model["branch_sign"]
    native = ca.external("controller_eval", str(Path(library).resolve())) if library else None
    rng = np.random.default_rng(2027)
    worst = np.zeros(5)
    count = c_count = 0
    for sign in (1, -1):
        model["branch_sign"] = sign
        f = build(model)
        for _ in range(80):
            q = rng.uniform(-0.75, 0.75, 6)
            g = np.array(model["gravity_if_level_feet"]) if count%2 else rng.normal(size=3)*5
            result = f(q,g)
            if not float(result[0]): continue
            p = np.asarray(result[1]).ravel()
            error, torque, tool, rot = mechanics(model,q,g,p)
            delta = 1e-6*np.eye(6)
            finite_diff = np.array([(float(f(q+v,g)[5])-float(f(q-v,g)[5]))/2e-6 for v in delta])
            tau = np.asarray(result[4]).ravel()
            worst = np.maximum(worst, [error, np.max(abs(torque-tau)), np.max(abs(finite_diff-tau)),
                                       np.max(abs(tool-np.asarray(result[2]).ravel())),np.max(abs(rot-np.asarray(result[3])))])
            if native and sign==compiled_sign:
                for a,b in zip(result,native(q,g)):
                    np.testing.assert_allclose(np.asarray(a),np.asarray(b),atol=1e-10,rtol=1e-10)
                c_count += 1
            count += 1
    assert count>100 and (not native or c_count>50)
    np.testing.assert_array_less(worst,[1e-9,1e-8,3e-6,1e-9,1e-9])
    # Deliberately disjoint spheres to exercise invalid-pose reporting.
    for leg in model["legs"]: leg["rod_length_m"] = 0.001
    invalid = build(model)(np.zeros(6), [0,0,-9.8])
    assert not float(invalid[0]) and np.all(np.asarray(invalid[4])==0)
    print("valid poses:",count,"compiled C comparisons:",c_count)
    print("max errors [rod m, virtual-work Nm, finite-difference Nm, tool m, rotation]:",worst)


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--library")
    run(parser.parse_args().library)
