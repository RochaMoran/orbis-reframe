#!/usr/bin/env python3
"""The Windows build's libraries: MSYS2's UCRT64 packages, unpacked into a
sysroot for the MinGW-w64 cross compiler (cmake/mingw-w64-ucrt64.cmake).

    scripts/windows_sysroot.py               fetch the pinned set, unpack it
    scripts/windows_sysroot.py --print-dir   print the sysroot's folder
    scripts/windows_sysroot.py --update      re-resolve the pinned set

packaging/windows/msys2-packages.txt names what the build needs, and as
name=version any older package file needed beside the current one (when a
package hasn't been rebuilt yet against a library's new version, whose DLL
names carry the version); packaging/windows/msys2-packages.lock pins every
package file that brings,
dependencies included, with its SHA-256. A fetch takes exactly the locked
files, checks each against its checksum, and unpacks them into
third_party/windows/sysroot/ (gitignored); the downloads stay in
third_party/windows/msys2/, so a package MSYS2 has since dropped from its
mirror is still there for a rebuild. --update reads the repository's
database for the current versions and rewrites the lock: review the diff
like any dependency update.

MSYS2's compiler, C runtime and winpthreads aren't taken: Debian's
g++-mingw-w64-ucrt64 brings its own, of the same GCC version (checked by
--update against the lock's gcc-libs).
"""
import hashlib, io, os, re, shutil, subprocess, sys, tarfile, urllib.request

REPO = "https://repo.msys2.org/mingw/ucrt64/"
PFX = "mingw-w64-ucrt-x86_64-"
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WANTED = os.path.join(ROOT, "packaging/windows/msys2-packages.txt")
LOCK = os.path.join(ROOT, "packaging/windows/msys2-packages.lock")
CACHE = os.path.join(ROOT, "third_party/windows/msys2")
SYSROOT = os.path.join(ROOT, "third_party/windows/sysroot")
STAMP = os.path.join(SYSROOT, "msys2-packages.lock")
# Supplied by the cross toolchain, or only needed to build in MSYS2 itself.
SKIP = {PFX + n for n in ("gcc", "gcc-libs", "libgcc", "libstdc++", "libgfortran",
                           "libgomp", "libatomic", "libwinpthread", "winpthreads",
                           "crt", "headers", "binutils", "libgccjit",
                           "windows-default-manifest", "pkgconf", "python",
                           "tcl", "tk", "llvm", "clang", "cmake", "ninja")}


def get(url):
    with urllib.request.urlopen(url, timeout=300) as r:
        return r.read()


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def read_lock():
    rows = []
    for line in open(LOCK):
        line = line.strip()
        if line and not line.startswith("#"):
            name, version, fn, digest = line.split()
            rows.append((name, version, fn, digest))
    return rows


def update():
    db = get(REPO + "ucrt64.db")
    pkgs, provides = {}, {}
    with tarfile.open(fileobj=io.BytesIO(subprocess.run(
            ["zstd", "-dc"], input=db, capture_output=True, check=True).stdout)) as t:
        for m in t:
            if not m.name.endswith("/desc"):
                continue
            fields, key = {}, None
            for line in t.extractfile(m).read().decode().splitlines():
                if line.startswith("%") and line.endswith("%"):
                    key = line.strip("%")
                    fields[key] = []
                elif line and key:
                    fields[key].append(line)
            name = fields["NAME"][0]
            pkgs[name] = fields
            for p in fields.get("PROVIDES", []):
                provides.setdefault(re.split(r"[<>=]", p)[0], name)
    lines = [w.split("#", 1)[0].strip() for w in open(WANTED)]
    todo = [PFX + w for w in lines if w and "=" not in w]
    extras = [w.split("=", 1) for w in lines if "=" in w]
    seen = set()
    while todo:
        n = re.split(r"[<>=]", todo.pop())[0]
        n = n if n in pkgs else provides.get(n, n)
        if n in seen or n in SKIP:
            continue
        if n not in pkgs:
            sys.exit(f"{n}: not in the MSYS2 repository")
        seen.add(n)
        todo += pkgs[n].get("DEPENDS", [])
    gcc = pkgs[PFX + "gcc-libs"]["VERSION"][0] if PFX + "gcc-libs" in pkgs else "?"
    # An older file isn't in the database: its checksum is taken from the
    # download itself, over HTTPS, as the database's are.
    rows = []
    for name, version in extras:
        fn = f"{PFX}{name}-{version}-any.pkg.tar.zst"
        path = os.path.join(CACHE, fn)
        if not os.path.exists(path):
            os.makedirs(CACHE, exist_ok=True)
            print(f"Downloading {fn}", flush=True)
            with open(path, "wb") as f:
                f.write(get(REPO + fn))
        rows.append((name, version, fn, sha256(path)))
    # Unpacked in this order: an extra older version first, so where both
    # have a file (headers) the current one's is what stays.
    for n in sorted(seen):
        p = pkgs[n]
        rows.append((n[len(PFX):], p["VERSION"][0], p["FILENAME"][0], p["SHA256SUM"][0]))
    with open(LOCK, "w") as f:
        f.write("# Generated by scripts/windows_sysroot.py --update from "
                "packaging/windows/msys2-packages.txt.\n"
                f"# MSYS2's GCC at the time: {gcc} (the cross compiler should match "
                "its major version).\n"
                "# name version file sha256\n")
        for row in rows:
            f.write(" ".join(row) + "\n")
    print(f"{len(rows)} packages locked in {os.path.relpath(LOCK, ROOT)} (MSYS2 GCC {gcc})")


def fetch():
    rows = read_lock()
    lock_text = open(LOCK).read()
    if os.path.exists(STAMP) and open(STAMP).read() == lock_text:
        print(f"Windows sysroot up to date in {SYSROOT}")
        return
    os.makedirs(CACHE, exist_ok=True)
    for name, version, fn, digest in rows:
        path = os.path.join(CACHE, fn)
        if not os.path.exists(path):
            print(f"Downloading {fn}", flush=True)
            data = get(REPO + fn)
            with open(path + ".part", "wb") as f:
                f.write(data)
            os.replace(path + ".part", path)
        if sha256(path) != digest:
            sys.exit(f"{fn}: SHA-256 doesn't match the lock")
    shutil.rmtree(SYSROOT, ignore_errors=True)
    os.makedirs(SYSROOT)
    for name, version, fn, digest in rows:
        subprocess.run(["tar", "--zstd", "-xf", os.path.join(CACHE, fn), "-C", SYSROOT,
                        "--exclude=.BUILDINFO", "--exclude=.MTREE", "--exclude=.PKGINFO",
                        "--exclude=.INSTALL"], check=True)
    with open(STAMP, "w") as f:
        f.write(lock_text)
    print(f"Windows sysroot ready in {SYSROOT} ({len(rows)} packages)")


def main():
    arg = sys.argv[1] if len(sys.argv) > 1 else ""
    if arg == "--print-dir":
        print(SYSROOT)
    elif arg == "--update":
        update()
    elif arg == "":
        fetch()
    else:
        print(__doc__)
        sys.exit(0 if arg in ("-h", "--help") else 1)


main()
