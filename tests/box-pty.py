#!/usr/bin/env python3
"""Exercise the interactive editor against a real terminal."""

import errno
import os
import pty
import select
import signal
import sys
import time


def check(binary):
    prompt = b"box> "
    child, tty = pty.fork()
    if not child:
        env = {**os.environ, "TERM": "xterm", "PS1": prompt.decode(), "PS2": "more> "}
        os.execve(binary, [binary, "sh", "-i"], env)

    pending = b""

    def expect(text):
        nonlocal pending
        deadline = time.monotonic() + 5
        while text not in pending:
            wait = max(0, deadline - time.monotonic())
            if not select.select([tty], [], [], wait)[0]:
                raise AssertionError((text, pending[-500:]))
            data = os.read(tty, 4096)
            if not data:
                raise AssertionError((text, pending[-500:]))
            pending += data
        pending = pending.split(text, 1)[1]

    def send(keys):
        os.write(tty, keys)

    try:
        expect(prompt)
        send(b"echo bx\033[Do\014")
        expect(b"\033[H\033[2J\rbox> echo box")
        send(b"\r")
        expect(b"\r\nbox\r\n")
        expect(prompt)
        send(b"\033[A\r")
        expect(b"\r\nbox\r\n")
        expect(prompt)
        send(b"if true; then\r")
        expect(b"more> ")
        send(b"echo cancel\003")
        expect(b"^C\r\n")
        expect(prompt)
        send(b"echo $?\r")
        expect(b"\r\n130\r\n")
        expect(prompt)
        send(b"complete -W 'world wombat' echo; echo ready\r")
        expect(b"\r\nready\r\n")
        expect(prompt)
        send(b"echo wo\t\t")
        expect(b"\r\nwombat\r\nworld\r\n")
        expect(prompt)
        send(b"r\t\r")
        expect(b"\r\nworld\r\n")
        expect(prompt)
        send(b"exit 0\r")
        deadline = time.monotonic() + 5
        while select.select([tty], [], [], max(0, deadline - time.monotonic()))[0]:
            try:
                if not os.read(tty, 4096):
                    break
            except OSError as error:
                if error.errno != errno.EIO:
                    raise
                break
        else:
            raise AssertionError("Box did not exit")
        _, status = os.waitpid(child, 0)
        child = 0
        assert status == 0, status
    finally:
        if child:
            os.kill(child, signal.SIGHUP)
            os.waitpid(child, 0)
        os.close(tty)


if __name__ == "__main__":
    check(os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else "./box"))
    print("PASS: Box cursor editing, Ctrl-L, history, Ctrl-C and Tab completion")
