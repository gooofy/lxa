"""The files an app saves, compared between lxa and the reference (Phase 280).

A `snapshot` step lists them relative to the app directory of the private
copy (`writable: true`).  `collect` turns them into the `app_files` records
of a bundle's meta.json; `compare` compares the records of two bundles
(doc/rdd-snapshot.md "Saved files").
"""

import hashlib
import json
import os
import re
import shutil

CONTENT_DIR = "files"   # <bundle>/files/<record index>.bin
KEYS = {"path", "hash_only", "ignore"}
STATES = ("gone", "drawer")
IGNORE_KEYS = {"offset", "length", "why"}


class CompareError(ValueError):
    """Two bundles that cannot be compared: different `files` settings or
    hidden areas, or a reference without the saved file."""


def normalise(entry):
    """A `files` item (path or mapping) -> {"path", "hash_only", "ignore"}, or
    {"path", "is"} for a file that is to be gone and for a drawer."""
    if isinstance(entry, str):
        entry = {"path": entry}
    if isinstance(entry, dict) and "is" in entry:
        if set(entry) != {"path", "is"} or not isinstance(entry["path"], str) or entry["is"] not in STATES:
            raise ValueError("`is` goes with a path only and is one of %s: %r" % (", ".join(STATES), entry))
        return {"path": check_path(entry["path"]), "is": entry["is"]}
    if not isinstance(entry, dict) or not set(entry) <= KEYS or not isinstance(entry.get("path"), str):
        raise ValueError("a file is a path or a mapping of %s: %r" % (", ".join(sorted(KEYS)), entry))
    path = check_path(entry["path"])
    hash_only = entry.get("hash_only", False)
    if not isinstance(hash_only, bool):
        raise ValueError("%s: hash_only must be true or false" % path)
    ignore = entry.get("ignore", [])
    if not isinstance(ignore, list):
        raise ValueError("%s: ignore must be a list" % path)
    for r in ignore:
        if not (isinstance(r, dict) and set(r) == IGNORE_KEYS
                and type(r["offset"]) is int and r["offset"] >= 0
                and type(r["length"]) is int and r["length"] > 0
                and isinstance(r["why"], str) and r["why"].strip()):
            raise ValueError("%s: an ignored range needs offset >= 0, length > 0 and why: %r" % (path, r))
    return {"path": path, "hash_only": hash_only, "ignore": [dict(r) for r in ignore]}


def check_path(path):
    """`path` if it names something inside the app directory, else ValueError."""
    # an empty component is the parent directory in AmigaDOS, a colon names a device
    if ":" in path or any(part in ("", ".", "..") for part in path.split("/")):
        raise ValueError("file path %r is not a plain path inside the app directory" % path)
    return path


def _fold(name):
    """A host file name as AmigaDOS compares it (lxa may write Latin-1 bytes)."""
    raw = os.fsencode(name)
    try:
        return raw.decode("utf-8").casefold()
    except UnicodeDecodeError:
        return raw.decode("latin-1").casefold()


def _match(directory, part):
    """The name in `directory` that AmigaDOS takes for `part`, or None."""
    try:
        names = os.listdir(directory)
    except OSError:
        return None
    return part if part in names else next((n for n in sorted(names) if _fold(n) == _fold(part)), None)


def _locate(app_dir, rel):
    path = app_dir
    for part in rel.split("/") if rel else []:
        match = _match(path, part)
        if match is None:
            return None
        path = os.path.join(path, match)
    return path


def locate(app_dir, rel):
    """Host path of the file `rel`, matched without regard to case; None if
    there is no such file."""
    path = _locate(app_dir, rel)
    return path if path and os.path.isfile(path) else None


def locate_dir(app_dir, rel):
    """The same for a directory; "" and "." are `app_dir` itself."""
    path = _locate(app_dir, "/".join(p for p in rel.split("/") if p != "."))
    return path if path and os.path.isdir(path) else None


def listing(app_dir):
    """[(relative path, os.stat_result)] of the files in `app_dir`, sorted."""
    out = []
    for directory, _, files in os.walk(app_dir):
        for name in files:
            path = os.path.join(directory, name)
            try:
                out.append((os.path.relpath(path, app_dir), os.stat(path)))
            except OSError:         # a link that leads nowhere
                pass
    return sorted(out, key=lambda f: f[0])


def place(app_dir, rel, source):
    """Copy the host file `source` to `rel` in `app_dir`, replacing the file
    AmigaDOS would open and creating missing directories.  Symbolic links are
    not followed: they may lead out of the private copy."""
    path = app_dir
    parts = rel.split("/")
    for i, part in enumerate(parts):
        path = os.path.join(path, _match(path, part) or part)
        if os.path.islink(path):
            raise ValueError("%s: %s is a symbolic link in the app directory" % (rel, path))
        if i < len(parts) - 1 and not os.path.isdir(path):
            os.mkdir(path)
    if os.path.isfile(path):
        os.unlink(path)     # a shipped file may be read-only, and so is its copy
    shutil.copyfile(source, path)


def _mask(data, ignore):
    """Zero the ignored ranges (clipped to the file)."""
    data = bytearray(data)
    for r in ignore:
        end = min(r["offset"] + r["length"], len(data))
        if r["offset"] < end:
            data[r["offset"]:end] = bytes(end - r["offset"])
    return bytes(data)


def _read(path):
    with open(path, "rb") as f:
        return f.read()


def collect(app_dir, entries, bundle_dir, require, baseline=None):
    """Records of the normalised `entries`, the content of those without
    hash_only stored in the bundle.  `require` (reference): a missing file is
    an error, otherwise it is recorded as missing.  `baseline(path)` (reference)
    names the host file that was there before the program ran, or None: a file
    still identical to it was never saved, which is an error."""
    records, contents = [], []
    for e in entries:       # check every entry before the bundle is touched
        if "is" in e:
            found = _state(app_dir, e["path"])
            if require and found != e["is"]:
                raise ValueError("%s: is %s, not %s" % (e["path"], found, e["is"]))
            records.append(dict(e, found=found))
            contents.append(None)
            continue
        src = locate(app_dir, e["path"])
        if src is None:
            if require:
                raise FileNotFoundError("the app saved no file %r in %s" % (e["path"], app_dir))
            records.append({"path": e["path"], "missing": True})
            contents.append(None)
            continue
        raw = _read(src)
        before = baseline(e["path"]) if baseline else None
        if before is not None and raw == _read(before):
            raise ValueError("%s was not changed by the app" % e["path"])
        data = _mask(raw, e["ignore"])
        records.append({"path": e["path"], "size": len(data), "sha256": hashlib.sha256(data).hexdigest(),
                        "hash_only": e["hash_only"], "ignore": e["ignore"]})
        contents.append(None if e["hash_only"] else data)
    cdir = os.path.join(bundle_dir, CONTENT_DIR)
    drop_content(bundle_dir)
    for i, data in enumerate(contents):
        if data is not None:
            os.makedirs(cdir, exist_ok=True)
            with open(content_path(bundle_dir, i), "wb") as f:
                f.write(data)
    return records


def _state(app_dir, rel):
    path = _locate(app_dir, rel)
    return "gone" if path is None else "drawer" if os.path.isdir(path) else "file"


def drop_content(bundle_dir):
    """Delete the content an earlier snapshot stored: only files named as
    `collect` names them (validate_bundle rejects anything else)."""
    cdir = os.path.join(bundle_dir, CONTENT_DIR)
    if os.path.islink(cdir) or not os.path.isdir(cdir):
        return
    for name in os.listdir(cdir):
        path = os.path.join(cdir, name)
        if re.fullmatch(r"[0-9]+\.bin", name) and os.path.isfile(path):
            os.unlink(path)
    if not os.listdir(cdir):
        os.rmdir(cdir)


def content_path(bundle_dir, index):
    return os.path.join(bundle_dir, CONTENT_DIR, "%d.bin" % index)


def content_problems(bundle_dir, records):
    """Stored content that does not match the records: missing, or a file
    under files/ that no record allows (it must not reach a golden)."""
    stored = {content_path(bundle_dir, i) for i, r in enumerate(records)
              if not (r.get("missing") or r.get("hash_only") or "is" in r)}
    hashed = {content_path(bundle_dir, i) for i, r in enumerate(records) if r.get("hash_only")}
    found = {os.path.join(root, name) for root, _, names in os.walk(os.path.join(bundle_dir, CONTENT_DIR))
             for name in names}
    rel = lambda p: os.path.relpath(p, bundle_dir)  # noqa: E731
    return (["missing %s" % rel(p) for p in sorted(stored - found)]
            + ["%s: %s" % (rel(p), "content stored for a hash_only file" if p in hashed
                           else "not listed in app_files") for p in sorted(found - stored)])


def _records(bundle_dir):
    """{path: (index, record)} of a bundle; empty when it has no app_files."""
    with open(os.path.join(bundle_dir, "meta.json")) as f:
        meta = json.load(f)
    return {r["path"]: (i, r) for i, r in enumerate(meta.get("app_files", []))}


def _first_offset(lpath, rpath):
    a, b = _read(lpath), _read(rpath)
    return next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), min(len(a), len(b)))


def _value(record):
    """What a difference reports for one side; None: no file."""
    if "is" in record:
        return {"found": record["found"]}
    return None if record.get("missing") else {"size": record["size"], "sha256": record["sha256"]}


def _settings(record):
    return record.get("is"), record.get("hash_only"), record.get("ignore")


def compare(lpath, rpath):
    """Differences of the saved files of two bundle directories (lxa,
    reference): [{"path", "kind": "missing"|"left"|"size"|"content", "lxa", "ref",
    "first_offset"}] where lxa and ref are {"size", "sha256"} of the masked
    content, None for no file, or {"found"} where `is` was asked for; "left" is
    a file that should be gone."""
    lrec, rrec = _records(lpath), _records(rpath)
    out = []
    for path in sorted(set(lrec) | set(rrec)):
        li, a = lrec.get(path, (None, None))
        ri, b = rrec.get(path, (None, None))
        if b is not None and b.get("missing"):
            raise CompareError("the reference bundle %s has no saved file %s" % (rpath, path))
        if a is None or b is None or (not a.get("missing") and _settings(a) != _settings(b)):
            raise CompareError("saved file %s: %s and %s were taken with different `files` settings; "
                               "re-promote the golden (or repeat the reference run)" % (path, lpath, rpath))
        if "is" in b and b["found"] != b["is"]:
            raise CompareError("the reference bundle %s: %s is %s" % (rpath, path, b["found"]))
        offset = None
        if "is" in a:
            if a["found"] == a["is"]:
                continue
            kind = "left" if a["is"] == "gone" else "missing"
        elif a.get("missing"):
            kind = "missing"
        elif _value(a) == _value(b):
            continue
        else:
            kind = "size" if a["size"] != b["size"] else "content"
            if not a["hash_only"]:
                offset = _first_offset(content_path(lpath, li), content_path(rpath, ri))
        out.append({"path": path, "kind": kind, "lxa": _value(a), "ref": _value(b), "first_offset": offset})
    return out
