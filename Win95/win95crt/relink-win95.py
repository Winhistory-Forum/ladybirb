#!/usr/bin/env python3
"""relink-win95.py - relink Ladybird executables as Windows 95 OSR2 (MSVCRT40) PEs.

Reads the link inputs (objects + LINK_LIBRARIES) for each executable from
/workspace/build-win95/build.ninja, then links them again with:

  - the static GCC runtime (-static -static-libgcc -static-libstdc++)
    so no libgcc_s/libstdc++-6/libwinpthread-1/libssp-0 DLLs are imported
  - /workspace/port/win95crt/libmsvcrt.a (MSVCRT40.DLL import library) and
    libmsvcrtfb.a (MinGW's C99/UCRT fallback objects)
  - the Win95 kernel32/advapi32/crypt32/ole32/avrt/ws2_32 shims
    (win95crt.o win95compat.o win95sync.o win95extra.o wsock32shim.o)
  - everything in a linker --start-group so the runtime archives resolve the
    late libstdc++/libmingwex/libgcc references
  - -lws2_32, -lntdll, -lcrypt32, -lavrt dropped (no such DLLs on Win95);

Usage: relink-win95.py [--out DIR] [--install] [target ...]
       default targets: all 11 executables, out dir: port/win95crt/out
"""
import os
import shutil
import subprocess
import sys

BUILD = '/workspace/build-win95'
CRT = '/workspace/port/win95crt'
NOCMOV = '/workspace/port/nocmov/lib'  # Pentium/i586 (no-CMOV) runtime archives; must precede CRT/GCC dirs
CXX = '/usr/bin/i686-w64-mingw32-g++-posix'
CHECK = '/workspace/port/win95-exports/check_pe.py'

ALL_TARGETS = [
    'js.exe', 'wasm.exe', 'xml.exe', 'dns.exe', 'image.exe',
    'ImageDecoder.exe', 'RequestServer.exe', 'WebContent.exe',
    'WebWorker.exe', 'WebDriver.exe', 'Ladybird.exe',
]

SHIM_OBJS = ['win95crt.o', 'win95compat.o', 'win95sync.o', 'win95extra.o', 'win95direct.o', 'win95wide.o', 'wsock32shim.o']
RUNTIME_ARCHIVES = ['-lmsvcrtfb', '-lstdc++', '-lmingwex', '-lmingw32', '-lgcc', '-lgcc_eh', '-lmsvcrt', '-lpthread']
WIN_SYSTEM_LIBS = ['-lkernel32', '-luser32', '-lgdi32', '-lwinspool', '-lshell32', '-lole32',
                   '-loleaut32', '-luuid', '-lcomdlg32', '-ladvapi32']


def parse_edges():
    edges = {}
    lines = open(os.path.join(BUILD, 'build.ninja')).read().splitlines()
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith('build ') and ': CXX_EXECUTABLE_LINKER__' in line:
            left, rest = line[len('build '):].split(': ', 1)
            parts = rest.split()
            objs = []
            for p in parts[1:]:
                if p in ('|', '||'):
                    break
                objs.append(p)
            edge = {'objs': objs, 'libs': []}
            j = i + 1
            while j < len(lines) and lines[j].startswith('  '):
                if lines[j].startswith('  LINK_LIBRARIES = '):
                    edge['libs'] = lines[j].split(' = ', 1)[1].split()
                j += 1
            edges[left.strip()] = edge
            i = j
        else:
            i += 1
    return edges


def filter_libs(libs):
    drop_exact = {'-lws2_32', '-lntdll', '-lcrypt32', '-lavrt', '-Wl,--start-group', '-Wl,--end-group'}
    drop_suffix = ('libws2_32.a', 'libntdll.a', 'libcrypt32.a', 'libavrt.a')
    out = []
    for tok in libs:
        if tok in drop_exact:
            continue
        if any(tok.endswith(s) for s in drop_suffix):
            continue
        out.append(tok)
    return out


def link(target, edges, outdir, quiet=False):
    edge = edges['bin/' + target]
    out = os.path.join(outdir, target)
    cmd = [CXX, '-fuse-ld=lld', '-static', '-static-libgcc', '-static-libstdc++',
           '-fstack-protector-strong', '-pthread', '-L' + NOCMOV, '-L' + CRT]
    cmd += edge['objs']
    cmd += [os.path.join(CRT, o) for o in SHIM_OBJS]
    cmd += ['-o', out, '-Wl,--start-group']
    cmd += filter_libs(edge['libs'])
    cmd += ['-lksguid']  # static KSDATAFORMAT GUIDs (LibMedia WASAPI objects)
    cmd += RUNTIME_ARCHIVES
    cmd += ['-Wl,--end-group']
    cmd += WIN_SYSTEM_LIBS

    if not quiet:
        print('  ' + ' '.join(cmd[:12]) + ' ...')
    r = subprocess.run(cmd, cwd=BUILD, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout[-4000:])
        sys.stderr.write(r.stderr[-8000:])
        raise SystemExit('link failed for ' + target)
    return out


def main():
    args = sys.argv[1:]
    outdir = os.path.join(CRT, 'out')
    install = False
    targets = []
    while args:
        a = args.pop(0)
        if a == '--out':
            outdir = args.pop(0)
        elif a == '--install':
            install = True
        else:
            targets.append(a)
    if not targets:
        targets = ALL_TARGETS
    os.makedirs(outdir, exist_ok=True)
    edges = parse_edges()

    failed = 0
    for t in targets:
        print('== linking', t)
        try:
            out = link(t, edges, outdir)
        except SystemExit as e:
            print(e)
            failed += 1
            continue
        r = subprocess.run([sys.executable, CHECK, out], capture_output=True, text=True)
        print(r.stdout.strip())
        if 'CLEAN' not in r.stdout:
            failed += 1

    if install and failed == 0:
        for t in targets:
            shutil.copy2(os.path.join(outdir, t), os.path.join(BUILD, 'bin', t))
        print('installed into', os.path.join(BUILD, 'bin'))
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()

