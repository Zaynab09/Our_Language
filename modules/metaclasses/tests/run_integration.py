"""Run real class, Value, GC and call-frame tests without CMake or Docker.

Pass separate checkouts or extracted branch archives. The script neither
modifies dependencies nor fetches or merges branches. No fixtures are linked.
"""
from pathlib import Path
import argparse
import os
import subprocess
import tempfile

from run_native import ROOT, find_compiler


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--classes", type=Path, required=True,
                        help="Umed checkout containing shared Value and GC")
    parser.add_argument("--functions", type=Path, required=True,
                        help="Behruz checkout containing frame.h and frame.c")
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
