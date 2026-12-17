"""The D3 two-hand grip check, isolated from the original build and game paths.

This profile assumes the local 25-joint candidate bind and the native reference's
two-hand hold throughout the clip. Do not apply it to a one-handed move.
"""
from __future__ import annotations

import json
import math

import numpy as np
from scipy.spatial.transform import Rotation

from . import motion
from .files import hx, number, sha


def _pose(raw, bind, codec, *, first=False):
    if raw[:8] != b"_A2G0400":
        raise ValueError("太刀双手握持检查只支持 G2A 0040")
    reader = motion.codec_for(raw, codec=codec)
    clip = reader.read(raw)
    if clip.fps != 60 or clip.frame_count < 2:
        raise ValueError("太刀双手握持检查需要至少两帧的 60 fps 动画")
    count = 1 if first else clip.frame_count
    xyz = np.tile(bind["offsets"], (count, 1, 1))
    turns = np.broadcast_to(np.eye(3), (count, 25, 3, 3)).copy()
    tracks = {}
    for bone in clip.bones:
        j = bone.bone_id
        for tr in bone.tracks:
            key = j, tr.opcode
            if key in tracks:
                raise ValueError(f"重复动画轨道 {key}")
            samples = np.array([reader.evaluate_track(clip, tr, f) for f in range(count)])
            if not np.isfinite(samples).all():
                raise ValueError(f"轨道 {key} 出现无效数值")
            tracks[key] = samples
            if j < 25:
                if tr.opcode == 0:
                    turns[:, j] = Rotation.from_rotvec(samples).as_matrix()
                elif tr.opcode == 1:
                    xyz[:, j] = samples
                elif tr.opcode != 2 or not np.allclose(samples, 1., atol=.001):
                    raise ValueError(f"太刀身体骨 {j} 含不支持的变换")
    for j, parent in enumerate(bind["parents"]):
        if parent < 0:
            continue
        if (j, 0) not in tracks:
            raise ValueError(f"太刀目标缺少身体骨 {j} 的旋转")
        xyz[:, j] = xyz[:, parent] + np.einsum("fij,fj->fi", turns[:, parent], xyz[:, j])
        turns[:, j] = turns[:, parent] @ turns[:, j]
    grip = np.einsum("fji,fj->fi", turns[:, 22], xyz[:, 20] - xyz[:, 19])
    tip = xyz[:, 22] + bind["tip"] * turns[:, 22, :, 2]
    return tracks, grip, tip


def reference(config, package, codec):
    if not isinstance(config, dict) or set(config) != {"bind", "reference", "tip"}:
        raise ValueError("katana_grip 需要 bind、reference 和 tip")
    bind = config["bind"].read_bytes()
    if sha(bind) != "1a15ffdbc16cd94f26a987bcc431a56aa34788c413b06ba6bdf03c04fb440907":
        raise ValueError("前 25 个关节与 D3 复核过的三代候选绑定不同")
    data = json.loads(bind)
    length = float(config["tip"])
    if not math.isfinite(length) or length <= 0:
        raise ValueError("参考模型长度无效")
    state = dict(parents=data["live_parent_indices"][:25], tip=length,
                 offsets=np.array(data["candidate_first25_bind_TRS"], dtype=float)[:, 7:])
    rid = number(config["reference"])
    native = package.read(rid, 0x6FA91671)
    tracks, grip, _ = _pose(native, state, codec, first=True)
    state.update(grip=grip[0], tracks=tracks, reference=hx(rid), bind_sha256=sha(bind))
    return state


def measure(raw, reference, windows, codec):
    tracks, grip, tip = _pose(raw, reference, codec)
    original = reference["tracks"]
    missing = sorted(original.keys() - tracks.keys())
    extra = sorted(tracks.keys() - original.keys())
    delta = float(np.linalg.norm(grip-reference["grip"], axis=1).max())
    changed = [key for key, base in original.items() if key[0] in (21, 22)
               and (key not in tracks or np.max(np.abs(tracks[key] - base[0])) >= .001)]
    speeds = np.linalg.norm(np.diff(tip, axis=0), axis=1)
    peaks = []
    for start, end in windows:
        if not 0 <= start < end <= len(speeds):
            raise ValueError(f"物理判定区间 [{start}, {end}) 超出参考端点速度序列")
        i = start + int(speeds[start:end].argmax())
        peak = 0 < i < len(speeds)-1 and speeds[i] > max(speeds[i-1], speeds[i+1])
        peaks.append(dict(window=[start, end], frame=i, local_peak=bool(peak)))
    top = int(speeds.argmax())
    aligned = not windows or (all(p["local_peak"] for p in peaks) and top in [p["frame"] for p in peaks])
    # Tolerances are D3 acceptance limits, only for this explicitly selected profile.
    return dict(reference=reference["reference"], bind_sha256=reference["bind_sha256"],
                reference_span=round(float(np.linalg.norm(reference["grip"])), 5),
                max_grip_error=round(delta, 6), mount_drift=changed,
                missing_tracks=missing, extra_tracks=extra,
                grip_ok=not (missing or extra or changed) and delta < .03,
                tip_length=reference["tip"], global_peak=top, peaks=peaks, aligned=aligned)
