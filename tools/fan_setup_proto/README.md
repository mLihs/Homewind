# Homewind Fan Setup Prototyp (S0)

Prototyp zum Konzept `FAN_SETUP_MODE_CONCEPT.md`, Abschnitt 8.1. Er kann nur eines: die Lüfterdaten aus der Xiaomi- und der Dyson-Cloud auslesen, bedient über eine einfache Webseite. Kein BLE, keine Lüfter, kein Display, kein NVS.

## Stand

| Was | Status |
|---|---|
| Cloud-Logik (Login, Signatur, RC4, Cookies, JSON, Dyson-Entschlüsselung) | auf dem Rechner getestet gegen eine nachgebaute Cloud, 9 Tests, mit Speicherprüfung (ASan/UBSan) |
| Unabhängige Prüfung | Code gegen die Quellen von ESP-IDF 5.5 und Arduino-Core gelesen, 67 gezielte Fehler eingebaut; Funde eingearbeitet |
| Krypto-Ergebnisse | stimmen mit dem Python-Code des Token Extractors überein (feste Prüfwerte) |
| Sketch für den ESP32 | baut mit Core 3.3.13; XIAO: 1 183 534 B Flash (35 %), 50 368 B statischer RAM |
| Echte Xiaomi- und Dyson-Cloud | auf dem XIAO getestet (29.11.): 2 Xiaomi-Lüfter (Region `de`) und TP09 (`438E`). Messwerte im Konzept, Abschnitt 6.6 |

## Bauen und flashen

1. `secrets.example.h` nach `secrets.h` kopieren, WLAN eintragen.
2. Homewind baut mit ESP32 Arduino Core 3.3.12 (oder 3.3.7, nicht 3.3.11). Dieser Sketch wurde mit 3.3.13 gebaut; die Board-Menüs stimmen mit 3.3.12 überein. Keine zusätzlichen Bibliotheken.

XIAO (Basic):
```
arduino-cli compile --fqbn "esp32:esp32:XIAO_ESP32S3:USBMode=hwcdc,CDCOnBoot=default,FlashSize=8M,PartitionScheme=default_8MB,PSRAM=disabled" tools/fan_setup_proto
arduino-cli upload  --fqbn "esp32:esp32:XIAO_ESP32S3" -p /dev/cu.usbmodemXXXX tools/fan_setup_proto
```
Touch:
```
arduino-cli compile --fqbn "esp32:esp32:waveshare_esp32_s3_touch_amoled_164:USBMode=hwcdc,CDCOnBoot=cdc,PartitionScheme=app3M_fat9M_16MB,PSRAM=enabled" tools/fan_setup_proto
```
Die Zeile „Sketch uses … bytes“ notieren: Das ist der Flash-Bedarf mit TLS und CA-Bündel.

## Testen

1. Seriellen Monitor öffnen (115200). Dort steht die Adresse, sonst `http://fanproto.local/`.
2. Oben auf der Seite muss stehen: **Selbsttest: PASS** und **Uhrzeit: ok**. Bei FAIL nicht weitermachen und die Zeile schicken.
3. **Dyson:** E-Mail eintragen → „Code anfordern“ → Code aus der Mail und Passwort → „Anmelden und Geräte holen“.
   - Erwartet: TP09 mit Typ `438E` (bzw. `438K`), Credential „88 Zeichen“, Status „ok“.
   - Bei HTTP 429: anderen User-Agent eintragen (`DysonLink/205298 Darwin/27.0.0`) und frühestens nach 30 min erneut versuchen.
4. **Xiaomi:** Region wählen → „QR-Code anzeigen“ → mit Mi Home scannen und bestätigen.
   - „Automatisch“ fragt alle 8 Regionen nacheinander ab (~40 s), Europa zuerst. Gefundene Lüfter erscheinen sofort, nicht erst am Ende.
   - Eine gewählte Region ist ein einzelner Durchlauf (3–7 s). Für eine andere Region muss im Prototyp neu gescannt werden.
   - Erwartet: deine Lüfter mit Modell, IP, Region und gekürztem Token. Die ersten und letzten 4 Zeichen mit dem Token Extractor vergleichen.
5. „Messwerte laden“ drücken und den Block kopieren (oder die `[heap]`-Zeilen aus dem seriellen Monitor), je Board einmal. Die Seite fragt alle 1,5 s den Status ab; das kostet kurzzeitig 1–2 KB und steckt in `minEver` mit drin.

## Was ich zurück brauche

- Flash-Größe je Board
- Messwerte-Block je Board, nach einem Dyson- und einem Xiaomi-Durchlauf
- Hat Xiaomi nach dem Scan noch etwas verlangt (2FA, Captcha)?
- Dyson: mit welchem User-Agent ging es, gab es 429?
- Dauer je Login (steht in der Statuszeile)

Wichtig in den Messwerten: `minEver` ist der niedrigste freie interne Heap seit dem Start (exakt), `phaseMinLargest` der kleinste größte Block je Schritt (alle ~5 ms abgetastet), `stackFree` der unbenutzte Rest des 16-KB-Stacks des Cloud-Tasks.

## Sicherheit

- Zertifikate werden geprüft (CA-Bündel des ESP32-Cores), es gibt kein `setInsecure`.
- Nur HTTPS zu den Clouds. Eine Weiterleitung auf `http://` wird abgelehnt.
- Passwort, Code, `ssecurity`, `serviceToken` und das Dyson-Token liegen nur im RAM. Der Prototyp überschreibt seine eigenen Kopien nach Gebrauch, so gut es geht. Kopien in den Puffern von HTTP-Client und TLS-Bibliothek kann er nicht überschreiben. Kein Test prüft das Überschreiben.
- Die Seite zeigt nie ein Credential (nur die Länge) und Tokens nur gekürzt.
- Der serielle Monitor zeigt keine Geheimnisse, **solange „Core Debug Level“ auf „None“ steht**. Bei „Verbose“ loggt der Arduino-Webserver die Formulardaten samt Passwort.
- Grenzen des Prototyps:
  - Die Seite ist ohne Anmeldung für jeden im WLAN erreichbar. Nur im eigenen Netz laufen lassen.
  - Das Dyson-Passwort geht per HTTP vom Browser zum ESP32. Der Arduino-Webserver hält es intern bis zur nächsten Anfrage; das lässt sich dort nicht überschreiben.
  - Ablaufdaten von Zertifikaten prüft der Arduino-Core nicht.

## Noch nicht belegt (zeigt erst die Hardware)

- Ob der Xiaomi-Long-Poll auf dem ESP32 sauber in den 10-s-Timeout läuft.
- Ob die echten Xiaomi-Cookies so ankommen wie angenommen (welche Domain `serviceToken` trägt).
- Der Xiaomi-Login läuft wie im Token Extractor mit dem User-Agent `python-requests/…`. Lehnt Xiaomi das vom ESP32 ab, ist `kLoginAgent` in `proto_xiaomi.cpp` die Stelle zum Ändern.

Aus den Quellen belegt (nicht auf Hardware): Das CA-Bündel ist im Core eingebaut und wird vom Core selbst genutzt; ein POST ohne Body sendet `Content-Length: 0`.

Bekannte Abweichungen vom Token Extractor, vermutlich ohne Wirkung: Cookie-Pfade werden nicht beachtet; ein Cookie, das der Prototyp selbst setzt (`userId`, `serviceToken`), ersetzt ein gleichnamiges aus dem Login, statt beide zu senden.

## Dateien

| Datei | Inhalt |
|---|---|
| `fan_setup_proto.ino` | WLAN, SNTP, Webserver, Cloud-Task, Heap-Messung |
| `proto_xiaomi.*` | QR-Login, Signatur, RC4, Geräteliste aus 8 Regionen |
| `proto_dyson.*` | Login per Mail-Code, Geräteliste, Entschlüsselung |
| `proto_http.h`, `proto_http_esp.cpp`, `proto_http_util.cpp` | HTTPS-Aufruf, Cookies, URLs |
| `proto_json.*` | JSON-Leser im Strom, ohne die Antwort zu puffern |
| `proto_crypto.*`, `proto_selftest.cpp` | SHA, AES, Base64, RC4, Prüfwerte |
| `proto_page.h` | die Webseite |
| `host/` | Tests auf dem Rechner (nicht Teil des Sketches) |

## Tests auf dem Rechner

```
cd tools/fan_setup_proto/host && python3 -m pytest -q .
```
Braucht `g++`, OpenSSL-Header, `pytest`, `cryptography`. Auf macOS mit Homebrew-OpenSSL davor `CPLUS_INCLUDE_PATH=/opt/homebrew/opt/openssl@3/include LIBRARY_PATH=/opt/homebrew/opt/openssl@3/lib` setzen. Die Tests bauen dieselben Quelldateien wie der Sketch (nur der HTTP-Aufruf und die Krypto-Bibliothek sind ausgetauscht) und lassen sie gegen `fake_cloud.py` laufen. Die nachgebaute Cloud prüft bei Xiaomi Signatur, RC4, Nonce mit Uhrzeit, Cookies, Header und die Datenfelder, bei Dyson Reihenfolge, Header und JSON-Bodys. Dazu kommen Einzeltests für URLs, Cookies, JSON und Base64.

Nicht abgedeckt: das Verhalten von `esp_http_client` selbst (zum Beispiel die Behandlung von HTTP 401, im Code nach den IDF-Quellen gelöst) und das Überschreiben von Geheimnissen.
