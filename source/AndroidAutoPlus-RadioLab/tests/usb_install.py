#!/usr/bin/env python3
"""Installs build/car/*.vbf from a make-believe USB stick with Homebrew's own service (its build for the PC), next to this project.
  python tests/usb_install.py [folder of SPAppstore]"""
import glob
import os
import shutil
import sys
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STORE = os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.join(os.path.dirname(HERE), "SPAppstore")
sys.argv[1:] = ["usb"]
sys.path.insert(0, os.path.join(STORE, "tests"))
import harness as H  # noqa: E402
H.WORK = os.path.join(HERE, "build", "usb-install")
shutil.rmtree(H.WORK, ignore_errors=True); os.makedirs(H.WORK)
import part_usb as U  # noqa: E402
from part_arbiter import Arbiter  # noqa: E402

VERSION, = [int(x.split("=")[1].split(";")[0]) for x in open(os.path.join(HERE, "app.conf"), encoding="utf-8") if x.split("=")[0].strip() == "Version"]
mine, = glob.glob(os.path.join(HERE, "build", "car", "*.vbf"))
certs = os.path.join(H.WORK, "certs"); H.make_certs(certs)
for live in (False, True):
    tag = "while the unit runs: " if live else "at the next start: "
    root, _ = H.make_unit("unit-live" if live else "unit", certs)
    arb = Arbiter(root) if live else None
    svc = H.start_service(root)
    try:
        H.state()
        stick = os.path.join(root, "UH1"); os.makedirs(stick)
        shutil.copy(mine, stick); name = os.path.basename(mine)
        f = U.entry(U.look(), name)
        H.check(tag + "listed as Android Auto+, 0x000000DA, new", (f["name"], f["id"], f["state"], f["versionCode"]) == ("Android Auto+", "0x000000DA", "available", VERSION), f)
        s = U.install(name)
        app = os.path.join(root, "HDD3", "Qt", "0x000000DA", "app")
        H.check(tag + "installed without an error", s["job"]["error"] == "" and s["job"]["live"] == live, s["job"])
        H.check(tag + "every file as it was built", H.tree_hash(app) == H.tree_hash(os.path.join(HERE, "build", "pkg")))
        H.check(tag + "and listed among the installed apps", [i["name"] for i in s["installed"]] == ["Android Auto+"], s["installed"])
    finally:
        svc.terminate(); svc.wait()
sys.exit(0 if all(H.results) else "FAILED")
