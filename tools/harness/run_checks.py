#!/usr/bin/env python3
"""Single CI entrypoint: runs lint_repo, check_hijacks, and harness unit tests."""
from __future__ import annotations

import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent


def main() -> int:
    steps = [
        ("lint_repo", [sys.executable, str(HERE / "lint_repo.py")]),
        ("check_hijacks", [sys.executable, str(HERE / "check_hijacks.py"), "--no-write"]),
        ("test_harness", [sys.executable, "-m", "unittest", "discover", "-s", str(HERE), "-p", "test_*.py", "-v"]),
    ]
    failed = []
    for name, cmd in steps:
        print(f"=== [{name}] ===")
        res = subprocess.run(cmd)
        if res.returncode != 0:
            failed.append(name)
    if failed:
        print(f"[run_checks] FAILED: {', '.join(failed)}")
        return 1
    print("[run_checks] ALL CHECKS PASSED")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
