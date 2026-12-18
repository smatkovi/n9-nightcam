#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Builds a Harmattan-compatible .deb from a staging directory.

    python3 mkdeb.py STAGE OUT.deb
    python3 mkdeb.py --info OUT.deb      # stand-in for "dpkg-deb -I/-c"

STAGE holds the file tree as it should land on the device plus
STAGE/DEBIAN/control (and optionally postinst etc. and _aegis). Everything
else (md5sums, Installed-Size, both tar.gz and the ar wrapper) is made here.

Why not dpkg-deb or GNU ar? GNU ar appends "/" to member names, which the
Harmattan dpkg (1.15.x) was never tested with; dpkg-deb writes them without,
and so does this script. Member order debian-binary, control.tar.gz,
data.tar.gz is mandatory, and gzip (the old dpkg knows no xz/zstd).

The output is reproducible: fixed mtime (SOURCE_DATE_EPOCH or 0), uid/gid 0,
sorted entries, gzip without timestamp.
"""

import gzip
import hashlib
import io
import os
import stat
import sys
import tarfile
import time

MTIME = int(os.environ.get("SOURCE_DATE_EPOCH", "0"))


def collect(root):
    """(dirs, files) relative to root, without DEBIAN, sorted."""
    dirs, files = [], []
    for base, subdirs, names in os.walk(root):
        subdirs.sort()
        rel = os.path.relpath(base, root)
        if rel == ".":
            rel = ""
        if rel.split(os.sep)[0] == "DEBIAN":
            subdirs[:] = []
            continue
        if rel:
            dirs.append(rel)
        for n in sorted(names):
            files.append(os.path.join(rel, n) if rel else n)
    return sorted(dirs), sorted(files)


def tar_gz(entries):
    """entries: list of (name, is_dir, mode, bytes|None) -> gzip bytes."""
    raw = io.BytesIO()
    tf = tarfile.open(fileobj=raw, mode="w", format=tarfile.GNU_FORMAT)
    for name, is_dir, mode, data in entries:
        ti = tarfile.TarInfo("./" + name if not name.startswith("./") else name)
        ti.mtime = MTIME
        ti.uid = ti.gid = 0
        ti.uname = ti.gname = "root"
        if is_dir:
            ti.type = tarfile.DIRTYPE
            ti.mode = mode or 0o755
            ti.size = 0
            tf.addfile(ti)
        else:
            ti.type = tarfile.REGTYPE
            ti.mode = mode
            ti.size = len(data)
            tf.addfile(ti, io.BytesIO(data))
    tf.close()
    out = io.BytesIO()
    # mtime=0: otherwise the build time ends up in the gzip header.
    with gzip.GzipFile(fileobj=out, mode="wb", compresslevel=9, mtime=0) as gz:
        gz.write(raw.getvalue())
    return out.getvalue()


def ar_member(name, data, mtime=None):
    if mtime is None:
        mtime = MTIME
    hdr = "%-16s%-12d%-6d%-6d%-8o%-10d`\n" % (name, mtime, 0, 0, 0o100644, len(data))
    hdr = hdr.encode("ascii")
    assert len(hdr) == 60, (name, len(hdr))
    # ar members are padded to an even length.
    return hdr + data + (b"\n" if len(data) % 2 else b"")


def read_ar(path):
    """[(name, offset, size)] of an ar archive, for --info."""
    out = []
    with open(path, "rb") as f:
        if f.read(8) != b"!<arch>\n":
            raise ValueError("%s is not an ar archive" % path)
        while True:
            hdr = f.read(60)
            if len(hdr) < 60 or hdr[58:60] != b"`\n":
                break
            name = hdr[0:16].decode("ascii", "replace").rstrip().rstrip("/")
            size = int(hdr[48:58].decode("ascii").strip())
            off = f.tell()
            out.append((name, off, size))
            f.seek(off + size + (size & 1))
    return out


def info(path):
    """Shows members, control and file list, like dpkg-deb -I/-c."""
    members = read_ar(path)
    print("== ar members of %s (%d B)" % (path, os.path.getsize(path)))
    for name, off, size in members:
        print("   %-16s %9d B  @%d" % (name, size, off))
    names = [m[0] for m in members]
    if names[:1] != ["debian-binary"]:
        print("   !! first member must be debian-binary")
    if len(names) < 3 or not names[1].startswith("control.tar") \
            or not names[2].startswith("data.tar"):
        print("   !! order must be debian-binary, control.tar.gz, data.tar.gz")
    with open(path, "rb") as f:
        for name, off, size in members:
            f.seek(off)
            blob = f.read(size)
            if name == "debian-binary":
                print("== debian-binary: %s" % blob.decode().strip())
            elif name.startswith("control.tar"):
                tf = tarfile.open(fileobj=io.BytesIO(blob), mode="r:*")
                print("== control.tar.gz: %s" % ", ".join(tf.getnames()))
                ctl = tf.extractfile("./control")
                print("== control")
                for line in ctl.read().decode("utf-8").splitlines():
                    print("   " + (line[:100] + " ..." if len(line) > 100 else line))
            elif name.startswith("data.tar"):
                tf = tarfile.open(fileobj=io.BytesIO(blob), mode="r:*")
                print("== data.tar.gz")
                for ti in tf:
                    print("   %s %-10s %9d %s" % (
                        "d" if ti.isdir() else "-", oct(ti.mode)[2:].rjust(4, "0"),
                        ti.size, ti.name))
    return 0


def main(argv):
    if len(argv) == 3 and argv[1] == "--info":
        return info(argv[2])
    if len(argv) != 3:
        sys.stderr.write(__doc__)
        return 2
    root, out = argv[1], argv[2]
    ctl_path = os.path.join(root, "DEBIAN", "control")
    if not os.path.isfile(ctl_path):
        sys.stderr.write("error: %s missing\n" % ctl_path)
        return 1

    dirs, files = collect(root)
    if not files:
        sys.stderr.write("error: %s contains nothing besides DEBIAN\n" % root)
        return 1

    # --- data.tar.gz --------------------------------------------------------
    data_entries = []
    for d in dirs:
        data_entries.append((d, True, 0o755, None))
    md5lines = []
    total = 0
    for f in files:
        p = os.path.join(root, f)
        with open(p, "rb") as fh:
            blob = fh.read()
        mode = 0o755 if os.stat(p).st_mode & stat.S_IXUSR else 0o644
        data_entries.append((f, False, mode, blob))
        md5lines.append("%s  %s\n" % (hashlib.md5(blob).hexdigest(), f))
        total += len(blob)
    # directories first, then files, like dpkg-deb.
    data_entries.sort(key=lambda e: (not e[1], e[0]))
    data_tgz = tar_gz(data_entries)

    # --- control.tar.gz -----------------------------------------------------
    with open(ctl_path, "rb") as fh:
        ctl = fh.read().decode("utf-8")
    installed_kib = (total + 1023) // 1024
    lines = []
    seen = False
    for line in ctl.splitlines():
        if line.startswith("Installed-Size:"):
            lines.append("Installed-Size: %d" % installed_kib)
            seen = True
        else:
            lines.append(line)
    if not seen:
        # after Architecture, else at the end of the header fields
        ins = len(lines)
        for i, line in enumerate(lines):
            if line.startswith("Architecture:"):
                ins = i + 1
                break
        lines.insert(ins, "Installed-Size: %d" % installed_kib)
    ctl = "\n".join(lines).rstrip("\n") + "\n"

    ctl_entries = [
        ("control", False, 0o644, ctl.encode("utf-8")),
        ("md5sums", False, 0o644, "".join(md5lines).encode("utf-8")),
    ]
    for extra in ("preinst", "postinst", "prerm", "postrm"):
        p = os.path.join(root, "DEBIAN", extra)
        if os.path.isfile(p):
            with open(p, "rb") as fh:
                ctl_entries.append((extra, False, 0o755, fh.read()))
    ctl_entries.sort(key=lambda e: e[0])
    ctl_tgz = tar_gz(ctl_entries)

    # --- ar wrapper ----------------------------------------------------------
    tmp = out + ".new"
    with open(tmp, "wb") as f:
        f.write(b"!<arch>\n")
        f.write(ar_member("debian-binary", b"2.0\n"))
        f.write(ar_member("control.tar.gz", ctl_tgz))
        f.write(ar_member("data.tar.gz", data_tgz))
        # Harmattan's Aegis reads the credential request from a fourth ar
        # member "_aegis" (what aegis-builder appends); plain XML is enough
        # for an unsigned package.
        aegis = os.path.join(root, "DEBIAN", "_aegis")
        if os.path.isfile(aegis):
            with open(aegis, "rb") as fh:
                f.write(ar_member("_aegis", fh.read()))
    os.replace(tmp, out)

    print("%s: %d B  (payload %d B in %d files, Installed-Size %d KiB)"
          % (out, os.path.getsize(out), total, len(files), installed_kib))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
