#!/usr/bin/env python3
"""build-dll-win95.py - link the Windows 95 Ladybird as a small launcher LADYBIRD.EXE + shared LADYBIRD.DLL.

Why: on Windows 95 the loader charges an executable's image pages to every process that maps it
(~50 MB of commit per LADYBIRD.EXE process for the 144 MB multicall exe, 4 processes at
about:blank), while a DLL's image pages are charged once system-wide (see port/DLLPROBE-win95.md).

What is built (same object set as the multicall exe, see build-multicall-win95.py):
  * LADYBIRD.DLL - the browser UI + WebContent + RequestServer + ImageDecoder + WebWorker, with
    the multicall dispatcher (UI/Win32/Win95Multicall.cpp) exported as `win95_ladybird_main`
    (compiled with -DWIN95_LADYBIRD_DLL so the symbol gets __declspec(dllexport));
  * LADYBIRD.EXE - UI/Win32/Win95Loader.c, a ~40 KB C launcher (built with the small-probe
    recipe: -Os, msvcrt40 import lib, 0 CMOV) that LoadLibraryA()s LADYBIRD.DLL from its own
    directory and calls win95_ladybird_main(argc, argv).

Usage: build-dll-win95.py [--out DIR] [--no-strip] [--no-check] [--skip-dll] [--skip-exe]
"""
import importlib.util
import json
import os
import shlex
import subprocess
import sys

BUILD = '/workspace/build-win95'
CRT = '/workspace/port/win95crt'
NOCMOV = '/workspace/port/nocmov/lib'  # Pentium/i586 (no-CMOV) runtime archives; must precede CRT/GCC dirs
SRC = '/workspace/src/ladybird-prerust'
OBJCOPY = '/usr/bin/i686-w64-mingw32-objcopy'
STRIP = '/usr/bin/i686-w64-mingw32-strip'
CXX = '/usr/bin/i686-w64-mingw32-g++-posix'
CC = '/usr/bin/i686-w64-mingw32-gcc'
CHECK = '/workspace/port/win95-exports/check_pe.py'

# The ladybird_main symbol shared by all five entry-point objects.
OLD_MAIN = '__Z13ladybird_mainN4Main9ArgumentsE'

# (role entry point, object built from that role's main.cpp, symbol it is renamed to)
ROLES = [
    ('ui', 'UI/Win32/CMakeFiles/ladybird.dir/main.cpp.obj'),
    ('webcontent', 'Services/WebContent/CMakeFiles/WebContent.dir/main.cpp.obj'),
    ('requestserver', 'Services/RequestServer/CMakeFiles/RequestServer.dir/main.cpp.obj'),
    ('imagedecoder', 'Services/ImageDecoder/CMakeFiles/ImageDecoder.dir/main.cpp.obj'),
    ('webworker', 'Services/WebWorker/CMakeFiles/WebWorker.dir/main.cpp.obj'),
]


def new_main_symbol(role):
    name = 'ladybird_main_' + role
    return '__Z%d%sN4Main9ArgumentsE' % (len(name), name)


def load_relink_module():
    spec = importlib.util.spec_from_file_location('relink_win95', os.path.join(CRT, 'relink-win95.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def compile_dispatcher(workdir):
    """Compile UI/Win32/Win95Multicall.cpp with main.cpp's flags + -DWIN95_LADYBIRD_DLL."""
    out = os.path.join(workdir, 'Win95Multicall.dll.obj')
    source = os.path.join(SRC, 'UI/Win32/Win95Multicall.cpp')
    commands = json.load(open(os.path.join(BUILD, 'compile_commands.json')))
    for entry in commands:
        if entry['file'].endswith('UI/Win32/main.cpp') and entry['file'].startswith(SRC):
            tokens = shlex.split(entry['command'])
            break
    else:
        raise SystemExit('compile_commands.json has no entry for UI/Win32/main.cpp')

    i = tokens.index('-o')
    tokens[i + 1] = out
    tokens[tokens.index('-c') + 1] = source
    tokens.append('-DWIN95_LADYBIRD_DLL')
    r = subprocess.run(tokens, cwd=BUILD, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout[-4000:] + r.stderr[-8000:])
        raise SystemExit('failed to compile Win95Multicall.cpp (DLL)')
    assert '-D_WIN32_WINNT=0x0400' in tokens, 'Win95 dispatcher must be compiled for the Win95 target'
    return out


def renamed_role_object(role, obj, workdir):
    out = os.path.join(workdir, 'multicall_main_%s.obj' % role)
    r = subprocess.run([OBJCOPY, '--redefine-sym', '%s=%s' % (OLD_MAIN, new_main_symbol(role)),
                        os.path.join(BUILD, obj), out], capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stderr)
        raise SystemExit('objcopy failed for ' + obj)
    return out


def dedupe(tokens):
    seen = set()
    out = []
    for token in tokens:
        if token in seen:
            continue
        seen.add(token)
        out.append(token)
    return out


def clear_tls_directory(path):
    """Windows 95 cannot load a DLL that has a TLS directory (LoadLibraryA fails with
    ERROR_DLL_INIT_FAILED = 1114 even when the callback list is empty; see DLLSPLIT-win95.md).
    The mingw-w64 runtime always emits a TLS directory (for its native-TLS callbacks), but this
    DLL uses GCC's emulated TLS (__emutls_v.*), so no runtime feature needs the loader's TLS.
    Clear data-directory entry 9 (IMAGE_DIRECTORY_ENTRY_TLS) so the loader ignores it."""
    import struct
    data = bytearray(open(path, 'rb').read())
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    dd = pe + 24 + 96
    rva, size = struct.unpack_from('<II', data, dd + 9 * 8)
    if rva:
        struct.pack_into('<II', data, dd + 9 * 8, 0, 0)
        open(path, 'wb').write(data)
    return rva


def exe_image_size(path):
    """SizeOfImage from the PE optional header (what the loader charges/maps)."""
    import struct
    data = open(path, 'rb').read(4096)
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    magic = struct.unpack_from('<H', data, pe + 24)[0]
    assert magic == 0x10b, 'not a PE32 file'
    return struct.unpack_from('<I', data, pe + 24 + 56)[0]


def build_dll(outdir, workdir, relink, edges, strip, check):
    targets = ['Ladybird.exe', 'WebContent.exe', 'RequestServer.exe', 'ImageDecoder.exe', 'WebWorker.exe']

    print('== compiling dispatcher (DLL)')
    dispatcher = compile_dispatcher(workdir)

    print('== renaming role entry points')
    role_objects = []
    for role, obj in ROLES:
        role_objects.append(renamed_role_object(role, obj, workdir))
        print('   %-16s %s -> %s' % (role, os.path.basename(obj), new_main_symbol(role)))

    ui_objects = edges['bin/Ladybird.exe']['objs']
    objects = []
    for obj in ui_objects:
        if obj.endswith('UI/Win32/CMakeFiles/ladybird.dir/main.cpp.obj'):
            objects.append(role_objects[0])
        else:
            objects.append(obj)
    objects += role_objects[1:]
    objects.append(dispatcher)

    libraries = []
    for target in targets:
        libraries += relink.filter_libs(edges['bin/' + target]['libs'])
    libraries = [token for token in libraries if token not in ('-Wl,--start-group', '-Wl,--end-group')]
    libraries = dedupe(libraries)

    out = os.path.join(outdir, 'LADYBIRB.DLL')
    # A fixed image base: Win95 has no ASLR, and the DLL only stays shared (no per-process relocation
    # copy of its pages) when every process maps it at its preferred base. 0x10000000 is in the free
    # part of the Win95 user address space (the launcher exe is at 0x400000, Win95's own system DLLs
    # and heaps live at >= 0x80000000).
    cmd = [CXX, '-fuse-ld=lld', '-shared', '-static', '-static-libgcc', '-static-libstdc++',
           '-fstack-protector-strong', '-pthread', '-L' + NOCMOV, '-L' + CRT,
           '-Wl,--image-base,0x10000000']
    cmd += objects
    cmd += [os.path.join(CRT, o) for o in relink.SHIM_OBJS]
    cmd += ['-o', out, '-Wl,--start-group']
    cmd += libraries
    cmd += ['-lksguid']  # static KSDATAFORMAT GUIDs (LibMedia WASAPI objects)
    cmd += relink.RUNTIME_ARCHIVES
    cmd += ['-Wl,--end-group']
    cmd += relink.WIN_SYSTEM_LIBS

    print('== linking %s (%d objects, %d libraries)' % (out, len(objects), len(libraries)))
    r = subprocess.run(cmd, cwd=BUILD, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout[-4000:] + r.stderr[-12000:])
        raise SystemExit('DLL link failed')
    if r.stderr.strip():
        sys.stderr.write(r.stderr[-4000:])

    if strip:
        subprocess.run([STRIP, out], check=True)

    tls_rva = clear_tls_directory(out)
    print('   TLS directory cleared (was rva 0x%x): Windows 95 cannot process a DLL TLS directory' % tls_rva)

    # The export must survive the strip: the launcher looks it up by name at runtime.
    r = subprocess.run(['/usr/bin/i686-w64-mingw32-objdump', '-p', out], capture_output=True, text=True)
    if 'win95_ladybird_main' not in r.stdout:
        raise SystemExit('LADYBIRB.DLL does not export win95_ladybird_main')
    print('   export ok: win95_ladybird_main')
    print('   %s: %.1f MB (SizeOfImage %.1f MB)' % (out, os.path.getsize(out) / 1048576.0, exe_image_size(out) / 1048576.0))

    if check:
        r = subprocess.run([sys.executable, CHECK, out], capture_output=True, text=True)
        print(r.stdout.strip())
        if 'CLEAN' not in r.stdout:
            raise SystemExit('PE import check failed for LADYBIRB.DLL')
    return out


def build_loader(outdir, strip, check):
    out = os.path.join(outdir, 'LADYBIRB.EXE')
    loader = os.path.join(SRC, 'UI/Win32/Win95Loader.c')
    # Same recipe as the tiny Win95 probes (win95vm/tests/build_memmon.sh).
    cmd = [CC, '-Os', '-march=pentium', '-mtune=pentium', '-mno-mmx', '-mno-sse', '-mno-sse2',
           '-D_WIN32_WINNT=0x0400', '-DWINVER=0x0400',
           '-Wl,--major-subsystem-version,4,--minor-subsystem-version,0',
           '-Wl,--major-os-version,4,--minor-os-version,0',
           '-static', '-L' + NOCMOV, '-L/workspace/ladybird95/build/win95crt', '-o', out,
           loader, '/workspace/ladybird95/src/win95crt.c', '/workspace/ladybird95/src/win95compat.c',
           '-luser32', '-lkernel32']
    print('== building launcher %s' % out)
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout[-4000:] + r.stderr[-8000:])
        raise SystemExit('launcher build failed')
    if strip:
        subprocess.run([STRIP, out], check=True)
    print('   %s: %d bytes (SizeOfImage %d bytes)' % (out, os.path.getsize(out), exe_image_size(out)))

    # No CMOV / SSE anywhere in the launcher.
    r = subprocess.run(['/usr/bin/i686-w64-mingw32-objdump', '-d', out], capture_output=True, text=True)
    bad = [l for l in r.stdout.splitlines() if ('cmov' in l or '%xmm' in l)]
    if bad:
        sys.stderr.write('\n'.join(bad[:10]) + '\n')
        raise SystemExit('launcher contains CMOV/XMM instructions')
    print('   cmov/xmm audit: 0')

    if check:
        r = subprocess.run([sys.executable, CHECK, out], capture_output=True, text=True)
        print(r.stdout.strip())
        if 'CLEAN' not in r.stdout:
            raise SystemExit('PE import check failed for LADYBIRB.EXE')
    return out


def main():
    args = sys.argv[1:]
    outdir = '/workspace/win95vm/dllbuild'
    strip = True
    check = True
    skip_dll = False
    skip_exe = False
    while args:
        a = args.pop(0)
        if a == '--out':
            outdir = args.pop(0)
        elif a == '--no-strip':
            strip = False
        elif a == '--no-check':
            check = False
        elif a == '--skip-dll':
            skip_dll = True
        elif a == '--skip-exe':
            skip_exe = True
        else:
            raise SystemExit('unknown argument: ' + a)

    os.makedirs(outdir, exist_ok=True)
    workdir = os.path.join(outdir, 'obj')
    os.makedirs(workdir, exist_ok=True)

    if not skip_dll:
        relink = load_relink_module()
        edges = relink.parse_edges()
        build_dll(outdir, workdir, relink, edges, strip, check)
    if not skip_exe:
        build_loader(outdir, strip, check)


if __name__ == '__main__':
    main()
