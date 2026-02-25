#!/usr/bin/env bash
# Starts a local cluster of dos-node processes; Ctrl-C stops it.
set -euo pipefail

cd "$(dirname "$0")/.."
NODES=${NODES:-5}
BASE_PORT=${BASE_PORT:-7001}
BIN=${BIN:-build/src/dos-node}
DATA=${DATA:-data}

[[ -x $BIN ]] || { echo "build first: make build" >&2; exit 1; }

peers=""
for ((i = 1; i <= NODES; i++)); do
    peers+="node$i=127.0.0.1:$((BASE_PORT + i - 1)),"
done
peers=${peers%,}

pids=()
trap 'kill "${pids[@]}" 2>/dev/null || true; wait' EXIT
trap 'exit 0' INT TERM

mkdir -p "$DATA"
for ((i = 1; i <= NODES; i++)); do
    "$BIN" --node-id="node$i" --listen="127.0.0.1:$((BASE_PORT + i - 1))" \
        --data-dir="$DATA/node$i" --peers="$peers" >"$DATA/node$i.log" 2>&1 &
    pids+=($!)
    echo "node$i pid $! port $((BASE_PORT + i - 1)) log $DATA/node$i.log"
done

echo "cluster is up; try: build/tools/dosctl --servers=127.0.0.1:$BASE_PORT status"
wait
