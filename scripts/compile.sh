#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 1 || $# -gt 2 ]]; then
  echo "usage: $0 <file.jule> [output]" >&2
  exit 2
fi

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SOURCE="$1"
OUT="${2:-a.out}"
TMPDIR="$(mktemp -d)"
trap 'rm -rf "${TMPDIR}"' EXIT
mkdir -p "$(dirname "${OUT}")"

"${ROOT}/scripts/jlc.sh" --emit-llvm -o "${TMPDIR}/module.ll" "${SOURCE}"
clang "${TMPDIR}/module.ll" -o "${OUT}"
