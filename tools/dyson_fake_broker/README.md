# fake_dyson_broker

Minimal MQTT broker that approximates a Dyson fan for `tools/dyson_probe` P0.

```bash
python3 fake_dyson_broker.py --serial NK6-EU-P0PROBE01 --product 438 --password probe
python3 fake_dyson_broker.py --auth-fail
python3 fake_dyson_broker.py --pool 2          # max concurrent sessions (dead keep a slot)
python3 fake_dyson_broker.py --raw-password --password '<88-char mqtt password>'
python3 fake_dyson_broker.py --product 438E --mdns-product 438   # like the real TP09
```

Like the real TP09 (P0, 2026-11-28): CONNECT without clean session gets
`CONNACK 3`; PUBLISH to a topic other than `<product>/<serial>/command` gets
PUBACK but is not applied (`commands[...]["applied"] == False`).

```bash
python3 -m unittest test_sticker_password.py test_tp09_behaviour.py -v
```

Optional: `pip install zeroconf` for `_dyson_mqtt._tcp` advertisement.
