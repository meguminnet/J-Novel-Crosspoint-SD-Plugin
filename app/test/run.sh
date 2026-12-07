#!/usr/bin/env bash
# Drives ../../app.bin in dessen's desktop runner against a fake J-Novel Club.
# usage: test/run.sh <dessen checkout with build/dessen built>
set -u
DESSEN=${1:?dessen checkout}
HERE=$(cd "$(dirname "$0")" && pwd)
APP="$HERE/../../app.bin"
RUNNER="$DESSEN/build/dessen"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
fails=0

# run <name> <keys> [optimizer]: fresh card and server, then feed keys to the app.
run() {
  rm -rf "$WORK/net" "$WORK/fs"
  python3 -I "$HERE/fixtures.py" "$WORK/net" "$WORK/fs" ${3:+optimizer}
  [ -n "${SETUP:-}" ] && eval "$SETUP"
  again "$2"
  CASE=$1
}
# again <keys>: run the app once more on the same card and server.
again() {
  printf '%b' "$1" | DESSEN_HINTS=1 DESSEN_FS_ROOT="$WORK/fs" DESSEN_NET_ROOT="$WORK/net" "$RUNNER" "$APP" \
    >"$WORK/out" 2>"$WORK/err"
}
expect() {  # expect <text the screen trace must contain>
  if ! grep -qF -- "$1" "$WORK/out"; then echo "FAIL [$CASE] screen lacks: $1"; fails=$((fails + 1)); fi
}
expect_file() {
  if [ ! -f "$WORK/fs/$1" ]; then echo "FAIL [$CASE] missing file: $1"; fails=$((fails + 1)); fi
}
expect_no_file() {
  if [ -e "$WORK/fs/$1" ]; then echo "FAIL [$CASE] unexpected file: $1"; fails=$((fails + 1)); fi
}

LIB="$WORK/net/labs.j-novel.club/app/v2/me/library?include=serie&format=json"

# The app opens on the series list (Part 1 is selected); Confirm opens a series.
run "library is read and sorted by series" "b"
expect "25 volumes in 6 series."
expect "Refresh library (updated today)"
expect "Page 1/2"
expect "Ascendance of a Bookworm: Part 1"
expect "4 volumes"
expect_file "app/library.idx"
grep "Ascendance of a Bookworm: Part [0-9]$" "$WORK/out" | tail -5 | grep -o "Part [0-9]" | tr '\n' ' ' |
  grep -q "Part 1 Part 2 Part 3 Part 4 Part 5" || { echo "FAIL [$CASE] series not in A-Z order"; fails=$((fails + 1)); }

run "series list pages" "nnnnnb"
expect "Page 2/2"
expect "Héros “Quoted”"
expect "1 volume"

run "volumes of a series, in order" "c"
expect "Ascendance of a Bookworm: Part 1 Volume 1"
expect "On reader"
expect "Preorder"
grep "Part 1 Volume [0-9]" "$WORK/out" | tail -4 | grep -o "Volume [0-9]" | tr '\n' ' ' |
  grep -q "Volume 1 Volume 3 Volume 4 Volume 5" || { echo "FAIL [$CASE] volumes not in number order"; fails=$((fails + 1)); }

run "back returns to the series list" "cb"
expect "Ascendance of a Bookworm: Part 5"

run "second start uses the cache" "b"
rm -r "$WORK/net/labs.j-novel.club/app/v2/me"
again "b"
expect "Ascendance of a Bookworm: Part 1"
grep -q "Reading your library" "$WORK/out" && { echo "FAIL [$CASE] library read again"; fails=$((fails + 1)); }

run "new purchases are found on start" "b"
JNC_BOOKS=26 python3 -I "$HERE/fixtures.py" "$WORK/net" "$WORK/fs.new"
again "b"
expect "Checking for new purchases"
expect "26 volumes in 7 series."

run "no new purchases" "b"
again "b"
expect "Checking for new purchases"
awk '/^refresh/{last=f; f=""; next} {f=f $0 "\n"} END{printf "%s", last}' "$WORK/out" | grep -q "Checking for new" &&
  { echo "FAIL [$CASE] check message left on screen"; fails=$((fails + 1)); }
grep -q "Reading your library" "$WORK/out" && { echo "FAIL [$CASE] library read again"; fails=$((fails + 1)); }

run "refresh reads the library again" "b"
again "pcb"
expect "Reading your library"
expect "25 volumes in 6 series."
expect_file "app/lib-a00.dat"
expect_no_file "app/lib-b00.dat"

# A refresh that fails half way keeps the old list.
run "failed refresh keeps the cache" "b"
echo 500 > "$LIB&skip=8&limit=8.status"
again "pcb"
expect "Ascendance of a Bookworm: Part 1"
expect_file "app/lib-b00.dat"
expect_no_file "app/lib-a00.dat"

# 6 volumes no longer fit one response: smaller requests are used.
BIG_BOOKS=1 run "large library answers" "b"
expect "25 volumes in 6 series."

JNC_BOOKS=425 run "big library" "b"
expect "425 volumes in 46 series."
expect "Page 1/10"
again "nnnnnnnnnnc"
expect "Big Series 05 Volume 1"
grep "Big Series 05 Volume" "$WORK/out" | tail -5 | grep -o "Volume [0-9]*" | tr '\n' ' ' |
  grep -q "Volume 1 Volume 2 Volume 3 Volume 4 Volume 5" || { echo "FAIL [$CASE] big series out of order"; fails=$((fails + 1)); }

run "download direct" "nnnnncc"
expect "Downloading"
expect "Saved to /J-Novel Club."
expect_file "J-Novel Club/Héros “Quoted” ’s - Vol_2.epub"

run "not an EPUB is deleted" "cnnnc"
expect "not a valid EPUB and was deleted"
expect_no_file "J-Novel Club/Ascendance of a Bookworm - Part 1 Volume 5.epub"

run "preorder refused" "cnnc"
expect "preorder and cannot be downloaded"

run "open a book saved under the old name" "cc"
expect "[launch reader /J-Novel Club/Ascendance of a Bookworm_ Part 1 Volume 1.epub]"

run "optimizer down falls back to J-Novel Club" "nnnnncc" optimizer
expect "straight from J-Novel Club"
expect_file "J-Novel Club/Héros “Quoted” ’s - Vol_2.epub"

SETUP='rm "$WORK/fs/app/config.json"' run "sign in on the reader" "cceve@example.com\nsecret\nb"
expect "Sign in first"
expect "25 volumes in 6 series."
grep -q '"email":"eve@example.com","password":"secret"' "$WORK/fs/app/config.json" || { echo "FAIL [$CASE] config.json not saved"; fails=$((fails + 1)); }
grep -q '"id":"tok123"' "$WORK/fs/app/token.json" || { echo "FAIL [$CASE] token.json not saved"; fails=$((fails + 1)); }

# An expired token (410) must trigger a new sign-in; here that sign-in is refused, which shows it ran.
SETUP='echo "{\"id\":\"old\"}" > "$WORK/fs/app/token.json"; echo 410 > "$LIB&skip=0&limit=8.status"; echo 401 > "$WORK/net/labs.j-novel.club/app/v2/auth/login?format=json.status"' run "expired token signs in again" "b"
expect "J-Novel Club rejected this email and password."

SETUP='echo 401 > "$WORK/net/labs.j-novel.club/app/v2/auth/login?format=json.status"' run "rejected sign-in" "b"
expect "J-Novel Club rejected this email and password."
expect_no_file "app/library.idx"

run "optimizer switch" "ppcncb" optimizer
expect "Downloads now come straight from J-Novel Club."
grep -q '"use_server":"off","api_base":"https://labs.j-novel.club","server_key":""' "$WORK/fs/app/config.json" ||
  { echo "FAIL [$CASE] optimizer not switched off in config.json"; fails=$((fails + 1)); }

SETUP='f="$WORK/net/opt.test/app/v2/me/library/volume/vol01?format=json"; mkdir -p "${f%/*}"; echo "{\"error\":\"wrong or missing optimizer password\"}" > "$f"; echo 401 > "$f.status"' run "optimizer password refused" "nnnnncc" optimizer
expect "The optimizer rejected its password."
expect_no_file "J-Novel Club/Héros “Quoted” ’s - Vol_2.epub"

SETUP='rm -r "$WORK/fs/J-Novel Club"' run "no J-Novel Club folder" "cc"
expect "the top of the card"
expect_file "Ascendance of a Bookworm - Part 1 Volume 1.epub"

if [ "$fails" -eq 0 ]; then echo "all app tests passed"; else echo "$fails failure(s)"; exit 1; fi
