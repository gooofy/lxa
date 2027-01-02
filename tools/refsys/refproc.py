"""The processes of a reference instance (refctl): which they are, and how they end.

refctl starts the emulator and its X server each as the leader of a session and of a
process group, and gives both a mark of their own in the environment, new at each boot.
Numbers are used again, and what state.json names may be somebody else's by now: a group
is an instance's only when its number, its session and the mark fit.  The leader may be
gone; what it started has the group and the mark, too.  A machine of an older refctl has no
mark; there an argument of its command line does, which only that instance has.
"""
import os
import signal
import time

MARK = "LXA_REFCTL_MACHINE"


def _stat(pid):
    """-> (state, group, session)"""
    with open("/proc/%d/stat" % pid) as f:
        fields = f.read().rpartition(")")[2].split()
    return fields[0], int(fields[2]), int(fields[3])


def members(group, mark):
    """The numbers of the living processes of this group with this mark, or argument."""
    found = []
    if not group or not mark or group == os.getpgrp():
        return found
    want = ("%s=%s" % (MARK, mark)).encode()
    for name in os.listdir("/proc"):
        if not name.isdigit():
            continue
        try:
            state, pgrp, session = _stat(int(name))
            # zombies have ended
            if pgrp != group or session != group or state in "ZX":
                continue
            with open("/proc/%s/environ" % name, "rb") as f:
                marked = want in f.read().split(b"\0")
            with open("/proc/%s/cmdline" % name, "rb") as f:
                if marked or mark.encode() in f.read().split(b"\0"):
                    found.append(int(name))
        except (OSError, ValueError):       # it has just ended, or is another user's
            pass
    return found


def _wait(group, mark, seconds):
    deadline = time.time() + seconds
    while members(group, mark):
        if time.time() > deadline:
            return False
        time.sleep(0.05)
    return True


def end(group, mark, patience=3.0):
    """End the group -> True when nothing of it is left."""
    for sig, seconds in ((signal.SIGTERM, patience), (signal.SIGKILL, 10.0)):
        if not members(group, mark):
            return True
        try:
            os.killpg(group, sig)
        except ProcessLookupError:
            pass
        if _wait(group, mark, seconds):
            return True
    return False


def emulator_state(state, ended):
    """What is known of an emulator, in words.  state: the instance's state.json; ended: the
    file in which its shell notes how it ended.  None: it ends just now, ask again."""
    shell = state.get("fsuae_pid")
    left = members(shell, state.get("mark"))    # before the file: a shell that is gone has written it
    try:
        with open(ended) as f:
            status = int(f.read())
        return "the emulator has ended: " + (
            "signal %d" % (status - 128) if status > 128 else "exit status %d" % status)
    except (OSError, ValueError):
        pass
    if state.get("stopped"):
        return "the emulator was stopped"
    if not shell:
        return "the emulator was not started"
    if left == [shell]:
        return None
    return "the emulator runs" if left else "how the emulator ended is not known"
