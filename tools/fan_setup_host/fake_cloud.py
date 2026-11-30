"""Fake Xiaomi and Dyson cloud for the host tests of the fan setup prototype.

Routes by Host header. Every request is checked the way the real clouds would care about
(signature, RC4, cookies, headers, bodies); problems are collected in ``problems``.
The Xiaomi crypto below is the reference from the Token Extractor (xiaomi_cloud.py).
"""

import base64
import hashlib
import json
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qsl, urlsplit

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

SSECURITY = base64.b64encode(bytes(range(40, 56))).decode()
USER_ID = "6400112233"
SERVICE_TOKEN = "sT0k/en+with=odd+chars/" + "x" * 180 + "=="
LP_URL = "https://c3.lp.account.xiaomi.com/lp/s?t=abc&k=1%2F2"
LOCATION = "https://sts.api.io.mi.com/sts?d=wb_1&ticket=0&sign=a%2Fb%2Bc%3D&_userIdNeedEncrypt=true"
DYSON_UA = "okhttp/4.12.0"
DYSON_TOKEN = "DYSON-BEARER-" + "t" * 40
DYSON_EMAIL = "martin+test@example.org"
DYSON_CODE = "123456"
DYSON_PASSWORD = 'pä"ss\\wörd €1'
CHALLENGE = "3b1f0a52-0000-4000-8000-1234567890ab"


def rc4(key: bytes, data: bytes) -> bytes:
    s = list(range(256))
    j = 0
    for i in range(256):
        j = (j + s[i] + key[i % len(key)]) & 255
        s[i], s[j] = s[j], s[i]
    i = j = 0
    out = bytearray()
    for byte in bytes(1024) + data:
        i = (i + 1) & 255
        j = (j + s[i]) & 255
        s[i], s[j] = s[j], s[i]
        out.append(byte ^ s[(s[i] + s[j]) & 255])
    return bytes(out[1024:])


def signed_nonce(nonce: str) -> str:
    return base64.b64encode(hashlib.sha256(base64.b64decode(SSECURITY) + base64.b64decode(nonce)).digest()).decode()


def enc_signature(path: str, method: str, snonce: str, params) -> str:
    parts = [method.upper(), path.replace("/app/", "/", 1)] + [f"{k}={v}" for k, v in params] + [snonce]
    return base64.b64encode(hashlib.sha1("&".join(parts).encode()).digest()).decode()


def dyson_encrypt(serial: str, credential: str, tail: bytes = b"", pad_byte=None) -> str:
    plain = json.dumps({"serial": serial, "apPasswordHash": credential}, separators=(",", ":")).encode() + tail
    pad = 16 - len(plain) % 16
    plain += bytes([pad if pad_byte is None else pad_byte]) * pad
    enc = Cipher(algorithms.AES(bytes(range(1, 33))), modes.CBC(bytes(16))).encryptor()
    return base64.b64encode(enc.update(plain) + enc.finalize()).decode()


CRED_A = base64.b64encode(hashlib.sha512(b"tp09").digest()).decode()
CRED_B = base64.b64encode(hashlib.sha512(b"hp07").digest()).decode()
CRED_C = base64.b64encode(hashlib.sha512(b"vac").digest()).decode()

DYSON_MANIFEST = [
    {
        "category": "ec", "connectionCategory": "lecAndWifi", "model": "TP09", "name": "Schlafzimmer ☃ \"Lüfter\"",
        "serialNumber": "Y5D-EU-RFA0001A", "type": "438", "variant": "K",
        "connectedConfiguration": {
            "firmware": {"version": "438MPF.00.01.007.0002", "autoUpdateEnabled": True, "newVersionAvailable": False,
                         "capabilities": ["AdvanceOscillationDay1", "Scheduling"]},
            "mqtt": {"localBrokerCredentials": dyson_encrypt("Y5D-EU-RFA0001A", CRED_A), "mqttRootTopicLevel": "438E",
                     "remoteBrokerType": "wss"},
        },
    },
    {
        "category": "ec", "connectionCategory": "wifiOnly", "model": "HP07", "name": None,
        "serialNumber": "A1B-EU-HP00002B", "type": "527", "variant": "K",
        "connectedConfiguration": {
            "firmware": {"version": "x", "autoUpdateEnabled": True, "newVersionAvailable": False},
            # trailing bytes in the old style (backspace), not PKCS#7
            "mqtt": {"localBrokerCredentials": dyson_encrypt("A1B-EU-HP00002B", CRED_B, pad_byte=8),
                     "mqttRootTopicLevel": "527K", "remoteBrokerType": "wss"},
        },
    },
    {
        "category": "robot", "connectionCategory": "lecAndWifi", "model": "RB03", "name": "Sauger",
        "serialNumber": "R2D-EU-VAC0003C", "type": "277", "variant": None,
        "connectedConfiguration": {
            "firmware": {"version": "y", "autoUpdateEnabled": False, "newVersionAvailable": False},
            # more data after the first JSON object, as libdyson-rest reports for robots
            "mqtt": {"localBrokerCredentials": dyson_encrypt("R2D-EU-VAC0003C", CRED_C, tail=b'{"more":[1,2,{"x":"}"}]}'),
                     "mqttRootTopicLevel": "277", "remoteBrokerType": "wss"},
        },
    },
    {"category": "flrc", "connectionCategory": "lecOnly", "model": "V15", "name": "Akkusauger", "serialNumber": "V15-EU-LEC0004D",
     "type": "X", "variant": None, "connectedConfiguration": None},
    {
        "category": "ec", "connectionCategory": "wifiOnly", "model": "BP02", "name": "Kaputt", "serialNumber": "B1G-EU-BAD0005E",
        "type": "664", "variant": None,
        "connectedConfiguration": {"firmware": {"version": "z"},
                                   "mqtt": {"localBrokerCredentials": "QUJDREVGR0hJSktMTU5PUA==", "mqttRootTopicLevel": "664",
                                            "remoteBrokerType": "wss"}},
    },
]

TOKEN_1 = "00112233445566778899aabbccddeeff"
TOKEN_2 = "FFEEDDCCBBAA99887766554433221100"
TOKEN_3 = "0123456789abcdef0123456789abcdef"

XIAOMI_DEVICES = {
    ("de", "1001"): [
        {"did": "111", "token": TOKEN_1, "longitude": "0", "name": "Wohnzimmer Lüfter \U0001F32C", "model": "dmaker.fan.p33",
         "localip": "192.168.1.50", "isOnline": True, "extra": {"isSetPincode": 0, "nested": {"model": "zhimi.fan.fake", "token": "x"}},
         "prop": {"list": [1, 2, {"did": "999"}]}, "desc": "j" * 6000},
        {"did": "112", "token": "aa" * 16, "name": "Lampe", "model": "yeelink.light.color3", "localip": "192.168.1.51", "isOnline": True},
        {"did": "113", "token": "kurz", "name": "Kaputter Token", "model": "zhimi.fan.za5", "localip": "", "isOnline": False},
        {"did": "blt.3.abc", "token": "bb" * 12, "name": "Sensor", "model": "lumi.sensor_ht", "isOnline": False},
    ],
    ("de", "1002"): [
        {"did": "121", "token": TOKEN_2, "name": "", "model": "zhimi.fan.za5", "localip": "192.168.1.60", "isOnline": False},
        {"did": "111", "token": TOKEN_1, "name": "Doppelt", "model": "dmaker.fan.p33", "localip": "192.168.1.50", "isOnline": True},
    ],
    ("de", "2001"): [
        {"did": "131", "token": TOKEN_3, "name": "Geteilter \"Lüfter\"\\n", "model": "xiaomi.fan.p70", "localip": "10.0.0.7", "isOnline": True},
    ],
    ("sg", "5001"): [
        {"did": "111", "token": TOKEN_1, "name": "Gleicher in anderer Region", "model": "dmaker.fan.p33", "isOnline": True},
    ],
}
XIAOMI_HOMES = {"de": [{"id": "1001", "name": "Zuhause"}, {"id": 1002}], "sg": [{"id": 5001}], "cn": [], "ru": None}
XIAOMI_SHARED = {"de": [{"home_id": 2001, "home_owner": 777}]}


XIAOMI_API_HOSTS = {"api.io.mi.com"} | {f"{s}.api.io.mi.com" for s in ("de", "i2", "us", "sg", "ru", "in", "tw")}


class State:
    def __init__(self):
        self.problems = []
        self.lp_calls = 0
        # What the long poll does before the login arrives; None = never scanned.
        self.lp_script = ["502", "hang", "empty"]
        self.location = LOCATION
        self.dyson_account_status = "ACTIVE"
        self.api_calls = []
        self.dyson_provisioned = False
        self.dyson_calls = []
        self.lock = threading.Lock()

    def problem(self, text):
        with self.lock:
            self.problems.append(text)


STATE = State()


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def reply(self, status, body=b"", headers=()):
        if isinstance(body, str):
            body = body.encode()
        self.send_response(status)
        for name, value in headers:
            self.send_header(name, value)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def cookies(self):
        out = {}
        for part in (self.headers.get("Cookie") or "").split(";"):
            if "=" in part:
                name, value = part.strip().split("=", 1)
                out[name] = value
        return out

    def do_GET(self):
        self.route("GET")

    def do_POST(self):
        self.route("POST")

    def route(self, method):
        host = self.headers.get("Host", "")
        url = urlsplit(self.path)
        length = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(length) if length else b""
        if self.headers.get("Accept-Encoding") != "identity":
            STATE.problem(f"{host}{url.path}: Accept-Encoding is not identity")
        if host in ("account.xiaomi.com", "c3.lp.account.xiaomi.com", "sts.api.io.mi.com"):
            if not (self.headers.get("User-Agent") or "").startswith("python-requests/"):
                STATE.problem(f"{host}{url.path}: login steps use the requests agent in the extractor")
        if host == "account.xiaomi.com" and url.path == "/longPolling/loginUrl":
            return self.xiaomi_login_url(url)
        if host == "c3.lp.account.xiaomi.com":
            return self.xiaomi_long_poll(url)
        if host == "sts.api.io.mi.com":
            return self.xiaomi_sts(url)
        if host in XIAOMI_API_HOSTS:
            return self.xiaomi_api(method, host, url, body)
        if host == "appapi.cp.dyson.com":
            return self.dyson(method, url, body)
        STATE.problem(f"unexpected host {host}{self.path}")
        self.reply(404)

    # ---- Xiaomi -----------------------------------------------------------------
    def xiaomi_login_url(self, url):
        params = dict(parse_qsl(url.query, keep_blank_values=True))
        expected = {"_qrsize": "480", "qs": "%3Fsid%3Dxiaomiio%26_json%3Dtrue", "callback": "https://sts.api.io.mi.com/sts",
                    "_hasLogo": "false", "sid": "xiaomiio", "serviceParam": "", "_locale": "en_GB"}
        for key, value in expected.items():
            if params.get(key) != value:
                STATE.problem(f"loginUrl param {key}={params.get(key)!r}")
        if abs(int(params.get("_dc", "0")) / 1000 - time.time()) > 30:
            STATE.problem("loginUrl _dc is not the current time")
        data = {"loginUrl": "https://account.xiaomi.com/longPolling/login?ticket=lp_abc&dc=c3&sid=xiaomiio",
                "qr": "https://account.xiaomi.com/longPolling/qr?ticket=lp_abc&size=480", "lp": LP_URL, "timeout": 30, "code": 0}
        self.reply(200, "&&&START&&&" + json.dumps(data),
                   [("Set-Cookie", "deviceId=dev123; Path=/"), ("Set-Cookie", "uLocale=en_GB; Domain=.xiaomi.com; Path=/")])

    def xiaomi_long_poll(self, url):
        if f"{url.path}?{url.query}" != LP_URL.split("xiaomi.com", 1)[1]:
            STATE.problem(f"long poll URL changed: {self.path}")
        if "uLocale" not in self.cookies() or "deviceId" in self.cookies():
            STATE.problem(f"long poll cookies wrong: {sorted(self.cookies())}")
        with STATE.lock:
            STATE.lp_calls += 1
            call = STATE.lp_calls
        script = STATE.lp_script
        step = "hang" if script is None else script[call - 1] if call <= len(script) else "login"
        if step == "502":
            return self.reply(502, "bad gateway")
        if step == "empty":
            return self.reply(200, "")  # headers, no body yet
        if step == "hang":
            time.sleep(2.5)  # longer than the client's poll timeout
            try:
                self.reply(200, "&&&START&&&{}")
            except OSError:
                pass
            return
        data = {"userId": int(USER_ID), "ssecurity": SSECURITY, "cUserId": "cU-abc", "passToken": "pT" * 40,
                "location": STATE.location,
                "psecurity": "x", "nonce": 1234, "qs": "%3Fsid%3Dxiaomiio", "code": 0, "desc": "ok"}
        self.reply(200, "&&&START&&&" + json.dumps(data), [("Set-Cookie", "passToken=pt1; Domain=account.xiaomi.com; Path=/")])

    def xiaomi_sts(self, url):
        if url.path == "/sts":
            if f"{url.path}?{url.query}" != LOCATION.split("mi.com", 1)[1]:
                STATE.problem(f"sts URL changed: {self.path}")
            if self.headers.get("Content-Type") != "application/x-www-form-urlencoded":
                STATE.problem("sts without the content-type header")
            return self.reply(302, "", [
                ("Location", "/sts2?step=2&x=1%2F2"),
                ("Set-Cookie", "hop1=h1value; Domain=.mi.com; Path=/"),
                ("Set-Cookie", "old=EXPIRED; Domain=mi.com; Path=/; Expires=Thu, 01-Dec-1994 16:00:00 GMT"),
                ("Set-Cookie", "gone=1; Domain=mi.com; Max-Age=0"),
                ("Set-Cookie", "foreign=1; Domain=example.org"),
            ])
        if url.path == "/sts2":
            if self.cookies().get("hop1") != "h1value":
                STATE.problem("sts2: cookie from the first hop missing")
            if url.query != "step=2&x=1%2F2":
                STATE.problem(f"sts2 query changed: {url.query}")
            return self.reply(200, "ok", [
                ("Set-Cookie", f"serviceToken={SERVICE_TOKEN}; Domain=.mi.com; Path=/; HttpOnly"),
                ("Set-Cookie", "stsOnly=1; Path=/"),
                ("set-cookie", "userId=WRONG-FROM-JAR; Domain=.mi.com"),
            ])
        self.reply(404)

    def xiaomi_api(self, method, host, url, body):
        server = host.split(".")[0] if host != "api.io.mi.com" else "cn"
        where = f"{server}{url.path}"
        with STATE.lock:
            STATE.api_calls.append(where)
        if server == "us":
            self.close_connection = True  # network trouble: drop without an answer
            self.connection.close()
            return
        if server == "i2":
            return self.reply(401, "auth")
        if server == "tw":
            return self.reply(200, "this is not base64 !!!")
        if method != "POST" or body:
            STATE.problem(f"{where}: expected POST with an empty body")
        for name, value in {"User-Agent": None, "Content-Type": "application/x-www-form-urlencoded",
                            "x-xiaomi-protocal-flag-cli": "PROTOCAL-HTTP2", "MIOT-ENCRYPT-ALGORITHM": "ENCRYPT-RC4"}.items():
            got = self.headers.get(name)
            if got is None or (value and got != value):
                STATE.problem(f"{where}: header {name}={got!r}")
        if "APP/com.xiaomi.mihome" not in (self.headers.get("User-Agent") or ""):
            STATE.problem(f"{where}: user agent")
        cookies = self.cookies()
        want = {"userId": USER_ID, "serviceToken": SERVICE_TOKEN, "yetAnotherServiceToken": SERVICE_TOKEN, "locale": "en_GB",
                "timezone": "GMT+02:00", "is_daylight": "1", "dst_offset": "3600000", "channel": "MI_APP_STORE", "hop1": "h1value"}
        for name, value in want.items():
            if cookies.get(name) != value:
                STATE.problem(f"{where}: cookie {name} wrong or missing")
        for name in ("deviceId", "uLocale", "old", "gone", "foreign", "stsOnly", "passToken"):
            if name in cookies:
                STATE.problem(f"{where}: cookie {name} must not be sent here")
        names_sent = [part.strip().split("=", 1)[0] for part in (self.headers.get("Cookie") or "").split(";")]
        if len(names_sent) != len(set(names_sent)):
            STATE.problem(f"{where}: a cookie was sent twice: {names_sent}")

        params = parse_qsl(url.query, keep_blank_values=True)
        names = [k for k, _ in params]
        if names != ["data", "rc4_hash__", "signature", "ssecurity", "_nonce"]:
            STATE.problem(f"{where}: params {names}")
            return self.reply(400)
        p = dict(params)
        if p["ssecurity"] != SSECURITY:
            STATE.problem(f"{where}: ssecurity")
        nonce_raw = base64.b64decode(p["_nonce"])
        if len(nonce_raw) != 12 or abs(int.from_bytes(nonce_raw[8:], "big") - int(time.time() / 60)) > 1:
            STATE.problem(f"{where}: nonce does not carry the current minute")
        snonce = signed_nonce(p["_nonce"])
        if p["signature"] != enc_signature(url.path, "POST", snonce, [("data", p["data"]), ("rc4_hash__", p["rc4_hash__"])]):
            STATE.problem(f"{where}: signature")
        key = base64.b64decode(snonce)
        data = rc4(key, base64.b64decode(p["data"])).decode()
        rc4_hash = rc4(key, base64.b64decode(p["rc4_hash__"])).decode()
        if rc4_hash != enc_signature(url.path, "POST", snonce, [("data", data)]):
            STATE.problem(f"{where}: rc4_hash__")

        if url.path == "/app/v2/homeroom/gethome":
            if data != '{"fg": true, "fetch_share": true, "fetch_share_dev": true, "limit": 300, "app_ver": 7}':
                STATE.problem(f"{where}: data {data}")
            homes = XIAOMI_HOMES.get(server, "missing")
            if server == "in":
                answer = {"code": 3, "message": "auth err"}
            elif homes == "missing":
                answer = {"code": 0, "message": "ok", "result": {}}
            else:
                answer = {"code": 0, "message": "ok", "result": {"homelist": homes, "has_more": False}}
        elif url.path == "/app/v2/user/get_device_cnt":
            if data != '{ "fetch_own": true, "fetch_share": true}':
                STATE.problem(f"{where}: data {data}")
            shared = XIAOMI_SHARED.get(server)
            answer = {"code": 0, "result": {"own": {"count": 3}, "share": {"share_family": shared} if shared else None}}
        elif url.path == "/app/v2/home/home_device_list":
            try:
                query = json.loads(data)
            except ValueError:
                STATE.problem(f"{where}: data is not JSON: {data}")
                return self.reply(400)
            home = str(query.get("home_id"))
            owner = 777 if home == "2001" else int(USER_ID)
            expected = ('{"home_owner": ' + str(owner) + ',"home_id": ' + home +
                        ',  "limit": 200,  "get_split_device": true, "support_smart_home": true}')
            if data != expected:
                STATE.problem(f"{where}: data {data}")
            answer = {"code": 0, "message": "ok",
                      "result": {"device_info": XIAOMI_DEVICES.get((server, home)), "has_more": False, "max_did": ""}}
        else:
            STATE.problem(f"{where}: unknown path")
            return self.reply(404)
        encrypted = rc4(key, json.dumps(answer).encode())
        if server == "ru":
            encrypted = encrypted[: len(encrypted) // 2]  # connection cut in the middle of the answer
        self.reply(200, base64.b64encode(encrypted))

    # ---- Dyson ------------------------------------------------------------------
    def dyson(self, method, url, body):
        with STATE.lock:
            STATE.dyson_calls.append(f"{method} {url.path}")
        if "iot-credentials" in url.path:
            STATE.problem("Dyson: iot-credentials must never be called")
        if self.headers.get("User-Agent") != DYSON_UA:
            return self.reply(429, "error code: 1015")
        query = dict(parse_qsl(url.query))
        if url.path == "/v1/provisioningservice/application/Android/version" and method == "GET":
            STATE.dyson_provisioned = True
            return self.reply(200, '"5.0.21061"')
        if not STATE.dyson_provisioned:
            STATE.problem(f"Dyson {url.path} before provisioning")
            return self.reply(401)
        if url.path.startswith("/v3/userregistration/email/") and method == "POST":
            if self.headers.get("Content-Type") != "application/json":
                STATE.problem(f"Dyson {url.path}: content type")
            try:
                payload = json.loads(body.decode("utf-8"))
            except ValueError:
                STATE.problem(f"Dyson {url.path}: body is not JSON: {body!r}")
                return self.reply(400)
            step = url.path.rsplit("/", 1)[1]
            if step == "userstatus":
                if query != {"country": "DE"} or payload != {"email": DYSON_EMAIL}:
                    STATE.problem(f"Dyson userstatus: {query} {payload}")
                return self.reply(200, json.dumps({"accountStatus": STATE.dyson_account_status,
                                                   "authenticationMethod": "EMAIL_PWD_2FA"}))
            if step == "auth":
                if query != {"country": "DE", "culture": "de-DE"} or payload != {"email": DYSON_EMAIL}:
                    STATE.problem(f"Dyson auth: {query} {payload}")
                return self.reply(200, json.dumps({"challengeId": CHALLENGE}))
            if step == "verify":
                if query != {"country": "DE", "culture": "de-DE"}:
                    STATE.problem(f"Dyson verify query: {query}")
                if set(payload) != {"challengeId", "email", "otpCode", "password"}:
                    STATE.problem(f"Dyson verify keys: {sorted(payload)}")
                if payload.get("challengeId") != CHALLENGE or payload.get("email") != DYSON_EMAIL:
                    STATE.problem("Dyson verify: challenge or email")
                if payload.get("otpCode") != DYSON_CODE or payload.get("password") != DYSON_PASSWORD:
                    return self.reply(401, '{"Message":"Unable to authenticate user."}')
                return self.reply(200, json.dumps({"account": "f0f0f0f0-0000-4000-8000-000000000001", "token": DYSON_TOKEN,
                                                   "tokenType": "Bearer"}))
        if url.path == "/v3/manifest" and method == "GET":
            if self.headers.get("Authorization") != f"Bearer {DYSON_TOKEN}":
                return self.reply(401)
            return self.reply(200, json.dumps(DYSON_MANIFEST))
        STATE.problem(f"Dyson: unexpected {method} {url.path}")
        self.reply(404)


def start(port=0):
    global STATE
    STATE = State()
    server = ThreadingHTTPServer(("127.0.0.1", port), Handler)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server
