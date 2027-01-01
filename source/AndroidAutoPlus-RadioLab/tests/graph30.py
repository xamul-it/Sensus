#!/usr/bin/env python3
"""src/graph30.c, the picture of an IHU 3.0, built for the PC and run against stand-ins for the unit's filters and display
(tests/graph30_test.c). Windows only: it uses the PC's own threads and events.  python tests/graph30.py"""
import os, subprocess, sys
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if os.name != "nt": print("ok    skipped: needs Windows"); sys.exit(0)
out = os.path.join(HERE, "build", "host"); os.makedirs(out, exist_ok=True)
exe = os.path.join(out, "graph30_test.exe")
T = os.path.join(HERE, "tests")
subprocess.check_call([sys.executable, "-m", "ziglang", "cc", "-target", "x86-windows-gnu", "-O1", "-w", "-I", os.path.join(T, "host30"), "-I", os.path.join(HERE, "core"),
                       "-DAPP_VERSION=\"test\"", os.path.join(T, "graph30_test.c"), "-o", exe])
sys.exit(subprocess.call([exe]))
