#!/usr/bin/env bash
set -euo pipefail

bin="${1:-./example.obfuscated}"

if [[ ! -x "$bin" ]]; then
  echo "missing executable: $bin" >&2
  exit 99
fi

valid_status=0
valid_output="$("$bin" MOTION-A7F09C3D)" || valid_status=$?
if [[ "$valid_status" -ne 0 ]]; then
  echo "valid license exited with status $valid_status: $valid_output" >&2
  exit 1
fi
if [[ "$valid_output" != "Access granted." ]]; then
  echo "valid license was rejected: $valid_output" >&2
  exit 1
fi

invalid_output="$("$bin" MOTION-DEADBEEF 2>/dev/null || true)"
if [[ "$invalid_output" != "Access denied." ]]; then
  echo "invalid license was accepted or returned wrong text: $invalid_output" >&2
  exit 1
fi

bad_format_output="$("$bin" nope 2>/dev/null || true)"
if [[ "$bad_format_output" != "Access denied." ]]; then
  echo "bad format returned wrong text: $bad_format_output" >&2
  exit 1
fi

if [[ "$bin" == *dist/* ]]; then
  leaked_strings="$(strings -a "$bin" | grep -E 'MOTION-|Access granted\\.|Access denied\\.' || true)"
  if [[ -n "$leaked_strings" ]]; then
    echo "challenge binary leaks obvious strings:" >&2
    echo "$leaked_strings" >&2
    exit 1
  fi

  if ! grep -aob 'MGIF' "$bin" >/dev/null; then
    echo "challenge binary does not contain GIF-like blob marker" >&2
    exit 1
  fi
fi
