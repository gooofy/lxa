"""Processes of the tests that must not outlive them, nor hold them up.

As a program: waits until the test's Python is gone, however it ended, and then
kills the processes and removes the directories it was told of."""

import os
import shutil
import signal
import subprocess
import sys
import time


def stat(pid):
    """(state, parent, start time) or None"""
    try:
        with open("/proc/%d/stat" % pid) as f:
            fields = f.read().rpartition(")")[2].split()
    except (OSError, ProcessLookupError):
        return None
    return fields[0], int(fields[1]), int(fields[19])


def name(pid):
    try:
        with open("/proc/%d/comm" % pid) as f:
            return f.read().strip()
    except OSError:
        return "?"


def family(pid):
    """a process and all that it has started, itself first"""
    parents = {int(p): s[1] for p in os.listdir("/proc") if p.isdigit() and (s := stat(int(p)))}
    found = [pid]
    for parent in found:
        found += [p for p, of in parents.items() if of == parent]
    return found


def kill(pid):
    """SIGKILL to the whole family; it reaches stopped processes, too"""
    for p in family(pid):
        try:
            os.kill(p, signal.SIGKILL)
        except ProcessLookupError:
            pass


def describe(pid):
    """what a process and its children are doing"""
    text = ""
    for p in family(pid):
        try:
            with open("/proc/%d/wchan" % p) as f:
                wchan = f.read()
        except OSError:
            wchan = "?"
        text += "%d %s: state %s, wchan %s\n" % (p, name(p), (stat(p) or "?")[0], wchan)
        if shutil.which("gdb"):
            try:
                text += subprocess.run(["gdb", "-p", str(p), "-batch", "-nx", "-ex", "thread apply all bt 20"],
                                       env={**os.environ, "DEBUGINFOD_URLS": ""}, stdin=subprocess.DEVNULL,
                                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=10,
                                       errors="replace").stdout[-6000:]
            except (subprocess.TimeoutExpired, OSError) as e:
                text += "no stack: %s\n" % e
    return text


_watcher = None                         # the pipe to it


def watch(what):
    """a process (its number) or a directory"""
    global _watcher
    if not _watcher:
        # a session of its own: Ctrl-C in the terminal is not for it
        watcher = subprocess.Popen([sys.executable, os.path.abspath(__file__)], stdin=subprocess.PIPE,
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
        watcher.wait()
        _watcher = watcher.stdin
    line = "dir %s\n" % what if isinstance(what, str) else "pid %d %d\n" % (what, stat(what)[2])
    _watcher.write(line.encode())
    _watcher.flush()


def main():
    if os.fork():                       # ctest kills all descendants of a test that takes too long
        return
    pids, dirs = [], []
    for line in sys.stdin:
        kind, _, what = line.rstrip("\n").partition(" ")
        if kind == "pid":
            pids.append([int(n) for n in what.split()])
        else:
            dirs.append(what)
    for pid, started in pids:
        s = stat(pid)
        if s and s[2] == started:       # not another one with the same number
            kill(pid)
    for _ in range(20):                 # what is dying may still write
        for d in dirs:
            shutil.rmtree(d, ignore_errors=True)
        if not any(map(os.path.exists, dirs)):
            break
        time.sleep(0.1)


if __name__ == "__main__":
    main()
