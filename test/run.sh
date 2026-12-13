#!/bin/sh
# Host-side integration test: run mk7d --mock against a throw-away root.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(dirname "$HERE")
PORT=${PORT:-15500}
TMP=${TMPDIR:-/tmp}/mk7oss-test
DATA="$TMP/root"

rm -rf "$TMP"
mkdir -p "$DATA/etc/config" "$DATA/etc/pineapple/campaigns" "$DATA/var/run" \
         "$DATA/var/log" "$DATA/root/handshakes" "$DATA/pineapple/ui/modules"

cp "$HERE/root/etc/config/system" "$DATA/etc/config/system"
cp "$HERE/root/etc/config/pineap" "$DATA/etc/config/pineap"
cp "$HERE/root/etc/config/wireless" "$DATA/etc/config/wireless"

printf '2.1.3\nStable\n' > "$DATA/etc/pineapple/version"
printf '<h2>WiFi Pineapple 2.1.3</h2>\n' > "$DATA/etc/pineapple/changelog"
printf '000000\tXEROX CORPORATION\n' > "$DATA/etc/pineapple/ouis"
printf '#!/bin/sh\necho reboot\n' > "$DATA/etc/pineapple/button_script"
touch "$DATA/etc/pineapple/setup_required"   # exercise setupRequired=true first

"$ROOT/build/mk7d" --mock --root "$DATA" --port "$PORT" --ui "$ROOT/ui" \
    > "$TMP/mk7d.log" 2>&1 &
PID=$!
cleanup() {
    kill "$PID" 2>/dev/null || true
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        kill -0 "$PID" 2>/dev/null || break
        sleep 0.2
    done
    kill -9 "$PID" 2>/dev/null || true
}
trap cleanup EXIT INT TERM
sleep 0.7
if ! kill -0 "$PID" 2>/dev/null; then
    echo "server failed to start:" >&2
    tail -5 "$TMP/mk7d.log" >&2
    exit 1
fi

python3 -u "$HERE/api_test.py" --base "http://127.0.0.1:$PORT" --root "$DATA"
RC=$?
cleanup
if [ $RC -ne 0 ]; then
    echo "--- server log ---"
    tail -50 "$TMP/mk7d.log"
fi
exit $RC
