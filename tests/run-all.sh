#!/bin/sh
# SPDX-License-Identifier: LGPL-3.0-or-later
# Run every check. One PASS/FAIL line per check; exits non-zero if any fails.
cd "$(dirname "$0")/.." || exit 2
LOG=build/run-all.log
mkdir -p build out
: > "$LOG"
failed=0

report() {   # report OK NAME DETAIL
    if [ "$1" = 0 ]; then echo "PASS $2: $3"; else echo "FAIL $2: $3 (see $LOG)"; failed=1; fi
}

# 1. Build, size, position-independent relocation stub
./build.sh >> "$LOG" 2>&1
rc=$?
python3 tests/check-loader.py > build/check-loader.txt 2>&1
cat build/check-loader.txt >> "$LOG"
if [ $rc = 0 ] && grep -q '^PASS size' build/check-loader.txt && \
   grep -q '^PASS pic' build/check-loader.txt; then r=0; else r=1; fi
report $r "1 build" "$(grep -E '^(PASS|FAIL) (size|pic)' build/check-loader.txt |
    sed 's/^[A-Z]* //' | tr '\n' ';' | sed 's/;$//')"
[ $rc = 0 ] || { echo "build failed, stopping"; tail -20 "$LOG"; exit 1; }

# 2. Navigation cases
out=$(host/build/nav tests/nav-cases.txt 2>&1); r=$?
echo "$out" >> "$LOG"
report $r "2 nav" "$(echo "$out" | tail -1)"

# 3. Rendered screens vs golden
out=$( (host/build/screens && python3 tests/compare.py) 2>&1); r=$?
echo "$out" >> "$LOG"
report $r "3 screens" "$(echo "$out" | tail -1)"

# 4. Patched OS images
out=$(python3 tests/check-os.py 2>&1); r=$?
echo "$out" >> "$LOG"
if python3 tools/make-os.py build/os-2.20-cu-876.bin build/refused.bin >> "$LOG" 2>&1; then
    r=1; echo "make-os accepted an already patched image" >> "$LOG"
fi
rm -f build/refused.bin
report $r "4 make-os" "$(echo "$out" | sed 's/^[A-Z]* //' | cut -d: -f1 | tr '\n' ',' |
    sed 's/,$//') checked; patched image refused"
echo "$out" | sed 's/^/    /'

# 5. Static review of the loader disassembly
if grep -q '^PASS oscall' build/check-loader.txt && grep -q '^PASS sig' build/check-loader.txt &&
   grep -q '^PASS exam' build/check-loader.txt
then r=0; else r=1; fi
report $r "5 static" "$(grep -E '^(PASS|FAIL) (oscall|vbr|sig|exam)' build/check-loader.txt |
    sed 's/^[A-Z]* //' | tr '\n' ';' | sed 's/;$//')"

# 6. Launch logic on the host
out=$(host/build/launch 2>&1); r=$?
echo "$out" >> "$LOG"
report $r "6 launch" "$(echo "$out" | tail -1)"

# 7. Exam Mode: the patched blobs run in both modes in tests/sh4.py
out=$(python3 tests/check-exam.py 2>&1); r=$?
echo "$out" >> "$LOG"
report $r "7 exam" "$(echo "$out" | grep '^diff' | sed 's/:.*//' | tr '\n' ',' | sed 's/,$//') random logs; \
$(echo "$out" | grep -c 'key ') hook-site runs vs stock; $(echo "$out" | tail -1)"

# 8. OS hooks: the patched images' power-off and start hooks run in tests/sh4.py
out=$(python3 tests/check-hooks.py 2>&1); r=$?
echo "$out" >> "$LOG"
report $r "8 hooks" "$(echo "$out" | grep -c '^table ') tables; $(echo "$out" | grep -c '^stock ') \
ways to the stock off; $(echo "$out" | grep -c '^hook ') hooked offs; \
$(echo "$out" | grep -c '^start ') start runs; \
$(echo "$out" | grep -c '^site ') OS call sites; $(echo "$out" | tail -1)"

exit $failed
