#!/usr/bin/env bash
#
# Download and decompress a NASDAQ TotalView-ITCH 5.0 sample day into data/.
#
# Usage:
#   scripts/fetch_itch.sh                 # default day (12302019, smallest file)
#   scripts/fetch_itch.sh 01302019        # a specific day (MMDDYYYY)
#   scripts/fetch_itch.sh --list          # list days available on the server
#   scripts/fetch_itch.sh 01302019 --keep-gz=no --dir /mnt/big
#
# Steps (each is skipped if already done, so re-running is safe):
#   1. check free disk space
#   2. download <DATE>.NASDAQ_ITCH50.gz (resumable) and verify its size
#   3. decompress to <DATE>.NASDAQ_ITCH50 (also verifies the gzip CRC)
#   4. write <DATE>.NASDAQ_ITCH50.sha256 for the decompressed file

set -euo pipefail

BASE_URL="https://emi.nasdaq.com/ITCH/Nasdaq%20ITCH"
DEFAULT_DATE="12302019"
EXPANSION_FACTOR=3          # decompressed size is roughly 2-3x the .gz

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
DATA_DIR="$(cd "$SCRIPT_DIR/.." && pwd)/data"
DATE=""
KEEP_GZ="yes"

die()  { echo "error: $*" >&2; exit 1; }
info() { echo "==> $*"; }

usage() {
    sed -n '3,15p' "$0" | sed 's/^# \{0,1\}//'
    exit "${1:-0}"
}

human() {
    awk -v b="$1" 'BEGIN { split("B KB MB GB TB", u); i = 1
        while (b >= 1024 && i < 5) { b /= 1024; i++ }
        printf "%.1f %s", b, u[i] }'
}

list_remote() {
    curl -fsS "$BASE_URL/" \
        | grep -oE '[0-9]+ <A HREF="[^"]+[0-9]{8}\.NASDAQ_ITCH50\.gz"' \
        | sed -E 's/^([0-9]+) .*\/([0-9]{8})\.NASDAQ_ITCH50\.gz"$/\2 \1/' \
        | while read -r d size; do printf '  %s  %10s\n' "$d" "$(human "$size")"; done
}

remote_size() {
    # Print Content-Length only for a 200 response (a 404 page has a length too).
    curl -sI "$1" | tr -d '\r' | awk '
        NR == 1 { ok = ($2 == 200) }
        tolower($1) == "content-length:" { len = $2 }
        END { if (ok && len) print len }'
}

local_size() {
    if [[ -f "$1" ]]; then wc -c < "$1" | tr -d ' '; else echo 0; fi
}

free_bytes() {
    df -Pk "$1" | awk 'NR == 2 { print $4 * 1024 }'
}

# ---- arguments --------------------------------------------------------------

while [[ $# -gt 0 ]]; do
    case "$1" in
        -h|--help)    usage 0 ;;
        --list)       info "Available days on $BASE_URL:"; list_remote; exit 0 ;;
        --dir)        shift; [[ $# -gt 0 ]] || die "--dir needs a path"; DATA_DIR="$1" ;;
        --dir=*)      DATA_DIR="${1#*=}" ;;
        --keep-gz=*)  KEEP_GZ="${1#*=}" ;;
        [0-9]*)       DATE="$1" ;;
        *)            echo "unknown argument: $1" >&2; usage 1 ;;
    esac
    shift
done

DATE="${DATE:-$DEFAULT_DATE}"
[[ "$DATE" =~ ^[0-9]{8}$ ]] || die "date must be MMDDYYYY, got '$DATE'"
[[ "$KEEP_GZ" == "yes" || "$KEEP_GZ" == "no" ]] || die "--keep-gz must be yes or no"

command -v curl >/dev/null || die "curl not installed (sudo apt install -y curl)"

if command -v pigz >/dev/null; then
    GUNZIP=(pigz -dc)
else
    GUNZIP=(gzip -dc)
    echo "note: install pigz for faster decompression (sudo apt install -y pigz)"
fi

if command -v sha256sum >/dev/null; then
    SHA256=(sha256sum)
else
    SHA256=(shasum -a 256)
fi

mkdir -p "$DATA_DIR"

NAME="$DATE.NASDAQ_ITCH50"
URL="$BASE_URL/$NAME.gz"
GZ="$DATA_DIR/$NAME.gz"
RAW="$DATA_DIR/$NAME"
SUM="$DATA_DIR/$NAME.sha256"

info "Day:       $DATE"
info "Directory: $DATA_DIR"

# ---- 1. sizes and disk space ------------------------------------------------

if [[ -s "$RAW" && -s "$SUM" ]]; then
    info "Already prepared: $RAW"
    cat "$SUM"
    exit 0
fi

REMOTE_SIZE="$(remote_size "$URL" || true)"
[[ -n "$REMOTE_SIZE" ]] || die "file not found on server: $URL (try --list)"
info "Compressed size: $(human "$REMOTE_SIZE")"

HAVE_GZ="$(local_size "$GZ")"
HAVE_PART="$(local_size "$GZ.part")"
NEED=$(( REMOTE_SIZE - HAVE_GZ - HAVE_PART ))
(( NEED < 0 )) && NEED=0
[[ -s "$RAW" ]] || NEED=$(( NEED + REMOTE_SIZE * EXPANSION_FACTOR ))
FREE="$(free_bytes "$DATA_DIR")"

info "Free space: $(human "$FREE"), estimated need: $(human "$NEED")"
(( FREE > NEED )) || die "not enough disk space in $DATA_DIR (grow the disk or use --dir)"

# ---- 2. download ------------------------------------------------------------

if [[ "$HAVE_GZ" == "$REMOTE_SIZE" ]]; then
    info "Already downloaded: $GZ"
elif [[ -s "$RAW" ]]; then
    info "Decompressed file exists, skipping download"
else
    [[ -f "$GZ" ]] && mv "$GZ" "$GZ.part"     # size mismatch: treat as partial
    info "Downloading $URL"
    curl -fL --retry 5 --retry-delay 5 -C - -o "$GZ.part" "$URL"
    GOT="$(local_size "$GZ.part")"
    [[ "$GOT" == "$REMOTE_SIZE" ]] || die "size mismatch: got $GOT, expected $REMOTE_SIZE (re-run to resume)"
    mv "$GZ.part" "$GZ"
    info "Download complete"
fi

# ---- 3. decompress ----------------------------------------------------------

if [[ -s "$RAW" ]]; then
    info "Already decompressed: $RAW"
else
    info "Decompressing (this takes a few minutes)"
    "${GUNZIP[@]}" "$GZ" > "$RAW.part" || { rm -f "$RAW.part"; die "decompression failed: $GZ is corrupt; delete it and re-run"; }
    mv "$RAW.part" "$RAW"
    info "Decompressed: $(human "$(local_size "$RAW")")"
fi

if [[ "$KEEP_GZ" == "no" && -f "$GZ" ]]; then
    rm -f "$GZ"
    info "Removed $GZ"
fi

# ---- 4. checksum ------------------------------------------------------------

info "Computing SHA-256 of the decompressed file"
( cd "$DATA_DIR" && "${SHA256[@]}" "$NAME" ) > "$SUM"

info "Done"
echo "  file:    $RAW"
echo "  size:    $(local_size "$RAW") bytes"
echo "  sha256:  $(cut -d' ' -f1 "$SUM")"
