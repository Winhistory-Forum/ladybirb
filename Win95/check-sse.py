#!/usr/bin/env python3
"""Audit i686-w64-mingw32 PE objects / static archives for SSE/SSE2/AVX/MMX code.

Windows 95 never sets CR4.OSFXSR, so any SSE+ instruction faults (#UD) regardless
of the CPU.  This scans `objdump -d` output for XMM/YMM/ZMM/MMX register use and
for the handful of SSE control instructions that take no vector register.

Usage: check-sse.py LIB_OR_OBJ [LIB_OR_OBJ ...]
Exit status 0 when clean, 1 when any SSE-ish instruction is found.
"""
import collections
import re
import subprocess
import sys

REG = re.compile(r'%(?:xmm|ymm|zmm|mm)[0-9]+')
MNEMONICS = re.compile(
    r'^(?:ldmxcsr|stmxcsr|fxsave|fxrstor|fxsave64|fxrstor64|emms|femms|'
    r'sfence|lfence|mfence|clflush|clflushopt|pause|vzeroupper|vzeroall|'
    r'prefetchnta|prefetcht[012]|prefetchw|movntdq|movntq|movntps|movntpd)$'
)

def scan(path):
    out = subprocess.run(['i686-w64-mingw32-objdump', '-d', path],
                         capture_output=True, text=True).stdout
    cur = None
    hits = collections.Counter()
    total = collections.Counter()
    for line in out.splitlines():
        m = re.match(r'^(\S+?\.(?:o|obj)):\s+file format', line)
        if m:
            cur = m.group(1)
            continue
        if cur is None:
            continue
        parts = line.split('\t')
        if len(parts) < 3 or not parts[0].rstrip().endswith(':'):
            continue
        insn = parts[2].strip()
        if not insn:
            continue
        total[cur] += 1
        mnemonic = insn.split()[0].lower()
        operands = insn[len(mnemonic):]
        if REG.search(operands) or MNEMONICS.match(mnemonic):
            hits[cur] += 1
    return hits, total

status = 0
for path in sys.argv[1:]:
    hits, total = scan(path)
    n = sum(hits.values())
    print(f'{path}: {n} SSE/MMX/AVX instructions in {len(hits)} of {len(total)} objects')
    for f, c in hits.most_common(20):
        print(f'  {c:7d} / {total[f]:7d}  {f}')
    if n:
        status = 1
sys.exit(status)
