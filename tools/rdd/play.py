"""Use a catalogued app interactively (Phase 281).

    cd tools && python3 -m rdd play <App> [--reset] [--rtg] [--workbench <size>] [--rootless]

The app is copied once to ${XDG_DATA_HOME:-~/.local/share}/lxa/play/<dir>
and lxa runs it there, so what the user saves stays; a later start reuses
the copy.  --reset renames the copy to <dir>.bak-<timestamp> and takes a
fresh one, but not while the app runs from it.  Nothing is ever deleted,
and the corpus is never written to.  Each app has its log beside its copy,
<dir>.log, and that of its previous run in <dir>.previous.log.

The whole Amiga screen is shown in one host window, whatever config.ini says (lxa --screen);
--rootless gives each window on the Workbench a host window of its own.
--workbench is lxa's option: the size and colours of the Workbench screen.
"""

import argparse
import difflib
import fcntl
import glob
import json
import os
import shutil
import sys
import tempfile
import time

from rdd import appfiles
from rdd.scenario import APPS_DIR, APPS_META, ROOT, manifest_assigns, shell_commands, start_needs, workbench_fonts_dir

LXA = os.path.join("build", "host", "bin", "lxa")
ROM = os.path.join("build", "target", "rom", "lxa.rom")
# runs its argument with chip memory only
NO_FAST_MEM = os.path.join("build", "target", "samples", "Samples", "Tests", "Dos", "NoFastMem")
# runs commands and then the program from a shell
RUN_SCRIPT = os.path.join("build", "target", "samples", "Samples", "Tests", "Dos", "RunScript")
BUILT = (LXA, ROM, os.path.join("build", "target", "sys", "System", "Shell"))


EXAMPLES = ROOT     # `start.files` of a manifest are files of this repository


class PlayError(Exception):
    pass


def play_root(env=None):
    env = os.environ if env is None else env
    data = env.get("XDG_DATA_HOME", "")
    if not os.path.isabs(data):     # unset, empty or relative: the XDG default
        data = os.path.join(env.get("HOME") or os.path.expanduser("~"), ".local", "share")
    return os.path.join(data, "lxa", "play")


def load_manifest(name):
    """The manifest of the app `name` (apps/<name>.json, case ignored), of
    the app it is an alias of."""
    names = {os.path.splitext(os.path.basename(p))[0]: p
             for p in glob.glob(os.path.join(APPS_META, "*.json"))}
    folded = {n.casefold(): n for n in names}
    found = name if name in names else folded.get(name.casefold())
    if found is None:
        close = [folded[n] for n in difflib.get_close_matches(name.casefold(), folded, n=5, cutoff=0.4)]
        raise PlayError("no app %r. %s" % (name, "Did you mean: %s?" % ", ".join(close) if close else
                                           "The apps are: %s" % ", ".join(sorted(names, key=str.casefold))))
    with open(names[found]) as f:
        manifest = json.load(f)
    if "alias_of" in manifest:
        return load_manifest(manifest["alias_of"])
    return manifest


def program(manifest, app_dir):
    """The host path of the app's program in the host directory `app_dir`."""
    exe = manifest["executable"]
    return appfiles.locate(app_dir, exe) or os.path.join(app_dir, exe)


def command(manifest, app_dir, lxa, rtg=False, rootless=False, fonts=None, workbench=None):
    """The lxa command line that runs the app in the host directory `app_dir`,
    from the program's own drawer.  `fonts`: the Workbench's fonts, which come
    behind those of the program and of lxa."""
    needs = start_needs(manifest)
    cmd = [lxa, "--rootless" if rootless else "--screen"] + (["--rtg"] if rtg or needs["rtg"] else [])
    if workbench:
        cmd += ["--workbench", workbench]
    for name, rel, add in manifest_assigns(manifest):
        cmd += ["--assign-add" if add else "--assign",
                "%s=%s" % (name, appfiles.locate_dir(app_dir, rel) or os.path.normpath(os.path.join(app_dir, rel)))]
    if fonts:
        cmd += ["--assign-add", "FONTS=%s" % fonts]
    if needs["stack"]:
        cmd += ["--stack", str(needs["stack"])]
    exe = program(manifest, app_dir)
    if needs["before"]:
        return cmd + [os.path.join(ROOT, RUN_SCRIPT),
                      shell_commands(needs, "CWD:%s" % os.path.basename(exe), needs["args"])]
    cmd += [exe] if needs["fast"] else [os.path.join(ROOT, NO_FAST_MEM), '"CWD:%s"' % os.path.basename(exe)]
    return cmd + ([needs["args"]] if needs["args"] else [])


def _inside(path, parent):
    return path == parent or path.startswith(os.path.join(parent, ""))


def _make_private(source, copy):
    """Make the fresh `copy` of `source` writable and keep its symbolic links
    from leading out of it: those that do in the source are replaced."""
    top = os.path.realpath(source)
    for directory, dirs, files in os.walk(copy):
        os.chmod(directory, os.stat(directory).st_mode | 0o700)
        for name in dirs + files:
            path = os.path.join(directory, name)
            if not os.path.islink(path):
                if name in files:
                    os.chmod(path, os.stat(path).st_mode | 0o600)
                continue
            target = os.path.realpath(os.path.join(source, os.path.relpath(path, copy)))
            os.unlink(path)
            if _inside(target, top):
                os.symlink(os.path.relpath(os.path.join(copy, os.path.relpath(target, top)), directory), path)
            elif os.path.isdir(target):
                shutil.copytree(target, path)
                _make_private(target, path)
            elif os.path.isfile(target):
                shutil.copyfile(target, path)


def _backup_name(copy, stamp):
    name, n = "%s.bak-%s" % (copy, stamp), 1
    while os.path.lexists(name):
        n += 1
        name = "%s.bak-%s-%d" % (copy, stamp, n)
    return name


def prepare(manifest, source, root, reset=False, stamp=None):
    """The private copy of the app in `root`, taken from `source` when there
    is none or on `reset` -> (copy, the backup made or None, copied now?)."""
    copy = os.path.join(root, manifest["dir"])
    have = os.path.isdir(copy)
    if have and not reset:
        return copy, None, False
    if not os.path.isdir(source) or not appfiles.locate(source, manifest["executable"]):
        raise PlayError("the files of %s are not there: %s\n(set LXA_APPS to the directory with the apps)"
                        % (manifest["name"], os.path.join(source, manifest["executable"])))
    os.makedirs(root, exist_ok=True)
    # under another name until it is complete
    partial = tempfile.mkdtemp(prefix=".%s.partial-" % manifest["dir"], dir=root)
    backup = None
    try:
        shutil.copytree(source, partial, symlinks=True, dirs_exist_ok=True)
        _make_private(source, partial)
        for target, own in start_needs(manifest)["files"].items():
            appfiles.place(partial, target, os.path.join(EXAMPLES, own))
        if have:
            backup = _backup_name(copy, stamp or time.strftime("%Y%m%d-%H%M%S"))
            os.rename(copy, backup)
        try:
            os.rename(partial, copy)
        except BaseException as e:
            if backup:
                try:
                    os.rename(backup, copy)
                except OSError:
                    raise PlayError("cannot put the new copy of %s in place: %s\nYour files are in %s; "
                                    "rename it to %s to go on with them"
                                    % (manifest["name"], e, backup, copy)) from e
            raise
    except (OSError, shutil.Error, ValueError) as e:       # ValueError: a file of ours would go through a link
        raise PlayError("cannot copy %s to %s: %s" % (source, copy, e)) from e
    finally:
        if os.path.isdir(partial):
            _make_writable_and_remove(partial)
    return copy, backup, True


def workbench_fonts(root, profile):
    """The copy of the Workbench's fonts in `root`, made on the first use ->
    (directory or None, why not).  A copy, because FONTS: is writable and the
    reference system must stay as it was built."""
    source, copy = workbench_fonts_dir(profile), os.path.join(root, ".fonts-%s" % profile)
    if os.path.isdir(copy):
        return copy, None
    if not os.path.isdir(source):
        return None, "%s; tools/refsys/build_refsys.sh makes them from your Workbench disks" % source
    partial = tempfile.mkdtemp(prefix=".fonts.partial-", dir=root)
    try:
        shutil.copytree(source, partial, dirs_exist_ok=True)
        _make_private(source, partial)
        os.rename(partial, copy)
    except (OSError, shutil.Error) as e:
        if not os.path.isdir(copy):     # else another start was faster
            return None, "cannot copy %s: %s" % (source, e)
    finally:
        if os.path.isdir(partial):
            _make_writable_and_remove(partial)
    return copy, None


def lock(root, manifest, reset):
    """A lock on the app's copy that lxa inherits through exec and that ends
    with it: shared by all who use the copy, exclusive for `reset`.  None
    where there are no locks: only `reset` minds."""
    os.makedirs(root, exist_ok=True)
    fd = os.open(os.path.join(root, ".%s.lock" % manifest["dir"]), os.O_RDWR | os.O_CREAT | os.O_CLOEXEC, 0o600)
    try:
        fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB if reset else fcntl.LOCK_SH)
    except BlockingIOError:
        os.close(fd)
        raise PlayError("%s is running: close it before --reset" % manifest["name"]) from None
    except OSError as e:        # a file system without locks, some network mounts
        copy = os.path.join(root, manifest["dir"])
        if reset and os.path.lexists(copy):
            os.close(fd)
            raise PlayError("cannot tell whether %s is running (no locks in %s: %s)\n"
                            "Close it, rename %s and start again without --reset"
                            % (manifest["name"], root, e.strerror, copy)) from None
        os.close(fd)
        return None
    os.set_inheritable(fd, True)
    return fd


def take_log(root, manifest):
    """The log file of this run -> (path, path of the log of the run before or
    None).  Each app has its own, and a second one when it runs twice at the same
    time: the one whose lock is free, which lxa inherits through exec.  What was
    in it is kept as the previous log.  The file stays the same one, so that the
    lock counts for everybody who opens it.  A log that cannot be written or kept
    is no reason not to start."""
    n = 1
    while True:
        name = os.path.join(root, manifest["dir"] if n == 1 else "%s.%d" % (manifest["dir"], n))
        log, previous = name + ".log", name + ".previous.log"
        try:
            fd = os.open(log, os.O_RDWR | os.O_CREAT | os.O_CLOEXEC, 0o600)
        except OSError as e:
            print("rdd play: cannot open the log %s: %s" % (log, e.strerror), file=sys.stderr)
            return log, None
        try:
            fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            os.close(fd)
            n += 1
            continue
        except OSError:         # no locks here: runs at the same time share the log
            pass
        os.set_inheritable(fd, True)
        return log, previous if os.fstat(fd).st_size and _keep_log(log, previous) else None


def _keep_log(log, previous):
    """Copy the log of the run before -> whether that worked."""
    new = previous + ".new"
    try:
        shutil.copyfile(log, new)
        os.replace(new, previous)
        return True
    except OSError as e:
        print("rdd play: the log of the run before is not kept: %s" % e.strerror, file=sys.stderr)
    try:
        os.unlink(new)
    except OSError:
        pass
    return False


def _make_writable_and_remove(path):
    """Delete an unfinished copy, which may have read-only directories."""
    for directory, _, _ in os.walk(path):
        os.chmod(directory, os.stat(directory).st_mode | 0o700)
    shutil.rmtree(path)


def start(name, reset=False, rtg=False, rootless=False, workbench=None):
    """Prepare the copy, say where things are and become lxa."""
    manifest = load_manifest(name)
    if not manifest.get("executable"):
        raise PlayError("the manifest of %s names no program" % name)
    needs = start_needs(manifest)
    built = BUILT + (() if needs["fast"] else (NO_FAST_MEM,)) + ((RUN_SCRIPT,) if needs["before"] else ())
    missing = [p for p in built if not os.path.isfile(os.path.join(ROOT, p))]
    if missing:
        raise PlayError("lxa is not built (%s is missing): run ./build.sh in %s" % (missing[0], ROOT))
    root = play_root()
    held = lock(root, manifest, reset)
    copy, backup, fresh = prepare(manifest, os.path.join(APPS_DIR, manifest["dir"]), root, reset=reset)
    if not appfiles.locate(copy, manifest["executable"]):
        raise PlayError("%s is gone from %s; `--reset` takes a fresh copy and keeps this one as a backup"
                        % (manifest["executable"], copy))
    lxa = os.path.join(ROOT, LXA)
    fonts, no_fonts = workbench_fonts(root, "rtg" if rtg or needs["rtg"] else "aga") if needs["fonts"] else (None, None)
    cmd = command(manifest, copy, lxa, rtg=rtg, rootless=rootless, fonts=fonts, workbench=workbench)
    drawer = os.path.dirname(program(manifest, copy))
    cmd[1:1] = ["-r", os.path.join(ROOT, ROM)]     # the ROM of this build, whatever config.ini says
    if backup:
        print("The old copy is kept in %s" % backup)
    print("%s runs in %s copy: %s" % (manifest["name"], "a new" if fresh else "your", copy))
    if no_fonts:
        print("The Workbench 3.1 fonts are missing (%s): %s uses them and may refuse to start or show other letters."
              % (no_fonts, manifest["name"]))
    print("Files you save go to %s" % drawer)
    print("Closing the host window ends lxa without asking the program: save your work first.")
    print("Right Amiga (menu shortcuts) is Right Ctrl, the Menu key or the right Super key, or what [keyboard] in config.ini says.")
    log, previous = take_log(root, manifest)
    print("Log: %s%s" % (log, " (of the run before: %s)" % previous if previous else ""), flush=True)
    if reset and held is not None:
        fcntl.flock(held, fcntl.LOCK_SH)
    os.chdir(drawer)      # the program starts in its own drawer, as from the Workbench
    os.environ["LXA_LOG"] = log
    os.execv(lxa, cmd)
    return 0


def main(argv):
    ap = argparse.ArgumentParser(prog="rdd play", description="use a catalogued app interactively")
    ap.add_argument("app", help="name of a manifest in apps/")
    ap.add_argument("--reset", action="store_true", help="rename the private copy and take a fresh one")
    ap.add_argument("--rtg", action="store_true", help="with an RTG graphics board (lxa --rtg); some manifests ask for it")
    ap.add_argument("--workbench", metavar="SIZE",
                    help="the Workbench screen, for example 640x256x4 or, with --rtg, 800x600 (lxa --workbench)")
    ap.add_argument("--rootless", action="store_true",
                    help="a host window for each window on the Workbench instead of the whole Amiga screen in one")
    a = ap.parse_args(argv)
    try:
        return start(a.app, reset=a.reset, rtg=a.rtg, rootless=a.rootless, workbench=a.workbench)
    except (PlayError, OSError) as e:
        print("rdd play: %s" % e, file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("rdd play: interrupted", file=sys.stderr)
        return 130
