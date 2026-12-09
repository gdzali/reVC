#!/bin/sh
# Map a "main+N" offset from revc.log to a source line.
# usage: utils/ps5/addr2line.sh <offset> [build-ps5/src/reVC.elf]
set -e
off=$1; elf=${2:-build-ps5/src/reVC.elf}
[ -n "$off" ] || { echo "usage: $0 <offset from main, e.g. +12345> [elf]"; exit 1; }
main=$(llvm-nm "$elf" 2>/dev/null | awk '$3=="main"{print $1}')
[ -n "$main" ] || main=$(nm "$elf" | awk '$3=="main"{print $1}')
addr=$(printf '0x%x' $(( 0x$main + ${off#+} )))
LLVM=${LLVM_CONFIG:+$($LLVM_CONFIG --bindir)/}
${LLVM}llvm-addr2line -f -C -e "$elf" "$addr" 2>/dev/null || addr2line -f -C -e "$elf" "$addr"
