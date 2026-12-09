#!/usr/bin/env python3
# Copyright (c) 2026 REVYTECH, Inc.
# SPDX-License-Identifier: BSD-2-Clause
#
# The one way the kit runs a command: an argument vector, never a shell, no
# input, and its output and its error output together.  Nothing here writes to
# a device; what a command does is the business of the caller's whitelist.
import os

EXIT_NOT_FOUND = 127
EXIT_SIGNALLED = 128
READ_CHUNK = 65536


def read_all(fd):
    chunks = []
    while True:
        chunk = os.read(fd, READ_CHUNK)
        if not chunk:
            return b"".join(chunks).decode(errors="replace")
        chunks.append(chunk)


def exit_code(status):
    if os.WIFSIGNALED(status):
        return EXIT_SIGNALLED + os.WTERMSIG(status)
    return os.WEXITSTATUS(status)


def execute(cmd):
    """Run a command; (exit status, its output)."""
    r, w = os.pipe()
    actions = [(os.POSIX_SPAWN_OPEN, 0, os.devnull, os.O_RDONLY, 0),
               (os.POSIX_SPAWN_DUP2, w, 1), (os.POSIX_SPAWN_DUP2, w, 2),
               (os.POSIX_SPAWN_CLOSE, r), (os.POSIX_SPAWN_CLOSE, w)]
    try:
        pid = os.posix_spawnp(cmd[0], list(cmd), os.environ,
                              file_actions=actions)
    except OSError as e:
        os.close(r)
        os.close(w)
        return EXIT_NOT_FOUND, "%s: %s" % (cmd[0], e.strerror)
    os.close(w)
    try:
        text = read_all(r)
    finally:
        os.close(r)
    _, status = os.waitpid(pid, 0)
    return exit_code(status), text
