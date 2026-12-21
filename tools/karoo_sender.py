#!/usr/bin/env python3
"""Test sender for the Homewind Karoo companion channel (docs/RIDE_CONTROL_COMPANION.md).

Opens a session, then sends 16-byte UDP packets: keep-alive at 4 Hz (carries the angle),
steer on change >= 0.5 deg (max 20 Hz), shift/turn events 3x 30 ms apart with one id.
Sends only while state shows rc not off/nowifi, rc_input=karoo and rc_sess=1; otherwise it
stops and starts a new session when allowed (2 s limit). Shift/turn/steer need rc=app
(--force ignores that, for tests without an app). The token is never printed.

Interactive commands: u/d shift up/down, l/r turn left/right, a <deg> hold angle,
0 straight, sweep (-20..+20..0 at 20 Hz), hold <s> <u|d|l|r> (wait s, then send), q quit.
Stopping the script = stop sending ("not connected" within 3 s).

Note on `hold`: Homewind stamps the age at ESP receive time, so a command held back here
is NOT dropped (it arrives fresh). The 1.5 s age drop (rc_d_age) can only be seen if the
ESP itself delays; `hold` only shows that a late-sent event still works.
"""
import argparse, http.client, os, socket, struct, sys, threading, time

EV = {"u": 2, "d": 3, "l": 4, "r": 5}
lock = threading.Lock()
S = {"rc": "", "input": "", "sess": "", "ok": False, "token": None, "port": 47112,
     "angle": 0.0, "force": False, "http": 80}


def log(msg):
    print(time.strftime("%H:%M:%S ") + msg, flush=True)


def http_call(host, method, path):
    c = http.client.HTTPConnection(host, S["http"], timeout=3)
    try:
        c.request(method, path, headers={"X-Homewind": "1"})
        r = c.getresponse()
        return r.status, r.getheader("Retry-After"), r.read().decode("utf-8", "replace")
    finally:
        c.close()


def get_state(host):
    st, _, body = http_call(host, "GET", "/api/v1/state")
    if st != 200:
        raise IOError("state HTTP %d" % st)
    s = dict(l.split("=", 1) for l in body.splitlines() if "=" in l)
    if "rc" not in s or "rc_sess" not in s:
        log("state has no rc/rc_sess: firmware without the Karoo channel")
        os._exit(1)
    return s


def new_session(host):
    """Returns seconds to wait before the next try (>= 2)."""
    with lock:  # a lost answer must not leave an old token in use
        S["token"], S["ok"] = None, False
    try:
        st, ra, body = http_call(host, "POST", "/api/v1/action/ridecontrol/session")
        if st == 200:
            kv = dict(l.split("=", 1) for l in body.splitlines() if "=" in l)
            token, port = int(kv["token"], 16), int(kv["port"])
            with lock:
                S["token"], S["port"] = token, port
            log("session ok (port %d)" % port)
            return 2
    except (OSError, http.client.HTTPException, KeyError, ValueError) as e:
        log("session call failed: %s" % e)
        return 2
    if st == 404:
        log("404: firmware without Ride Control")
        os._exit(1)
    log("session refused: %d %s" % (st, body.strip().replace("\n", " ")))
    if st == 429 and ra and ra.isdigit():
        return max(2, int(ra))
    return 2


def poller(host):
    last, next_sess = None, 0
    while True:
        try:
            s = get_state(host)
            rc, inp, sess = s.get("rc", ""), s.get("rc_input", ""), s.get("rc_sess", "")
            ok = rc not in ("off", "nowifi", "") and inp == "karoo" and sess == "1"
            with lock:
                ok = ok and S["token"] is not None  # sess=1 but no own token: call again
                S.update(rc=rc, input=inp, sess=sess, ok=ok)
            cur = (rc, s.get("rc_app", ""), s.get("rc_comp", ""), sess)
            if cur != last:
                log("rc=%s rc_app=%s rc_comp=%s rc_sess=%s" % cur)
                last = cur
            allowed = rc not in ("off", "nowifi", "") and inp == "karoo"
            if not ok and allowed and time.time() >= next_sess:
                next_sess = time.time() + new_session(host)
                time.sleep(0.2)
                continue  # re-read the state right away
        except Exception as e:  # network trouble: stop sending, keep polling
            with lock:
                S["ok"] = False
            log("poll/session error: %s" % e)
        time.sleep(1)


def packet(typ, token, seq=0, value=0, ev=0):
    return struct.pack("<BBBBIHhHH", 0x48, 0x57, 1, typ, token, seq & 0xFFFF, value, ev & 0xFFFF, 0)


def sender(sock, host_ip):
    seq, last_t, last_deg = 0, 0.0, 0.0
    while True:
        time.sleep(0.01)
        with lock:
            ok, tok, port, ang = S["ok"], S["token"], S["port"], S["angle"]
            app = S["rc"] == "app" or S["force"]
        if not ok or tok is None:
            continue
        now = time.time()
        moved = abs(ang - last_deg) >= 0.5 and now - last_t >= 0.05
        if (moved and app) or now - last_t >= 0.25:
            typ = 1 if (moved and app) else 6
            seq += 1
            try:
                sock.sendto(packet(typ, tok, seq, int(round(ang * 10))), (host_ip, port))
            except OSError as e:
                log("udp send failed: %s" % e)
                with lock:
                    S["ok"] = False
            last_t, last_deg = now, ang


class Events:
    def __init__(self, sock, ip):
        self.sock, self.ip, self.id = sock, ip, 0

    def send(self, key):
        with lock:
            ok, tok, port = S["ok"], S["token"], S["port"]
            app = S["rc"] == "app" or S["force"]
        if not (ok and tok is not None and app):
            log("not sent: not connected or rc!=app (state rc=%s)" % S["rc"])
            return None
        self.id = (self.id + 1) & 0xFFFF
        t0 = time.time()
        for i in range(3):
            if i:
                time.sleep(0.03)
                with lock:  # copies stay in the session of the first one
                    same = S["token"] == tok and S["port"] == port
                    ok = S["ok"] and (S["rc"] == "app" or S["force"])
                if not (ok and same):
                    log("event %s id=%d stopped after %d copies: session lost" % (key, self.id, i))
                    return t0
            try:
                self.sock.sendto(packet(EV[key], tok, ev=self.id), (self.ip, port))
            except OSError as e:
                log("udp send failed: %s" % e)
                with lock:
                    S["ok"] = False
                return t0
        log("event %s id=%d sent 3x" % (key, self.id))
        return t0


def sweep():
    pts = [i * 1.0 for i in range(0, 21)] + [20 - i * 1.0 for i in range(1, 41)] + \
          [-20 + i * 1.0 for i in range(1, 21)]
    for a in pts:  # 0 -> +20 -> -20 -> 0, ~1 deg per 50 ms
        S["angle"] = a
        time.sleep(0.05)
    log("sweep done")


def wait_ready(ev, timeout=30):
    end = time.time() + timeout
    while time.time() < end:
        with lock:
            if S["ok"] and (S["rc"] == "app" or S["force"]):
                return True
        time.sleep(0.2)
    return False


def latency(ev, n, host, ip):
    log("tcpdump: sudo tcpdump -i en0 -tt -n 'udp dst port 47112 or (src host %s and "
        "(tcp src port 47110 or tcp src port 36866))'" % ip)
    if not wait_ready(ev):
        sys.exit("not connected / rc!=app within 30 s")
    for i in range(n):
        t0 = ev.send("u" if i % 2 == 0 else "d")
        if t0:
            print("latency %d/%d first copy at %.6f" % (i + 1, n, t0), flush=True)
        time.sleep(1.2)
    _, _, body = http_call(host, "GET", "/api/v1/system/info")
    lines = [l for l in body.splitlines() if l.startswith(("rc_k_", "rc_d_"))]
    print("\n".join(lines) if lines else "no rc_k_/rc_d_ lines (not an --rc-cmd build)")


def interactive(ev):
    print("u d l r | a <deg> | 0 | sweep | hold <s> <u|d|l|r> | q")
    for line in sys.stdin:
        w = line.split()
        if not w:
            continue
        try:
            if w[0] in EV:
                ev.send(w[0])
            elif w[0] == "a":
                S["angle"] = max(-3276.0, min(3276.0, float(w[1])))
            elif w[0] == "0":
                S["angle"] = 0.0
            elif w[0] == "sweep":
                sweep()
            elif w[0] == "hold" and w[2] in EV:
                time.sleep(float(w[1]))
                ev.send(w[2])
            elif w[0] == "q":
                return
            else:
                print("?")
        except (IndexError, ValueError):
            print("?")


def main():
    ap = argparse.ArgumentParser(description="Homewind Karoo companion test sender "
                                 "(see docs/RIDE_CONTROL_COMPANION.md).")
    ap.add_argument("--host", required=True, help="Homewind IP or name, e.g. homewind.local")
    ap.add_argument("--http-port", type=int, default=80, help=argparse.SUPPRESS)
    ap.add_argument("--force", action="store_true", help="send shift/turn/steer without rc=app")
    ap.add_argument("--latency", type=int, metavar="N", help="send N shifts >= 1 s apart, "
                    "print send times and rc_k_*/rc_d_* from system/info")
    a = ap.parse_args()
    S["force"], S["http"] = a.force, a.http_port
    ip = socket.gethostbyname(a.host)  # IPv4; used for HTTP and UDP (session binds to it)
    log("using %s" % ip)
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    ev = Events(sock, ip)
    for fn, args in ((poller, (ip,)), (sender, (sock, ip))):
        threading.Thread(target=fn, args=args, daemon=True).start()
    try:
        if a.latency:
            latency(ev, a.latency, ip, ip)
        else:
            interactive(ev)
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
