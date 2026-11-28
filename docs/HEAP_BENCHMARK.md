# Heap Benchmark

Manual tracking of internal heap after WebUI connect. Same method across versions.

## How to measure

1. Flash the build under test (Touch or Basic).
2. Reboot the device; open the WebUI; wait until WebSocket is connected.
3. In the browser console:

```js
ApiV1.getState().system
// → { uptimeMs, freeHeap, largestFreeBlock }
```

4. Record two phases when possible:
   - `boot~30s` — shortly after reboot (`uptimeMs` ≈ 30 000)
   - `steady~1h` — after ~1 h runtime under normal use
5. Fragmentation: `frag% = round(100 * (1 - largestFreeBlock / freeHeap))`
6. Add a row below (newest on top).

Values are ESP internal heap (`ESP.getFreeHeap` / largest free block), not PSRAM.

## Log

| date | version | build | board | phase | freeHeap | largestFreeBlock | frag% | notes |
|------|---------|-------|-------|-------|----------|------------------|-------|-------|
| 2026-11-28 | 2.5.0 + Dyson P2 step 4 | `--dyson --fake-hr` basic 20261128 | basic (XIAO, `80b54ef3b9f8`) | 60-min simulated ride, 2 Dysons (real TP09 + fake broker on the Mac), built-in HR profile (5-min cycle, fans off → 93 % → off), no BLE sensors, no WebUI; `system/info` every 5 s | 56961 (avg) | 31732 (min) | 44 | G7 pass. 702 samples, 0 restarts, 0 HTTP errors, both fans connected in every sample, fake got 251 STATE-SET without a reconnect. free min 51920 (once); first quarter avg 56992, last quarter 56927 (no trend) |
| 2026-11-28 | 2.5.0 + Dyson P2 step 4 | release basic / flag-off / `--dyson` basic | basic (XIAO, `80b54ef3b9f8`) | idle gate 6.3, 180 s at 0.5 s from uptime ≥ 60 s, no BLE sensors, no WebUI | see notes | 31732 | 43 | 2.5.0 release 1 Xiaomi 55952 (min 53468); flag-off 1 Xiaomi 55928 (53444); `--dyson` type Xiaomi 1 Xiaomi 55406 (55120); `--dyson` 1 Dyson TP09 57228 (54776); `--dyson` 2 Dysons 57242 (54736). Dyson code at type Xiaomi −0.52 KB (static +136 B, two routes) |
| 2026-11-28 | **2.4.0** | release basic 20261127-150616 (flashed 09:12) | basic (XIAO, no PSRAM, `80b54ef3b3e4`) | after ~20 min ride (uptime 43 min); ride: Zwift Apple TV + fan + 2 WebUI + Karoo | 45740 | 31732 | 31 | Rider report: everything OK, no dropouts. Heap not sampled during the ride (no min); 5 samples after it steady 45.7 KB / 31.7 KB (no leak sign). vs 2.3.0 basic ride avg 48.1 / 31.7 KB: free ≈ −2.4 KB, block unchanged. G7 not proven during load, margin large after it |
| 2026-11-27 | 2.3.0 + P1 + core **3.3.13** | touch build 20261127-105731 flashed 110204 | touch (`80b54edabb8c`) | boot + light WebUI stress on 3.3.13 | 39546 (avg) | 30708 | 22 | G7 pass. vs P1@3.3.12 idle ~39.9/31.7 KB: free ≈ −0.4 KB, largest −1.0 KB |
| 2026-11-27 | 2.3.0 + P1 FanBus/FanCommon/SMA3 | touch build 20261127-100957 flashed 102144 | touch (`80b54edabb8c`) | WebUI/API stress (no ride): 5× (3 parallel `/` + 3 refresh/state), sample 0.2 s | 39893 (avg) | 31588 (avg); min free 38864 / min block 30708 | 21 | G7 pass. Better than 2.1.0 touch WebUI-stress lows (~34.7/23.5 KB). Settle 39720/30708 |
| 2026-11-27 | 2.3.0 + P1 FanBus/FanCommon/SMA3 | touch build 20261127-100957 flashed 102144 | touch (`80b54edabb8c`) | boot~1.5 min + 1× WebUI load; `GET /api/v1/system/info` ×20 @0.5 s | 39932 (steady) | 31732 | 21 | G7 pass. vs 2.3.0 touch ride ref (41283/30708): free ≈ −1.4 KB (lighter load), largest +1.0 KB. FanBus/arena path live |
| 2026-11-22 | 2.3.0 | release basic 20261122-233450 | basic (XIAO, no PSRAM) | ride~5 min; Karoo poll 2.5 s + 2 browsers + MyWhoosh mirror + HR + Assioma + NEO | 48132 (avg) | 31732 (min sample 19444) | 34 | G7 pass (heap measured on same Karoo API code before version label). `GET /api/v1/system/info` every 0.5 s. free min 40792 / avg 48132; largest block min 19444 (once) else ~31732; peaks hr 115 / 131 W / 72 rpm; apps=1; pwr_sensor=1 throughout. Margin block +3.4 KB |
| 2026-11-22 | 2.3.0 | release touch 20261122-233450 | touch | ride~5 min; Karoo poll 2.5 s + 2 browsers + MyWhoosh mirror + HR + Assioma + NEO | 41283 (avg) | 30708 | 25 | G7 pass (heap measured on same Karoo API code before version label). free min 39460 / avg 41283; largest block 30708 steady; peaks hr 115 / ~104 W / 78 rpm; apps=1. Earlier 60 s under load: free min 39500, block 30708 |
| 2026-11-21 | 2.1.0 (Touch UI 1.7.0, APP badge reason) | release touch 20261121-151156 | touch | idle ~10 min + WebUI stress | 45540 | 31732 | 30 | Release build, so values from `GET /api/v1/system/info` sampled every 0.2 s (no min since boot without serial commands). Trainer mirror ready, no app connected. Stress: 5 rounds of 3 parallel index loads (gzip 31 KB) + 3 parallel `telemetry/refresh`: lowest sample 34.7 KB free, largest block 23.5 KB; back to 45.5 / 31.7 KB after each round (no leak). Short transients between samples not covered |
| 2026-11-21 | 2.1.0 (Touch UI 1.7.0, APP badge reason) | release touch 20261121-151156 | touch | MyWhoosh connected via mirror, sensors on, standing + WebUI stress | 42900 | 31732 | 26 | Same method and stress as the row above, `app_connected:true` before and after. Idle with app 42.9 KB (about 2.6 KB less than without app). Lowest sample 32.3 KB free, largest block 18.4 KB (only 2.4 KB above G7 gate); back to 42.9 / 31.7 KB afterwards (no leak) |
| 2026-11-20 | same + Nagle on WS + WebUI load cleanup + reset report | diagnostic touch --trainer (log touch_fix_20261120-184128) | touch | WebUI loads: laptop reload, iPhone private tab (rejected twice as 3rd client, then connected), Zwift on the mirror | 41948 | 30708 | 27 | `telemetry/refresh` now costs 1–2 KB (before up to ~20 KB per client); app.js transfer ~5 KB. Min since boot 28.9 KB, lowest largest-block sample 23.5 KB; mirror + app connected, dropped=0, no restart |
| 2026-11-20 | same + HTTP request logging | diagnostic basic --trainer (logs xiao_http_20261120-091846, xiao_nagle_20261120-092603) | basic (XIAO, no PSRAM) | WebUI load and `telemetry/refresh` cost, 2 WS clients, trainer mirror on | 49500 (idle) | 31732 | 36 | Assets are cheap (app.css/app.js ~10 KB transient). `telemetry/refresh` (with or without `client_id`, 3× each via curl) dropped free 49.5 → 6.2 / 35.7 / 45.2 / 19.3 / 11.6 KB within 17 ms (min since boot 312 B); `sensor/server/resume` costs nothing. Cause: Nagle off on every AsyncWebServer connection → each small WS frame its own TCP segment. With `setNoDelay(false)` on WS connections the same test cost 2–12 KB (min 30.5 KB). Remaining: an iPhone cold load with up to 12 parallel requests (incl. apple-touch-icon ×2, favicon) still reached 2.0 KB once |
| 2026-11-20 | 1.8.2 + M2a part 2 + UX + APP_STATUS + WS watchdog | diagnostic basic --trainer (log xiao_trainer2_20261120-081903) | basic (XIAO, no PSRAM) | ~20 min ride, HR + NEO mirror + Assioma + Zwift on the mirror | 53798 (avg) | 31732 | 41 | Trainer runtime in internal RAM. Steady 54–56 KB free, largest block 31.7 KB. Boot with mirror + Zwift reconnect: min 53.6 KB. **WebUI is the risk:** cold load (private window) min free 2.4 KB, phone cold load right after 0.98 KB; a second WebUI during the ride: free 20 KB, largest block 3.9 KB, min since boot 792 B; laptop stopped acking (09:00): queue 0→13 in 8 s, free 56→28 KB, held until the laptop reconnected. No restart, no host reset, ERG down=744, dropped=6 (at the Assioma connect). Not release-ready until page serving is cheaper |
| 2026-11-20 | 1.8.2 + M2a part 2 + UX + APP_STATUS | diagnostic touch --trainer (log m2a_g7_20261119-193737) | touch | idle overnight, uptime 10:51 | 42472 | 29684 | 30 | After G7, no WebUI use: free 42.0–43.0 KB, largest block unchanged at 29.7 KB all night, min since boot unchanged 30260; mirror + app connected all night (up=348521, dropped=25); sensors asleep (Assioma, TICKR off the body), scans=991, no restart |
| 2026-11-19 | 1.8.2 + M2a part 2 + UX + APP_STATUS | diagnostic touch --trainer (log m2a_g7_20261119-193737) | touch | ride~61min | 41524 | 29684 | 28 | G7: HR + NEO 2T mirror + power meter, fan, Zwift Apple TV on the mirror, WebUI on one device; range 41.2–43.3 KB; largest block 31.7 → 29.7 KB at ~20:50; min since boot 36276 at ride start (after setup tests), 30260 at ~21:15; no sensor/trainer link loss, no restart; mirror up=40559 down=2421 dropped=7 |
| 2026-11-19 | 1.8.2 + M2a part 2 + UX | diagnostic touch --trainer (log m2a_ux_20261119-082830) | touch | idle~10h | 40668 | 22516 | 45 | Idle with mirror + app connected, WebUI opened from several devices during the day; largest block 31.7 → 24.6 (~15:40) → 22.5 KB (~16:50), min since boot 29672; free heap steady 40.7–44.8 KB (no leak). Controlled test 20:00: opening the WebUI on 2–3 devices repeatedly dropped min since boot 42044 → 29684 (transient), largest block 31.7 → 30.7 KB |
| 2026-11-18 | 1.8.2 + M2a part 1 | diagnostic 20261118-220448-trainer | touch | ride~16min | 41588 | 30708 | 26 | M2a smoke test, trainer mirror on (Trainer in PSRAM): HR + NEO 2T mirror + power meter, fan, Zwift Apple TV, WebUI; range 41.1–41.6 KB during the ride; min since boot 35260 |
| 2026-11-18 | 1.8.2 | diagnostic 20261118-201858 | touch | ride~31min | 50640 | 31732 | 37 | M2a D4 baseline (no mirror): HR + power meter, fan, Zwift Apple TV, WebUI; range 49.96–50.64 KB; min since boot 42432 (at first WebUI connect, before the ride) |
| 2026-11-18 | 1.8.2 | diagnostic 20261117-221836 | touch | ride~28min | 50528 | 31732 | 37 | G1 baseline (trainer mirror): HR, Zwift Apple TV, WebUI; range 50.1–50.5 KB; min since boot 44464 (from 6 min); DMA min 36704; serial `t` hung the loop at 28 min (diagnostic only) |
| 2026-11-08 | 1.7.0 + HomeWindWSAmoled 1.6.1 | diagnostic | touch | steady~88min | 47804 | 31732 | 34 | HR+CSC+PWR, Zwift, WebUI on 2 clients; range 47.8–52.8 KB; min since boot 38944; DMA min 31184 |
| 2026-11-08 | 1.7.0 + HomeWindWSAmoled 1.6.1 | diagnostic | touch | boot~2min | 52812 | 31732 | 40 | same run |
| 2026-11-07 | 1.7.0 | 20261107-201127 | basic | steady~29min | 86056 | 40948 | 52 | all sensors; range 82.8–86.1 KB |
| 2026-11-07 | 1.7.0 | 20261107-201127 | touch | steady~85min | 17280 | 7668 | 56 | HR+CSC+PWR, Zwift, WebUI; range 14.8–17.9 KB |
| 2026-11-01 | 1.5.0 | 20261101-161235 | touch | steady~78min | 22884 | 9204 | 60 | before reboot; WS connected |
| 2026-11-01 | 1.5.0 | 20261101-161235 | touch | boot~37s | 19988 | 10740 | 46 | after reboot; WS connected |
