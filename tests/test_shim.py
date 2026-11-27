"""Checks the shim and wallbugfix against a GMod dev-branch server install and TF2's Rubikon.

Set SERVER to the server directory and RUBIKON to vphysics_rubikon.so; the
tests are skipped when either is unset.

Library loads run in a fresh interpreter, because a library loaded into this
process cannot be unloaded and each case needs a clean global scope.
"""

import os
import re
import shutil
import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
SERVER = Path(os.environ.get("SERVER", "/nonexistent"))
SERVER_BIN = SERVER / "bin/linux64"
RUBIKON = Path(os.environ.get("RUBIKON", "/nonexistent"))


def glibc_needed(path):
    dump = subprocess.run(["objdump", "-T", path], capture_output=True, text=True, check=True).stdout
    return max(tuple(map(int, v.split("."))) for v in re.findall(r"GLIBC_([0-9.]+)", dump))


@unittest.skipUnless((SERVER_BIN / "libtier0_srv.so").is_file() and RUBIKON.is_file(),
                     "set SERVER to a GMod dev-branch server and RUBIKON to vphysics_rubikon.so")
class ShimTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = Path(tempfile.mkdtemp())
        shutil.copy(BUILD / "vphysics_srv.so", cls.dir / "vphysics_srv.so")
        shutil.copy(RUBIKON, cls.dir / "vphysics_rubikon.so")
        for lib in ("libtier0", "libvstdlib"):
            (cls.dir / f"{lib}.so").symlink_to(SERVER_BIN / f"{lib}_srv.so")

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir)

    def run_python(self, code):
        env = dict(os.environ, LD_LIBRARY_PATH=f"{self.dir}:{SERVER_BIN}")
        return subprocess.run([sys.executable, "-I", "-c", textwrap.dedent(code)],
                              env=env, capture_output=True, text=True, timeout=60)

    def test_needs_no_newer_glibc_than_the_server(self):
        server_glibc = glibc_needed(SERVER / "srcds_linux64")
        for built in ("vphysics_srv.so", "gmsv_wallbugfix_linux64.dll"):
            self.assertLessEqual(glibc_needed(BUILD / built), server_glibc, built)

    def test_shim_depends_on_libc_only(self):
        # Promoting the shim RTLD_GLOBAL promotes its dependencies; a global
        # libstdc++ breaks std::call_once in Rubikon's threads (see shim.cpp).
        dynamic = subprocess.run(["readelf", "-d", BUILD / "vphysics_srv.so"],
                                 capture_output=True, text=True, check=True).stdout
        self.assertEqual(set(re.findall(r"\[(.+?)\]", dynamic)) - {"vphysics_srv.so"}, {"libc.so.6"})

    def test_rubikon_alone_fails_on_the_open_wrappers(self):
        result = self.run_python(f"import ctypes; ctypes.CDLL({str(self.dir / 'vphysics_rubikon.so')!r})")
        self.assertRegex(result.stderr, r"undefined symbol: __wrap_(fopen|open)")

    def test_creates_every_interface_the_engine_asks_for(self):
        result = self.run_python(f"""
            import ctypes
            shim = ctypes.CDLL({str(self.dir / 'vphysics_srv.so')!r}, mode=ctypes.RTLD_LOCAL)
            create = shim.CreateInterface
            create.restype = ctypes.c_void_p
            create.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_int)]
            for name in [b"VPhysics031", b"VPhysicsCollision007", b"VPhysicsSurfaceProps001", b"NoSuch000"]:
                rc = ctypes.c_int(-1)
                print(name.decode(), bool(create(name, ctypes.byref(rc))), rc.value)
        """)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("VPhysics031 True 0", result.stdout)
        self.assertIn("VPhysicsCollision007 True 0", result.stdout)
        self.assertIn("VPhysicsSurfaceProps001 True 0", result.stdout)
        self.assertIn("NoSuch000 False 1", result.stdout)

    def test_wallbugfix_signature_matches_this_server_build_once(self):
        source = (ROOT / "src/wallbugfix.cpp").read_text()
        body = re.search(r"kSignature\[\] = \{(.*?)\};", source, re.S).group(1)
        signature = bytes(int(b, 16) for b in re.findall(r"0x([0-9a-f]{2})", body))
        server = (SERVER / "garrysmod/bin/linux64/server_srv.so").read_bytes()
        self.assertEqual(server.count(signature), 1, "dev update moved ClipVelocity; refresh kSignature")


if __name__ == "__main__":
    unittest.main(verbosity=2)
