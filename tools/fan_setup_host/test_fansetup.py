"""Host tests: the firmware's fan setup cloud code (src/fansetup) against the fake cloud.

Run: python3 -m pytest -q tools/fan_setup_host/   (needs g++, OpenSSL headers, pytest, cryptography)
"""

import json
import os
import subprocess
from pathlib import Path

import pytest

import fake_cloud as fc

HERE = Path(__file__).resolve().parent
SRC = HERE.parents[1] / "src" / "fansetup"
SOURCES = [HERE / "host_main.cpp", HERE / "host_http.cpp"] + [
    SRC / name for name in ("FsBuf.cpp", "FsCrypto.cpp", "FsJson.cpp", "FsHttp.cpp", "FsXiaomi.cpp", "FsDyson.cpp",
                            "FsSelfTest.cpp")]


@pytest.fixture(scope="session")
def binary(tmp_path_factory):
    out = tmp_path_factory.mktemp("bin") / "fansetup_host"
    subprocess.run(["g++", "-std=c++11", "-Wall", "-Wextra", "-Werror", "-O1", "-g", "-fsanitize=address,undefined",
                    "-DFANSETUP_HOST", "-I", str(SRC), "-o", str(out)] + [str(s) for s in SOURCES] + ["-lcrypto"],
                   check=True)
    return out


@pytest.fixture
def cloud():
    server = fc.start()
    yield server
    server.shutdown()
    server.server_close()


def run(binary, cloud, *args, expect=0):
    env = dict(os.environ, FANSETUP_FAKE_PORT=str(cloud.server_address[1]))
    done = subprocess.run([str(binary), *args], env=env, capture_output=True, text=True, timeout=120)
    assert done.stderr == "", done.stderr  # sanitizer reports land here
    assert done.returncode == expect, done.stdout
    return json.loads(done.stdout)


def test_selftest_matches_the_reference_vectors(binary, cloud):
    assert run(binary, cloud, "selftest") == {"selftest": "PASS"}


def test_helpers_buffers_urls_cookies_json_base64(binary, cloud):
    assert run(binary, cloud, "unit") == {"unit": "PASS"}


def test_xiaomi_qr_login_and_fan_list(binary, cloud):
    out = run(binary, cloud, "xiaomi")
    assert fc.STATE.problems == []
    assert out["qr"].startswith("https://account.xiaomi.com/longPolling/qr?")
    assert out["loginUrl"].startswith("https://account.xiaomi.com/longPolling/login?")
    assert out["timeout"] == 30
    assert out["polls"] == 4  # a 502, a timeout and an empty answer all mean "keep waiting"
    fans = {f["did"]: f for f in out["fans"]}
    assert sorted(fans) == ["111", "121", "131"]  # no lamp, no sensor, no broken token, no duplicates
    assert fans["111"] == {"did": "111", "name": "Wohnzimmer Lüfter \U0001F32C", "model": "dmaker.fan.p33", "token": fc.TOKEN_1,
                           "ip": "192.168.1.50", "server": "de", "online": True}
    assert fans["121"]["token"] == fc.TOKEN_2.lower() and fans["121"]["name"] == "zhimi.fan.za5"  # empty name -> model
    assert fans["131"]["name"] == 'Geteilter "Lüfter"\\n' and fans["131"]["ip"] == "10.0.0.7"  # shared home, other owner
    assert out["devicesSeen"] == 8 and out["full"] is False
    regions = out["regions"]
    assert regions["de"] == "ok" and regions["sg"] == "ok" and regions["cn"] == "ok"
    assert regions["ru"].startswith("network") and "unreadable" in regions["ru"]  # answer cut in the middle
    assert regions["i2"].startswith("refused") and "401" in regions["i2"]
    assert regions["us"].startswith("network")
    assert regions["tw"].startswith("network") and "unreadable" in regions["tw"]
    assert regions["in"].startswith("ok") and "code 3" in regions["in"]
    assert sum(1 for c in fc.STATE.api_calls if c.endswith("home_device_list")) == 4  # de: 3 homes, sg: 1


def test_xiaomi_qr_never_scanned_ends_at_the_timeout(binary, cloud):
    fc.STATE.lp_script = None
    original = fc.Handler.xiaomi_login_url

    def short(self, url):
        data = {"loginUrl": "l", "qr": "https://account.xiaomi.com/q", "lp": fc.LP_URL, "timeout": 3}
        self.reply(200, "&&&START&&&" + json.dumps(data), [("Set-Cookie", "uLocale=en_GB; Domain=.xiaomi.com")])

    fc.Handler.xiaomi_login_url = short
    try:
        out = run(binary, cloud, "xiaomi", expect=1)
    finally:
        fc.Handler.xiaomi_login_url = original
    assert out["error"] == "QR expired" and out["polls"] >= 2
    assert fc.STATE.api_calls == []


def test_xiaomi_plain_http_location_is_refused(binary, cloud):
    fc.STATE.lp_script = []
    fc.STATE.location = fc.LOCATION.replace("https://", "http://")
    out = run(binary, cloud, "xiaomi", expect=1)
    assert "incomplete" in out["error"]
    assert fc.STATE.api_calls == []


def test_dyson_inactive_account_stops_before_the_code_mail(binary, cloud):
    fc.STATE.dyson_account_status = "UNREGISTERED"
    out = run(binary, cloud, "dyson", fc.DYSON_EMAIL, fc.DYSON_CODE, fc.DYSON_PASSWORD, expect=1)
    assert out["step"] == "code" and "UNREGISTERED" in out["error"]
    assert "POST /v3/userregistration/email/auth" not in fc.STATE.dyson_calls


def test_dyson_login_and_manifest(binary, cloud):
    out = run(binary, cloud, "dyson", fc.DYSON_EMAIL, fc.DYSON_CODE, fc.DYSON_PASSWORD)
    assert fc.STATE.problems == []
    assert fc.STATE.dyson_calls == ["GET /v1/provisioningservice/application/Android/version",
                                    "POST /v3/userregistration/email/userstatus", "POST /v3/userregistration/email/auth",
                                    "POST /v3/userregistration/email/verify", "GET /v3/manifest"]
    devices = {d["serial"]: d for d in out["devices"]}
    assert len(devices) == 5
    tp09 = devices["Y5D-EU-RFA0001A"]
    assert tp09 == {"name": 'Schlafzimmer ☃ "Lüfter"', "model": "TP09", "serial": "Y5D-EU-RFA0001A", "type": "438",
                    "mqttType": "438E", "credential": fc.CRED_A, "support": "ok"}
    assert len(tp09["credential"]) == 88
    hp07 = devices["A1B-EU-HP00002B"]
    assert hp07["credential"] == fc.CRED_B and hp07["name"] == "Dyson A1B-EU-HP00002B" and hp07["support"] == "ok"
    robot = devices["R2D-EU-VAC0003C"]  # data after the JSON does not break the decryption
    assert robot["credential"] == fc.CRED_C and robot["support"] == "unsupported"
    assert devices["V15-EU-LEC0004D"]["support"] == "no_mqtt" and devices["V15-EU-LEC0004D"]["credential"] == ""
    assert devices["B1G-EU-BAD0005E"]["support"] == "decrypt_failed"


def test_dyson_wrong_code_is_reported(binary, cloud):
    out = run(binary, cloud, "dyson", fc.DYSON_EMAIL, "000000", fc.DYSON_PASSWORD, expect=1)
    assert out["step"] == "verify" and out["status"] == 401 and "wrong" in out["error"]
    assert "GET /v3/manifest" not in fc.STATE.dyson_calls


def test_dyson_blocked_user_agent_shows_429(binary, cloud):
    out = run(binary, cloud, "dyson", fc.DYSON_EMAIL, fc.DYSON_CODE, fc.DYSON_PASSWORD, "android client", expect=1)
    assert out["step"] == "code" and out["status"] == 429 and "429" in out["error"]
    assert len(fc.STATE.dyson_calls) == 1  # stops at the first refusal, no hammering
