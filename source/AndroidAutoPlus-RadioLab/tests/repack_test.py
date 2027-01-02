#!/usr/bin/env python3
"""src/repack.c on a PC: the zip it makes of an app folder, read back with Python's zipfile.
Needs a C compiler: CC (default: cc). Says nothing about what QtArbiter does with the zip."""
import os, shlex, subprocess, sys, tempfile, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "ihu"))
import manifest  # noqa: E402

MAIN = '''#include "../src/repack.c"
int main(int c, char **v)
{
  static wchar_t app[300], out[300];
  for (int i = 0; v[1][i]; i++) app[i] = v[1][i];
  for (int i = 0; v[2][i]; i++) out[i] = v[2][i];
  unsigned version = 0;
  return !repack_build(app, out, atoi(v[3]), &version);
}
'''

with tempfile.TemporaryDirectory() as tmp:
    app = os.path.join(tmp, "app")
    os.makedirs(os.path.join(app, "qml", "icons"))
    files = {"AAProdigy.exe": os.urandom(100001), "qml/main.qml": b"Item {}\n", "qml/icons/a.png": os.urandom(40000), "empty.txt": b""}
    for name, data in files.items():
        open(os.path.join(app, name), "wb").write(data)
    ini = os.path.join(app, "ManifestFile.ini")
    conf = dict(manifest.read_conf(os.path.join(HERE, "..", "app.conf")), Category="2", Version="59")
    manifest.write_manifest(conf, ini)
    before = open(ini, "rb").read()
    main = os.path.join(HERE, "_repack_main.c")
    exe = os.path.join(tmp, "repack")
    try:
        open(main, "w").write(MAIN)
        subprocess.check_call(shlex.split(os.environ.get("CC", "cc")) + ["-DREPACK_HOST", "-include", "stdarg.h", "-I", os.path.join(HERE, "..", "src"), "-I", HERE, "-o", exe, main])
    finally:
        if os.path.exists(main):
            os.remove(main)
    out = os.path.join(tmp, "out.zip")
    subprocess.check_call([exe, app + "/", out, "3"])
    with zipfile.ZipFile(out) as z:
        assert z.testzip() is None, "a CRC is wrong"
        assert sorted(z.namelist()) == sorted(list(files) + ["ManifestFile.ini"]), z.namelist()
        for name, data in files.items():
            assert z.read(name) == data, name
        new, old = z.read("ManifestFile.ini").decode("utf-16").splitlines(), before.decode("utf-16").splitlines()
    changed = [(a, b) for a, b in zip(old, new) if a != b]
    assert len(new) == len(old) and len(changed) == 2, changed
    assert any("ApplicationCategory" in b and b.endswith("= 3") for _, b in changed), changed
    assert any("ApplicationVersion" in b and b.endswith("= 60") for _, b in changed), changed
    assert open(ini, "rb").read() == before, "the installed manifest was written to"
    assert subprocess.call([exe, app + "/", out, "7"], stdout=subprocess.DEVNULL) != 0
print("PASS repack: files and CRCs, category and version in the copy only")
