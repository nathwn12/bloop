"""Repository consistency gate for Bloop (stdlib only; no build tools required)."""
from pathlib import Path
import hashlib
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
PACKAGING = ROOT / "packaging"


def fail(errors, message):
    errors.append(message)


def read(rel, errors):
    path = ROOT / rel
    if not path.is_file():
        fail(errors, f"missing required file: {rel}")
        return ""
    return path.read_text(encoding="utf-8")


def markdown_links(text):
    in_fence = False
    for raw in text.splitlines():
        line = raw.strip()
        if line.startswith("```"):
            in_fence = not in_fence
            continue
        if in_fence:
            continue
        for match in re.finditer(r"\[[^\]]*\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)", raw):
            yield match.group(1)


def check_version(errors):
    pkg = read("package.blood", errors)
    m = re.search(r'version:\s*"([0-9]+\.[0-9]+\.[0-9]+)"', pkg)
    if not m:
        fail(errors, "package.blood: version not found")
        return None
    ver = m.group(1)
    parts = ver.split(".")
    main = read("main.blood", errors)
    if f'pub const VERSION: str = "{ver}"' not in main:
        fail(errors, f"main.blood VERSION must be {ver}")
    iss = read("packaging/bloop.iss", errors)
    if f"AppVersion={ver}" not in iss:
        fail(errors, f"packaging/bloop.iss AppVersion must be {ver}")
    if f"VersionInfoVersion={ver}.0" not in iss:
        fail(errors, f"packaging/bloop.iss VersionInfoVersion must be {ver}.0")
    header = read("native/version.h", errors)
    expected = {
        f'#define BLOOP_VERSION "{ver}"',
        f'#define BLOOP_VERSION_W L"{ver}"',
        f'#define BLOOP_TITLE L"Bloop {ver}"',
        f"#define BLOOP_VER_MAJOR {parts[0]}",
        f"#define BLOOP_VER_MINOR {parts[1]}",
        f"#define BLOOP_VER_PATCH {parts[2]}",
    }
    lines = set(header.splitlines())
    for want in sorted(expected):
        if want not in lines:
            fail(errors, f"native/version.h missing: {want}")
    return ver


def check_scripts(errors):
    for rel in ("packaging/build-portable.py", "packaging/check_repo.py"):
        path = ROOT / rel
        if not path.is_file():
            fail(errors, f"missing script: {rel}")
            continue
        try:
            compile(path.read_text(encoding="utf-8"), rel, "exec")
        except SyntaxError as exc:
            fail(errors, f"{rel}: syntax error: {exc}")


def check_notices_and_installer(errors):
    portable = read("packaging/build-portable.py", errors)
    notices = re.findall(r'\((\d+),\s*"([^"]+)",\s*"([^"]+)"\)', portable)
    if len(notices) != 6:
        fail(errors, f"packaging/build-portable.py: expected 6 embedded notices, found {len(notices)}")
    for rid, rel, name in notices:
        path = ROOT / rel
        if not path.is_file():
            fail(errors, f"notice source missing: {rel}")
        elif path.stat().st_size == 0:
            fail(errors, f"notice source empty: {rel}")
    iss = read("packaging/bloop.iss", errors)
    if "SourceDir=.." not in iss:
        fail(errors, "packaging/bloop.iss must set SourceDir=.. for the packaging/ layout")
    for source in re.findall(r'^Source:\s*"([^"]+)"', iss, re.MULTILINE):
        if source == "{#Payload}":
            continue
        path = ROOT / Path(source.replace("\\", "/"))
        if not path.is_file():
            fail(errors, f"bloop.iss source missing: {source}")
    for want in ("LICENSE", "BLOOD-LICENSE.txt", "assets/fonts/Cinzel-OFL.txt",
                 "runtime/LICENSE.txt", "GPLv3.txt", "FFmpeg-NOTICE.md"):
        if want not in iss.replace("\\", "/"):
            fail(errors, f"bloop.iss missing notice: {want}")


def check_runtime_manifest(errors):
    provision = read("src/provision.blood", errors)
    files = re.findall(r'\("([\w.-]+)",\s*"([a-f0-9]{64})"\)', provision)
    if len(files) != 6:
        fail(errors, f"src/provision.blood: expected 6 pinned runtime files, found {len(files)}")
    for name, digest in files:
        path = ROOT / "runtime" / name
        if not path.is_file():
            fail(errors, f"runtime file missing: {name}")
            continue
        got = hashlib.sha256(path.read_bytes()).hexdigest()
        if got != digest:
            fail(errors, f"runtime hash mismatch: {name} got {got} want {digest}")
    if not (ROOT / "runtime" / ".provisioned").is_file():
        fail(errors, "runtime/.provisioned is missing")


def check_doc_links(errors):
    docs = [ROOT / "README.md", ROOT / "AGENTS.md"]
    docs += sorted((ROOT / "docs").glob("*.md"))
    docs += sorted((ROOT / "skills").glob("*/SKILL.md"))
    for path in docs:
        if not path.is_file():
            fail(errors, f"missing documentation file: {path.relative_to(ROOT).as_posix()}")
            continue
        for target in markdown_links(path.read_text(encoding="utf-8")):
            if re.match(r"^[a-zA-Z][a-zA-Z0-9+.-]*:", target) or target.startswith("#"):
                continue
            clean = target.split("#", 1)[0].split("?", 1)[0]
            if not clean:
                continue
            resolved = (path.parent / clean.replace("%20", " ")).resolve()
            if not resolved.exists():
                fail(errors, f"{path.relative_to(ROOT).as_posix()}: broken link {target}")


def check_layout(errors):
    for rel in ("docs/PUBLISH.md", "docs/RELEASE.md", "docs/RELEASE-NOTES.md",
                "docs/screenshot.png", "docs/setup.png", "skills/bloop/SKILL.md",
                "packaging/bloop.iss", "packaging/build-portable.py"):
        if not (ROOT / rel).is_file():
            fail(errors, f"missing layout file: {rel}")
    for old in ("PUBLISH.md", "RELEASE.md", "RELEASE-NOTES.md", "bloop.iss", "build-portable.py"):
        if (ROOT / old).exists():
            fail(errors, f"stale root file should live in docs/ or packaging/: {old}")


def main():
    errors = []
    version = check_version(errors)
    check_scripts(errors)
    check_notices_and_installer(errors)
    check_runtime_manifest(errors)
    check_doc_links(errors)
    check_layout(errors)
    if errors:
        print(f"repo checks FAILED ({len(errors)}):", file=sys.stderr)
        for item in errors:
            print(f"  - {item}", file=sys.stderr)
        return 1
    print(f"repo checks OK (Bloop v{version})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
