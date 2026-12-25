"""Run real class, Value, GC and call-frame tests without CMake or Docker.

Pass separate checkouts or extracted branch archives. The script neither
modifies dependencies nor fetches or merges branches. No fixtures are linked.
"""
from pathlib import Path
import argparse
import os
import re
import subprocess
import tempfile

from run_native import ROOT, find_compiler


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--classes", type=Path, required=True,
                        help="Umed checkout containing shared Value and GC")
    parser.add_argument("--functions", type=Path, required=True,
                        help="Behruz checkout containing frame.h and frame.c")
    parser.add_argument("--async", dest="async_root", type=Path,
                        help="Shohrux checkout with prototypes/async and runtime_roots")
    parser.add_argument("--cc")
    parser.add_argument("--target")
    parser.add_argument("--release", action="store_true")
    args = parser.parse_args()
    classes, functions = args.classes.resolve(), args.functions.resolve()
    class_api = classes / "prototypes/classes"
    frame = functions / "src/vm/frame.c"
    for dependency in (class_api / "classes.c", class_api / "classes.h",
                       classes / "include/zyron/value.h", classes / "include/zyron/type.h",
                       classes / "include/memory/gc.h", functions / "include/zyron/frame.h", frame):
        if not dependency.is_file():
            parser.error(f"Missing real dependency: {dependency}")
    memory = sorted((classes / "src/memory").glob("*.c"))
    runtime = sorted((classes / "src/runtime").glob("*.c"))
    collections = sorted((classes / "src/collections").glob("*.c"))
    if not memory or not runtime or not collections:
        parser.error("Classes checkout must contain the genuine memory, Value and collection sources")
    compiler = args.cc or find_compiler()
    if not compiler:
        parser.error("No C17 GCC/Clang compiler found")
    cmd = [compiler]
    if Path(compiler).name.lower() in ("clang++", "clang++.exe"):
        cmd.append("--driver-mode=gcc")
    target = args.target
    if not target and os.name == "nt" and "windhawk" in compiler.lower():
        target = "x86_64-w64-windows-gnu"
    if target:
        cmd.append("--target=" + target)
    cmd += ["-std=c17", "-Wall", "-Wextra", "-Wpedantic", "-Werror"]
    cmd += ["-O2"] if args.release else ["-O0", "-g"]
    cmd += ["-I", str(ROOT / "include"), "-I", str(classes / "include"),
            "-I", str(class_api), "-I", str(functions / "include")]
    diag = ["src/diagnostic.c", "src/value_diagnostic.c"]
    groups = [
        ("classes", ["-DZYRON_REAL_UMED_TEST=1", "tests/test_umed_adapter.c",
                     "src/umed_adapter.c", "src/class_factory.c", "src/type_protocol.c",
                     "src/diagnostic.c", class_api / "classes.c", *memory],
         ["umed_plain", "umed_hooks", "umed_rollback", "umed_foreign",
          "umed_metaclass_compatibility", "umed_status"]),
        ("types", ["tests/test_type_adapter.c", "src/type_protocol.c", "src/type_adapter.c",
                   *diag, *memory, *runtime, *collections],
         ["type_bridge", "implicit_conversion", "literal_conversion"]),
        ("fault_frames", ["-DZYRON_REAL_CLASS_FAULT_TEST=1", "tests/test_runtime_integration.c",
                          "src/fault.c", "src/umed_adapter.c", "src/class_factory.c", "src/type_protocol.c", *diag,
                          class_api / "classes.c", frame, *memory, *runtime, *collections],
         ["real_value_faults", "real_trigger_unwind", "real_oom", "real_hook_fault_rollback"]),
    ]
    if args.async_root:
        async_root = args.async_root.resolve()
        async_api = async_root / "prototypes/async"
        roots = async_root / "prototypes/memory/runtime_roots.c"
        suspend = functions / "src/vm/suspend.c"
        for dependency in (async_api / "async.h", async_api / "async_frame.h",
                           async_api / "async.c", async_api / "async_frame.c", roots, suspend):
            if not dependency.is_file():
                parser.error(f"Missing real async dependency: {dependency}")
        cmd += ["-I", str(async_api), "-I", str(roots.parent)]
        scheduler = [async_api / "async.c", async_api / "async_frame.c", roots,
                     frame, suspend, *memory, *runtime, *collections]
        # Upstream c722ad8 has no newline at the end of async_frame.c.
        # Keep all other warnings fatal, without editing the dependency.
        async_flags = ["-Wno-error=newline-eof"] if "clang" in Path(compiler).name.lower() else []
        registration = re.search(r"foreach\(async_case ([^)]+)\)", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"))
        if not registration:
            parser.error("Missing async CTest registration")
        groups += [
            ("async_rescue", [*async_flags, "tests/test_async_rescue.c", "src/async_rescue.c",
                              "src/fault.c", *diag, *scheduler],
             registration.group(1).split()),
            ("shohrux_scheduler", [async_api / "async.c", async_api / "test_async.c"], ["shohrux_scheduler"]),
            ("shohrux_frames", [*async_flags, async_api / "test_async_frame.c", *scheduler], ["shohrux_frames"]),
            ("shohrux_fault", [*async_flags, async_api / "test_async_fault.c", "src/fault.c", *diag, *scheduler], ["shohrux_fault"]),
            ("shohrux_stress", [*async_flags, async_api / "test_stress.c", *scheduler], ["shohrux_stress"]),
        ]
    print(f"Compiler: {compiler}; {'Release' if args.release else 'Debug'}", flush=True)
    total = sum(len(tests) for _, _, tests in groups)
    passed = 0
    with tempfile.TemporaryDirectory(prefix="zyron-real-") as directory:
        for name, sources, tests in groups:
            output = Path(directory) / (name + (".exe" if os.name == "nt" else ""))
            print(f"Building real {name}", flush=True)
            build = subprocess.run(cmd + [str(s) for s in sources] + ["-o", str(output), "-lm"], cwd=ROOT)
            if build.returncode:
                return 1
            for test in tests:
                result = subprocess.run([str(output), test], cwd=ROOT)
                print(f"{test}: {'PASS' if result.returncode == 0 else 'FAIL'}", flush=True)
                passed += result.returncode == 0
    print(f"REAL RESULT: {passed}/{total} passed", flush=True)
    return 0 if passed == total else 1


if __name__ == "__main__":
    raise SystemExit(main())
