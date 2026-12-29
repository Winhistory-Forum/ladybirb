#!/usr/bin/env python3
"""build-multicall-win95.py - link the Windows 95 "multicall" Ladybird.exe.

On Windows 95, Ladybird is shipped as a single executable that contains the browser UI
(UI/Win32) and all four helper services (WebContent, RequestServer, ImageDecoder, WebWorker).
The browser starts a helper by re-executing itself with `--win95-role=<name>`; see
Libraries/LibWebView/HelperProcess.cpp and UI/Win32/Win95Multicall.cpp in the source tree.

How it is built:
  * the regular targets build as usual (each with its own ladybird_main);
  * the ladybird_main symbol of each role's main.cpp.obj is renamed with objcopy
    (ladybird_main_webcontent, ...), and UI/Win32's becomes ladybird_main_ui;
  * UI/Win32/Win95Multicall.cpp (defining the dispatcher ladybird_main) is compiled with the
    exact flags of UI/Win32/main.cpp;
  * everything is linked together the same way relink-win95.py links the single-role exes
    (MSVCRT40 import lib, Win95 shims, static libgcc/libstdc++, --start-group over the union of
    the five link lines).

The result is one ~150-170 MB exe instead of five exes of 50-135 MB each (~480 MB).

Usage: build-multicall-win95.py [--out DIR] [--no-strip] [--no-check]
"""
import importlib.util
import json
import os
import shlex
import shutil
import subprocess
import sys

BUILD = '/workspace/build-win95'
CRT = '/workspace/port/win95crt'
NOCMOV = '/workspace/port/nocmov/lib'  # Pentium/i586 (no-CMOV) runtime archives; must precede CRT/GCC dirs
SRC = '/workspace/src/ladybird-prerust'
OBJCOPY = '/usr/bin/i686-w64-mingw32-objcopy'
STRIP = '/usr/bin/i686-w64-mingw32-strip'
CXX = '/usr/bin/i686-w64-mingw32-g++-posix'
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
    """Compile UI/Win32/Win95Multicall.cpp with the flags UI/Win32/main.cpp is compiled with."""
    out = os.path.join(workdir, 'Win95Multicall.obj')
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
    r = subprocess.run(tokens, cwd=BUILD, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout[-4000:] + r.stderr[-8000:])
        raise SystemExit('failed to compile Win95Multicall.cpp')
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


def main():
    args = sys.argv[1:]
    outdir = '/workspace/win95vm/bin-multicall'
    strip = True
    check = True
    while args:
        a = args.pop(0)
        if a == '--out':
            outdir = args.pop(0)
        elif a == '--no-strip':
            strip = False
        elif a == '--no-check':
            check = False
        else:
            raise SystemExit('unknown argument: ' + a)

    os.makedirs(outdir, exist_ok=True)
    workdir = os.path.join(outdir, 'obj')
    os.makedirs(workdir, exist_ok=True)

    relink = load_relink_module()
    edges = relink.parse_edges()

    targets = ['Ladybird.exe', 'WebContent.exe', 'RequestServer.exe', 'ImageDecoder.exe', 'WebWorker.exe']

    print('== compiling dispatcher')
    dispatcher = compile_dispatcher(workdir)

    print('== renaming role entry points')
    role_objects = []
    for role, obj in ROLES:
        role_objects.append(renamed_role_object(role, obj, workdir))
        print('   %-16s %s -> %s' % (role, os.path.basename(obj), new_main_symbol(role)))

    # All objects of the UI target, but with its main replaced by the renamed one, then the four
    # renamed service entry points and the dispatcher.
    ui_objects = edges['bin/Ladybird.exe']['objs']
    objects = []
    for obj in ui_objects:
        if obj.endswith('UI/Win32/CMakeFiles/ladybird.dir/main.cpp.obj'):
            objects.append(role_objects[0])
        else:
            objects.append(obj)
    objects += role_objects[1:]
    objects.append(dispatcher)

    # Union of the five link lines, in the order the five executables list them.
    libraries = []
    for target in targets:
        libraries += relink.filter_libs(edges['bin/' + target]['libs'])
    # CMake puts -Wl,--start-group in LINK_FLAGS and ends the list with -Wl,--end-group; both are
    # dropped by filter_libs (we wrap everything in our own single group below).
    libraries = [token for token in libraries if token not in ('-Wl,--start-group', '-Wl,--end-group')]
    libraries = dedupe(libraries)

    out = os.path.join(outdir, 'Ladybird.exe')
    cmd = [CXX, '-fuse-ld=lld', '-static', '-static-libgcc', '-static-libstdc++',
           '-fstack-protector-strong', '-pthread', '-L' + NOCMOV, '-L' + CRT]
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
        raise SystemExit('link failed')

    if strip:
        subprocess.run([STRIP, out], check=True)

    size = os.path.getsize(out)
    print('   %s: %.1f MB' % (out, size / (1024.0 * 1024.0)))

    if check:
        r = subprocess.run([sys.executable, CHECK, out], capture_output=True, text=True)
        print(r.stdout.strip())
        if 'CLEAN' not in r.stdout:
            raise SystemExit('PE import check failed')

    # Keep a copy of the dispatcher object next to the exe for reuse by relink experiments.
    shutil.copy2(dispatcher, os.path.join(outdir, 'Win95Multicall.obj'))


if __name__ == '__main__':
    main()
