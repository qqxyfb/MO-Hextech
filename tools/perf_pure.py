#!/usr/bin/env python3
"""Isolated foreground dense-battle benchmark supporting pure MO, MOEE-only, and HEXCore runs.

Strict discipline:
- Only runs in the isolated perf lab (F:\\hx-perflab), one game at a time, foreground (user-authorized).
- Never writes to the official game directory. Uses deploy_artifact (temp + os.replace) for DLL/MIX.
- Frame timings are sampled externally via ReadProcessMemory of Unsorted::CurrentFrame (0xA8ED84)
  without suspending game threads, so pure MO and plugin runs share one timing ruler.
"""
import argparse
import bisect
import ctypes
import ctypes.wintypes as wt
import hashlib
import json
import math
import os
import re
import shutil
import statistics
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import perf_lab as pl

OFF_TECH_UID = 16
OFF_TECH_HEALTH = 108
OFF_TECH_ALIVE = 144
OFF_TECH_LOC = 156
OFF_TECH_MISSION = 172
OFF_TECH_OWNER = 540
TECH_READ_BYTES = OFF_TECH_OWNER + 4 - OFF_TECH_UID

OFF_HOUSE_PLAINNAME = 90100
OFF_HOUSE_TYPE = 52
OFF_HOUSE_ARRIDX = 48
OFF_HOUSE_ISHUMAN = 492
OFF_HOUSE_DEFEATED = 501
OFF_HOUSETYPE_ID = 36  # inline char ID[...] inside HouseTypeClass

ADDR_TECH_ITEMS = 0xA8EC7C
ADDR_TECH_COUNT = 0xA8EC88
ADDR_HOUSE_ITEMS = 0xA8022C
ADDR_HOUSE_COUNT = 0xA80238
ADDR_CURRENT_FRAME = 0xA8ED84
ADDR_SCENARIO_PTR = 0xA8B230
ADDR_CURRENT_PLAYER = 0xA83D4C
SCEN_GLOBALVARS_OFF = 7304
GLOBALVAR_STRIDE = 41
GLOBALVAR_VALUE_OFF = 40


class MemReader:
    def __init__(self, pid):
        k = ctypes.windll.kernel32
        k.OpenProcess.argtypes = [wt.DWORD, wt.BOOL, wt.DWORD]
        k.OpenProcess.restype = wt.HANDLE
        self.h = k.OpenProcess(0x0010, False, pid)
        if not self.h:
            raise OSError(f"OpenProcess failed pid={pid} err={ctypes.GetLastError()}")
        self.k = k

    def close(self):
        if self.h:
            self.k.CloseHandle(self.h)
            self.h = None

    def read(self, addr, size):
        buf = ctypes.create_string_buffer(size)
        got = ctypes.c_size_t(0)
        ok = self.k.ReadProcessMemory(self.h, ctypes.c_void_p(addr), buf, size, ctypes.byref(got))
        if not ok or got.value != size:
            return None
        return buf.raw

    def u32(self, addr):
        b = self.read(addr, 4)
        return int.from_bytes(b, "little") if b else None

    def cstr(self, addr, n=64):
        b = self.read(addr, n)
        if not b:
            return None
        return b.split(b"\0")[0].decode("latin-1", errors="replace")


def find_gamemd_pid(lab, timeout_s=20):
    tw = time.monotonic()
    target = str(Path(lab) / "gamemd.exe").replace("\x27", "\x27\x27")
    while time.monotonic() - tw < timeout_s:
        out = subprocess.run(
            ["powershell", "-NoProfile", "-Command",
             f"Get-Process gamemd -ErrorAction SilentlyContinue | Where-Object {{ $_.Path -eq '{target}' }} | Select-Object -First 1 -ExpandProperty Id; exit 0"],
            capture_output=True, text=True).stdout.strip()
        if out.strip():
            return int(out.strip().splitlines()[0].strip())
        time.sleep(0.4)
    return None


def parse_sections(text):
    matches = list(re.finditer(r"^\[([^\]]+)\][ \t]*$", text, re.M))
    if not matches:
        return text, []
    prefix = text[:matches[0].start()]
    out = []
    for i, m in enumerate(matches):
        start = m.end()
        end = matches[i + 1].start() if i + 1 < len(matches) else len(text)
        out.append((m.group(1), text[start:end].strip("\r\n")))
    return prefix, out


def render_sections(prefix, sections):
    lines = [l for l in prefix.strip("\r\n").splitlines() if l.strip()]
    out = list(lines)
    seen = set()
    merged = []
    for name, body in sections:
        key = name.lower()
        if key in seen:
            continue
        seen.add(key)
        merged.append((name, body))
    for name, body in merged:
        out.append(f"[{name}]")
        if body.strip():
            for l in body.splitlines():
                if l.strip():
                    out.append(l.strip())
        out.append("")
    return "\n".join(out).rstrip("\n") + "\n"


def upsert_section(sections, name, append_lines=None, body_override=None):
    for i, (n, body) in enumerate(sections):
        if n.lower() == name.lower():
            lines = [l for l in body.splitlines() if l.strip()] if body.strip() else []
            if body_override is not None:
                lines = list(body_override)
            elif append_lines:
                lines.extend(append_lines)
            sections[i] = (n, "\n".join(lines))
            return
    lines = list(body_override or []) if body_override is not None else list(append_lines or [])
    sections.append((name, "\n".join(lines)))


def build_ring_offsets(max_r=45):
    out = []
    for r in range(0, max_r + 1):
        for dy in range(-r, r + 1):
            for dx in range(-r, r + 1):
                if max(abs(dx), abs(dy)) == r:
                    out.append((dx, dy))
    return out


RING = build_ring_offsets(45)


def ring_positions(cx, cy, count, used, cursor):
    positions = []
    cur = cursor[0] % len(RING)
    n = len(RING)
    steps = 0
    while len(positions) < count and steps < n * 4:
        dx, dy = RING[cur]
        cur = (cur + 1) % n
        steps += 1
        x, y = cx + dx, cy + dy
        if (x, y) in used:
            continue
        used.add((x, y))
        positions.append((x, y))
    cursor[0] = cur
    return positions


FRIENDLY_W1 = [
    ("AHVYBOT", 90, 171, 174), ("KTNK", 55, 173, 175), ("HOWI", 40, 169, 176),
    ("BLZZ", 55, 172, 170), ("CONF", 55, 175, 173), ("GGI", 95, 170, 171),
]
ENEMY_W1 = [
    ("MTNK", 105, 188, 166), ("HTNK", 40, 190, 168), ("DEVO", 40, 188, 162),
    ("GGI", 85, 186, 164), ("ROBO", 30, 192, 164),
]
FRIENDLY_AIR_W1 = [("BEAG", 24, 173, 167)]
ENEMY_AIR_W1 = [("VENTREX", 20, 188, 160)]


def scale_counts(items, scale):
    return [(m, max(8, int(round(base * scale))), cx, cy) for m, base, cx, cy in items]


def scale_air(items, scale):
    return [(m, max(6, int(round(base * scale))), cx, cy) for m, base, cx, cy in items]


def make_actions_entry(line_id, actions):
    parts = [str(len(actions))]
    for a in actions:
        parts.extend(str(x) for x in a)
    return f"{line_id}=" + ",".join(parts)


def make_events_entry(line_id, events):
    parts = [str(len(events))]
    for e in events:
        parts.extend(str(x) for x in e)
    return f"{line_id}=" + ",".join(parts)


def waypoint_letter(n):
    v = n + 1
    s = ""
    while v > 0:
        v, rem = divmod(v - 1, 26)
        s = chr(65 + rem) + s
    return s


def save_map(path, prefix, sections):
    text = render_sections(prefix, sections)
    Path(path).write_bytes(text.encode("latin-1"))


def build_calibration_map(base_text, out_path, param_list=(10, 20, 100), house="Neutral"):
    prefix, sections = parse_sections(base_text)
    trg_lines, tag_lines, ev_lines, act_lines = [], [], [], []
    n = 0x7D000000
    for i, p in enumerate(param_list):
        n += 0x10
        tid, tgid = f"{n:08X}", f"{n + 4:08X}"
        var_idx = 40 + i
        trg_lines.append(f"{tid}={house},<none>,CAL {p},0,1,1,1,0")
        tag_lines.append(f"{tgid}=0,CAL {p},{tid}")
        ev_lines.append(make_events_entry(tid, [(13, 0, p)]))
        act_lines.append(make_actions_entry(tid, [(28, 0, var_idx, 0, 0, 0, 0, "A"), (48, 0, 1, 0, 0, 0, 0, "R")]))
    upsert_section(sections, "Triggers", append_lines=trg_lines)
    upsert_section(sections, "Tags", append_lines=tag_lines)
    upsert_section(sections, "Events", append_lines=ev_lines)
    upsert_section(sections, "Actions", append_lines=act_lines)
    save_map(out_path, prefix, sections)


def build_dense_map(base_text, out_path, house_local="Guild3", house_enemy="Guild1",
                    timer_fpu=15.0, w2_frame_local=520, w2_frame_enemy=522):
    """Native dense scenario on official spawnmap terrain.

    Wave 1 pre-placed with Mission=Hunt. Wave 2 spawned by timed ReinforcementAt (80)
    triggers with team script Move(3) to battle waypoint 1 then QueueMission Hunt (11,15).
    Phase markers set GlobalVariables 30/31/32/33/34 via GlobalSet (28).
    """
    prefix, sections = parse_sections(base_text)

    sec_map = {k: v for k, v in sections}
    wp_body = sec_map.get("Waypoints", "")
    wp_keys = []
    for l in wp_body.splitlines():
        if "=" in l and l.split("=")[0].strip().isdigit():
            wp_keys.append(int(l.split("=")[0].strip()))
    max_wp = max(wp_keys) if wp_keys else 90
    wp_l1, wp_l2, wp_e1, wp_e2 = max_wp + 1, max_wp + 2, max_wp + 3, max_wp + 4
    wp_add = [
        f"{wp_l1}={174 * 1000 + 171}", f"{wp_l2}={171 * 1000 + 170}",
        f"{wp_e1}={166 * 1000 + 188}", f"{wp_e2}={164 * 1000 + 186}",
    ]
    upsert_section(sections, "Waypoints", append_lines=wp_add)

    def next_list_key(sec_name):
        body = {k: v for k, v in sections}.get(sec_name, "")
        nums = [int(l.split("=")[0]) for l in body.splitlines() if "=" in l and l.split("=")[0].strip().isdigit()]
        return (max(nums) + 1) if nums else 0

    tm_list_idx = next_list_key("TeamTypes")
    tf_list_idx = next_list_key("TaskForces")
    sc_list_idx = next_list_key("ScriptTypes")
    team_counter = 0

    def add_team(house, model, count, spawn_wp_key, target_wp_key, tag):
        nonlocal team_counter, tm_list_idx, tf_list_idx, sc_list_idx
        code = f"7E{team_counter:06X}"
        team_counter += 1
        tf_id, tm_id, sc_id = code + "01", code + "02", code + "03"
        tf_lines = [f"0={count},{model}", f"Name={tag} TF", "Group=-1"]
        upsert_section(sections, tf_id, body_override=tf_lines)
        team_body = [
            "Max=100", "Full=yes", f"Name={tag}", "Group=-1", f"House={house}",
            f"Script={sc_id}", "Whiner=no", "Droppod=no", "Suicide=no", "Loadable=no",
            "Prebuild=no", "Priority=5", f"Waypoint={waypoint_letter(spawn_wp_key)}",
            "Annoyance=no", "IonImmune=no", "Recruiter=no", "Reinforce=no",
            f"TaskForce={tf_id}", "TechLevel=0", "Aggressive=yes", "Autocreate=no",
            "GuardSlower=no", "OnTransOnly=no", "AvoidThreats=no", "LooseRecruit=no",
            "VeteranLevel=1", "IsBaseDefense=no", "UseTransportOrigin=no", "MindControlDecision=0",
            "OnlyTargetHouseEnemy=no", "TransportsReturnOnUnload=no", "AreTeamMembersRecruitable=no",
        ]
        upsert_section(sections, tm_id, body_override=team_body)
        upsert_section(sections, sc_id, body_override=[
            "0=11,15", f"Name={tag} SC"])
        upsert_section(sections, "TeamTypes", append_lines=[f"{tm_list_idx}={tm_id}"])
        upsert_section(sections, "TaskForces", append_lines=[f"{tf_list_idx}={tf_id}"])
        upsert_section(sections, "ScriptTypes", append_lines=[f"{sc_list_idx}={sc_id}"])
        tm_list_idx += 1
        tf_list_idx += 1
        sc_list_idx += 1
        team_counter += 1
        return tm_id

    battle_wp_key = 1  # existing waypoint 1 = 170177 -> (177,170)

    def teams_for(house, items, wps, name):
        teams = []
        for gi, (m, n, _, _) in enumerate(items):
            left, part = n, 0
            while left > 0:
                c = min(45, left)
                tag = f"{name}{gi}_{part}"
                tm = add_team(house, m, c, wps[gi % len(wps)], battle_wp_key, tag)
                teams.append((tm, wps[gi % len(wps)]))
                left -= c
                part += 1
        return teams

    l_items_w1 = scale_counts(FRIENDLY_W1, 1.0) + scale_air(FRIENDLY_AIR_W1, 1.0)
    e_items_w1 = scale_counts(ENEMY_W1, 1.0) + scale_air(ENEMY_AIR_W1, 1.0)
    l_items_w2 = scale_counts(FRIENDLY_W1, 0.55) + scale_air(FRIENDLY_AIR_W1, 0.55)
    e_items_w2 = scale_counts(ENEMY_W1, 0.55) + scale_air(ENEMY_AIR_W1, 0.55)
    l_w1_teams = teams_for(house_local, l_items_w1, [wp_l1, wp_l2], "W1L")
    e_w1_teams = teams_for(house_enemy, e_items_w1, [wp_e1, wp_e2], "W1E")
    l_w2_teams = teams_for(house_local, l_items_w2, [wp_l1, wp_l2], "W2L")
    e_w2_teams = teams_for(house_enemy, e_items_w2, [wp_e1, wp_e2], "W2E")

    trg_lines, tag_lines, ev_lines, act_lines = [], [], [], []
    next_t = 0x7B000000

    def emit(house, events, actions, name):
        nonlocal next_t
        next_t += 0x10
        tid, tgid = f"{next_t:08X}", f"{next_t + 4:08X}"
        trg_lines.append(f"{tid}={house},<none>,{name},0,1,1,1,0")
        tag_lines.append(f"{tgid}=0,{name},{tid}")
        ev_lines.append(make_events_entry(tid, events))
        act_lines.append(make_actions_entry(tid, actions))

    def fp(frame):
        return max(1, int(round(frame / timer_fpu)))

    emit("Neutral", [(13, 0, 2)], [(48, 0, 1, 0, 0, 0, 0, waypoint_letter(1))], "MC Camera")

    def emit_reinforcements(teams, param, label):
        for i in range(0, len(teams), 8):
            acts = [(80, 1, tm, 0, 0, 0, 0, waypoint_letter(wp)) for tm, wp in teams[i:i + 8]]
            emit("Neutral", [(13, 0, param)], acts, f"{label} {i}")

    emit_reinforcements(l_w1_teams, 2, "MC W1L")
    emit_reinforcements(e_w1_teams, 2, "MC W1E")
    emit_reinforcements(l_w2_teams, fp(w2_frame_local), "MC W2L")
    emit_reinforcements(e_w2_teams, fp(w2_frame_enemy), "MC W2E")

    for var_idx, fr, label in [(30, 180, "battle_start"), (31, 560, "dense_start"),
                               (32, 800, "dense_end"), (33, 960, "battle_end"), (34, 990, "end")]:
        emit("Neutral", [(13, 0, fp(fr))], [(28, 0, var_idx, 0, 0, 0, 0, "A")], f"MC Mark {label}")

    upsert_section(sections, "Triggers", append_lines=trg_lines)
    upsert_section(sections, "Tags", append_lines=tag_lines)
    upsert_section(sections, "Events", append_lines=ev_lines)
    upsert_section(sections, "Actions", append_lines=act_lines)
    save_map(out_path, prefix, sections)
    return {"l_w1_teams": len(l_w1_teams), "e_w1_teams": len(e_w1_teams),
            "l_w2_teams": len(l_w2_teams), "e_w2_teams": len(e_w2_teams),
            "l_w1_units": sum(c for _, c, _, _ in l_items_w1), "e_w1_units": sum(c for _, c, _, _ in e_items_w1),
            "l_w2_units": sum(c for _, c, _, _ in l_items_w2), "e_w2_units": sum(c for _, c, _, _ in e_items_w2)}


def read_houses(mr):
    cp = mr.u32(ADDR_CURRENT_PLAYER)
    h_items = mr.u32(ADDR_HOUSE_ITEMS)
    h_cnt = mr.u32(ADDR_HOUSE_COUNT) or 0
    houses = []
    if h_items and 0 < h_cnt < 64:
        raw = mr.read(h_items, h_cnt * 4) or b""
        for i in range(min(h_cnt, len(raw) // 4)):
            hp = int.from_bytes(raw[i * 4:i * 4 + 4], "little")
            if not hp:
                continue
            tp = mr.u32(hp + OFF_HOUSE_TYPE)
            houses.append({
                "pos": i, "ptr": hp, "name": mr.cstr(hp + OFF_HOUSE_PLAINNAME, 24),
                "is_player": hp == cp, "array_index": mr.u32(hp + OFF_HOUSE_ARRIDX),
                "country": mr.cstr(tp + OFF_HOUSETYPE_ID, 32) if tp else None,
                "is_human_flag": bool((mr.read(hp + OFF_HOUSE_ISHUMAN, 1) or b"\0")[0]),
                "defeated": bool((mr.read(hp + OFF_HOUSE_DEFEATED, 1) or b"\x01")[0]),
            })
    return houses


def read_units(mr):
    t_items = mr.u32(ADDR_TECH_ITEMS)
    t_cnt = mr.u32(ADDR_TECH_COUNT) or 0
    units = []
    if t_items and 0 < t_cnt < 10000:
        rawp = mr.read(t_items, t_cnt * 4) or b""
        for i in range(min(t_cnt, len(rawp) // 4)):
            tp = int.from_bytes(rawp[i * 4:i * 4 + 4], "little")
            if not tp:
                continue
            b = mr.read(tp + OFF_TECH_UID, TECH_READ_BYTES)
            if not b:
                continue
            uid = int.from_bytes(b[OFF_TECH_UID - OFF_TECH_UID:OFF_TECH_UID - OFF_TECH_UID + 4], "little")
            health = int.from_bytes(b[OFF_TECH_HEALTH - OFF_TECH_UID:OFF_TECH_HEALTH - OFF_TECH_UID + 4], "little", signed=True)
            alive = b[OFF_TECH_ALIVE - OFF_TECH_UID]
            x = int.from_bytes(b[OFF_TECH_LOC - OFF_TECH_UID:OFF_TECH_LOC - OFF_TECH_UID + 4], "little", signed=True)
            y = int.from_bytes(b[OFF_TECH_LOC - OFF_TECH_UID + 4:OFF_TECH_LOC - OFF_TECH_UID + 8], "little", signed=True)
            mission = int.from_bytes(b[OFF_TECH_MISSION - OFF_TECH_UID:OFF_TECH_MISSION - OFF_TECH_UID + 4], "little", signed=True)
            owner = int.from_bytes(b[OFF_TECH_OWNER - OFF_TECH_UID:OFF_TECH_OWNER - OFF_TECH_UID + 4], "little")
            if alive and health > 0:
                units.append((uid, owner, x, y, mission, health))
    return units, t_cnt


def summarize_units(units, houses, prev_uids=None):
    by_owner = {}
    for uid, owner, x, y, mission, health in units:
        by_owner[owner] = by_owner.get(owner, 0) + 1
    hp_to_pos = {h["ptr"]: h["pos"] for h in houses}
    by_pos = {}
    for k, v in by_owner.items():
        pos = hp_to_pos.get(k)
        key = str(pos) if pos is not None else "other"
        by_pos[key] = by_pos.get(key, 0) + v
    new_by_pos = {}
    if prev_uids is not None:
        for uid, owner, x, y, mission, health in units:
            if uid not in prev_uids:
                pos = hp_to_pos.get(owner)
                key = str(pos) if pos is not None else "other"
                new_by_pos[key] = new_by_pos.get(key, 0) + 1
    local_pos0_missions = {}
    for uid, owner, x, y, mission, health in units:
        if hp_to_pos.get(owner) == 0:
            local_pos0_missions[str(mission)] = local_pos0_missions.get(str(mission), 0) + 1
    # Units near battle window (leptons: 1 cell = 256 leptons; center ~ (177.5*256, 170.5*256))
    cx, cy = 177 * 256, 170 * 256
    near_battle = sum(1 for u in units if abs(u[2] - cx) < 35 * 256 and abs(u[3] - cy) < 35 * 256)
    return {
        "alive_total": len(units), "alive_by_pos": by_pos, "new_by_pos": new_by_pos,
        "pos0_missions": local_pos0_missions, "near_battle_center": near_battle,
    }


def deploy_core_files(lab, core_dir, moee_dll):
    core_dir = Path(core_dir).resolve()
    moee_dll = Path(moee_dll).resolve()
    for src, dst_name in ((core_dir / "HEXCore.dll", "HEXCore.syx"),
                          (core_dir / "HEXCore.mix", "HEXCore.mix"),
                          (core_dir / "HEXCore.ini", "HEXCore.ini"),
                          (moee_dll, "MOExperience.syx")):
        assert src.is_file(), f"Missing artifact {src}"
        pl.deploy_artifact(src, lab / dst_name)
    moee_res_src = core_dir / "MOExperienceResources"
    if moee_res_src.is_dir():
        shutil.copytree(moee_res_src, lab / "MOExperienceResources", dirs_exist_ok=True)
    art_res = ROOT / "build" / "release" / "artifacts" / "integrated" / "MOExperienceResources"
    if art_res.is_dir():
        shutil.copytree(art_res, lab / "MOExperienceResources", dirs_exist_ok=True)
    audio_src = core_dir / "MO-Hextech" / "Audio"
    if audio_src.is_dir():
        shutil.copytree(audio_src, lab / "MO-Hextech" / "Audio", dirs_exist_ok=True)


ADDR_TACTICAL_INSTANCE = 0x887324
OFF_TACTICAL_POS = 176


def summarize_intervals(vals_ms, ts_ns=None, t0_ns=None, t1_ns=None):
    if not vals_ms:
        return {}
    total_s = sum(vals_ms) / 1000.0
    sv = sorted(vals_ms)
    n = len(vals_ms)
    pct = lambda q: round(sv[min(n - 1, max(0, int(math.ceil(q * n) - 1)))], 3)
    out = {
        "frames": n, "wall_s": round(total_s, 3), "fps": round(n / max(1e-6, total_s), 3),
        "p50_ms": round(statistics.median(vals_ms), 3), "p95_ms": pct(0.95), "p99_ms": pct(0.99),
        "gt50_pct": round(100.0 * sum(1 for v in vals_ms if v > 50) / n, 2),
        "gt100_pct": round(100.0 * sum(1 for v in vals_ms if v > 100) / n, 2),
        "max_ms": round(max(vals_ms), 3),
    }
    if t0_ns is not None and t1_ns is not None:
        out["span_wall_s"] = round((t1_ns - t0_ns) / 1e9, 4)
    if ts_ns and len(ts_ns) >= 2:
        ts = sorted(ts_ns)
        last = ts[-1]
        min_r = None
        i = 0
        for i, t_i in enumerate(ts):
            if t_i + 1_000_000_000 > last:
                break
            cnt = bisect.bisect_left(ts, t_i + 1_000_000_000) - i
            if min_r is None or cnt < min_r:
                min_r = cnt
        out["rolling_1s_min_fps"] = min_r
        # Non-overlapping complete 1.0s windows starting at first timestamp in range (or t0_ns)
        base = t0_ns if t0_ns is not None else ts[0]
        end_lim = t1_ns if t1_ns is not None else last
        nonov = []
        k = 0
        while True:
            w0 = base + k * 1_000_000_000
            w1 = w0 + 1_000_000_000
            if w1 > end_lim:
                break
            nonov.append(bisect.bisect_left(ts, w1) - bisect.bisect_left(ts, w0))
            k += 1
        if nonov:
            out["complete_1s_windows_fps"] = nonov
            out["complete_1s_min_fps"] = min(nonov)
    return out


def align_moe_windows(rows, timed_intervals, t_min_ns, t_max_ns):
    """Align MOEE 1s window sequence to external timestamps by mean frame time correlation.

    timed_intervals: sorted list of (start_ns, dt_ms). Returns window start ns list and max fit error ms.
    """
    if not rows or not timed_intervals:
        return None, None
    iv_starts = [x[0] for x in timed_intervals]
    iv_vals = [x[1] for x in timed_intervals]
    cum_ms = [0.0]
    for r in rows:
        cum_ms.append(cum_ms[-1] + float(r["ms"]))
    mean_dts = [float(r["ms"]) / max(1, int(r["f"])) for r in rows]

    def score(off_ns):
        errs = []
        for i in range(len(rows)):
            w0 = int(off_ns + cum_ms[i] * 1e6)
            w1 = int(off_ns + cum_ms[i + 1] * 1e6)
            a = bisect.bisect_left(iv_starts, w0)
            b = bisect.bisect_left(iv_starts, w1)
            if b - a < 4:
                continue
            # Only use windows whose start lies within our sampled timeline
            if w0 < iv_starts[0] or w1 > iv_starts[-1]:
                continue
            ext_mean = sum(iv_vals[a:b]) / (b - a)
            errs.append((mean_dts[i] - ext_mean) ** 2)
        return sum(errs) / len(errs) if len(errs) >= 5 else 1e18

    lo = t_min_ns - 150_000_000_000
    hi = t_min_ns + 20_000_000_000
    best_off, best_s = lo, 1e18
    off = lo
    while off <= hi:
        s = score(off)
        if s < best_s:
            best_s, best_off = s, off
        off += 250_000_000
    step_lo, step_hi = best_off - 250_000_000, best_off + 250_000_000
    off = step_lo
    while off <= step_hi:
        s = score(off)
        if s < best_s:
            best_s, best_off = s, off
        off += 5_000_000
    bounds = [int(best_off + c * 1e6) for c in cum_ms]
    return bounds, round(math.sqrt(best_s), 3)


def run_pure_map(run_name, map_filename, timeout_s=200, target_end_frame=995, watch_vars=(30, 31, 32, 33, 34),
                 mode="pure", core_dir=None, moee_dll=None, bench_text=None, testcmds_text=None,
                 extra_env=None, snap_frames=(60, 500, 575, 800, 950), seed=386989446,
                 hex_perf=True, hex_log=False, extra_tail_s=0.0, moee_dll_dir_for_res=None,
                 poll_ms=0):
    """Foreground run in isolated lab with external CurrentFrame polling.

    mode='pure'   : Ares + cncnet5 + cncnet5mo only (no MOExperience, no HEXCore files in lab root).
    mode='moe'    : adds MOExperience.syx (Perf=1), no HEXCore.
    mode='plugin' : adds MOExperience.syx and HEXCore.syx with deployed HEXCore.mix/.ini.
    """
    if mode not in ("pure", "moe", "plugin"):
        raise ValueError(f"Invalid mode {mode}")
    game = pl.DEFAULT_GAME
    lab = pl.DEFAULT_LAB
    pl.ensure_lab(game, lab)
    assert (lab / ".hex-isolated").is_file()
    if pl.running_procs():
        raise RuntimeError(f"Game already running: {pl.running_procs()}")
    if mode == "plugin" and core_dir is None:
        raise ValueError("plugin mode requires core_dir")
    if mode in ("moe", "plugin") and moee_dll is None:
        moee_dll = ROOT / "third_party" / "moee" / "dist" / "MOExperience.dll"
    moee_dll = Path(moee_dll).resolve() if moee_dll else None

    if mode == "plugin":
        deploy_core_files(lab, core_dir, moee_dll)
    else:
        for name in ("HEXCore.mix", "HEXCore.ini", "HEXCore.syx"):
            (lab / name).unlink(missing_ok=True)
        if mode == "moe":
            pl.deploy_artifact(moee_dll, lab / "MOExperience.syx")
            moe_dir = Path(moee_dll_dir_for_res).resolve() if moee_dll_dir_for_res else moee_dll.parent
            moee_res_src = moe_dir / "MOExperienceResources"
            if moee_res_src.is_dir():
                shutil.copytree(moee_res_src, lab / "MOExperienceResources", dirs_exist_ok=True)
            art_res = ROOT / "build" / "release" / "artifacts" / "integrated" / "MOExperienceResources"
            if art_res.is_dir():
                shutil.copytree(art_res, lab / "MOExperienceResources", dirs_exist_ok=True)

    spawn_ini = pl.DEFAULT_SPAWN_INI.replace("ShortGame=True", "ShortGame=False").encode("utf-8")
    spawn_ini = pl.set_ini_key(spawn_ini, "Settings", "Scenario", map_filename)
    spawn_ini = pl.set_ini_key(spawn_ini, "Settings", "Seed", str(seed))
    (lab / "spawn.ini").write_bytes(spawn_ini)
    (lab / "RA2MO.ini").write_bytes(pl.set_ini_key((game / "RA2MO.ini").read_bytes(), "Options", "GameSpeed", "1"))
    shutil.copyfile(game / "ddraw.ini", lab / "ddraw.ini")
    if mode in ("moe", "plugin"):
        moe_ini = (ROOT / "third_party" / "moee" / "dist" / "MOExperience.ini").read_bytes()
        moe_ini = pl.set_ini_key(moe_ini, "Log", "Perf", "1")
        moe_ini = pl.set_ini_key(moe_ini, "Log", "MaxKB", "100000")
        (lab / "MOExperience.ini").write_bytes(moe_ini)

    pl.clean_lab_logs(lab)
    for stale in ("MOExperience.log", "HEXCore.bench", "HEXCore.testcmds"):
        p_stale = lab / stale
        if p_stale.exists():
            p_stale.unlink()

    if bench_text is not None:
        (lab / "HEXCore.bench").write_text(bench_text, encoding="ascii")
    if testcmds_text is not None:
        (lab / "HEXCore.testcmds").write_text(testcmds_text, encoding="ascii")

    run_dir = pl.DEFAULT_RUNS / run_name
    if run_dir.exists():
        shutil.rmtree(run_dir)
    run_dir.mkdir(parents=True, exist_ok=True)

    args = [str(lab / "SyringeEx.exe"), "gamemd.exe", "-SPAWN",
            "-i=Ares.dll", "-i=cncnet5.dll", "-i=cncnet5mo.dll"]
    if mode in ("moe", "plugin"):
        args.append("-i=MOExperience.syx")
    if mode == "plugin":
        args.append("-i=HEXCore.syx")
    args += ["--args=-SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:255", "--nodetach"]

    env = {k: v for k, v in os.environ.items() if not k.startswith("HEX_") and not k.startswith("HX_")}
    env["HEX_PERF"] = "1" if hex_perf else "0"
    env["HEX_LOG"] = "1" if hex_log else "0"
    env["HEX_TRACE"] = "0"
    env["HEX_RECORD"] = "0"
    env["HEX_RENDER_PROBE"] = "0"
    env["HEX_BENCH"] = "1" if bench_text is not None else "0"
    if extra_env:
        env.update({k: str(v) for k, v in extra_env.items()})

    injected_hashes = {}
    for f in ("HEXCore.syx", "MOExperience.syx"):
        if (lab / f).exists() and (f == "MOExperience.syx" and mode in ("moe", "plugin") or
                                  f == "HEXCore.syx" and mode == "plugin"):
            injected_hashes[f] = pl.sha256_file(lab / f)

    t0 = time.monotonic()
    frames_transitions = []
    poll_stats = {}
    var_flips = {int(v): [] for v in watch_vars}
    snaps = {}
    last_f = -1
    scen_ptr = 0
    houses = []
    houses_read = False
    stop_reason = "timeout"

    p = subprocess.Popen(args, cwd=str(lab), env=env)
    try:
        pid = find_gamemd_pid(lab, timeout_s=20)
        if pid is None:
            stop_reason = "gamemd-not-started"
        else:
            mr = MemReader(pid)
            var_state = {int(v): False for v in watch_vars}
            try:
                start_wait = time.monotonic()
                prev_f = mr.u32(ADDR_CURRENT_FRAME) or 0
                while time.monotonic() - start_wait < 90:
                    if p.poll() is not None:
                        break
                    f = mr.u32(ADDR_CURRENT_FRAME)
                    if f is not None and f != prev_f and f > 0:
                        break
                    time.sleep(0.05)

                last_f = prev_f
                snap_targets = sorted(snap_frames) if snap_frames else []
                snap_idx = 0
                prev_uids = set()
                reach_ns = None
                tac_inst = mr.u32(ADDR_TACTICAL_INSTANCE) or 0
                poll_cpu_start = time.process_time()
                poll_start = time.perf_counter()
                polls = 0
                while True:
                    if poll_ms:
                        time.sleep(poll_ms / 1000)
                    polls += 1
                    now_ns = time.perf_counter_ns()
                    if watch_vars and scen_ptr == 0:
                        scen_ptr = mr.u32(ADDR_SCENARIO_PTR) or 0
                    f = mr.u32(ADDR_CURRENT_FRAME)
                    if f is not None and f != last_f:
                        frames_transitions.append((f, now_ns))
                        last_f = f
                    if scen_ptr and watch_vars:
                        for v in var_state:
                            if not var_state[v]:
                                b = mr.read(scen_ptr + SCEN_GLOBALVARS_OFF + v * GLOBALVAR_STRIDE + GLOBALVAR_VALUE_OFF, 1)
                                if b and b[0] != 0:
                                    var_state[v] = True
                                    var_flips[int(v)].append((f, now_ns))
                    if snap_idx < len(snap_targets) and f is not None and f >= snap_targets[snap_idx]:
                        if not houses_read:
                            houses = read_houses(mr)
                            houses_read = True
                        units, _ = read_units(mr)
                        s = summarize_units(units, houses, prev_uids)
                        s["frame"] = f
                        s["now_ns"] = now_ns
                        if not tac_inst:
                            tac_inst = mr.u32(ADDR_TACTICAL_INSTANCE) or 0
                        if tac_inst:
                            tb = mr.read(tac_inst + OFF_TACTICAL_POS, 8)
                            if tb and len(tb) == 8:
                                s["tactical_pos"] = [int.from_bytes(tb[0:4], "little", signed=True),
                                                     int.from_bytes(tb[4:8], "little", signed=True)]
                        snaps[str(snap_targets[snap_idx])] = s
                        prev_uids = {u[0] for u in units}
                        snap_idx += 1
                    if f is not None and f >= target_end_frame:
                        if reach_ns is None:
                            reach_ns = now_ns
                        if (now_ns - reach_ns) / 1e9 >= extra_tail_s:
                            stop_reason = f"reached-frame-{target_end_frame}"
                            break
                    if p.poll() is not None:
                        stop_reason = f"process-exited-rc={p.returncode}"
                        break
                    if time.monotonic() - t0 > timeout_s:
                        stop_reason = "timeout"
                        break
                poll_stats = dict(interval_ms=poll_ms, polls=polls,
                                  cpu_s=round(time.process_time()-poll_cpu_start, 3),
                                  elapsed_s=round(time.perf_counter()-poll_start, 3))
                if not houses_read:
                    houses = read_houses(mr)
            finally:
                mr.close()
    finally:
        pl.kill_lab_game(lab)
        try:
            p.wait(timeout=8)
        except subprocess.TimeoutExpired:
            try:
                p.kill()
            except Exception:
                pass
        time.sleep(0.5)
        for rel, dst in (("debug/debug.log", "debug.log"), ("syringe.log", "syringe.log"),
                         ("MOExperience.log", "MOExperience.log"), ("HEXCore.log", "HEXCore.log")):
            src = lab / rel
            if src.exists():
                shutil.copy2(src, run_dir / dst)

    f_time = {}
    for f, ns in frames_transitions:
        if f not in f_time:
            f_time[f] = ns
    sorted_frames = sorted(f_time.keys())
    intervals = []  # (frame, dt_ms, start_ns)
    for a, b in zip(sorted_frames, sorted_frames[1:]):
        if b == a + 1:
            intervals.append((a, (f_time[b] - f_time[a]) / 1e6, f_time[a]))

    def stats_for_range(f0, f1):
        sub = [(dt, ts) for fr, dt, ts in intervals if f0 <= fr < f1]
        vals = [x[0] for x in sub]
        ts = [x[1] for x in sub]
        t0_ns = f_time.get(f0)
        t1_ns = f_time.get(f1)
        if t0_ns is not None and t1_ns is not None and t1_ns > t0_ns:
            sub2 = [(dt, ts0) for f2, dt, ts0 in intervals if t0_ns <= ts0 < t1_ns]
            if sub2:
                vals = [x[0] for x in sub2]
                ts = [x[1] for x in sub2]
            st = summarize_intervals(vals, ts, t0_ns, t1_ns)
            st["fps"] = round((f1 - f0) / max(1e-6, (t1_ns - t0_ns) / 1e9), 3)
            st["wall_s"] = round((t1_ns - t0_ns) / 1e9, 3)
            return st
        return summarize_intervals(vals, ts)

    def fps_between_vars(v0, v1):
        if var_flips.get(v0) and var_flips.get(v1):
            f0, t0_ns = var_flips[v0][0][0], var_flips[v0][0][1]
            f1, t1_ns = var_flips[v1][0][0], var_flips[v1][0][1]
            return {"f0": f0, "f1": f1, "fps": round((f1 - f0) / max(1e-6, (t1_ns - t0_ns) / 1e9), 3),
                    "wall_s": round((t1_ns - t0_ns) / 1e9, 3)}
        return None

    moe_result = None
    hx_txt = ""
    hx_path = run_dir / "HEXCore.log"
    if hx_path.exists():
        hx_txt = hx_path.read_text(encoding="utf-8", errors="replace")
    marks = {}
    for line in hx_txt.splitlines():
        if "BENCH mark " in line:
            d = pl.parse_kv_line(line[line.index("BENCH mark "):])
            marks[d["tag"]] = (int(d["frame"]), int(d["windows"]), int(d["tick"]))

    mark_ext_phases = {}
    if all(t in marks for t in ("battle_start", "dense_start", "dense_end", "battle_end")):
        for ph, ta_name, tb_name in (("battle", "battle_start", "dense_start"),
                                     ("dense", "dense_start", "dense_end"),
                                     ("late", "dense_end", "battle_end")):
            fa, _, _ = marks[ta_name]
            fb, _, _ = marks[tb_name]
            if fa in f_time and fb in f_time and f_time[fb] > f_time[fa]:
                ta, tb = f_time[fa], f_time[fb]
                sub = [(dt, tsn) for _, dt, tsn in intervals if ta <= tsn < tb]
                st = summarize_intervals([x[0] for x in sub], [x[1] for x in sub], ta, tb)
                st["fps"] = round((fb - fa) / max(1e-6, (tb - ta) / 1e9), 3)
                st["wall_s"] = round((tb - ta) / 1e9, 3)
                st["f_start"] = fa
                st["f_end"] = fb
                mark_ext_phases[ph] = st

    moe_log = run_dir / "MOExperience.log"
    if moe_log.exists():
        rows = pl.parse_perf_rows(moe_log.read_text(encoding="utf-8", errors="replace"))
        if rows:
            moe_result = {"overall": pl.metrics(rows)}
            if all(t in marks for t in ("battle_start", "dense_start", "dense_end")):
                for phase in ("battle", "dense"):
                    a, lo_w, ta = marks[f"{phase}_start"]
                    b, hi_w, tb = marks[f"{phase}_end"]
                    lo, hi = lo_w + 1, hi_w
                    if 0 <= lo < hi <= len(rows):
                        st = pl.metrics(rows[lo:hi])
                        st["min_window_fps"] = min(pl.metrics([r])["fps"] for r in rows[lo:hi])
                        st["tps"] = round(1000 * (b - a) / max(1, (tb - ta) % (1 << 64)), 3)
                        st["window_range"] = [lo, hi]
                        moe_result[phase] = st
            else:
                t_min = f_time[sorted_frames[0]] if sorted_frames else 0
                t_max = f_time[sorted_frames[-1]] if sorted_frames else 0
                t_bounds = [x[2] for x in intervals]
                iv = [(x[2], x[1]) for x in intervals]
                bounds, fit_rmse_ms = align_moe_windows(rows, iv, t_min, t_max)
                moe_result["align_rmse_ms"] = fit_rmse_ms
                if bounds and marks is not None:
                    for ph, f_a, f_b in (("battle", 180, 560), ("dense", 560, 800)):
                        if f_a in f_time and f_b in f_time:
                            ta, tb = f_time[f_a], f_time[f_b]
                            sel_idx = [i for i in range(len(rows)) if ta <= (bounds[i] + bounds[i + 1]) // 2 < tb]
                            if sel_idx:
                                sel = [rows[i] for i in sel_idx]
                                st = pl.metrics(sel)
                                st["min_window_fps"] = min(pl.metrics([r])["fps"] for r in sel)
                                st["window_indices"] = [sel_idx[0], sel_idx[-1]]
                                moe_result[ph] = st

    dbg_path = run_dir / "debug.log"
    init_seeds = re.findall(r"Seed is ([0-9a-fA-F]+)", dbg_path.read_text(errors="replace")) if dbg_path.exists() else []
    syr_path = run_dir / "syringe.log"
    loaded_dlls = re.findall(r'Recognized DLL: "([^"]+)"', syr_path.read_text(errors="replace")) if syr_path.exists() else []

    hx_summary = None
    if hx_path.exists():
        hx_summary = {
            "fastblit_lines": [l.strip() for l in hx_txt.splitlines() if "FastBlit" in l][:6],
            "voxel_lines": [l.strip() for l in hx_txt.splitlines() if "VoxelRuns" in l][:6],
            "disabled": [l.strip() for l in hx_txt.splitlines() if "match disabled" in l][:5],
            "marks": [l.strip() for l in hx_txt.splitlines() if "BENCH mark " in l][:10],
            "spawn_sum_added": sum(int(m.group(1)) for m in re.finditer(r"BENCH spawn [^\n]*? added=(\d+)", hx_txt)),
            "deck_hashes": sorted(set(re.findall(r"BENCH deck frame=\d+ count=(\d+) hash=([0-9a-f]+)", hx_txt))),
            "combat_mode_line": next((l.strip() for l in hx_txt.splitlines() if "BENCH combatReference=" in l), None),
            "has_fail_or_crash": ("CRASH:" in hx_txt or "Exception handler fired" in hx_txt or " FAIL" in hx_txt),
            "debug_exception": (dbg_path.exists() and ("Exception handler fired" in dbg_path.read_text(errors="replace") or "C0000005" in dbg_path.read_text(errors="replace"))),
        }

    result = {
        "name": run_name, "mode": mode, "pure": mode == "pure", "scenario": map_filename,
        "sampling": poll_stats,
        "stop_reason": stop_reason, "wall_s": round(time.monotonic() - t0, 2),
        "loaded_dlls": loaded_dlls, "init_seeds": init_seeds, "injected_hashes": injected_hashes,
        "env_hex": {k: v for k, v in env.items() if k.startswith("HEX_")},
        "houses": houses, "snapshots": snaps,
        "phase_180_560": stats_for_range(180, 560),
        "phase_560_800": stats_for_range(560, 800),
        "phase_180_960": stats_for_range(180, 960),
        "mark_ext_phases": mark_ext_phases,
        "var_flips": var_flips,
        "phase_by_global": {
            "battle": fps_between_vars(30, 31),
            "dense": fps_between_vars(31, 32),
        },
        "moe": moe_result, "hx": hx_summary,
        "map_sha": hashlib.sha256((lab / map_filename).read_bytes()).hexdigest() if (lab / map_filename).exists() else None,
    }
    (run_dir / "pure_result.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
    (run_dir / "frame_times.json").write_text(json.dumps(sorted([(f, f_time[f]) for f in f_time])), encoding="utf-8")
    return result


def build_map_in_lab(name="mc_pure_dense.map", house_local="Guild3", house_enemy="Guild1"):
    base = Path(pl.DEFAULT_GAME / "spawnmap.ini").read_text(encoding="latin-1")
    info = build_dense_map(base, pl.DEFAULT_LAB / name, house_local=house_local, house_enemy=house_enemy)
    return name, info


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--calibrate", action="store_true")
    ap.add_argument("--build-map", action="store_true")
    ap.add_argument("--mode", default="pure", choices=["pure", "moe", "plugin"])
    ap.add_argument("--core-dir", default=None)
    ap.add_argument("--moee-dll", default=None)
    ap.add_argument("--scenario", default="mc_pure_dense.map")
    ap.add_argument("--name", default="pure-test")
    ap.add_argument("--end-frame", type=int, default=995)
    args = ap.parse_args()
    if args.build_map:
        nm, info = build_map_in_lab()
        print(nm, info)
    elif args.calibrate:
        base = Path(pl.DEFAULT_GAME / "spawnmap.ini").read_text(encoding="latin-1")
        cal_name = "mc_calibrate.map"
        build_calibration_map(base, pl.DEFAULT_LAB / cal_name, param_list=(10, 20, 100))
        r = run_pure_map("pure-calibrate", cal_name, timeout_s=120, target_end_frame=330,
                         watch_vars=[40, 41, 42], mode="pure")
        print(json.dumps({"stop_reason": r["stop_reason"], "loaded_dlls": r["loaded_dlls"],
                          "var_flips": r["var_flips"], "houses": r["houses"],
                          "snapshots": r["snapshots"]}, indent=2))
    else:
        r = run_pure_map(args.name, args.scenario, target_end_frame=args.end_frame,
                         mode=args.mode, core_dir=args.core_dir, moee_dll=args.moee_dll)
        print(json.dumps({k: r.get(k) for k in
                          ["stop_reason", "loaded_dlls", "phase_180_560", "phase_560_800", "phase_by_global", "snapshots", "init_seeds"]},
                         indent=2))
