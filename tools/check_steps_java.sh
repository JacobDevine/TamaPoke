#!/usr/bin/env bash
# The phone's step-reading rules (android/.../StepMath.java), with plain javac:
# the Android app has no unit-test harness, and these rules credited one S24 a
# whole 12-day step count as a single day's walk. Skipped without a JDK.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
if ! command -v javac >/dev/null || ! command -v java >/dev/null; then
  echo "SKIP check_steps_java: no JDK"
  exit 0
fi
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
javac -d "$OUT" "$ROOT/android/app/src/main/java/org/tamapoke/app/StepMath.java" \
  "$ROOT/tools/java/StepMathCheck.java"
java -cp "$OUT" org.tamapoke.app.StepMathCheck
