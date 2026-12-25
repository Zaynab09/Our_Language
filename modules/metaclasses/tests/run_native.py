"""Compile and run all standalone CTest suites directly, without CMake/Docker.

Use GCC or Clang; on Windows the installed Windhawk Clang is also supported.
The shared runtime is intentionally replaced by fixtures, as in the 19
default CTest suites. This does not execute optional real runtime tests.
"""
from pathlib import Path
import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
TARGETS = {
    "zyron_metaclasses_tests": (
        "case", ["tests/test_metaclasses.c", "src/diagnostic.c",
                 "src/type_protocol.c", "src/class_factory.c", "src/value_diagnostic.c"]),
    "zyron_fault_tests": (
        "fault_case", ["tests/test_fault.c", "tests/fixtures/mock_runtime.c",
                       "src/fault.c", "src/diagnostic.c", "src/value_diagnostic.c"]),
    "zyron_type_adapter_tests": (
        "type_case", ["tests/test_type_adapter.c", "tests/fixtures/mock_type.c",
                      "src/type_protocol.c", "src/type_adapter.c",
                      "src/diagnostic.c", "src/value_diagnostic.c"]),
    "zyron_umed_adapter_tests": (
        "umed_case", ["tests/test_umed_adapter.c", "tests/fixtures/mock_classes.c",
                      "tests/fixtures/mock_runtime.c", "src/umed_adapter.c",
                      "src/class_factory.c", "src/type_protocol.c", "src/diagnostic.c"]),
}


def find_compiler():
    for name in ("gcc", "clang", "cc"):
        found = shutil.which(name)
        if found:
            return found
    if os.name == "nt":
        bundled = Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "Windhawk/Compiler/bin/clang++.exe"
        if bundled.is_file():
            return str(bundled)
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", help="Path or name of GCC/Clang")
    parser.add_argument("--target", help="Optional Clang target triple")
    parser.add_argument("--release", action="store_true", help="Compile with -O2 instead of -O0 -g")
    parser.add_argument("--werror", action="store_true", help="Treat compiler warnings as errors")
    args = parser.parse_args()
    compiler = args.cc or find_compiler()
    if not compiler:
        parser.error("No GCC/Clang found; set --cc to a C17-capable compiler")
    cmd = [compiler]
    if Path(compiler).name.lower() in ("clang++", "clang++.exe"):
        cmd.append("--driver-mode=gcc")
    target = args.target
    if not target and os.name == "nt" and "windhawk" in compiler.lower():
        target = "x86_64-w64-windows-gnu"
    if target:
        cmd.append("--target=" + target)
    cmd.extend(["-std=c17", "-Wall", "-Wextra", "-Wpedantic"])
    cmd.extend(["-O2"] if args.release else ["-O0", "-g"])
    if args.werror:
        cmd.append("-Werror")
    cmd.extend(["-I", "include", "-I", "tests/fixtures"])
    cmake = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    cases = []
    for executable, (group, _) in TARGETS.items():
        match = re.search(r"foreach\(" + group + r" ([^)]+)\)", cmake)
        if not match:
            raise RuntimeError(f"Missing CTest registration group: {group}")
        cases.extend((executable, case) for case in match.group(1).split())
    names = [case for _, case in cases]
    if not cases or len(names) != len(set(names)):
        raise RuntimeError("Invalid or duplicate test registrations")
    suffix = ".exe" if os.name == "nt" else ""
    print(f"Compiler: {compiler}", flush=True)
    print("Mode: " + ("Release (-O2)" if args.release else "Debug (-O0)"), flush=True)
    with tempfile.TemporaryDirectory(prefix="zyron-native-") as temp:
        build = Path(temp)
        for executable, (_, sources) in TARGETS.items():
            print(f"Building {executable}", flush=True)
            result = subprocess.run(cmd + sources + ["-o", str(build / (executable + suffix))],
                                    cwd=ROOT, check=False)
            if result.returncode != 0:
                print("Build failed; tests were not run.", file=sys.stderr)
                return 1
        passed = 0
        for i, (executable, case) in enumerate(cases, 1):
            result = subprocess.run([str(build / (executable + suffix)), case], cwd=ROOT,
                                    capture_output=True, text=True, errors="replace", check=False)
            print(f"{i:02}/{len(cases)} metaclasses.{case}: "
                  + ("PASS" if result.returncode == 0 else "FAIL"), flush=True)
            if result.returncode != 0:
                print(result.stdout, result.stderr, sep="", end="", flush=True)
            passed += result.returncode == 0
        print(f"RESULT: {passed}/{len(cases)} passed", flush=True)
    return 0 if passed == len(cases) else 1


if __name__ == "__main__":
    raise SystemExit(main())
