#!/usr/bin/env python3
"""Servidor que imita a la Switch y comprueba el receptor compilado en PC."""
import os, socket, struct, subprocess, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))

def packet(flags, w, h, data, seq=0):
    return struct.pack('<4sHHIIIIII', b'SFTR', 2, flags, w, h, 0, len(data), 0, seq) + data

def run(exe, chunks):
    srv = socket.socket(); srv.bind(('127.0.0.1', 0)); srv.listen(1)
    got = {}
    def serve():
        c, _ = srv.accept()
        got['request'] = c.recv(4, socket.MSG_WAITALL)
        blob = b''.join(chunks)
        for i in range(0, len(blob), 1000):       # troceado como en una red real
            try: c.sendall(blob[i:i + 1000])
            except OSError: break
        time.sleep(0.3); c.close()
    t = threading.Thread(target=serve, daemon=True); t.start()
    out = subprocess.run([exe, str(srv.getsockname()[1])], capture_output=True, text=True, timeout=30).stdout.split('\n')
    t.join(5); srv.close()
    assert got['request'] == b'SFTK', got
    return [l for l in out if l]

def main():
    with tempfile.TemporaryDirectory() as d:
        exe = os.path.join(d, 'host_test')
        subprocess.run(['cc', '-std=gnu11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                        os.path.join(HERE, 'host_test.c'), os.path.join(HERE, '..', 'src', 'sft.c'), '-o', exe], check=True)
        big = os.urandom(700_000)
        out = run(exe, [packet(0, 0, 0, b''), packet(2 | 4, 1280, 720, big, 1),
                        packet(8, 48000, 2, bytes(3200), 2), packet(8 | 16, 0, 0, bytes(192), 3),
                        packet(2 | 128, 1920, 1080, b'abc', 4)])
        assert out == ['empty', f'kind=1 flags=6 1280x720 len={len(big)} seq=1 sum={sum(big)}',
                       'kind=2 flags=8 48000x2 len=3200 seq=2 sum=0', 'kind=3 flags=24 0x0 len=192 seq=3 sum=0',
                       'kind=1 flags=2 1920x1080 len=3 seq=4 sum=294', 'end'], out
        assert run(exe, [b'X' * 32]) == ['bad']
        assert run(exe, [packet(2, 4000, 720, b'a')]) == ['bad']
        assert run(exe, [packet(2, 1280, 720, bytes(100))[:80]]) == ['truncated']
        huge = struct.pack('<4sHHIIIIII', b'SFTR', 2, 2, 1280, 720, 0, 0xFFFFFFFF, 0, 0)
        assert run(exe, [huge]) == ['bad']
    print('OK: 5 casos')

if __name__ == '__main__':
    main()
