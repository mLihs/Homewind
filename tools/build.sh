#!/usr/bin/env bash
# Build and flash the Homewind Touch and Basic firmware variants.
# See tools/README.md.

set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORKSPACE="$(cd "$ROOT/.." && pwd)"
CACHE_ROOT="$ROOT/build/.cache"

# Board option ids match the ESP32 Arduino core 3.3.12/3.3.13 menus.
# Touch: ARDUINO_SETUP.md (PSRAM on, 16MB, USB CDC on boot).
# Basic: XIAO ESP32-S3 (8 MB OPI PSRAM on). CDCOnBoot=default means Enabled on this board.
TOUCH_FQBN="esp32:esp32:waveshare_esp32_s3_touch_amoled_164:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=cdc,MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,FlashMode=qio,PartitionScheme=app3M_fat9M_16MB,DebugLevel=none,PSRAM=enabled,LoopCore=1,EventsCore=1,EraseFlash=none"
TOUCH_DIR="esp32.esp32.waveshare_esp32_s3_touch_amoled_164"
BASIC_FQBN="esp32:esp32:XIAO_ESP32S3:UploadSpeed=921600,USBMode=hwcdc,CDCOnBoot=default,MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,FlashMode=qio,FlashSize=8M,PartitionScheme=default_8MB,DebugLevel=none,PSRAM=opi,LoopCore=1,EventsCore=1,EraseFlash=none"
BASIC_DIR="esp32.esp32.XIAO_ESP32S3"

WORKSPACE_LIBS=(
  HomeWindWSAmoled
  BluetoothBikeSensorServer
  NimBLE-Arduino
  FanCommon
  SmartMiFanAsync
  DysonFanAsync
  wifiMangerLite
  GitFirmwareUpdate
  NVSUtilityLibrary
  DebugLog
  homewind-ride-controler-lib
)

# Expected HEAD of the workspace copy of homewind-ride-controler-lib. Change it only together with a library update.
RIDE_CONTROL_LIB_COMMIT=ff628bdd6dc9cfeb61bf02ffbff05cdcc550f04c
RIDE_CONTROL_LIB_DIR="$WORKSPACE/homewind-ride-controler-lib"

usage() {
  cat <<EOF
Usage: tools/build.sh [build|flash|ports] [touch|basic|all] [options]

  build (default)   compile, write local manifest.json; by default also copy to the website tree
  flash             upload an existing build (no compile)
  ports             list serial ports

Variants:
  touch             Waveshare ESP32-S3-Touch-AMOLED-1.64, display on
  basic             XIAO ESP32-S3, display off
  all               both (default). Cannot be combined with flashing.

Options:
  --flash           flash after a successful build (single variant only)
  --port PATH       serial port, e.g. /dev/cu.usbmodem1101
  --no-deploy       keep the local manifest; do not copy firmware into the website tree
  --clean           delete the object cache before compiling
  --fan-power       test stamp: force HW_ENABLE_FAN_POWER_MODE=1 (needs --no-deploy)
  --dyson           test stamp only (Dyson driver is on in every release build from 2.6.0; needs --no-deploy)
  --fake-hr         test stamp: HW_DEBUG_FAKE_HR=1, built-in 5-min HR profile instead of a strap (needs --no-deploy)
  --demo-ui         test stamp: HW_DEBUG_DEMO_UI=1, Touch main screen shows fixed values for photos (touch, needs --no-deploy)
  --rc-cmd          test stamp: HW_DEBUG_RIDE_CONTROL_CMD=1, ridecontrol/cmd test entry and counters in system/info (needs --no-deploy)
  --save-stop N     test stamp: HW_DIAG_FAN_SAVE_STOP=N, fan setup Save restarts after NVS write N
                    (1 fan_type, 2 fan blob, 3 fan_names) like a power cut (needs --no-deploy)
  --trainer         test stamp only (trainer mirror is on in every release build from 2.0; needs --no-deploy)
  -h, --help        show this help

Examples:
  tools/build.sh
  tools/build.sh touch --flash
  tools/build.sh flash basic --port /dev/cu.usbmodem1101
  tools/build.sh basic --no-deploy --fan-power --flash
EOF
}

die() {
  echo "error: $*" >&2
  exit 1
}

require_tools() {
  command -v arduino-cli >/dev/null 2>&1 || die "arduino-cli not found"
  command -v python3 >/dev/null 2>&1 || die "python3 not found"
  [[ ! -f "$ROOT/build_opt.h" ]] || die "$ROOT/build_opt.h would override the variant flags. Remove it."
  for name in "${WORKSPACE_LIBS[@]}"; do
    [[ -f "$WORKSPACE/$name/library.properties" ]] || die "missing workspace library: $WORKSPACE/$name"
  done
  check_ride_control_commit
}

check_ride_control_commit() {
  local dir="$RIDE_CONTROL_LIB_DIR"
  [[ "$(git -C "$dir" rev-parse --is-inside-work-tree 2>/dev/null)" == "true" ]] || die "$dir is not a git work tree"
  local head
  head="$(git -C "$dir" rev-parse HEAD)" || die "cannot read HEAD of $dir"
  echo "homewind-ride-controler-lib commit: $head"
  [[ "$head" == "$RIDE_CONTROL_LIB_COMMIT" ]] || die "homewind-ride-controler-lib is at $head, build.sh expects $RIDE_CONTROL_LIB_COMMIT"
  local dirty
  dirty="$(git -C "$dir" status --porcelain --untracked-files=all)" || die "git status failed in $dir"
  [[ -z "$dirty" ]] || die "homewind-ride-controler-lib has uncommitted changes (untracked files included)"
}

read_version() {
  VERSION="$(grep '^version=' "$ROOT/library.properties" | head -n 1 | cut -d= -f2- | tr -d '[:space:]')"
  [[ -n "$VERSION" ]] || die "no version= in $ROOT/library.properties"
  BUILD_ID="$(date +%Y%m%d-%H%M%S)"
}

list_ports() {
  arduino-cli board list --json | python3 -c '
import json, sys
data = json.load(sys.stdin)
skip = ("debug-console", "wlan-debug", "Bluetooth-Incoming-Port")
found = False
for item in data.get("detected_ports", []):
    port = item.get("port") or {}
    addr = port.get("address") or ""
    if port.get("protocol") != "serial":
        continue
    if any(part in addr for part in skip):
        continue
    found = True
    boards = item.get("matching_boards") or []
    names = ", ".join(b.get("name", "") for b in boards if b.get("name"))
    print(f"{addr}\t{names}" if names else addr)
if not found:
    sys.exit(2)
'
}

detect_port() {
  if [[ -n "$PORT" ]]; then
    echo "$PORT"
    return
  fi
  local ports
  if ! ports="$(list_ports)"; then
    die "no board port found. Connect the ESP32 and pass --port."
  fi
  local count
  count="$(printf '%s\n' "$ports" | sed '/^$/d' | wc -l | tr -d ' ')"
  if [[ "$count" -ne 1 ]]; then
    echo "Several serial ports found:" >&2
    printf '%s\n' "$ports" >&2
    die "pass --port to choose one."
  fi
  printf '%s\n' "$ports" | head -n 1 | cut -f1
}

# Our files live in $opt_dir, outside the build path: arduino-cli wipes the
# build path when build.options.json changes (e.g. a new sketch file), and the
# core's prebuild hook then leaves an empty build_opt.h there.
write_build_stamp() {
  local cache="$1"
  local display="$2"
  local opt_dir="$3"
  local include_dir="$opt_dir/include"
  mkdir -p "$include_dir"
  python3 - "$include_dir/homewind_build_stamp.h" "$opt_dir/build_opt.h.new" "$display" "$VERSION" "$BUILD_ID" "$include_dir" "$FAN_POWER" "$TRAINER" "$DYSON" "$FAKE_HR" "$SAVE_STOP" "$DEMO_UI" "$RC_CMD" <<'PY'
import sys
header, opt, display, version, build_id, include_dir, fan_power, trainer, dyson, fake_hr, save_stop, demo_ui, rc_cmd = sys.argv[1:]
with open(header, "w", encoding="utf-8") as fh:
    fh.write("#pragma once\n")
    fh.write(f"#define HW_ENABLE_DISPLAY {display}\n")
    if fan_power == "1":
        fh.write("#define HW_ENABLE_FAN_POWER_MODE 1\n")
    if dyson == "1":
        fh.write("#define HW_ENABLE_FAN_DYSON 1\n")
    if fake_hr == "1":
        fh.write("#define HW_DEBUG_FAKE_HR 1\n")
    if demo_ui == "1":
        fh.write("#define HW_DEBUG_DEMO_UI 1\n")
    if rc_cmd == "1":
        fh.write("#define HW_DEBUG_RIDE_CONTROL_CMD 1\n")
    if save_stop != "0":
        fh.write(f"#define HW_DIAG_FAN_SAVE_STOP {save_stop}\n")
    fh.write(f'#define FW_VERSION "{version}"\n')
    fh.write(f'#define FW_BUILD_ID "{build_id}"\n')
# Response-file quoting so the space in "ESP-Code 1_1" stays one argument.
with open(opt, "w", encoding="utf-8") as fh:
    fh.write(f'"-I{include_dir}"\n')
    # Discovery snapshot size = BLE_DISCOVERY_MAX in BLERelayManager.h (15 fit
    # into one DISCOVERY_RESULTS frame). Applies to every translation unit.
    fh.write("-DBBS_MAX_DISCOVERED=15\n")
    # Power sensor type (static_assert in BLERelayManager.h).
    fh.write("-DBBS_COMPILE_POWER=1\n")
    # Trainer mirror GA from 2.0 (static_assert matches BBS_COMPILE_TRAINER).
    fh.write("-DHW_ENABLE_TRAINER_MIRROR=1\n-DBBS_COMPILE_TRAINER=1\n")
    # Trainer mirror runtime in PSRAM (both variants have it).
    fh.write("-DBBS_TRAINER_PSRAM=1\n")
PY
  # The sketch-folder sdkconfig.h shadow reaches library sources too; "none"
  # when it is missing, so adding or removing it also counts as a change.
  if [[ -f "$ROOT/sdkconfig.h" ]]; then
    cp -f "$ROOT/sdkconfig.h" "$opt_dir/sdkconfig.stamp.new"
  else
    echo none >"$opt_dir/sdkconfig.stamp.new"
  fi
  # arduino-cli does not recompile library objects when build_opt.h or
  # sdkconfig.h change.
  if [[ -f "$opt_dir/build_opt.h" ]] && { ! cmp -s "$opt_dir/build_opt.h.new" "$opt_dir/build_opt.h" ||
      ! cmp -s "$opt_dir/sdkconfig.stamp.new" "$opt_dir/sdkconfig.stamp"; }; then
    echo "    build_opt.h or sdkconfig.h changed: discarding $cache"
    rm -rf "$cache"
    mkdir -p "$cache"
  fi
  mv -f "$opt_dir/build_opt.h.new" "$opt_dir/build_opt.h"
  mv -f "$opt_dir/sdkconfig.stamp.new" "$opt_dir/sdkconfig.stamp"
}

library_args() {
  LIB_ARGS=()
  local name
  for name in "${WORKSPACE_LIBS[@]}"; do
    LIB_ARGS+=(--library "$WORKSPACE/$name")
  done
}

variant_settings() {
  case "$1" in
    touch)
      FQBN="$TOUCH_FQBN"
      BOARD_DIR="$TOUCH_DIR"
      DISPLAY=1
      EXPECT_URL="firmware/homewind-touch/latest.json"
      REJECT_URL="firmware/homewind-basic/latest.json"
      ;;
    basic)
      FQBN="$BASIC_FQBN"
      BOARD_DIR="$BASIC_DIR"
      DISPLAY=0
      EXPECT_URL="firmware/homewind-basic/latest.json"
      REJECT_URL="firmware/homewind-touch/latest.json"
      ;;
    *)
      die "unknown variant: $1"
      ;;
  esac
}

assert_workspace_libs() {
  local log="$1"
  local variant="$2"
  local name
  for name in "${WORKSPACE_LIBS[@]}"; do
    if grep -F "/Arduino/libraries/${name}/" "$log" >/dev/null; then
      die "$variant build compiled the Arduino libraries copy of $name"
    fi
    if [[ "$variant" == "basic" && "$name" == "HomeWindWSAmoled" ]]; then
      continue
    fi
    if ! grep -F "$WORKSPACE/$name/" "$log" >/dev/null; then
      die "$variant build did not compile workspace library $name"
    fi
  done
  assert_ride_control_lib "$log" "$variant"
}

# A link in ~/Documents/Arduino/libraries shows up in the log as its target,
# so check where HomewindRideControl was really taken from. "Not used:" lines
# of a "Multiple libraries were found" block are ignored on purpose.
assert_ride_control_lib() {
  local log="$1"
  local variant="$2"
  local lines count folder
  lines="$(grep -E '^Using library HomewindRideControl ' "$log" || true)"
  count="$(printf '%s' "$lines" | grep -c . || true)"
  [[ "$count" -eq 1 ]] || die "$variant build log has $count 'Using library HomewindRideControl' lines, expected 1"
  folder="${lines#* in folder: }"
  folder="${folder%"${folder##*[![:space:]]}"}"   # arduino-cli appends a space
  folder="${folder% (legacy)}"
  [[ "$folder" == "$RIDE_CONTROL_LIB_DIR" ]] || die "$variant build used HomewindRideControl from $folder, expected $RIDE_CONTROL_LIB_DIR"
  echo "    ${lines%"${lines##*[![:space:]]}"}"
  python3 - "$log" "$RIDE_CONTROL_LIB_DIR" <<'PY' || die "$variant build compiled HomewindRideControl sources from another folder"
import sys
log, ours = sys.argv[1:]
bad = [l for l in open(log, encoding="utf-8", errors="replace")
       if "/homewind-ride-controler-lib/src" in l.replace(ours + "/", "")]
if bad:
    print("error: " + bad[0].strip()[:300], file=sys.stderr)
    sys.exit(1)
PY
}

assert_variant_binary() {
  local bin="$1"
  strings "$bin" | grep -F "$VERSION" >/dev/null || die "binary is missing version $VERSION: $bin"
  strings "$bin" | grep -F "$BUILD_ID" >/dev/null || die "binary is missing build id $BUILD_ID: $bin"
  strings "$bin" | grep -F "$EXPECT_URL" >/dev/null || die "binary is missing $EXPECT_URL: $bin"
  if strings "$bin" | grep -F "$REJECT_URL" >/dev/null; then
    die "binary contains the other variant URL ($REJECT_URL): $bin"
  fi
}

publish_bins() {
  local cache="$1"
  local dest="$2"
  mkdir -p "$dest"
  cp -f "$cache/flash_args" "$dest/flash_args"
  local offset name
  while read -r offset name; do
    [[ "$offset" == 0x* ]] || continue
    [[ -n "$name" ]] || continue
    [[ -f "$cache/$name" ]] || die "missing $cache/$name"
    cp -f "$cache/$name" "$dest/$name"
    echo "  $name"
  done < "$cache/flash_args"
}

build_variant() {
  local variant="$1"
  variant_settings "$variant"
  local cache="$CACHE_ROOT/$variant"
  local opt_dir="$CACHE_ROOT/$variant.opt"
  local published="$ROOT/build/$BOARD_DIR"
  local log="$cache.log"

  if [[ "$CLEAN" -eq 1 ]]; then
    rm -rf "$cache"
  fi
  mkdir -p "$cache"
  write_build_stamp "$cache" "$DISPLAY" "$opt_dir"

  echo
  echo "==> Build $variant  version $VERSION  build $BUILD_ID  display=$DISPLAY  fan_power=$FAN_POWER  trainer=$TRAINER"
  echo "    FQBN: $FQBN"
  echo "    log: $log"
  library_args
  if ! arduino-cli compile \
    --fqbn "$FQBN" \
    --build-path "$cache" \
    --build-property "build.opt.path=$opt_dir/build_opt.h" \
    --verbose \
    --warnings none \
    "${LIB_ARGS[@]}" \
    "$ROOT" >"$log" 2>&1; then
    echo "compile failed. Last lines of $log:" >&2
    tail -n 40 "$log" >&2
    exit 1
  fi
  grep -E "Sketch uses|Global variables" "$log" || true
  grep -F "@$opt_dir/build_opt.h" "$log" >/dev/null || die "compile did not use $opt_dir/build_opt.h"

  [[ -f "$cache/Homewind.ino.bin" ]] || die "compile did not produce $cache/Homewind.ino.bin"
  [[ -f "$cache/flash_args" ]] || die "compile did not produce $cache/flash_args"
  assert_workspace_libs "$log" "$variant"
  assert_variant_binary "$cache/Homewind.ino.bin"

  echo "==> Artifacts -> $published"
  publish_bins "$cache" "$published"
  rm -f "$published"/*.elf "$published"/*.map "$published"/*.merged.bin
}

flash_variant() {
  local variant="$1"
  variant_settings "$variant"
  local published="$ROOT/build/$BOARD_DIR"
  [[ -f "$published/Homewind.ino.bin" ]] || die "no build for $variant. Run: tools/build.sh $variant"
  local port
  port="$(detect_port)"
  echo
  echo "==> Flash $variant on $port"
  arduino-cli upload \
    --port "$port" \
    --fqbn "$FQBN" \
    --input-dir "$published" \
    "$ROOT"
}

write_manifest_variant() {
  local variant="$1"
  local -a args=(--board "$variant")
  echo
  if [[ "$DEPLOY" -eq 1 ]]; then
    echo "==> ESP Web Tools manifest + website deploy ($variant)"
    args+=(--deploy)
  else
    echo "==> ESP Web Tools manifest ($variant)"
  fi
  python3 "$ROOT/tools/update_manifest.py" "${args[@]}"
}

COMMAND="build"
VARIANT=""
PORT=""
DEPLOY=1
CLEAN=0
FLASH_AFTER=0
FAN_POWER=0
TRAINER=0
DYSON=0
FAKE_HR=0
SAVE_STOP=0
DEMO_UI=0
RC_CMD=0

while [[ $# -gt 0 ]]; do
  case "$1" in
    build|flash|ports) COMMAND="$1"; shift ;;
    touch|basic|all) VARIANT="$1"; shift ;;
    --flash) FLASH_AFTER=1; shift ;;
    --port)
      [[ $# -ge 2 ]] || die "--port needs a path"
      PORT="$2"; shift 2 ;;
    --port=*) PORT="${1#*=}"; shift ;;
    --no-deploy) DEPLOY=0; shift ;;
    --clean) CLEAN=1; shift ;;
    --fan-power) FAN_POWER=1; shift ;;
    --trainer) TRAINER=1; shift ;;
    --dyson) DYSON=1; shift ;;
    --fake-hr) FAKE_HR=1; shift ;;
    --demo-ui) DEMO_UI=1; shift ;;
    --rc-cmd) RC_CMD=1; shift ;;
    --save-stop)
      [[ $# -ge 2 && "$2" =~ ^[123]$ ]] || die "--save-stop needs 1, 2 or 3"
      SAVE_STOP="$2"; shift 2 ;;
    -h|--help) usage; exit 0 ;;
    *) die "unknown argument: $1 (try --help)" ;;
  esac
done

if [[ "$COMMAND" == "ports" ]]; then
  list_ports || die "no board port found"
  exit 0
fi

VARIANT="${VARIANT:-all}"
if [[ "$FAN_POWER" -eq 1 && "$COMMAND" != "build" ]]; then
  die "--fan-power only applies to build"
fi
if [[ "$FAN_POWER" -eq 1 && "$DEPLOY" -eq 1 ]]; then
  die "--fan-power is a test build: add --no-deploy"
fi
if [[ "$TRAINER" -eq 1 && "$COMMAND" != "build" ]]; then
  die "--trainer only applies to build"
fi
if [[ "$TRAINER" -eq 1 && "$DEPLOY" -eq 1 ]]; then
  die "--trainer is only a build-id stamp: add --no-deploy (release builds already include the mirror)"
fi
if [[ "$DYSON" -eq 1 && "$COMMAND" != "build" ]]; then
  die "--dyson only applies to build"
fi
if [[ "$DYSON" -eq 1 && "$DEPLOY" -eq 1 ]]; then
  die "--dyson is a test build: add --no-deploy"
fi
if [[ "$FAKE_HR" -eq 1 && ( "$COMMAND" != "build" || "$DEPLOY" -eq 1 ) ]]; then
  die "--fake-hr is a test build: use build with --no-deploy"
fi
if [[ "$SAVE_STOP" -ne 0 && ( "$COMMAND" != "build" || "$DEPLOY" -eq 1 ) ]]; then
  die "--save-stop is a test build: use build with --no-deploy"
fi
if [[ "$DEMO_UI" -eq 1 && ( "$COMMAND" != "build" || "$DEPLOY" -eq 1 || "$VARIANT" != "touch" ) ]]; then
  die "--demo-ui is a test build: use build touch with --no-deploy"
fi
if [[ "$RC_CMD" -eq 1 && ( "$COMMAND" != "build" || "$DEPLOY" -eq 1 ) ]]; then
  die "--rc-cmd is a test build: use build with --no-deploy"
fi
require_tools
read_version
if [[ "$FAN_POWER" -eq 1 ]]; then
  BUILD_ID="$BUILD_ID-fanpower"   # marks the binary; system/info shows only 8 chars
fi
if [[ "$TRAINER" -eq 1 ]]; then
  BUILD_ID="$BUILD_ID-trainer"
fi
if [[ "$DYSON" -eq 1 ]]; then
  BUILD_ID="$BUILD_ID-dyson"
fi
if [[ "$FAKE_HR" -eq 1 ]]; then
  BUILD_ID="$BUILD_ID-fakehr"
fi
if [[ "$DEMO_UI" -eq 1 ]]; then
  BUILD_ID="$BUILD_ID-demoui"
fi
if [[ "$RC_CMD" -eq 1 ]]; then
  BUILD_ID="$BUILD_ID-rccmd"
fi
if [[ "$SAVE_STOP" -ne 0 ]]; then
  BUILD_ID="$BUILD_ID-savestop$SAVE_STOP"
fi
if [[ "$COMMAND" == "flash" || "$FLASH_AFTER" -eq 1 ]]; then
  [[ "$VARIANT" != "all" ]] || die "flashing needs one variant: touch or basic"
fi

variants=()
if [[ "$VARIANT" == "all" ]]; then
  variants=(touch basic)
else
  variant_settings "$VARIANT"
  variants=("$VARIANT")
fi

if [[ "$COMMAND" != "flash" ]]; then
  for variant in "${variants[@]}"; do
    build_variant "$variant"
    write_manifest_variant "$variant"
  done
fi

if [[ "$COMMAND" == "flash" || "$FLASH_AFTER" -eq 1 ]]; then
  flash_variant "$VARIANT"
fi

echo
echo "Done. Version $VERSION, build $BUILD_ID."
