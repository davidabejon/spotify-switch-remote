#!/usr/bin/env python3
"""Proof of concept: control another Spotify Connect device from the PC.

Uses the app's own identity (source/platform/pair.c, ap.c, login5.c) and the
internal connect-state service plus the dealer websocket, not the Web API.
Standard library only.

    python tools/connect_spike.py --cache ../spike-cache.json            # probe
    python tools/connect_spike.py --cache ../spike-cache.json watch 60
    python tools/connect_spike.py --cache ../spike-cache.json volume 40
    python tools/connect_spike.py --selftest

The cache file holds a refresh token. It and the dump directory must live
outside the repository. Tokens are never printed.

Commands: probe (default), devices, watch N, pause, resume, next, prev,
seek MS, volume PCT, shuffle on|off, repeat off|context|track,
add_to_queue URI, play CONTEXT_URI [TRACK_URI], transfer DEVICE_ID.
Only probe (pause then resume) and the explicit commands change playback.
"""

import argparse
import base64
import gzip
import hashlib
import hmac
import http.client
import json
import os
import secrets
import select
import socket
import ssl
import struct
import sys
import tempfile
import time
import urllib.parse

CLIENT_ID = "65b708073fc0480ea92a077233ca87bd"
SCOPES = ("streaming playlist-read-private playlist-read-collaborative "
          "user-library-read user-library-modify user-read-email user-read-private")
USER_AGENT = "spotify-switch/1.0"
DEVICE_NAME = "spotify-switch remote"

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def say(*parts):
    print(*parts, flush=True)


class SpikeError(Exception):
    pass


# --------------------------------------------------------------- protobuf

def varint(n):
    n &= (1 << 64) - 1
    out = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        out.append(b | (0x80 if n else 0))
        if not n:
            return bytes(out)


def pb_int(field, value):
    return varint(field << 3) + varint(int(value))


def pb_bytes(field, value):
    if isinstance(value, str):
        value = value.encode()
    return varint(field << 3 | 2) + varint(len(value)) + value


def _read_varint(data, i):
    shift = value = 0
    while True:
        if i >= len(data) or shift > 63:
            raise ValueError("bad varint")
        b = data[i]
        i += 1
        value |= (b & 0x7F) << shift
        if not b & 0x80:
            return value, i
        shift += 7


def pb_fields(data):
    """[(field, wire_type, int or bytes)]"""
    out, i = [], 0
    while i < len(data):
        key, i = _read_varint(data, i)
        field, wire = key >> 3, key & 7
        if wire == 0:
            value, i = _read_varint(data, i)
        else:
            if wire == 2:
                size, i = _read_varint(data, i)
            elif wire in (1, 5):
                size = 8 if wire == 1 else 4
            else:
                raise ValueError("unsupported wire type %d" % wire)
            value = data[i:i + size]
            if len(value) != size:
                raise ValueError("truncated field")
            i += size
        out.append((field, wire, value))
    return out


def pb_get(data, field, default=None):
    for f, _, v in pb_fields(data):
        if f == field:
            return v
    return default


# Just enough of spotify/connectstate/{connect,player}.proto to turn a protobuf
# cluster into the same dict shape the JSON form has.
# field number -> (name, kind); kind: str int bool, a schema, [schema], {schema}
_OPTIONS = {1: ("shuffling_context", "bool"), 2: ("repeating_context", "bool"),
            3: ("repeating_track", "bool")}
_TRACK = {1: ("uri", "str"), 2: ("uid", "str"), 3: ("metadata", {None: "str"}),
          6: ("provider", "str")}
_PLAYER = {1: ("timestamp", "int"), 2: ("context_uri", "str"), 7: ("track", _TRACK),
           10: ("position_as_of_timestamp", "int"), 11: ("duration", "int"),
           12: ("is_playing", "bool"), 13: ("is_paused", "bool"),
           16: ("options", _OPTIONS), 20: ("next_tracks", [_TRACK])}
_CAPS = {2: ("can_be_player", "bool"), 12: ("hidden", "bool"),
         13: ("disable_volume", "bool"), 16: ("is_controllable", "bool")}
_DEVINFO = {1: ("can_play", "bool"), 2: ("volume", "int"), 3: ("name", "str"),
            4: ("capabilities", _CAPS), 7: ("device_type", "int"),
            10: ("device_id", "str")}
_CLUSTER = {1: ("changed_timestamp_ms", "int"), 2: ("active_device_id", "str"),
            3: ("player_state", _PLAYER), 4: ("device", {None: _DEVINFO}),
            9: ("server_timestamp_ms", "int")}
_UPDATE = {1: ("cluster", _CLUSTER), 2: ("update_reason", "int"),
           3: ("ack_id", "str"), 4: ("devices_that_changed", ["str"])}

DEVICE_TYPES = ["unknown", "computer", "tablet", "smartphone", "speaker", "tv",
                "avr", "stb", "audio_dongle", "game_console", "cast_video",
                "cast_audio", "automobile", "smartwatch", "chromebook"]


def _value(kind, raw):
    if kind == "str":
        return raw.decode("utf-8", "replace")
    if kind == "int":
        return raw - (1 << 64) if raw >= 1 << 63 else raw
    if kind == "bool":
        return bool(raw)
    return pb_decode(kind, raw)


def pb_decode(schema, data):
    out = {}
    for field, _, raw in pb_fields(data):
        if field not in schema:
            continue
        name, kind = schema[field]
        if isinstance(kind, list):
            out.setdefault(name, []).append(_value(kind[0], raw))
        elif isinstance(kind, dict) and None in kind:      # map<string, X>
            key = pb_get(raw, 1, b"").decode("utf-8", "replace")
            val = pb_get(raw, 2, b"")
            out.setdefault(name, {})[key] = _value(kind[None], val)
        else:
            out[name] = _value(kind, raw)
    return out


# ---------------------------------------------------------------- shannon
# Port of source/platform/shannon.c (itself a port of the MIT shannon crate).

M32 = 0xFFFFFFFF
INITKONST = 0x6996C53A
KEYP = 13


def _rotl(w, n):
    return ((w << n) | (w >> (32 - n))) & M32


class Shannon:
    def __init__(self, key):
        r = [1, 1]
        for i in range(2, 16):
            r.append((r[i - 1] + r[i - 2]) & M32)
        self.R, self.CRC = r, [0] * 16
        self.konst, self.sbuf, self.mbuf, self.nbuf = INITKONST, 0, 0, 0
        self._loadkey(key)
        self.konst = self.R[0]
        self.initR = list(self.R)

    def nonce(self, nonce):
        self.R = list(self.initR)
        self.konst = INITKONST
        self._loadkey(nonce)
        self.konst = self.R[0]
        self.nbuf = 0

    def nonce_u32(self, n):
        self.nonce(struct.pack(">I", n))

    def _cycle(self):
        R = self.R
        t = R[12] ^ R[13] ^ self.konst
        t ^= _rotl(t, 5) | _rotl(t, 7)
        t ^= _rotl(t, 19) | _rotl(t, 22)
        t ^= _rotl(R[0], 1)
        del R[0]
        R.append(t)
        t = R[2] ^ R[15]
        t ^= _rotl(t, 7) | _rotl(t, 22)
        t ^= _rotl(t, 5) | _rotl(t, 19)
        R[0] ^= t
        self.sbuf = t ^ R[8] ^ R[12]

    def _diffuse(self):
        for _ in range(16):
            self._cycle()

    def _macfunc(self, i):
        c = self.CRC
        t = c[0] ^ c[2] ^ c[15] ^ i
        del c[0]
        c.append(t)
        self.R[KEYP] ^= i

    def _loadkey(self, key):
        padded = key + b"\0" * (-len(key) % 4)
        for (word,) in struct.iter_unpack("<I", padded):
            self.R[KEYP] ^= word
            self._cycle()
        self.R[KEYP] ^= len(key)
        self._cycle()
        self.CRC = list(self.R)
        self._diffuse()
        self.R = [a ^ b for a, b in zip(self.R, self.CRC)]

    def _byte(self, buf, at, decrypting):
        key = (self.sbuf >> (32 - self.nbuf)) & 0xFF
        if decrypting:
            buf[at] ^= key
            self.mbuf ^= (buf[at] << (32 - self.nbuf)) & M32
        else:
            self.mbuf ^= (buf[at] << (32 - self.nbuf)) & M32
            buf[at] ^= key
        self.nbuf -= 8

    def _process(self, data, decrypting):
        buf, at, size = bytearray(data), 0, len(data)
        while self.nbuf and at < size:
            self._byte(buf, at, decrypting)
            at += 1
            self._macfunc(self.mbuf)      # per byte, exactly as shannon.c does
        if self.nbuf:
            return bytes(buf)
        end = at + ((size - at) & ~3)
        while at < end:
            self._cycle()
            (t,) = struct.unpack_from("<I", buf, at)
            if decrypting:
                t ^= self.sbuf
                self._macfunc(t)
            else:
                self._macfunc(t)
                t ^= self.sbuf
            struct.pack_into("<I", buf, at, t)
            at += 4
        if at < size:
            self._cycle()
            self.mbuf, self.nbuf = 0, 32
            while at < size:
                self._byte(buf, at, decrypting)
                at += 1
        return bytes(buf)

    def encrypt(self, data):
        return self._process(data, False)

    def decrypt(self, data):
        return self._process(data, True)

    def finish(self, size):
        if self.nbuf:
            self._macfunc(self.mbuf)
        self._cycle()
        self.R[KEYP] ^= INITKONST ^ (self.nbuf << 3)
        self.nbuf = 0
        self.R = [a ^ b for a, b in zip(self.R, self.CRC)]
        self._diffuse()
        out = bytearray()
        while len(out) < size:
            self._cycle()
            out += struct.pack("<I", self.sbuf)
        return bytes(out[:size])


# ------------------------------------------------------------------- http

def http_request(method, host, path, headers=None, body=None, timeout=30):
    """(status, lowercase headers, body), gzip already removed."""
    conn = http.client.HTTPSConnection(host, timeout=timeout,
                                       context=ssl.create_default_context())
    try:
        h = {"User-Agent": USER_AGENT, "Accept-Encoding": "gzip"}
        h.update(headers or {})
        conn.request(method, path, body=body, headers=h)
        r = conn.getresponse()
        data = r.read()
        rh = {k.lower(): v for k, v in r.getheaders()}
        if rh.get("content-encoding") == "gzip" and data:
            data = gzip.decompress(data)
        return r.status, rh, data
    finally:
        conn.close()


def post_form(host, path, fields):
    status, _, body = http_request(
        "POST", host, path,
        {"Content-Type": "application/x-www-form-urlencoded"},
        urllib.parse.urlencode(fields))
    try:
        return status, json.loads(body)
    except ValueError:
        return status, {}


def resolve(kinds):
    query = "&".join("type=" + k for k in kinds)
    status, _, body = http_request("GET", "apresolve.spotify.com", "/?" + query)
    if status != 200:
        raise SpikeError("apresolve returned HTTP %d" % status)
    return json.loads(body)


# ----------------------------------------------------------- cache, OAuth

def inside_repo(path):
    repo = os.path.normcase(os.path.realpath(REPO))
    p = os.path.normcase(os.path.realpath(path))
    return p == repo or p.startswith(repo + os.sep)


class Cache:
    def __init__(self, path):
        if inside_repo(path):
            raise SpikeError("--cache must be outside the repository")
        self.path = os.path.abspath(path)
        try:
            with open(self.path, encoding="utf-8") as f:
                self.data = json.load(f)
        except FileNotFoundError:
            self.data = {}
        if len(self.data.get("device_id", "")) != 40:
            self.data["device_id"] = secrets.token_hex(20)
            self.save()

    def save(self):
        os.makedirs(os.path.dirname(self.path), exist_ok=True)
        fd, tmp = tempfile.mkstemp(dir=os.path.dirname(self.path), suffix=".tmp")
        with os.fdopen(fd, "w", encoding="utf-8") as f:
            json.dump(self.data, f)
        os.replace(tmp, self.path)


def pair():
    status, r = post_form("accounts.spotify.com", "/oauth2/device/authorize",
                          {"client_id": CLIENT_ID, "scope": SCOPES})
    if status != 200 or "device_code" not in r:
        raise SpikeError("device authorize failed: HTTP %d %s" % (status, r.get("error")))
    say("PAIRING: open", r.get("verification_uri_complete") or r["verification_uri"])
    say("PAIRING: URL", r["verification_uri"], " code", r["user_code"])
    interval = int(r.get("interval", 5))
    deadline = time.time() + int(r.get("expires_in", 3600))
    while time.time() < deadline:
        time.sleep(interval)
        try:
            status, t = post_form("accounts.spotify.com", "/api/token", {
                "client_id": CLIENT_ID,
                "grant_type": "urn:ietf:params:oauth:grant-type:device_code",
                "device_code": r["device_code"]})
        except OSError:
            continue
        if status == 200 and "access_token" in t:
            say("PAIRING: authorised")
            return t
        if t.get("error") == "slow_down":
            interval += 5
        elif t.get("error") != "authorization_pending":
            raise SpikeError("pairing failed: %s" % t.get("error"))
    raise SpikeError("pairing code expired")


def oauth_token(cache):
    refresh = cache.data.get("refresh_token")
    if refresh:
        status, t = post_form("accounts.spotify.com", "/api/token", {
            "client_id": CLIENT_ID, "grant_type": "refresh_token",
            "refresh_token": refresh})
        if status != 200 or "access_token" not in t:
            if t.get("error") != "invalid_grant":
                raise SpikeError("token refresh failed: HTTP %d %s" % (status, t.get("error")))
            say("stored refresh token is dead; pairing again")
            t = pair()
    else:
        t = pair()
    if t.get("refresh_token"):
        cache.data["refresh_token"] = t["refresh_token"]
        cache.save()
    return t["access_token"]


# ----------------------------------------------------------- access point

DH_PRIME = int(
    "ffffffffffffffffc90fdaa22168c234c4c6628b80dc1cd129024e088a67cc74"
    "020bbea63b139b22514a08798e3404ddef9519b3cd3a431b302b0a6df25f1437"
    "4fe1356d6d51c245e485b576625e7ec6f44c42e9a63a3620ffffffffffffffff", 16)


def server_key():
    """The AP's RSA modulus, read out of ap.c so there is one copy of it."""
    with open(os.path.join(REPO, "source", "platform", "ap.c"), encoding="utf-8") as f:
        src = f.read()
    start = src.index("SERVER_KEY[256] = {") + len("SERVER_KEY[256] = {")
    body = src[start:src.index("};", start)]
    key = bytes(int(x, 16) for x in body.replace("\n", "").split(",") if x.strip())
    if len(key) != 256:
        raise SpikeError("could not read SERVER_KEY from ap.c")
    return int.from_bytes(key, "big")


def verify_gs(gs, sig):
    if len(sig) != 256:
        return False
    prefix = bytes.fromhex("3021300906052b0e03021a05000414")   # SHA-1 DigestInfo
    tail = prefix + hashlib.sha1(gs).digest()
    want = b"\x00\x01" + b"\xff" * (256 - 3 - len(tail)) + b"\x00" + tail
    got = pow(int.from_bytes(sig, "big"), 65537, server_key())
    return got.to_bytes(256, "big") == want


def recv_exact(sock, n):
    out = bytearray()
    while len(out) < n:
        chunk = sock.recv(n - len(out))
        if not chunk:
            raise SpikeError("connection closed by the access point")
        out += chunk
    return bytes(out)


class AccessPoint:
    def __init__(self, host, port):
        self.sock = socket.create_connection((host, port), timeout=15)
        self.send_n = self.recv_n = 0
        try:
            self._handshake()
        except BaseException:
            self.sock.close()
            raise

    def _handshake(self):
        priv = int.from_bytes(secrets.token_bytes(95), "little")
        gc = pow(2, priv, DH_PRIME).to_bytes(96, "big")
        build = (pb_int(0x0A, 0) + pb_int(0x14, 0) + pb_int(0x1E, 0x11) +
                 pb_int(0x28, 124200290))
        dh = pb_bytes(0x0A, gc) + pb_int(0x14, 1)
        hello = (pb_bytes(0x0A, build) + pb_int(0x1E, 0) +
                 pb_bytes(0x32, pb_bytes(0x0A, dh)) +
                 pb_bytes(0x3C, secrets.token_bytes(16)) + pb_bytes(0x46, b"\x1e"))
        acc = b"\x00\x04" + struct.pack(">I", 6 + len(hello)) + hello
        self.sock.sendall(acc)
        head = recv_exact(self.sock, 4)
        (size,) = struct.unpack(">I", head)
        if not 4 <= size <= 128 * 1024:
            raise SpikeError("bad APResponseMessage size")
        body = recv_exact(self.sock, size - 4)
        acc += head + body
        if pb_get(body, 0x1E) is not None:
            raise SpikeError("access point refused the hello")
        chal = body
        for field in (0x0A, 0x0A, 0x0A):
            chal = pb_get(chal, field)
            if chal is None:
                raise SpikeError("no DH challenge from the access point")
        gs, sig = pb_get(chal, 0x0A), pb_get(chal, 0x1E)
        if gs is None or sig is None or not verify_gs(gs, sig):
            raise SpikeError("server key verification failed")
        shared = pow(int.from_bytes(gs, "big"), priv, DH_PRIME).to_bytes(96, "big")
        data = b"".join(hmac.new(shared, acc + bytes([i]), hashlib.sha1).digest()
                        for i in range(1, 6))
        challenge = hmac.new(data[:20], acc, hashlib.sha1).digest()
        resp = (pb_bytes(0x0A, pb_bytes(0x0A, pb_bytes(0x0A, challenge))) +
                pb_bytes(0x14, b"") + pb_bytes(0x1E, b""))
        self.sock.sendall(struct.pack(">I", 4 + len(resp)) + resp)
        self.enc = Shannon(data[20:52])
        self.dec = Shannon(data[52:84])

    def send(self, cmd, payload):
        self.enc.nonce_u32(self.send_n)
        self.send_n += 1
        packet = self.enc.encrypt(struct.pack(">BH", cmd, len(payload)) + payload)
        self.sock.sendall(packet + self.enc.finish(4))

    def recv(self):
        self.dec.nonce_u32(self.recv_n)
        self.recv_n += 1
        cmd, size = struct.unpack(">BH", self.dec.decrypt(recv_exact(self.sock, 3)))
        payload = self.dec.decrypt(recv_exact(self.sock, size)) if size else b""
        if recv_exact(self.sock, 4) != self.dec.finish(4):
            raise SpikeError("bad MAC from the access point")
        return cmd, payload

    def login(self, username, auth_type, auth_data, device_id):
        creds = b""
        if username:
            creds += pb_bytes(0x0A, username)
        creds += pb_int(0x14, auth_type) + pb_bytes(0x1E, auth_data)
        system = (pb_int(0x0A, 5) + pb_int(0x3C, 5) +
                  pb_bytes(0x5A, "spotify-switch") + pb_bytes(0x64, device_id))
        self.send(0xAB, pb_bytes(0x0A, creds) + pb_bytes(0x32, system) +
                  pb_bytes(0x46, "spotify-switch 1.0"))
        for _ in range(8):
            cmd, payload = self.recv()
            if cmd == 0xAC:                                    # APWelcome
                return (pb_get(payload, 0x0A).decode(), pb_get(payload, 0x1E),
                        pb_get(payload, 0x28))
            if cmd == 0xAD:
                raise SpikeError("AP login refused, code %s" % pb_get(payload, 0x0A))
            if cmd == 0x04:
                self.send(0x49, b"\0\0\0\0")
        raise SpikeError("no APWelcome")

    def close(self):
        self.sock.close()


def ap_credentials(token, device_id):
    """(username, reusable credential), logging in twice as the app does."""
    last = "no access points"
    for entry in resolve(["accesspoint"])["accesspoint"][:6]:
        host, port = entry.rsplit(":", 1)
        try:
            ap = AccessPoint(host, int(port))
            try:
                user, kind, reusable = ap.login(None, 3, token.encode(), device_id)
            finally:
                ap.close()
            ap = AccessPoint(host, int(port))
            try:
                user, _, reusable = ap.login(user, kind, reusable, device_id)
            finally:
                ap.close()
            return user, reusable
        except (OSError, SpikeError) as e:
            last = str(e)
            if "login refused" in last:
                break
    raise SpikeError("access point: " + last)


# ----------------------------------------------------------------- login5

def trailing_zeros(v):
    return 64 if v == 0 else (v & -v).bit_length() - 1


def solve_hashcash(context, prefix, length, limit_s=60):
    target = int.from_bytes(hashlib.sha1(context).digest()[12:], "big")
    base = hashlib.sha1(prefix)
    start = time.time()
    counter = 0
    while True:
        suffix = struct.pack(">QQ", (target + counter) & (1 << 64) - 1, counter)
        h = base.copy()
        h.update(suffix)
        if trailing_zeros(int.from_bytes(h.digest()[12:], "big")) >= length:
            return suffix, time.time() - start
        counter += 1
        if not counter & 0x3FF and time.time() - start > limit_s:
            raise SpikeError("hashcash of length %d took too long" % length)


def login5(username, credential, device_id):
    client_info = pb_bytes(1, CLIENT_ID) + pb_bytes(2, device_id)
    stored = pb_bytes(1, username) + pb_bytes(2, credential)
    context = solutions = b""
    for _ in range(4):
        req = pb_bytes(1, client_info)
        if context:
            req += pb_bytes(2, context)
        if solutions:
            req += pb_bytes(3, solutions)
        req += pb_bytes(100, stored)
        status, _, body = http_request(
            "POST", "login5.spotify.com", "/v3/login",
            {"Content-Type": "application/x-protobuf",
             "Accept": "application/x-protobuf"}, req)
        if status != 200:
            raise SpikeError("login5 returned HTTP %d" % status)
        ok = pb_get(body, 1)
        if ok is not None:
            return pb_get(ok, 2).decode()
        if pb_get(body, 2) is not None:
            raise SpikeError("login5 refused, error %d" % pb_get(body, 2))
        challenges = pb_get(body, 3)
        if challenges is None:
            raise SpikeError("login5 answered neither ok, error nor challenge")
        context = pb_get(body, 5, context)
        hashcash = pb_get(pb_get(challenges, 1, b""), 1)
        if hashcash is None:
            raise SpikeError("login5 wants a challenge other than hashcash")
        length = pb_get(hashcash, 2, 0)
        suffix, took = solve_hashcash(context, pb_get(hashcash, 1, b""), length)
        say("login5: hashcash length %d solved in %.2f s" % (length, took))
        duration = pb_int(1, int(took)) + pb_int(2, int((took % 1) * 1e9))
        solution = pb_bytes(1, suffix) + pb_bytes(2, duration)
        solutions = pb_bytes(1, pb_bytes(1, solution))
    raise SpikeError("login5 kept issuing challenges")


# -------------------------------------------------------------- websocket

def ws_frame(opcode, payload, mask=None, fin=True):
    mask = secrets.token_bytes(4) if mask is None else mask
    n = len(payload)
    head = bytes([(0x80 if fin else 0) | opcode])
    if n < 126:
        head += bytes([0x80 | n])
    elif n < 65536:
        head += bytes([0x80 | 126]) + struct.pack(">H", n)
    else:
        head += bytes([0x80 | 127]) + struct.pack(">Q", n)
    return head + mask + bytes(b ^ mask[i & 3] for i, b in enumerate(payload))


def ws_parse(buf):
    """Takes one whole frame off the bytearray: (fin, opcode, payload) or None."""
    if len(buf) < 2:
        return None
    n, at = buf[1] & 0x7F, 2
    masked = buf[1] & 0x80
    if n == 126:
        if len(buf) < 4:
            return None
        n, at = struct.unpack_from(">H", buf, 2)[0], 4
    elif n == 127:
        if len(buf) < 10:
            return None
        n, at = struct.unpack_from(">Q", buf, 2)[0], 10
    mask = None
    if masked:
        if len(buf) < at + 4:
            return None
        mask, at = bytes(buf[at:at + 4]), at + 4
    if len(buf) < at + n:
        return None
    payload = bytes(buf[at:at + n])
    if mask:
        payload = bytes(b ^ mask[i & 3] for i, b in enumerate(payload))
    fin, opcode = bool(buf[0] & 0x80), buf[0] & 0x0F
    del buf[:at + n]
    return fin, opcode, payload


class WebSocket:
    """Single-threaded: the socket is only touched from poll() and send()."""

    def __init__(self, host, port, path):
        raw = socket.create_connection((host, port), timeout=20)
        self.sock = ssl.create_default_context().wrap_socket(raw, server_hostname=host)
        key = base64.b64encode(secrets.token_bytes(16)).decode()
        self.sock.sendall((
            "GET %s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\n"
            "Connection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
            "Sec-WebSocket-Version: 13\r\nUser-Agent: %s\r\n\r\n"
            % (path, host, key, USER_AGENT)).encode())
        head = b""
        while b"\r\n\r\n" not in head:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise SpikeError("dealer closed during the upgrade")
            head += chunk
        head, rest = head.split(b"\r\n\r\n", 1)
        lines = head.decode("latin-1").split("\r\n")
        if lines[0].split()[1:2] != ["101"]:
            # The path carries the token, so only the status line is shown.
            raise SpikeError("dealer refused the upgrade: " + lines[0])
        want = base64.b64encode(hashlib.sha1(
            (key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()).decode()
        if not any(l.lower().startswith("sec-websocket-accept:") and
                   l.split(":", 1)[1].strip() == want for l in lines[1:]):
            raise SpikeError("dealer sent a bad Sec-WebSocket-Accept")
        self.buf = bytearray(rest)
        self.fragments = bytearray()

    def send(self, payload, opcode=1):
        self.sock.sendall(ws_frame(opcode, payload))

    def poll(self, timeout):
        """One text/binary message, or None if none completed in time."""
        deadline = time.time() + timeout
        while True:
            frame = ws_parse(self.buf)
            if frame:
                fin, op, payload = frame
                if op == 8:
                    code = struct.unpack(">H", payload[:2])[0] if len(payload) >= 2 else 0
                    raise SpikeError("dealer closed the websocket (%d)" % code)
                if op == 9:
                    self.send(payload, 10)
                elif op in (0, 1, 2):
                    self.fragments += payload
                    if fin:
                        message, self.fragments = bytes(self.fragments), bytearray()
                        return message
                continue
            if not self.sock.pending():
                left = max(0, deadline - time.time())
                if not select.select([self.sock], [], [], left)[0]:
                    return None
            chunk = self.sock.recv(65536)
            if not chunk:
                raise SpikeError("dealer connection lost")
            self.buf += chunk

    def close(self):
        try:
            self.send(struct.pack(">H", 1000), 8)
        except OSError:
            pass
        self.sock.close()


# ----------------------------------------------------------------- cluster

def decode_payload(headers, payload):
    """A dealer payload in any of the shapes seen -> (object, description)."""
    lower = {k.lower(): v for k, v in (headers or {}).items()}
    if isinstance(payload, dict) and "compressed" in payload:
        data, how = base64.b64decode(payload["compressed"]), "base64"
    elif isinstance(payload, dict):
        return payload, "inline JSON"
    elif isinstance(payload, str):
        data, how = base64.b64decode(payload), "base64"
    else:
        return payload, "unknown"
    if lower.get("transfer-encoding") == "gzip" or data[:2] == b"\x1f\x8b":
        data, how = gzip.decompress(data), how + "+gzip"
    if data[:1] == b"{":
        return json.loads(data), how + " JSON"
    return data, how + " protobuf"


def cluster_from_bytes(data, is_update):
    """JSON or protobuf bytes -> (cluster dict, update dict)."""
    if data[:1] == b"{":
        obj = json.loads(data)
    else:
        obj = pb_decode(_UPDATE if is_update else _CLUSTER, data)
    return (obj.get("cluster", obj) if isinstance(obj, dict) else {}), obj


def num(v):
    try:
        return int(v)          # JSON carries int64 as a string
    except (TypeError, ValueError):
        return 0


class ClusterState:
    def __init__(self):
        self.cluster = {}
        self.received = 0.0

    def set(self, cluster):
        self.cluster = cluster
        self.received = time.time()

    @property
    def active(self):
        return self.cluster.get("active_device_id") or ""

    @property
    def player(self):
        return self.cluster.get("player_state") or {}

    def position(self):
        p = self.player
        pos = num(p.get("position_as_of_timestamp"))
        if p.get("is_playing") and not p.get("is_paused"):
            server = num(self.cluster.get("server_timestamp_ms"))
            now = (server + (time.time() - self.received) * 1000
                   if server else time.time() * 1000)
            pos += max(0, int(now - num(p.get("timestamp"))))
        return min(pos, num(p.get("duration")) or pos)

    def show(self):
        # JSON names the map "devices"; the protobuf field is "device".
        devices = self.cluster.get("devices") or self.cluster.get("device") or {}
        say("devices (%d):" % len(devices))
        for did, d in devices.items():
            kind = d.get("device_type", 0)
            if isinstance(kind, int) and 0 <= kind < len(DEVICE_TYPES):
                kind = DEVICE_TYPES[kind]
            caps = d.get("capabilities") or {}
            say("  %s %s  name=%r type=%s volume=%d%% can_play=%s%s" % (
                "*" if did == self.active else " ", did, d.get("name", ""), kind,
                round(num(d.get("volume")) * 100 / 65535),
                bool(d.get("can_play")),
                " volume_disabled" if caps.get("disable_volume") else ""))
        p = self.player
        opts = p.get("options") or {}
        say("active=%s" % (self.active or "none"))
        say("track=%s playing=%s paused=%s position=%d duration=%d" % (
            (p.get("track") or {}).get("uri", "none"), bool(p.get("is_playing")),
            bool(p.get("is_paused")), self.position(), num(p.get("duration"))))
        say("context=%s shuffle=%s repeat_context=%s repeat_track=%s" % (
            p.get("context_uri", "none"), bool(opts.get("shuffling_context")),
            bool(opts.get("repeating_context")), bool(opts.get("repeating_track"))))


# ------------------------------------------------------------------ remote

class Remote:
    def __init__(self, token, device_id, dump=None, verbose=False):
        self.token = token
        self.device_id = device_id
        self.dump_dir = dump
        self.verbose = verbose
        self.state = ClusterState()
        self.updates = 0
        self.ws = None
        self.connection_id = None
        self.registered = None
        self.from_id = device_id
        hosts = resolve(["dealer", "spclient"])
        self.dealer_host, port = hosts["dealer"][0].rsplit(":", 1)
        self.dealer_port = int(port)
        self.spclient = hosts["spclient"][0].rsplit(":", 1)[0]

    def dump(self, name, data):
        if not self.dump_dir:
            return
        os.makedirs(self.dump_dir, exist_ok=True)
        stamp = "%d-%s" % (time.time_ns() // 1000000, name)
        with open(os.path.join(self.dump_dir, stamp), "wb") as f:
            f.write(data)

    def connect_dealer(self):
        self.ws = WebSocket(self.dealer_host, self.dealer_port,
                            "/?access_token=" + urllib.parse.quote(self.token, safe=""))
        self.next_ping = time.time() + 15
        self.last_pong = time.time()
        deadline = time.time() + 15
        while not self.connection_id:
            if time.time() > deadline:
                raise SpikeError("no Spotify-Connection-Id from the dealer")
            self.pump_once(1)

    def pump_once(self, timeout):
        now = time.time()
        if now >= self.next_ping:
            self.ws.send(b'{"type":"ping"}')
            self.next_ping = now + 15
        if now - self.last_pong > 45:
            raise SpikeError("no pong from the dealer for 45 s")
        raw = self.ws.poll(max(0, min(timeout, self.next_ping - now)))
        if raw is not None:
            self.handle(json.loads(raw))

    def pump(self, seconds):
        end = time.time() + seconds
        while (left := end - time.time()) > 0:
            self.pump_once(left)

    def handle(self, msg):
        kind, headers = msg.get("type"), msg.get("headers") or {}
        if kind == "pong":
            self.last_pong = time.time()
        elif kind == "ping":
            self.ws.send(b'{"type":"pong"}')
        elif kind == "request":
            payload, how = decode_payload(headers, msg.get("payload"))
            command = payload.get("command", {}) if isinstance(payload, dict) else {}
            say("dealer request %s (%s) endpoint=%s: answering unsuccessful" % (
                msg.get("message_ident"), how, command.get("endpoint")))
            self.ws.send(json.dumps({"type": "reply", "key": msg.get("key"),
                                     "payload": {"success": False}}).encode())
        elif kind == "message":
            uri = msg.get("uri", "")
            if uri.startswith("hm://pusher/v1/connections/"):
                for k, v in headers.items():
                    if k.lower() == "spotify-connection-id":
                        self.connection_id = v
            elif uri.startswith("hm://connect-state/v1/cluster"):
                for payload in msg.get("payloads") or []:
                    self.cluster_update(headers, payload)
            elif self.verbose:
                say("dealer message", uri.split("?")[0][:60])

    def cluster_update(self, headers, payload):
        obj, how = decode_payload(headers, payload)
        if isinstance(obj, bytes):
            self.dump("update.pb", obj)
            obj = pb_decode(_UPDATE, obj)
        else:
            self.dump("update.json", json.dumps(obj).encode())
        cluster = obj.get("cluster", obj)
        self.state.set(cluster)
        self.updates += 1
        p = cluster.get("player_state") or {}
        say("cluster update [%s] reason=%s active=%s paused=%s position=%d track=%s" % (
            how, obj.get("update_reason"), self.state.active or "none",
            bool(p.get("is_paused")), self.state.position(),
            (p.get("track") or {}).get("uri", "none")))

    # -- spclient

    def request(self, method, path, body, content_type="application/json"):
        headers = {"Authorization": "Bearer " + self.token,
                   "X-Spotify-Connection-Id": self.connection_id,
                   "Content-Type": content_type}
        return http_request(method, self.spclient, path, headers, body)

    def _put_state(self, path, body, content_type):
        status, headers, data = self.request("PUT", path, body, content_type)
        if status == 200 and data:
            is_json = data[:1] == b"{"
            self.dump("put." + ("json" if is_json else "pb"), data)
            cluster, _ = cluster_from_bytes(data, False)
            self.state.set(cluster)
        return status, headers, data

    def _hobs(self, short):
        device = self.device_id[:32] if short else self.device_id
        body = {"member_type": "CONNECT_STATE", "device": {"device_info": {
            "capabilities": {"can_be_player": False, "hidden": True,
                             "needs_full_player_state": True}}}}
        path = "/connect-state/v1/devices/hobs_" + device
        return path, json.dumps(body).encode(), "application/json"

    def _protobuf(self):
        caps = (pb_int(2, 0) + pb_int(12, 1) + pb_int(22, 1))
        info = (pb_int(1, 0) + pb_bytes(3, DEVICE_NAME) + pb_bytes(4, caps) +
                pb_int(7, DEVICE_TYPES.index("game_console")) +
                pb_bytes(9, "3.2.6") + pb_bytes(10, self.device_id) +
                pb_bytes(13, CLIENT_ID))
        body = (pb_bytes(2, pb_bytes(1, info)) + pb_int(3, 2) + pb_int(5, 3) +
                pb_int(6, 1) + pb_int(12, int(time.time() * 1000)))
        return ("/connect-state/v1/devices/" + self.device_id, body,
                "application/x-protobuf")

    def register(self, mode="auto"):
        variants = {"hobs": lambda: self._hobs(False),
                    "hobs32": lambda: self._hobs(True),
                    "protobuf": self._protobuf}
        for name in (list(variants) if mode == "auto" else [mode]):
            args = variants[name]()
            status, _, data = self._put_state(*args)
            say("register [%s]: HTTP %d, %d bytes%s" % (
                name, status, len(data),
                "" if status == 200 else " " + data[:200].decode("utf-8", "replace")))
            if status == 200:
                self.registered = (name, args)
                return name
        raise SpikeError("no registration variant was accepted")

    def refresh(self):
        """Re-PUT the registration: a full snapshot, independent of pushes."""
        args = (self._protobuf() if self.registered[0] == "protobuf"
                else self.registered[1])
        return self._put_state(*args)[0]

    def close(self):
        if self.registered:
            try:
                status = self.request("DELETE", self.registered[1][0], None)[0]
                say("unregister: HTTP %d" % status)
            except OSError as e:
                say("unregister failed:", e)
            self.registered = None
        if self.ws:
            self.ws.close()
            self.ws = None

    # -- commands

    def send_command(self, method, kind, to, body):
        """A refused (400/403/404) request had no effect, so another `from`
        id is tried; which one the service wants is not yet known."""
        candidates = [self.from_id]
        for other in (self.device_id, "hobs_" + self.device_id,
                      "hobs_" + self.device_id[:32]):
            if other not in candidates:
                candidates.append(other)
        for source in candidates:
            path = "/connect-state/v1/%s/from/%s/to/%s" % (
                kind, urllib.parse.quote(source, safe=""),
                urllib.parse.quote(to, safe=""))
            status, _, data = self.request(method, path, json.dumps(body).encode())
            label = ("device_id" if source == self.device_id else
                     "hobs id" if source.startswith("hobs_") else "custom")
            say("%s %s: HTTP %d (from=%s) %s" % (
                kind, body.get("command", {}).get("endpoint", ""), status, label,
                data[:200].decode("utf-8", "replace")))
            if status not in (400, 403, 404):
                if status < 300:
                    self.from_id = source
                break
        return status

    def command(self, to, endpoint, **args):
        return self.send_command("POST", "player/command", to,
                                 {"command": dict(endpoint=endpoint, **args)})

    def volume(self, to, percent):
        value = round(max(0, min(100, percent)) * 65535 / 100)
        return self.send_command("PUT", "connect/volume", to, {"volume": value})

    def transfer(self, to):
        return self.send_command("POST", "connect/transfer", to,
                                 {"transfer_options": {"restore_paused": "restore"}})


def run_command(remote, args):
    name, rest = args.command, args.args

    def arg(i=0):
        if len(rest) <= i:
            raise SpikeError("%s needs more arguments" % name)
        return rest[i]

    if name == "watch":
        seconds = float(rest[0]) if rest else 30
        say("watching for %g s" % seconds)
        remote.pump(seconds)
        say("received %d cluster updates" % remote.updates)
        remote.state.show()
        return 0
    if name == "devices":
        return 0

    to = args.to or remote.state.active
    if name == "transfer":
        to = arg()
    if not to:
        raise SpikeError("no active device; pass --to DEVICE_ID")

    before = remote.updates
    if name in ("pause", "resume"):
        status = remote.command(to, name)
    elif name in ("next", "prev"):
        status = remote.command(to, "skip_" + name)
    elif name == "seek":
        status = remote.command(to, "seek_to", value=int(arg()))
    elif name == "volume":
        status = remote.volume(to, float(arg()))
    elif name == "shuffle":
        if arg() not in ("on", "off"):
            raise SpikeError("shuffle takes on or off")
        status = remote.command(to, "set_shuffling_context", value=arg() == "on")
    elif name == "repeat":
        if arg() not in ("off", "context", "track"):
            raise SpikeError("repeat takes off, context or track")
        status = remote.command(to, "set_options",
                                repeating_context=arg() == "context",
                                repeating_track=arg() == "track")
    elif name == "add_to_queue":
        status = remote.command(to, "add_to_queue", track={
            "uri": arg(), "provider": "queue", "metadata": {"is_queued": "true"}})
    elif name == "play":
        options = {"license": "tft", "skip_to": {},
                   "player_options_override": {}}
        if len(rest) > 1:
            options["skip_to"] = {"track_uri": rest[1]}
        status = remote.command(
            to, "play",
            context={"uri": arg(), "url": "context://" + arg(), "metadata": {}},
            play_origin={"feature_identifier": "harmony"},
            options=options)
    elif name == "transfer":
        status = remote.transfer(to)
    else:
        raise SpikeError("unknown command " + name)

    remote.pump(3)
    say("cluster updates after the command: %d" % (remote.updates - before))
    remote.state.show()
    return 0 if status < 300 else 1


def probe(remote, args):
    to = remote.state.active
    p = remote.state.player
    if not (to and p.get("is_playing") and not p.get("is_paused")):
        say("probe: nothing is actively playing; playback left alone")
        remote.pump(5)
        say("probe: %d cluster updates received" % remote.updates)
        return 0
    ok = True
    owe_resume = False
    try:
        for endpoint, want_paused in (("pause", True), ("resume", False)):
            before = remote.updates
            owe_resume = True
            status = remote.command(to, endpoint)
            if endpoint == "resume" and status < 300:
                owe_resume = False
            remote.pump(3)
            count = remote.updates - before
            pushed = bool(remote.state.player.get("is_paused")) == want_paused
            seen = remote.state.received
            refreshed = remote.refresh()
            if remote.state.received == seen:
                snapshot = "unavailable"
            else:
                snapshot = bool(remote.state.player.get("is_paused")) == want_paused
            say("probe %s: HTTP %d; %d pushed updates, pushed state matches=%s; "
                "snapshot (HTTP %d) matches=%s" % (
                    endpoint, status, count, bool(count) and pushed,
                    refreshed, snapshot))
            ok = ok and status < 300 and (snapshot is True or bool(count) and pushed)
    finally:
        # Never leave the user's music paused because the probe failed.
        if owe_resume:
            say("probe: resuming again before leaving")
            remote.command(to, "resume")
    return 0 if ok else 1


def open_remote(token, kind, cache, args):
    remote = Remote(token, cache.data["device_id"], args.dump, args.verbose)
    if args.from_id:
        remote.from_id = args.from_id
    try:
        remote.connect_dealer()
        say("dealer [%s token]: connected, got a connection id" % kind)
        remote.register(args.register)
    except BaseException:
        remote.close()
        raise
    return remote


def run(args):
    cache = Cache(args.cache)
    if args.dump is None:
        args.dump = os.path.join(os.path.dirname(cache.path), "connect-dump")
    if inside_repo(args.dump):
        raise SpikeError("--dump must be outside the repository")
    oauth = oauth_token(cache)

    if args.command == "probe" and args.auth == "auto":
        # Does the OAuth token alone get through dealer and connect-state?
        try:
            open_remote(oauth, "oauth", cache, args).close()
            say("auth check: OAuth token accepted")
        except (OSError, SpikeError) as e:
            say("auth check: OAuth token NOT accepted:", e)

    remote = None
    errors = []
    for kind in (["login5", "oauth"] if args.auth == "auto" else [args.auth]):
        try:
            token = oauth
            if kind == "login5":
                user, reusable = ap_credentials(oauth, cache.data["device_id"])
                say("access point: login ok")
                token = login5(user, reusable, cache.data["device_id"])
                say("login5: ok")
            remote = open_remote(token, kind, cache, args)
            break
        except (OSError, SpikeError) as e:
            say("%s path failed: %s" % (kind, e))
            errors.append(str(e))
    if not remote:
        raise SpikeError("could not connect: " + "; ".join(errors))

    try:
        remote.pump(1)
        remote.state.show()
        say("raw payloads in", os.path.abspath(args.dump))
        if args.command == "probe":
            return probe(remote, args)
        return run_command(remote, args)
    finally:
        remote.close()


# ---------------------------------------------------------------- selftest

def selftest():
    def check(cond, what):
        if not cond:
            raise SpikeError("selftest failed: " + what)
        say("ok:", what)

    # MACs cover the plaintext, so splitting a packet must not change either.
    key, data = bytes(range(32)), bytes(range(256)) * 3 + b"xyz"
    a, b = Shannon(key), Shannon(key)
    a.nonce_u32(7)
    b.nonce_u32(7)
    enc = a.encrypt(data)
    mac = a.finish(4)
    check(b.decrypt(enc) == data and b.finish(4) == mac, "shannon round trip")

    msg = pb_int(1, 300) + pb_bytes(2, "hi") + pb_int(100, -1)
    check(pb_fields(msg) == [(1, 0, 300), (2, 2, b"hi"), (100, 0, 2**64 - 1)],
          "protobuf round trip")
    info = pb_int(1, 1) + pb_int(2, 65535) + pb_bytes(3, "Kitchen") + pb_int(7, 4)
    player = pb_int(1, 1000) + pb_int(10, 5) + pb_int(12, 1) + pb_int(13, 1)
    cluster = (pb_bytes(2, "abc") + pb_bytes(3, player) +
               pb_bytes(4, pb_bytes(1, "abc") + pb_bytes(2, info)))
    update = pb_bytes(1, cluster) + pb_int(2, 2)
    payload = base64.b64encode(gzip.compress(update)).decode()
    obj, how = decode_payload({"Transfer-Encoding": "gzip"}, payload)
    decoded = pb_decode(_UPDATE, obj)["cluster"]
    check(how == "base64+gzip protobuf" and decoded["device"]["abc"]["name"] == "Kitchen"
          and decoded["player_state"]["is_paused"], "gzip protobuf cluster decode")

    for size in (0, 125, 126, 65535, 65536):
        body = bytes(i & 0xFF for i in range(size))
        frame = ws_frame(1, body)
        short = bytearray(frame[:-1])
        buf = bytearray(frame + b"tail")
        check(ws_parse(short) is None and ws_parse(buf) == (True, 1, body)
              and buf == b"tail", "websocket framing, %d bytes" % size)
    check(ws_frame(1, b"Hello", bytes.fromhex("37fa213d")).hex() ==
          "818537fa213d7f9f4d5158", "websocket RFC 6455 masked vector")

    suffix, _ = solve_hashcash(b"context", b"prefix", 10)
    digest = hashlib.sha1(b"prefix" + suffix).digest()
    check(trailing_zeros(int.from_bytes(digest[12:], "big")) >= 10, "hashcash")
    check(server_key().bit_length() == 2048, "AP server key read from ap.c")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--cache", help="file for the refresh token (outside the repo)")
    ap.add_argument("--dump", help="directory for raw payloads "
                                   "(default: connect-dump next to --cache)")
    ap.add_argument("--auth", choices=("auto", "oauth", "login5"), default="auto")
    ap.add_argument("--register", choices=("auto", "hobs", "hobs32", "protobuf"),
                    default="auto")
    ap.add_argument("--from-id", help="override the `from` id in commands")
    ap.add_argument("--to", help="target device id (default: the active one)")
    ap.add_argument("--verbose", action="store_true")
    ap.add_argument("--selftest", action="store_true", help="offline checks only")
    ap.add_argument("--probe", action="store_true", help="same as the probe command")
    ap.add_argument("command", nargs="?", default="probe", choices=(
        "probe", "devices", "watch", "pause", "resume", "next", "prev", "seek",
        "volume", "shuffle", "repeat", "add_to_queue", "play", "transfer"))
    ap.add_argument("args", nargs="*")
    args = ap.parse_args()
    for stream in (sys.stdout, sys.stderr):
        stream.reconfigure(encoding="utf-8", errors="replace")
    try:
        if args.selftest:
            return selftest()
        if not args.cache:
            ap.error("--cache is required")
        if args.probe:
            args.command = "probe"
        return run(args)
    except (SpikeError, OSError, ValueError, http.client.HTTPException) as e:
        say("error:", e)
        return 1
    except KeyboardInterrupt:
        return 130


if __name__ == "__main__":
    sys.exit(main())
