#!/usr/bin/env python3
"""Unit tests for incremental selection logic in tools/runtime_compile.py."""

import json
import os
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import runtime_compile as rc  # noqa: E402


def write_file(path: Path, content: str):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(content, encoding="utf-8")


def main() -> int:
    with tempfile.TemporaryDirectory(prefix="hex_inc_test_") as tmp:
        base = Path(tmp)
        obj_dir = base / "obj"
        deps_dir = obj_dir / "deps"
        obj_dir.mkdir(parents=True)
        deps_dir.mkdir(parents=True)

        # Two sources: a.cpp depends on common.h + a_only.inc; b.cpp depends on common.h only.
        a_src = base / "a.cpp"
        b_src = base / "b.cpp"
        common_h = base / "common.h"
        a_inc = base / "a_only.inc"
        for p, c in [(a_src, "int a;"), (b_src, "int b;"), (common_h, "// common"), (a_inc, "// incA")]:
            write_file(p, c)

        sources = [("a.cpp", str(a_src), "a.obj"), ("b.cpp", str(b_src), "b.obj")]
        for _, _, obj_name in sources:
            write_file(obj_dir / obj_name, "objbytes")
        for _, _, obj_name in sources:
            write_file(deps_dir / (Path(obj_name).stem + ".deps.json"), "{}")

        deps = {}
        for _, src_abs, _ in sources:
            deps[rc.norm_key(src_abs)] = [
                rc.norm_key(src_abs), rc.norm_key(common_h),
            ]
        deps[rc.norm_key(str(a_src))].append(rc.norm_key(a_inc))

        meta = {k: rc.stat_meta(k) for deps_list in deps.values() for k in deps_list}
        cur_meta = rc.collect_current_meta(deps, [s[1] for s in sources])

        # 1. No changes -> nothing dirty
        dirty = rc.select_dirty_sources(sources, str(obj_dir), str(deps_dir), deps, meta, cur_meta)
        assert dirty == [], f"expected clean, got {dirty}"

        # 2. a_only.inc touched/changed -> only a.cpp dirty (per-TU precision)
        cur2 = dict(cur_meta)
        cur2[rc.norm_key(a_inc)] = [cur_meta[rc.norm_key(a_inc)][0] + 100, cur_meta[rc.norm_key(a_inc)][1] + 1]
        dirty = rc.select_dirty_sources(sources, str(obj_dir), str(deps_dir), deps, meta, cur2)
        assert len(dirty) == 1 and dirty[0][1] == "a.cpp" and dirty[0][4] == "dep-changed"
        assert dirty[0][5] == rc.norm_key(a_inc)

        # 3. mtime rewound (zip extraction with OLD timestamp) still detected
        cur3 = dict(cur_meta)
        cur3[rc.norm_key(a_inc)] = [cur_meta[rc.norm_key(a_inc)][0] - 10_000_000, cur_meta[rc.norm_key(a_inc)][1] + 2]
        dirty = rc.select_dirty_sources(sources, str(obj_dir), str(deps_dir), deps, meta, cur3)
        assert len(dirty) == 1 and dirty[0][1] == "a.cpp"

        # 4. Same size but mtime_ns changed (touch -d) -> detected
        cur4 = dict(cur_meta)
        cur4[rc.norm_key(common_h)] = [cur_meta[rc.norm_key(common_h)][0] - 5, cur_meta[rc.norm_key(common_h)][1]]
        dirty = rc.select_dirty_sources(sources, str(obj_dir), str(deps_dir), deps, meta, cur4)
        assert len(dirty) == 2  # common.h used by both

        # 5. Dependency deleted -> dirty with dep-missing
        cur5 = dict(cur_meta)
        cur5[rc.norm_key(a_inc)] = None
        dirty = rc.select_dirty_sources(sources, str(obj_dir), str(deps_dir), deps, meta, cur5)
        assert len(dirty) == 1 and dirty[0][4] == "dep-missing"

        # 6. Metadata key omitted (self-heal after mid-build modification) -> dirty
        meta6 = {k: v for k, v in meta.items() if k != rc.norm_key(a_inc)}
        dirty = rc.select_dirty_sources(sources, str(obj_dir), str(deps_dir), deps, meta6, cur_meta)
        assert len(dirty) == 1 and dirty[0][1] == "a.cpp"

        # 7. Missing obj / missing deps.json / missing dep record
        (obj_dir / "b.obj").unlink()
        dirty = rc.select_dirty_sources(sources, str(obj_dir), str(deps_dir), deps, meta, cur_meta)
        assert len(dirty) == 1 and dirty[0][1] == "b.cpp" and dirty[0][4] == "obj-missing"
        write_file(obj_dir / "b.obj", "objbytes")

        (deps_dir / "a.deps.json").unlink()
        dirty = rc.select_dirty_sources(sources, str(obj_dir), str(deps_dir), deps, meta, cur_meta)
        assert len(dirty) == 1 and dirty[0][4] == "dep-json-missing"
        write_file(deps_dir / "a.deps.json", "{}")

        deps_no_b = {k: v for k, v in deps.items() if k != rc.norm_key(str(b_src))}
        dirty = rc.select_dirty_sources(sources, str(obj_dir), str(deps_dir), deps_no_b, meta, cur_meta)
        assert len(dirty) == 1 and dirty[0][4] == "no-dep-record"

        # 8. priority_key puts heavy TUs first and preserves relative order of others
        mixed = [
            (0, r"src\small1.cpp"),
            (1, r"..\..\src\hex\starfall\HexRuntime.cpp"),
            (2, r"src\small2.cpp"),
            (3, r"src\Starfall.cpp"),
            (4, r"src\ResearchUI.cpp"),
        ]
        ordered = [x[1] for x in sorted(mixed, key=rc.priority_key)]
        assert ordered == [mixed[1][1], mixed[3][1], mixed[4][1], mixed[0][1], mixed[2][1]], ordered

        # 9. read_deps_json parses BOM + Source + Includes, deduplicated & normalized
        dj = deps_dir / "sample.deps.json"
        raw = {"Version": "1.2", "Data": [{"Source": "D:\\X\\Main.CPP",
                                          "Includes": ["d:\\x\\main.cpp", "D:\\Y\\H.H"]}]}
        dj.write_bytes(b"\xef\xbb\xbf" + json.dumps(raw).encode("utf-8"))
        dep_keys, src_k = rc.read_deps_json(dj, "fallback.cpp")
        assert src_k == rc.norm_key("D:\\X\\Main.CPP")
        assert src_k in dep_keys and rc.norm_key("D:\\Y\\H.H") in dep_keys
        assert len(dep_keys) == 2  # duplicate Source inside Includes removed

    print("PASS test_runtime_inc (9 cases)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
