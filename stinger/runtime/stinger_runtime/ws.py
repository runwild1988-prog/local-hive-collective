"""A small WebSocket (RFC 6455) server side and client side on plain sockets, so the runtime needs nothing beyond Python itself.

Text messages only (JSON), with ping/pong and close. Server frames are not masked; client frames are. One thread reads; any thread may
send (sends are locked).
"""
import base64
import hashlib
import os
import socket
import struct
import threading
import urllib.parse

GUID = b'258EAFA5-E914-47DA-95CA-C5AB0DC85B11'
MAX_MESSAGE = 16 << 20


class Closed(Exception):
    pass


def accept_key(key):
    return base64.b64encode(hashlib.sha1(key.encode() + GUID).digest()).decode()


class Socket:
    """One WebSocket over a connected socket. client=True masks what it sends (the client side)."""

    def __init__(self, sock, client=False, rfile=None):
        self.sock, self.client = sock, client
        self.rfile = rfile or sock.makefile('rb')
        self.lock = threading.Lock()
        self.closed = False

    def _read(self, n):
        b = self.rfile.read(n)
        if b is None or len(b) < n:
            raise Closed('the connection ended')
        return b

    def _frame(self):
        b1, b2 = self._read(2)
        fin, op, masked, n = b1 & 0x80, b1 & 0x0F, b2 & 0x80, b2 & 0x7F
        if b1 & 0x70:
            raise Closed('unexpected frame bits')
        if n == 126:
            n = struct.unpack('>H', self._read(2))[0]
        elif n == 127:
            n = struct.unpack('>Q', self._read(8))[0]
        if n > MAX_MESSAGE:
            raise Closed('message too big')
        if not self.client and not masked:
            raise Closed('a client frame must be masked')
        mask = self._read(4) if masked else None
        data = self._read(n)
        if mask:
            data = bytes(c ^ mask[i % 4] for i, c in enumerate(data)) if n < 4096 else _unmask(data, mask)
        return bool(fin), op, data

    def recv(self):
        """The next text message as str; raises Closed when the other side closes or the connection drops."""
        parts, kind = [], None
        while True:
            fin, op, data = self._frame()
            if op == 0x8:
                code = struct.unpack('>H', data[:2])[0] if len(data) >= 2 else 1000
                try:
                    self._send(0x8, struct.pack('>H', code if code in (1000, 1001) else 1000))
                except OSError:
                    pass
                self.closed = True
                raise Closed(f'closed ({code})')
            if op == 0x9:
                self._send(0xA, data)
                continue
            if op == 0xA:
                continue
            if op in (0x1, 0x2):
                if kind is not None:
                    raise Closed('a new message began before the last one ended')
                kind, parts = op, [data]
            elif op == 0x0:
                if kind is None:
                    raise Closed('a continuation with nothing to continue')
                parts.append(data)
            else:
                raise Closed(f'unknown opcode {op}')
            if sum(len(p) for p in parts) > MAX_MESSAGE:
                raise Closed('message too big')
            if fin:
                if kind != 0x1:
                    raise Closed('only text messages are used')
                return b''.join(parts).decode('utf-8')

    def _send(self, op, data):
        n = len(data)
        head = bytes([0x80 | op])
        mb = 0x80 if self.client else 0
        if n < 126:
            head += bytes([mb | n])
        elif n < 65536:
            head += bytes([mb | 126]) + struct.pack('>H', n)
        else:
            head += bytes([mb | 127]) + struct.pack('>Q', n)
        if self.client:
            mask = os.urandom(4)
            data = mask + _unmask(data, mask)
        with self.lock:
            if self.closed and op != 0x8:
                raise Closed('already closed')
            self.sock.sendall(head + data)

    def send(self, text):
        self._send(0x1, text.encode('utf-8'))

    def close(self, code=1000):
        if not self.closed:
            try:
                self._send(0x8, struct.pack('>H', code))
            except OSError:
                pass
        self.closed = True
        try:
            self.sock.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self.sock.close()


def _unmask(data, mask):
    n = len(data)
    whole = int.from_bytes(mask * (n // 4 + 1), 'little')
    return (int.from_bytes(data, 'little') ^ (whole & ((1 << (8 * n)) - 1))).to_bytes(n, 'little')


def connect(url, origin=None, timeout=10, headers=None):
    """Client side: open ws://127.0.0.1:PORT/path?query. Returns a Socket."""
    u = urllib.parse.urlsplit(url)
    if u.scheme != 'ws' or not u.hostname or not u.port:
        raise ValueError('needs ws://host:port/path')
    sock = socket.create_connection((u.hostname, u.port), timeout=timeout)
    key = base64.b64encode(os.urandom(16)).decode()
    path = (u.path or '/') + (('?' + u.query) if u.query else '')
    lines = [f'GET {path} HTTP/1.1', f'Host: {u.hostname}:{u.port}', 'Upgrade: websocket', 'Connection: Upgrade',
             f'Sec-WebSocket-Key: {key}', 'Sec-WebSocket-Version: 13']
    if origin:
        lines.append(f'Origin: {origin}')
    for k, v in (headers or {}).items():
        lines.append(f'{k}: {v}')
    sock.sendall(('\r\n'.join(lines) + '\r\n\r\n').encode())
    rfile = sock.makefile('rb')
    status = rfile.readline(4096).decode('latin-1')
    headers = {}
    while True:
        line = rfile.readline(8192).decode('latin-1')
        if line in ('\r\n', '\n', ''):
            break
        k, _, v = line.partition(':')
        headers[k.strip().lower()] = v.strip()
    if ' 101 ' not in status or headers.get('sec-websocket-accept') != accept_key(key):
        sock.close()
        raise Closed(f'the server did not accept the connection: {status.strip()}')
    sock.settimeout(None)
    return Socket(sock, client=True, rfile=rfile)
