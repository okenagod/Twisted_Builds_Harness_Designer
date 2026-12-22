#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Rerun every ctest test with QtTest writing its output to a file, and print the output of
the failing ones. For CI runners where ctest shows nothing under a failed test (Windows).

Usage: ci_test_output.py <ctest preset> [output folder]

Each test's command, working directory and ENVIRONMENT come from
`ctest --show-only=json-v1`, so this does not depend on where the build puts the test
programs. Qt's bin folder ($QT_ROOT_DIR/bin) is put first on PATH so the Qt DLLs are found.
Exits 1 if ctest lists no tests or a test program is missing; otherwise 0 (the test step
has already failed the job).
"""
import json
import os
import subprocess
import sys


def main() -> int:
    preset = sys.argv[1] if len(sys.argv) > 1 else "release"
    out_dir = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else "test-output")
    os.makedirs(out_dir, exist_ok=True)
    listing = subprocess.run(["ctest", "--preset", preset, "--show-only=json-v1"],
                             capture_output=True, text=True)
    if listing.returncode != 0:
        print(f"ERROR: ctest --show-only failed ({listing.returncode}):\n{listing.stderr}")
        return 1
    tests = json.loads(listing.stdout).get("tests", [])
    if not tests:
        print("ERROR: ctest lists no tests: nothing to rerun.")
        return 1

    base_env = dict(os.environ)
    qt_root = base_env.get("QT_ROOT_DIR")
    if qt_root:
        base_env["PATH"] = os.path.join(qt_root, "bin") + os.pathsep + base_env.get("PATH", "")

    missing = 0
    failed = []
    for test in tests:
        name = test["name"]
        command = test.get("command") or []
        props = {p["name"]: p["value"] for p in test.get("properties", [])}
        if not command or not os.path.exists(command[0]):
            print(f"== {name}: MISSING program {command[:1]}")
            missing += 1
            continue
        env = dict(base_env)
        for item in props.get("ENVIRONMENT", []):
            key, _, value = item.partition("=")
            env[key] = value
        log = os.path.join(out_dir, f"{name}.txt")
        console = os.path.join(out_dir, f"{name}-console.txt")
        with open(console, "w", encoding="utf-8", errors="replace") as stream:
            code = subprocess.run(command + ["-o", f"{log},txt", "-o", "-,txt"],
                                  cwd=props.get("WORKING_DIRECTORY"), env=env,
                                  stdout=stream, stderr=subprocess.STDOUT).returncode
        print(f"== {name}: exit {code} (0x{code & 0xFFFFFFFF:08X})")
        if code != 0:
            failed.append((name, log, console))

    for name, log, console in failed:
        for title, path in ((name, log), (f"{name} (console)", console)):
            print(f"---- {title} ----")
            try:
                with open(path, encoding="utf-8", errors="replace") as f:
                    print(f.read())
            except OSError as e:
                print(f"(no file: {e})")
    print(f"{len(tests)} tests rerun, {len(failed)} failed, {missing} missing; output in {out_dir}")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
