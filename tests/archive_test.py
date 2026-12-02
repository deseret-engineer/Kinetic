#!/usr/bin/env python3
"""Archives that modules and wallpapers are added from (modman.fetch): the limits hold while the
archive's index is read, before anything is unpacked: the archive's own size, every entry (folders
too), the contents, and what a compressed tar unpacks to on the way (a long header is read whole)."""
import io
import os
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


def make_tar(name, mode, entries, pax=None):
    path = os.path.join(T, name)
    with tarfile.open(path, mode, format=tarfile.PAX_FORMAT) as t:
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


def make_zip(name, entries):
    path = os.path.join(T, name)
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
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
    assert "too big" in refused(os.path.join(T, "dirs.zip"), "too many entries")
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
    assert "too big" in refused(p, "a header unpacking past the limit")
    # and the archive file itself: refused by its size, unread
    p = make_zip("stored.zip", [("m/module.sh", b"#!/bin/bash\n"), ("m/noise", os.urandom(M.MAX_ARCHIVE))])
    assert "too big" in refused(p, "an archive file over the limit")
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

# paths outside and links are refused as before
assert "unsafe" in refused(make_zip("evil.zip", [("m/module.sh", b"x"), ("m/../../x", b"x")]), "a path outside")
p = os.path.join(T, "link.tar")
with tarfile.open(p, "w") as t:
    i = tarfile.TarInfo("m/module.sh"); i.size = 1; t.addfile(i, io.BytesIO(b"x"))
    i = tarfile.TarInfo("m/pw"); i.type = tarfile.SYMTYPE; i.linkname = "/etc/passwd"; t.addfile(i)
refused(p, "a link to outside")

import shutil  # noqa: E402
shutil.rmtree(T)
print("archives: every kind unpacks; size, entries (folders too) and unpacked headers bounded before unpacking")
