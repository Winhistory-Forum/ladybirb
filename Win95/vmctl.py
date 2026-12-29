#!/usr/bin/env python3
"""Tiny QEMU HMP client for the Win95 test VM monitor socket (/tmp/qm.sock)."""
import socket, sys, time

def run(cmds, sock_path='/tmp/qm.sock'):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.connect(sock_path)
    s.settimeout(2)
    out = b''
    try:
        out += s.recv(65536)
    except socket.timeout:
        pass
    for c in cmds:
        s.sendall((c + '\n').encode())
        time.sleep(0.15)
        try:
            while True:
                chunk = s.recv(65536)
                if not chunk:
                    break
                out += chunk
                if b'(qemu) ' in chunk:
                    break
        except socket.timeout:
            pass
    s.close()
    return out.decode('utf-8', 'replace')

if __name__ == '__main__':
    print(run(sys.argv[1:]))
