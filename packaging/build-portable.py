"""Build the Bloop executable with icon, version info and offline runtime resources."""
import argparse
import ctypes as ct
from pathlib import Path
import hashlib
import os
import re
import shutil
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
PACKAGING = Path(__file__).resolve().parent
ISS = PACKAGING / "bloop.iss"
DEVELOPER = "nathwn12"
NOTICE_RESOURCES = (
    (208, "LICENSE", "LICENSE.txt"),
    (209, "BLOOD-LICENSE.txt", "BLOOD-LICENSE.txt"),
    (210, "assets/fonts/Cinzel-OFL.txt", "Cinzel-OFL.txt"),
    (211, "runtime/LICENSE.txt", "FFmpeg-LGPLv3.txt"),
    (212, "GPLv3.txt", "GPLv3.txt"),
    (213, "FFmpeg-NOTICE.md", "FFmpeg-NOTICE.md"),
)


def _wstr(s):
    return (s + "\0").encode("utf-16-le")


def _vs_block(key, wtype, value=b"", children=b""):
    vlen = (len(value) // 2) if wtype == 1 else len(value)
    head = struct.pack("<HHH", 0, vlen, wtype) + _wstr(key)
    head += b"\0" * ((-len(head)) % 4)
    body = head + value + children
    body += b"\0" * ((-len(body)) % 4)
    return struct.pack("<H", len(body)) + body[2:]


def make_version_info(version):
    fixed = struct.pack(
        "<13I", 0xFEEF04BD, 0x00010000,
        (version[0] << 16) | version[1], (version[2] << 16) | version[3],
        (version[0] << 16) | version[1], (version[2] << 16) | version[3],
        0x3F, 0, 0x00040004, 1, 0, 0, 0,
    )
    strings = {
        "CompanyName": DEVELOPER,
        "FileDescription": "Bloop - continuous replay, recording and screenshots",
        "FileVersion": ".".join(str(v) for v in version),
        "InternalName": "Bloop",
        "LegalCopyright": f"Copyright (C) 2026 {DEVELOPER}",
        "OriginalFilename": "bloop.exe",
        "ProductName": "Bloop",
        "ProductVersion": ".".join(str(v) for v in version),
    }
    entries = b"".join(_vs_block(k, 1, _wstr(v)) for k, v in strings.items())
    info = _vs_block("040904B0", 1, b"", entries)
    trans = _vs_block("Translation", 0, struct.pack("<HH", 0x0409, 1200))
    return _vs_block("VS_VERSION_INFO", 0, fixed,
                     _vs_block("StringFileInfo", 1, b"", info) +
                     _vs_block("VarFileInfo", 0, b"", trans))


def check_version():
    pkg = (ROOT / "package.blood").read_text(encoding="utf-8")
    m = re.search(r'version:\s*"([0-9]+\.[0-9]+\.[0-9]+)"', pkg)
    if not m:
        raise ValueError("Cannot read version from package.blood")
    ver = m.group(1)
    iss = ISS.read_text(encoding="utf-8")
    if f"AppVersion={ver}" not in iss or f"VersionInfoVersion={ver}.0" not in iss:
        raise ValueError("packaging/bloop.iss version does not match package.blood")
    main = (ROOT / "main.blood").read_text(encoding="utf-8")
    if f'pub const VERSION: str = "{ver}"' not in main:
        raise ValueError("main.blood VERSION does not match package.blood")
    parts = tuple(int(p) for p in ver.split("."))
    macro = "#pragma once\n"
    macro += f'#define BLOOP_VERSION "{ver}"\n'
    macro += f'#define BLOOP_VERSION_W L"{ver}"\n'
    macro += f'#define BLOOP_TITLE L"Bloop {ver}"\n'
    macro += f"#define BLOOP_VER_MAJOR {parts[0]}\n#define BLOOP_VER_MINOR {parts[1]}\n#define BLOOP_VER_PATCH {parts[2]}\n"
    hdr = ROOT / "native" / "version.h"
    if not hdr.exists() or hdr.read_text(encoding="utf-8") != macro:
        hdr.write_text(macro, encoding="utf-8")
    return parts


def embed_icon(exe, version):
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
        files = re.findall(r'\(\"([\w.-]+)\", \"([a-f0-9]{64})\"\)', manifest)
        if len(files) != 6:
            raise ValueError("Expected six pinned runtime files")
        for rid, (name, digest) in enumerate(files, 201):
            data = (ROOT / "runtime" / name).read_bytes()
            if hashlib.sha256(data).hexdigest() != digest:
                raise ValueError(f"Runtime hash mismatch for {name}")
            put(10, rid, data)
        put(10, 207, (ROOT / "runtime/.provisioned").read_bytes())
        for rid, rel, _ in NOTICE_RESOURCES:
            data = (ROOT / rel).read_bytes()
            if not data:
                raise ValueError(f"Empty notice resource {rel}")
            put(10, rid, data)
        put(16, 1, make_version_info(version))
    except BaseException:
        end(handle, True)
        raise
    if not end(handle, False):
        raise ct.WinError(ct.get_last_error())


def verify_version_info(exe, version):
    lib = ct.WinDLL("version", use_last_error=True)
    lib.GetFileVersionInfoSizeW.argtypes = [ct.c_wchar_p, ct.POINTER(ct.c_uint32)]
    lib.GetFileVersionInfoSizeW.restype = ct.c_uint32
    lib.GetFileVersionInfoW.argtypes = [ct.c_wchar_p, ct.c_uint32, ct.c_uint32, ct.c_void_p]
    lib.GetFileVersionInfoW.restype = ct.c_int
    lib.VerQueryValueW.argtypes = [ct.c_void_p, ct.c_wchar_p, ct.POINTER(ct.c_void_p), ct.POINTER(ct.c_uint)]
    lib.VerQueryValueW.restype = ct.c_int
    size = lib.GetFileVersionInfoSizeW(str(exe), None)
    if not size:
        raise RuntimeError("Missing Bloop version info")
    data = ct.create_string_buffer(size)
    if not lib.GetFileVersionInfoW(str(exe), 0, size, data):
        raise RuntimeError("Cannot read Bloop version info")
    ptr = ct.c_void_p()
    length = ct.c_uint(0)
    if not lib.VerQueryValueW(data, "\\", ct.byref(ptr), ct.byref(length)) or not ptr.value:
        raise RuntimeError("Missing VS_FIXEDFILEINFO")
    vals = ct.cast(ptr, ct.POINTER(ct.c_uint32 * 13)).contents
    found = (vals[2] >> 16, vals[2] & 0xFFFF, vals[3] >> 16, vals[3] & 0xFFFF)
    if found != tuple(version):
        raise RuntimeError(f"Unexpected VERSIONINFO {found}, expected {tuple(version)}")


def validate(exe, stage, version):
    with exe.open("rb") as stream:
        stream.seek(0x3C)
        stream.seek(struct.unpack("<I", stream.read(4))[0] + 24 + 68)
        if stream.read(2) != b"\x02\x00":
            raise RuntimeError("Expected Windows GUI subsystem")
    if ct.windll.shell32.ExtractIconExW(str(exe), -1, None, None, 0) != 1:
        raise RuntimeError("Missing Bloop icon")
    verify_version_info(exe, version)
    profile = stage / "profile"
    profile.mkdir()
    env = dict(os.environ, LOCALAPPDATA=str(profile), TEMP=str(stage), TMP=str(stage))

    def probe():
        check = subprocess.run([str(exe), "--probe"], cwd=stage, env=env, timeout=60,
                               capture_output=True, check=True)
        if b"verify_ok=true all 6 files sha256 verified" not in check.stdout:
            raise RuntimeError("Runtime probe failed")

    probe()
    licenses = profile / "Bloop/Blood-v1/licenses"
    for _, rel, name in NOTICE_RESOURCES:
        dest = licenses / name
        if not dest.is_file() or dest.read_bytes() != (ROOT / rel).read_bytes():
            raise RuntimeError(f"Missing or mismatched notice {name}")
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


def _refuse_redirected(paths, what):
    if any(p.is_symlink() or getattr(p, "is_junction", lambda: False)() for p in paths):
        raise RuntimeError(f"Refusing redirected {what}")


def _atomic_publish(exe, target, digest):
    with tempfile.NamedTemporaryFile(dir=target.parent, prefix=".bloop-", delete=False) as fp:
        pending = Path(fp.name)
    try:
        shutil.copyfile(exe, pending)
        if hashlib.sha256(pending.read_bytes()).digest() != digest:
            raise RuntimeError("Staged copy mismatch")
        os.replace(pending, target)
    finally:
        pending.unlink(missing_ok=True)


def publish(exe, out_dir=None):
    digest = hashlib.sha256(exe.read_bytes()).digest()
    if out_dir is not None:
        folder = Path(out_dir).resolve()
        if folder.exists():
            _refuse_redirected((folder,), "output folder")
        else:
            folder.mkdir(parents=True)
        target = folder / "bloop.exe"
        if target.exists() and target.is_dir():
            raise RuntimeError("Output target is a directory")
        _refuse_redirected((target,), "output executable")
        _atomic_publish(exe, target, digest)
        print(target, digest.hex())
        return target, digest
    desktop = Path.home() / "Desktop"
    folder = desktop / "bloop"
    folder.mkdir(exist_ok=True)
    target = folder / "bloop.exe"
    _refuse_redirected((desktop, folder, target), "Desktop, folder or executable")
    kernel = ct.WinDLL("kernel32", use_last_error=True)
    kernel.CreateMutexW.restype = ct.c_void_p
    kernel.CloseHandle.argtypes = [ct.c_void_p]
    guard = kernel.CreateMutexW(None, False, "BloopSingleInstance")
    if not guard:
        raise ct.WinError(ct.get_last_error())
    try:
        if ct.get_last_error() == 183:
            raise RuntimeError("Finish recording and quit Bloop from the tray before updating.")
        _atomic_publish(exe, target, digest)
        migrate_startup(target)
        print(target, digest.hex())
        return target, digest
    finally:
        kernel.CloseHandle(guard)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", metavar="DIR",
                        help="write the validated portable bloop.exe to DIR instead of the Desktop")
    args = parser.parse_args(argv)
    version = check_version()
    with tempfile.TemporaryDirectory(dir=os.getenv("BLOOP_BUILD_TEMP"), prefix="bloop-build-") as tmp:
        stage = Path(tmp)
        output = stage / "bloop.exe"
        env = dict(os.environ, TEMP=tmp, TMP=tmp, TMPDIR=tmp)
        subprocess.run(["blood", "build", "-o", str(output)], cwd=ROOT, env=env, check=True)
        full_version = version + (0,)
        embed_icon(output, full_version)
        validate(output, stage, full_version)
        publish(output, args.out)


if __name__ == "__main__":
    main()
