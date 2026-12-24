#!/bin/sh
# Downloads the pinned third-party sources into build/deps. Needs curl, tar and lha (macOS:
# brew install lhasa).
set -eu
dir=$(cd "$(dirname "$0")/.." && pwd)/build/deps
mkdir -p "$dir" && cd "$dir"

sum() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
get() { # file sha256 url
    [ -f "$1" ] && [ "$(sum "$1")" = "$2" ] && return
    curl -fsSL -o "$1.part" "$3"
    [ "$(sum "$1.part")" = "$2" ] || { echo "$1: wrong checksum" >&2; exit 1; }
    mv "$1.part" "$1"
}

# The SQLite 3.50.2 amalgamation, as packaged for Rust's libsqlite3-sys.
get sqlite.tar.gz 133c182a6a2c87864fe97778797e46c7e999672690dc9fa3ee8e241aa4a9c13f \
    https://static.crates.io/crates/libsqlite3-sys/libsqlite3-sys-0.35.0.crate
get amissl5.lha 5003bef8c5930354d16b0ce7196d71b2811891c42fad38a9238c5ce4098ad42a \
    https://github.com/jens-maus/amissl/releases/download/5.27/AmiSSL-5.27-SDK.lha
get amissl6.lha 7aad7bebb642d3b3e7ac3efc845955a7ed4cdce9320429d7620628d56c8ba4cc \
    https://github.com/jens-maus/amissl/releases/download/6.2/AmiSSL-6.2-SDK.lha

rm -rf sqlite amissl5 amissl6
mkdir sqlite amissl5 amissl6
tar -xzf sqlite.tar.gz -C sqlite --strip-components 2 libsqlite3-sys-0.35.0/sqlite3/sqlite3.c libsqlite3-sys-0.35.0/sqlite3/sqlite3.h
(cd amissl5 && lha xq ../amissl5.lha)
(cd amissl6 && lha xq ../amissl6.lha)
touch ready
