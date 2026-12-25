#!/bin/sh
# Runs ctest for an already built phase, without cmd.exe, so that patterns such as "a|b" work.
# Usage: tools/test.sh <phase> [ctest arguments]. Failed checks are listed at the end.
cd "$(dirname "$0")/.." || exit 1
phase=$1; shift
ctest=$(ls -d "/c/Program Files"*"/Microsoft Visual Studio/2022/"*/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/ctest.exe | head -1)
PATH="/c/Qt/6.12.1/msvc2022_64/bin:$PWD/third_party/pdfium/bin:$PATH"; export PATH
"$ctest" --test-dir "build/$phase" "$@" 2>&1 | grep -E "Failed|Skipped|tests passed|Total Test|No tests" 
grep -hE "^FAIL!|^   Actual|^   Expected|failure location" "build/$phase/Testing/Temporary/LastTest.log" | cut -c1-250 | head -${WB_LINES:-40}
