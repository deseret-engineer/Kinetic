#!/usr/bin/env python3
"""Archives that modules and wallpapers are added from (modman.fetch): the limits hold while the
archive's index is read, before anything is unpacked: the archive's own size, every entry (folders
too), the contents, and what a compressed tar unpacks to on the way (a long header is read whole)."""
import io
import lzma
import os
import subprocess
import sys
import tarfile
import tempfile
import zipfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "lib"))
import modman as M  # noqa: E402

T = tempfile.mkdtemp(prefix="kinetic-archive-test-")
MODULE = {"m/module.sh": b"#!/bin/bash\n", "m/module.json": b"{}\n", "m/app/Page.qml": b"Item {}\n"}
n = 0


def fetch(path):
    global n
    n += 1
    into = os.path.join(T, f"into-{n}")
    try:
        root, _ = M.fetch(path, into)
        return root
    except M.Refused as e:
        return e


def refused(path, why):
    r = fetch(path)
    assert isinstance(r, M.Refused), f"{os.path.basename(path)} was accepted: {why}"
    return str(r)


def refused_here(path, why):
    """Refused by the unpacking itself, in this process, where the test can change what it works with
    (fetch runs it in a process of its own)."""
    global n
    n += 1
    try:
        M.unpack_here("zip" if path.endswith(".zip") else "tar", path, os.path.join(T, f"into-{n}", "src"))
    except M.Refused as e:
        return str(e)
    raise AssertionError(f"{os.path.basename(path)} was accepted: {why}")


def make_tar(name, mode, entries, pax=None, pax_raw=None, **how):
    path = os.path.join(T, name)
    with tarfile.open(path, mode, format=tarfile.PAX_FORMAT, **how) as t:
        if pax_raw:  # an extended header of these records, as they are
            i = tarfile.TarInfo("PaxHeader")
            i.type, i.size = tarfile.XHDTYPE, len(pax_raw)
            t.format = tarfile.USTAR_FORMAT
            t.addfile(i, io.BytesIO(pax_raw))
            t.format = tarfile.PAX_FORMAT
        for n_, data in entries:
            i = tarfile.TarInfo(n_)
            if data is None:
                i.type = tarfile.DIRTYPE
                t.addfile(i)
            else:
                i.size = len(data)
                if pax:
                    i.pax_headers = pax
                t.addfile(i, io.BytesIO(data))
    return path


def make_zip(name, entries, method=zipfile.ZIP_DEFLATED):
    path = os.path.join(T, name)
    with zipfile.ZipFile(path, "w", method) as z:
        for n_, data in entries:
            if data is None:
                z.writestr(n_.rstrip("/") + "/", b"")
            else:
                z.writestr(n_, data)
    return path


good = [("m", None), ("m/app", None)] + list(MODULE.items())

# a module unpacks from every kind of archive
for name, mode in (("ok.tar", "w"), ("ok.tar.gz", "w:gz"), ("ok.tar.bz2", "w:bz2"), ("ok.tar.xz", "w:xz")):
    root = fetch(make_tar(name, mode, good))
    assert isinstance(root, str), f"{name}: {root}"
    assert open(os.path.join(root, "module.sh"), "rb").read() == MODULE["m/module.sh"], name
    assert os.path.isfile(os.path.join(root, "app", "Page.qml")), name
root = fetch(make_zip("ok.zip", good))
assert isinstance(root, str), f"ok.zip: {root}"
assert os.path.isfile(os.path.join(root, "app", "Page.qml"))

# folders count: an archive of nothing but folders is refused (it was let through when only files counted)
dirs = [(f"m/d{i}", None) for i in range(M.MAX_ENTRIES + 1)] + list(MODULE.items())
assert "too big" in refused(make_tar("dirs.tar.gz", "w:gz", dirs), "too many folders")
assert "too big" in refused(make_zip("dirs.zip", dirs), "too many folders")

# a zip with too many entries is refused before zipfile reads its directory at all
real_zipfile = M.zipfile.ZipFile


def never(*a, **k):
    raise AssertionError("zipfile parsed a directory that is over the limit")


M.zipfile.ZipFile = never
try:
    assert "too big" in refused_here(os.path.join(T, "dirs.zip"), "too many entries")
finally:
    M.zipfile.ZipFile = real_zipfile

# the contents' size: declared sizes over 64 MB refused before unpacking
big = [("m/module.sh", b"#!/bin/bash\n"), ("m/zeros", bytes(M.MAX_BYTES + 1))]
assert "too big" in refused(make_tar("big.tar.gz", "w:gz", big), "contents over 64 MB")
assert "too big" in refused(make_zip("big.zip", big), "contents over 64 MB")
assert not any(os.path.exists(os.path.join(T, f"into-{i}", "src", "m", "zeros")) for i in range(n + 1)), "unpacked before refusing"

# what a compressed tar unpacks to is bounded while its headers are read: a long pax header (which
# tarfile reads whole) unpacking past the limit is refused, the archive itself being small
limit = M.MAX_ARCHIVE
M.MAX_ARCHIVE = 1 << 20
try:
    p = make_tar("pax.tar.gz", "w:gz", list(MODULE.items()), pax={"comment": "x" * (2 << 20)})
    assert os.path.getsize(p) < M.MAX_ARCHIVE
    assert "too big" in refused_here(p, "a header unpacking past the limit")
    # and the archive file itself: refused by its size, unread
    p = make_zip("stored.zip", [("m/module.sh", b"#!/bin/bash\n"), ("m/noise", os.urandom(M.MAX_ARCHIVE))])
    assert "too big" in refused_here(p, "an archive file over the limit")
finally:
    M.MAX_ARCHIVE = limit

# a folder too big is refused before it is copied
d = os.path.join(T, "folder", "m")
os.makedirs(d)
open(os.path.join(d, "module.sh"), "w").write("#!/bin/bash\n")
for i in range(M.MAX_ENTRIES + 1):
    os.mkdir(os.path.join(d, f"d{i}"))
assert "too big" in refused(os.path.join(T, "folder"), "too many folders")
assert not os.path.exists(os.path.join(T, f"into-{n}", "src")), "the folder was copied before refusing"

# a broken archive is refused, not a traceback
for name, data in (("broken.tar.gz", b"\x1f\x8b" + os.urandom(200)), ("broken.tar.xz", b"\xfd7zXZ\x00" + os.urandom(200)),
                   ("broken.tar", os.urandom(1024)), ("broken.zip", os.urandom(1024))):
    open(os.path.join(T, name), "wb").write(data)
    assert "could not read" in refused(os.path.join(T, name), "a broken archive"), name

# an xz decoder takes the memory the file names (its dictionary, up to 4 GiB) before it gives any output:
# every preset unpacks (-9, 64 MiB of dictionary, needs the most), a bigger dictionary is refused unread
root = fetch(make_tar("nine.tar.xz", "w:xz", good, preset=9))
assert isinstance(root, str), f"nine.tar.xz: {root}"
plain = open(make_tar("plain.tar", "w", good), "rb").read()
p = os.path.join(T, "dict.tar.xz")
open(p, "wb").write(lzma.compress(plain, lzma.FORMAT_XZ, filters=[{"id": lzma.FILTER_LZMA2, "dict_size": 1 << 30}]))
assert os.path.getsize(p) < 4096
assert "memory" in refused(p, "an xz dictionary of 1 GiB")
# several xz streams with padding between them are one file, as for xz itself
p = os.path.join(T, "streams.tar.xz")
half = len(plain) // 2 // 512 * 512
open(p, "wb").write(lzma.compress(plain[:half]) + bytes(8) + lzma.compress(plain[half:]) + bytes(4))
root = fetch(p)
assert isinstance(root, str) and os.path.isfile(os.path.join(root, "app", "Page.qml")), f"streams.tar.xz: {root}"
# and one cut short is refused, not unpacked as far as it goes
whole = open(os.path.join(T, "ok.tar.xz"), "rb").read()
open(os.path.join(T, "cut.tar.xz"), "wb").write(whole[:len(whole) // 2])
assert "could not read" in refused(os.path.join(T, "cut.tar.xz"), "an xz file cut short")

# whatever else an archive leads the parsers to, the process unpacking it is held by the kernel: a tar
# whose headers alone would take over a gigabyte to hold (4 million pax records in each of 40 MB of
# headers, well inside the limit on what a tar unpacks to) ends at the memory limit, refused
record = b"".join(b"%d k%07d=\n" % (len("12 k0000000=\n"), i) for i in range(3_000_000))
p = make_tar("records.tar.gz", "w:gz", [("m/module.sh", b"#!/bin/bash\n")], pax_raw=record)
assert os.path.getsize(p) < M.MAX_ARCHIVE and len(record) < M.MAX_ARCHIVE
assert "too much memory" in refused(p, "headers that take a gigabyte to hold")

# a zip packed with LZMA names its own dictionary too, and zipfile cannot limit it: refused, like
# anything but stored, deflate and bzip2; so is an encrypted one
for name, method in (("bz.zip", zipfile.ZIP_BZIP2), ("st.zip", zipfile.ZIP_STORED)):
    root = fetch(make_zip(name, good, method))
    assert isinstance(root, str), f"{name}: {root}"
assert "plain zip" in refused(make_zip("lzma.zip", good, zipfile.ZIP_LZMA), "a zip packed with LZMA")
data = bytearray(open(os.path.join(T, "ok.zip"), "rb").read())
at = data.rindex(M.ZIP_DIRECTORY_ENTRY)
data[at + 8] |= 1  # the last entry's flags in the directory: encrypted
open(os.path.join(T, "locked.zip"), "wb").write(data)
assert "encrypted" in refused(os.path.join(T, "locked.zip"), "an encrypted zip")

# a tar that grows between the count and the unpacking is counted again as it is unpacked
real_open = M.open_tar_stream
calls = []


def swapped(f):
    calls.append(f)
    return real_open(open(os.path.join(T, "big.tar.gz"), "rb") if len(calls) == 2 else f)


M.open_tar_stream = swapped
try:
    assert "too big" in refused_here(os.path.join(T, "ok.tar.gz"), "a tar swapped for a bigger one")
finally:
    M.open_tar_stream = real_open
assert not os.path.exists(os.path.join(T, f"into-{n}", "src", "m", "zeros")), "the bigger tar was unpacked"

# a git link: what arrives is one pack no bigger than the limit, and the tree is counted before the checkout
git_env = dict(os.environ, GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_SYSTEM=os.devnull)


def make_repo(name, fill):
    d = os.path.join(T, name)
    os.makedirs(os.path.join(d, "m"))
    open(os.path.join(d, "m", "module.sh"), "w").write("#!/bin/bash\n")
    fill(os.path.join(d, "m"))
    for cmd in (["init", "-q", "-b", "main"], ["add", "-A"],
                ["-c", "user.name=t", "-c", "user.email=t@example.invalid", "commit", "-q", "-m", "x"]):
        subprocess.run(["git", "-C", d] + cmd, check=True, env=git_env, capture_output=True)
    return "file://" + d


def fetch_git(url):
    os.environ["KINETIC_ALLOW_FILE_URLS"] = "1"
    try:
        return fetch(url)
    finally:
        del os.environ["KINETIC_ALLOW_FILE_URLS"]


def refused_git(url, why):
    r = fetch_git(url)
    assert isinstance(r, M.Refused), f"{url} was accepted: {why}"
    assert not os.path.exists(os.path.join(T, f"into-{n}", "src", "m")), f"checked out before refusing: {why}"
    return str(r)


def many(d):
    for i in range(M.MAX_FILES + 1):
        open(os.path.join(d, f"f{i}"), "w").close()


root = fetch_git(make_repo("repo-ok", lambda d: open(os.path.join(d, "module.json"), "w").write("{}\n")))
assert isinstance(root, str) and os.path.isfile(os.path.join(root, "module.json")), f"a git link: {root}"
assert not os.path.exists(os.path.join(root, ".git"))
assert "too big" in refused_git(make_repo("repo-many", many), "too many files")
assert "too big" in refused_git(make_repo("repo-big", lambda d: open(os.path.join(d, "zeros"), "wb").truncate(M.MAX_BYTES + 1)),
                                "contents over 64 MB")
assert "links" in refused_git(make_repo("repo-link", lambda d: os.symlink("/etc/passwd", os.path.join(d, "pw"))), "a link")
M.MAX_ARCHIVE = 1 << 20
try:
    url = make_repo("repo-noise", lambda d: open(os.path.join(d, "noise"), "wb").write(os.urandom(4 << 20)))
    assert "too big" in refused_git(url, "a pack over the limit")
finally:
    M.MAX_ARCHIVE = limit

# paths outside and links are refused as before
assert "unsafe" in refused(make_zip("evil.zip", [("m/module.sh", b"x"), ("m/../../x", b"x")]), "a path outside")
p = os.path.join(T, "link.tar")
with tarfile.open(p, "w") as t:
    i = tarfile.TarInfo("m/module.sh"); i.size = 1; t.addfile(i, io.BytesIO(b"x"))
    i = tarfile.TarInfo("m/pw"); i.type = tarfile.SYMTYPE; i.linkname = "/etc/passwd"; t.addfile(i)
refused(p, "a link to outside")

import shutil  # noqa: E402
shutil.rmtree(T)
print("archives: every kind unpacks; size, entries (folders too), unpacked headers and decoder memory bounded "
      "before unpacking; git links bounded before the checkout")
