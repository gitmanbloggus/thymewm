#!/usr/bin/env python3
"""Send QEMU monitor (HMP) commands over the vm-test unix socket.

Usage: hmp.py "mouse_move 10 20" "mouse_button 1" "mouse_button 0"
"""
import os
import socket
import sys
import time


def main():
    work = os.environ.get("WORK", "/tmp/thymewm-vm")
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(os.path.join(work, "mon.sock"))
    s.settimeout(0.3)
    try:
        s.recv(4096)  # banner
    except socket.timeout:
        pass
    for c in sys.argv[1:]:
        s.sendall((c + "\n").encode())
        time.sleep(0.15)
        out = b""
        while True:
            try:
                chunk = s.recv(4096)
            except socket.timeout:
                break
            if not chunk:
                break
            out += chunk
        text = out.decode(errors="replace").strip()
        if text:
            print(text)
    s.close()


if __name__ == "__main__":
    main()
