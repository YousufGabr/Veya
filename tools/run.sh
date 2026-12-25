#!/bin/sh
# Runs one test or program of a phase with Qt on PATH. Usage: tools/run.sh <phase> <program> [arguments]
cd "$(dirname "$0")/.." || exit 1
phase=$1; exe=$2; shift 2
mkdir -p "build/$phase/run"
PATH="/c/Qt/6.12.1/msvc2022_64/bin:$PWD/third_party/pdfium/bin:$PATH"; export PATH
root=$PWD; cd "build/$phase/run" && exec "$root/build/$phase/bin/$exe.exe" "$@"
