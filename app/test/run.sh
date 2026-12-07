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
  printf '%b' "$2" | DESSEN_HINTS=1 DESSEN_FS_ROOT="$WORK/fs" DESSEN_NET_ROOT="$WORK/net" "$RUNNER" "$APP" \
    >"$WORK/out" 2>"$WORK/err"
  CASE=$1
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

run "library loads" "b"
expect "Settings and account"
expect "Ascendance of a Bookworm: Part 1 Volume 1"
expect "On reader"
expect "Preorder"
expect "Héros “Quoted” ’s: Vol/2"

# 6 volumes no longer fit one response: the screen is filled from smaller requests.
BIG_BOOKS=1 run "large library answers" "b"
expect "Ascendance of a Bookworm: Part 2 Volume 1"
expect "Page 1"

run "download direct" "nc"
expect "Downloading"
expect "Saved to /J-Novel Club."
expect_file "J-Novel Club/Héros “Quoted” ’s - Vol_2.epub"

run "not an EPUB is deleted" "nnnnc"
expect "not a valid EPUB and was deleted"
expect_no_file "J-Novel Club/Ascendance of a Bookworm - Part 1 Volume 5.epub"

run "preorder refused" "nnnc"
expect "preorder and cannot be downloaded"

run "open a book saved under the old name" "c"
expect "[launch reader /J-Novel Club/Ascendance of a Bookworm_ Part 1 Volume 1.epub]"

run "next and previous page" "nnnnnnnnppppppppp"
expect "Page 2"
expect "Ascendance of a Bookworm: Part 2 Volume 2"

run "optimizer down falls back to J-Novel Club" "nc" optimizer
expect "straight from J-Novel Club"
expect_file "J-Novel Club/Héros “Quoted” ’s - Vol_2.epub"

SETUP='rm "$WORK/fs/app/config.json"' run "sign in on the reader" "pcceve@example.com\nsecret\nb"
expect "Sign in first"
expect "Signed in as eve@example.com"
grep -q '"email":"eve@example.com","password":"secret"' "$WORK/fs/app/config.json" || { echo "FAIL [$CASE] config.json not saved"; fails=$((fails + 1)); }
grep -q '"id":"tok123"' "$WORK/fs/app/token.json" || { echo "FAIL [$CASE] token.json not saved"; fails=$((fails + 1)); }

# An expired token (410) must trigger a new sign-in; here that sign-in is refused, which shows it ran.
SETUP='echo "{\"id\":\"old\"}" > "$WORK/fs/app/token.json"; echo 410 > "$WORK/net/labs.j-novel.club/app/v2/me/library?format=json&skip=0&limit=6.status"; echo 401 > "$WORK/net/labs.j-novel.club/app/v2/auth/login?format=json.status"' run "expired token signs in again" "b"
expect "J-Novel Club rejected this email and password."

SETUP='echo 401 > "$WORK/net/labs.j-novel.club/app/v2/auth/login?format=json.status"' run "rejected sign-in" "b"
expect "J-Novel Club rejected this email and password."

run "optimizer switch" "pcncb" optimizer
expect "Downloads now come straight from J-Novel Club."
grep -q '"use_server":"off","api_base":"https://labs.j-novel.club","server_key":""' "$WORK/fs/app/config.json" ||
  { echo "FAIL [$CASE] optimizer not switched off in config.json"; fails=$((fails + 1)); }

SETUP='f="$WORK/net/opt.test/app/v2/me/library/volume/vol01?format=json"; mkdir -p "${f%/*}"; echo "{\"error\":\"wrong or missing optimizer password\"}" > "$f"; echo 401 > "$f.status"' run "optimizer password refused" "nc" optimizer
expect "The optimizer rejected its password."
expect_no_file "J-Novel Club/Héros “Quoted” ’s - Vol_2.epub"

SETUP='rm -r "$WORK/fs/J-Novel Club"' run "no J-Novel Club folder" "c"
expect "the top of the card"
expect_file "Ascendance of a Bookworm - Part 1 Volume 1.epub"

if [ "$fails" -eq 0 ]; then echo "all app tests passed"; else echo "$fails failure(s)"; exit 1; fi
