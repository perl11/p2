#!/bin/sh
# make test.xs: builds the XS modules of test/xs (XSTest, MIME::Base64, Digest::MD5) with
# lib/p5/ExtUtils-ParseXS/bin/p2xs into test/xs/blib and runs the test/xs/*.t TAP files with p2,
# in the bytecode VM and the JIT. Skipped without perl (the converter is a perl program) and on
# Windows (p2xs does not build DLLs yet).
cd "$(dirname "$0")/.." || exit 1
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) echo "skip test.xs on Windows"; exit 0;; esac
if ! command -v perl >/dev/null 2>&1; then echo "skip test.xs: no perl"; exit 0; fi
P2=./bin/p2
B=test/xs/blib
rm -rf $B
for d in test/xs/XSTest test/xs/MIME-Base64 test/xs/Digest-MD5; do
  if ! perl lib/p5/ExtUtils-ParseXS/bin/p2xs ${CC:+-cc "$CC"} -o $B $d >/dev/null; then
    echo "not ok - p2xs $d"
    exit 1
  fi
done
fail=0
count=0
for t in test/xs/*.t; do
  for m in -B -J; do
    count=$((count + 1))
    out=$($P2 $m -I$B/lib -I$B/arch $t 2>&1 </dev/null)
    rc=$?
    plan=$(echo "$out" | sed -n 's/^1\.\.\([0-9][0-9]*\).*/\1/p' | head -1)
    ok=$(echo "$out" | grep -c '^ok')
    if [ $rc -ne 0 ] || [ -z "$plan" ] || [ "$ok" != "$plan" ] || echo "$out" | grep -q '^not ok'; then
      echo "not ok - $t ($m) rc=$rc plan=${plan:-none} ok=$ok"
      echo "$out" | grep -v '^ok' | head -10
      fail=$((fail + 1))
    else
      echo "ok - $t ($m)"
    fi
  done
done
rm -rf $B
if [ $fail -ne 0 ]; then echo "test.xs: $fail of $count failed"; exit 1; fi
echo "test.xs: all $count passed"
