"""Build the Blood executable with the Windows icon. Bundle the verified runtime for offline startup."""
import ctypes as ct
from pathlib import Path
import hashlib
import re
import struct
import subprocess
import os
import shutil
import tempfile

ROOT = Path(__file__).resolve().parent


def embed_icon(exe):
    ico = (ROOT / "native" / "bloop.ico").read_bytes()
    count = struct.unpack_from("<H", ico, 4)[0]
    lib = ct.WinDLL("kernel32", use_last_error=True)
    begin, update, end = lib.BeginUpdateResourceW, lib.UpdateResourceW, lib.EndUpdateResourceW
    ptr = ct.c_void_p
    begin.argtypes = [ct.c_wchar_p, ct.c_int]
    begin.restype = ptr
    update.argtypes = [ptr, ptr, ptr, ct.c_ushort, ptr, ct.c_uint]
    end.argtypes = [ptr, ct.c_int]
    handle = begin(str(exe), False)
    if not handle:
        raise ct.WinError(ct.get_last_error())

    def put(kind, number, data):
        if not update(handle, kind, number, 0, data, len(data)):
            raise ct.WinError(ct.get_last_error())

    try:
        group = ico[:6]
        for index in range(count):
            entry = 6 + 16 * index
            size, offset = struct.unpack_from("<II", ico, entry + 8)
            put(3, index + 1, ico[offset:offset + size])
            group += ico[entry:entry + 12] + struct.pack("<H", index + 1)
        put(14, 101, group)
        manifest = (ROOT / "src/provision.blood").read_text(encoding="utf-8")
        files = re.findall(r'\("([\w.-]+)", "([a-f0-9]{64})"\)', manifest)
        if len(files) != 6:
            raise ValueError("Expected six pinned runtime files")
        for rid, (name, digest) in enumerate(files, 201):
            data = (ROOT / "runtime" / name).read_bytes()
            if hashlib.sha256(data).hexdigest() != digest:
                raise ValueError(f"Runtime hash mismatch for {name}")
            put(10, rid, data)
        put(10, 207, (ROOT / "runtime/.provisioned").read_bytes())
    except BaseException:
        end(handle, True)
        raise
    if not end(handle, False):
        raise ct.WinError(ct.get_last_error())


def validate(exe, stage):
    with exe.open("rb") as stream:
        stream.seek(0x3C)
        stream.seek(struct.unpack("<I", stream.read(4))[0] + 24 + 68)
        if stream.read(2) != b"\x02\x00":
            raise RuntimeError("Expected Windows GUI subsystem")
    if ct.windll.shell32.ExtractIconExW(str(exe), -1, None, None, 0) != 1:
        raise RuntimeError("Missing Bloop icon")
    profile = stage / "profile"
    profile.mkdir()
    env = dict(os.environ, LOCALAPPDATA=str(profile), TEMP=str(stage), TMP=str(stage))
    def probe():
        check = subprocess.run([str(exe), "--probe"], cwd=stage, env=env, timeout=60,
                               capture_output=True, check=True)
        if b"verify_ok=true all 6 files sha256 verified" not in check.stdout:
            raise RuntimeError("Runtime probe failed")
    probe()
    dll = profile / "Bloop/Blood-v1/runtime/swscale-10.dll"
    expected = hashlib.sha256(dll.read_bytes()).digest()
    dll.unlink()
    probe()
    if hashlib.sha256(dll.read_bytes()).digest() != expected:
        raise RuntimeError("Missing DLL repair failed")
    dll.write_bytes(b"repair test")
    probe()
    if hashlib.sha256(dll.read_bytes()).digest() != expected:
        raise RuntimeError("Runtime repair failed")


def migrate_startup(target):
    import winreg
    legacy = f'"{target}"'
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER,
                            r"Software\Microsoft\Windows\CurrentVersion\Run", 0,
                            winreg.KEY_QUERY_VALUE | winreg.KEY_SET_VALUE) as key:
            command, kind = winreg.QueryValueEx(key, "Bloop")
            if kind == winreg.REG_SZ and command.casefold() == legacy.casefold():
                winreg.SetValueEx(key, "Bloop", 0, kind, legacy + " --tray")
    except FileNotFoundError:
        pass


def publish(exe):
    target = Path.home() / "Desktop/bloop.exe"
    if any(p.is_symlink() or getattr(p, "is_junction", lambda: False)()
           for p in (target.parent, target)):
        raise RuntimeError("Refusing redirected Desktop or executable")
    kernel = ct.WinDLL("kernel32", use_last_error=True)
    kernel.CreateMutexW.restype = ct.c_void_p
    kernel.CloseHandle.argtypes = [ct.c_void_p]
    guard = kernel.CreateMutexW(None, False, "BloopSingleInstance")
    if not guard:
        raise ct.WinError(ct.get_last_error())
    try:
        if ct.get_last_error() == 183:
            raise RuntimeError("Finish recording and quit Bloop from the tray before updating.")
        digest = hashlib.sha256(exe.read_bytes()).digest()
        with tempfile.NamedTemporaryFile(dir=target.parent, prefix=".bloop-", delete=False) as fp:
            pending = Path(fp.name)
        try:
            shutil.copyfile(exe, pending)
            if hashlib.sha256(pending.read_bytes()).digest() != digest:
                raise RuntimeError("Staged copy mismatch")
            os.replace(pending, target)
        finally:
            pending.unlink(missing_ok=True)
        migrate_startup(target)
        print(target, digest.hex())
    finally:
        kernel.CloseHandle(guard)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(dir=os.getenv("BLOOP_BUILD_TEMP") or (r"S:\artifacts\_scratch" if Path(r"S:\artifacts\_scratch").is_dir() else None), prefix="bloop-build-") as tmp:
        stage = Path(tmp)
        output = stage / "bloop.exe"
        env = dict(os.environ, TEMP=tmp, TMP=tmp, TMPDIR=tmp)
        subprocess.run(["blood", "build", "-o", str(output)], cwd=ROOT, env=env, check=True)
        embed_icon(output)
        validate(output, stage)
        publish(output)
