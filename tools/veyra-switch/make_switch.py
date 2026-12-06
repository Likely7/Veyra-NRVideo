#!/usr/bin/env python3
"""Generate a dual-version switching script based on the actual difference between the "author's original version vs. the customized build product of this warehouse".

why it is needed
------------
The set of files to be replaced by the switching script, **each upstream version may be different**: this repository may have new shaders,
New interface files have been added, or upstream changes have caused a shader that was originally consistent byte-by-byte to no longer be consistent. Copying the previous version of the script will miss files.
The consequence of omission is "two versions running together" (for example, after switching to the author's version, a certain shader is still compiled by us).

Therefore: first compare files one by one, and then generate a script based on the comparison results. You have to run it again every time you upgrade.

Comparison range (recursive, including subdirectories)
--------------------------
    veyra_qml_ui.exe program directory\\veyra_qml_ui.exe vs build directory\\veyra_qml_ui.exe
    shaders\\**\\*.dxil program directory\\shaders\\** vs build directory\\shaders\\**
                            (Including shaders\\dis\\ subdirectory, 44 in total: top level 25 + dis 19)
    qml\\Veyra\\** Program directory\\qml\\Veyra\\** vs Source code warehouse\\qml\\Veyra\\**

Files with the same bytes do not enter the switching set (no switching is necessary). Different: non-interface files one by one `copy`
(Backup as `*.orig` / `*.p5`); press **Entire Directory** on the interface `robocopy /MIR` Sync (backup as
`qml.orig\\Veyra` / `qml.p5\\Veyra`), because the interface files will reference each other, it makes no sense to replace them one by one.

usage
----
    # Just look at the differences and list the files that will go into the switch set (don't change anything)
    python make_switch.py --package <program directory> --build <build directory> --repo <source code directory>

    # Backup + generate two copies of.cmd + set to take effect as customized version
    python make_switch.py --package ... --build ... --repo ... --apply

premise:`--package` It should currently be the **author's original version** (just overwritten by the new version). If it is a customized version, the comparison is meaningless.
The tool will detect and alert.
"""
from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import sys

EOL = '\r\n'


def sha(path: str) -> str | None:
    try:
        with open(path, 'rb') as f:
            return hashlib.sha256(f.read()).hexdigest()
    except OSError:
        return None


def size(path: str) -> int:
    try:
        return os.path.getsize(path)
    except OSError:
        return 0


def walk_rel(root: str, exts: tuple[str, ...] | None = None) -> dict[str, str]:
    """Recursively collect relative paths -> absolute paths."""
    out: dict[str, str] = {}
    for dp, _dn, fn in os.walk(root):
        for f in fn:
            if exts and not f.lower().endswith(exts):
                continue
            p = os.path.join(dp, f)
            out[os.path.relpath(p, root)] = p
    return out


def collect_diff(package: str, build: str, repo: str):
    """Return (non-interface difference, interface difference, prompt). The difference items are (relative path, author's original, customized product)."""
    other: list[tuple[str, str, str]] = []
    qml: list[tuple[str, str, str]] = []
    notes: list[str] = []

    # --- Main program ---
    a = os.path.join(package, 'veyra_qml_ui.exe')
    b = os.path.join(build, 'veyra_qml_ui.exe')
    if not os.path.isfile(b):
        notes.append('★ There is no veyra_qml_ui.exe in the build directory, please compile first')
    elif not os.path.isfile(a):
        notes.append('★ There is no veyra_qml_ui.exe in the program directory')
    elif sha(a) == sha(b):
        notes.append('★ The main program is the same as the built product byte by byte - please confirm that the current program directory is the original version of the author and is built correctly')
    else:
        other.append(('veyra_qml_ui.exe', a, b))

    # --- Shaders (recursive, including dis\ subdirectory) ---
    fa = walk_rel(os.path.join(package, 'shaders'), ('.dxil',))
    fb = walk_rel(os.path.join(build, 'shaders'), ('.dxil',))
    same = 0
    for rel in sorted(set(fa) | set(fb)):
        if rel not in fb:
            notes.append('★ Shaders included in the package but not built: shaders\\%s' % rel)
            continue
        if rel not in fa:
            notes.append('★ Shaders that are built but not included in the package: shaders\\%s' % rel)
            continue
        if sha(fa[rel]) != sha(fb[rel]):
            other.append((os.path.join('shaders', rel), fa[rel], fb[rel]))
        else:
            same += 1
    n_top = sum(1 for r in set(fa) & set(fb) if os.sep not in r)
    notes.append('Shader comparison %d (top level %d + dis subdirectory %d): consistent %d, different %d'
                 % (len(set(fa) & set(fb)), n_top, len(set(fa) & set(fb)) - n_top,
                    same, len(other) - (1 if any(r[0] == 'veyra_qml_ui.exe' for r in other) else 0)))

    # --- Interface (synchronize the entire directory; only list the truly different ones) ---
    qa = os.path.join(package, 'qml', 'Veyra')
    qb = os.path.join(repo, 'qml', 'Veyra')
    if not os.path.isdir(qb):
        notes.append('★ qml\\Veyra cannot be found in the source code warehouse')
    else:
        ga, gb = walk_rel(qa), walk_rel(qb)
        for rel in sorted(set(ga) | set(gb)):
            av, bv = ga.get(rel), gb.get(rel)
            if bv is None:
                notes.append('Interface: Not available in the customized version, it will be deleted from the author version when switching: %s' % rel)
                qml.append((rel, av or '', ''))
            elif av is None:
                notes.append('Interface: Customized version Newly added: %s' % rel)
                qml.append((rel, '', bv))
            elif sha(av) != sha(bv):
                qml.append((rel, av, bv))
        notes.append('The interface compares %d files: %d are different (the entire directory is synchronized when switching, not replaced one by one)'
                     % (len(set(ga) | set(gb)), len(qml)))
    return other, qml, notes


def write_gbk_crlf(path: str, text: str) -> None:
    with open(path, 'wb') as f:
        f.write(text.replace('\n', EOL).encode('gbk'))


def write_utf8(path: str, text: str, bom: bool = False) -> None:
    enc = 'utf-8-sig' if bom else 'utf-8'
    with open(path, 'wb') as f:
        f.write(text.replace('\n', EOL).encode(enc))


def build_cmd(is_p5: bool, other: list[tuple[str, str, str]], qml_diff) -> str:
    suffix = '.p5' if is_p5 else '.orig'
    src_dir = 'qml.p5' if is_p5 else 'qml.orig'
    title = ('P5 / HDR customized version (this repository build: Dolby Vision Profile 5 correct conversion, HDR brightness curve /'
             'Seven presets/intensity/monitor peaking/HDR10 metadata)' if is_p5 else
             'Author\'s full version (author\'s original version, including Remote Play / Moonlight / Xbox / FSR / XeSS)')
    files = [rel for rel, _a, _b in other]

    L: list[str] = ['@echo off', 'chcp 936 >nul', 'setlocal', 'cd /d "%~dp0"', '',
                    'rem ============================================================',
                    'rem  ' + title,
                    'rem ============================================================', '',
                    'rem --- Running preflight: Any replacement while the program is running may only be half successful, so stop it first ---',
                    'tasklist /fi "imagename eq veyra_qml_ui.exe" 2>nul | find /i "veyra_qml_ui.exe" >nul',
                    'if not errorlevel 1 (',
                    '  echo [ERROR] Veyra is running. Please exit the program completely before running this script.',
                    '  echo Otherwise, only part of the exe, shader, and interface may be replaced, causing version inconsistency.',
                    '  pause',
                    '  exit /b 1',
                    ')', '',
                    'rem --- Existence check (no movement if one is missing, avoid cutting in half) ---']
    for rel in files:
        L += ['if not exist "%s%s" (' % (rel, suffix),
              '  echo [Error] %s%s cannot be found and cannot be switched.' % (rel, suffix),
              '  pause',
              '  exit /b 1',
              ')']
    L += ['if not exist "%s\\Veyra" (' % src_dir,
          '  echo [Error] The %s\\Veyra folder cannot be found and cannot be switched.' % src_dir,
          '  pause',
          '  exit /b 1',
          ')', '', 'rem --- replace ---']
    for rel in files:
        L.append('copy /y "%s%s" "%s" >nul 2>nul' % (rel, suffix, rel))
    L += ['if errorlevel 1 (',
          '  echo [Error] File replacement failed. Please exit Veyra completely before running this script.',
          '  pause',
          '  exit /b 1',
          ')',
          'rem interface entire directory synchronization (the customized version and the author version have %d different files)' % len(qml_diff),
          'robocopy "%s\\Veyra" "qml\\Veyra" /MIR /NFL /NDL /NJH /NJS /NP >nul' % src_dir,
          'if errorlevel 8 (',
          '  echo [Error] Interface file synchronization failed. Please exit Veyra completely before running this script.',
          '  pause',
          '  exit /b 1',
          ')', '']
    L.append('echo has switched to ' + ('P5 / HDR customized version.' if is_p5 else 'Author\'s full version.'))
    if is_p5:
        L += ['echo * Dolby Vision Profile 5 converted correctly (no more greenish)',
              'echo * HDR brightness curve + seven presets + intensity + monitor peaking + HDR10 metadata',
              'echo * Home page clearing, building adaptation and other customization of this warehouse']
    else:
        L += ['echo Note: This version does not include Dolby Vision Profile 5 conversion, and playing P5 sources will appear greenish;',
              'Echo also does not have HDR brightness curve and other customizations. It is recommended to use "Startup-P5 Repair Version.cmd" for daily watching movies.']
    L += ['echo Starting Veyra...',
          # The two versions must each use their own data directories: this warehouse extends fields to the chain session/default library and occupies
          # With the new version number, the upstream decoder cannot read the file we wrote, and will determine that "the mode session is damaged and has refused to overwrite the original file."
          # The data directory is the single root of all user state (sessions, interface preferences, default libraries), so just isolate it.
          'start "" "veyra_qml_ui.exe" --data-dir "%%~dp0runtime_local\\user-data-2.0.0-%s" %%*'
          % ('p5' if is_p5 else 'author'),
          'exit /b 0', '']
    return '\n'.join(L)


def build_switch_doc(other, qml_diff, pkg_name: str) -> str:
    lines = [
        'Veyra dual version switching instructions (%s + customized by this warehouse)' % pkg_name,
        '=' * 50,
        '',
        'Two copies of.cmd are used to switch between two versions of the same program. **This file is provided by tools/veyra-switch/make_switch.py',
        'Generated based on the actual differences of "author\'s original vs custom built product", so the files listed below are all that will be replaced;',
        'The two versions of the files not listed are exactly the same and do not need to be switched (if the shader differences increase after a certain upgrade, the script will automatically add corresponding lines).',
        '',
        'Files that will be replaced:',
        '',
    ]
    for rel, a, b in other:
        lines.append('    %-34s Author %9d B / Customized %9d B' % (rel, size(a), size(b)))
    lines.append('    %-34s %d files are different (whole directory synchronization)' % ('qml\\Veyra\\', len(qml_diff)))
    lines += [
        '',
        'Backup naming:',
        '',
        '    *.orig author\'s original version (veyra_qml_ui.exe.orig, each.dxil.orig)',
        '    *.p5 Customized version of this warehouse (veyra_qml_ui.exe.p5, each.dxil.p5)',
        '    qml.orig\\Veyra author\'s original interface',
        '    qml.p5\\Veyra This warehouse customization interface',
        '',
        '',
        '1) Start-P5 repair version.cmd ← Use this for daily watching movies',
        '   ------------------------------------------------',
        '   This warehouse is a customized version built based on the source code of the author\'s distribution package, including:',
        '     * Dolby Vision Profile 5 converted correctly by IPT-PQ-C2 (no more greenish cast)',
        '     * HDR brightness curve + seven one-click presets + intensity knob + monitor peaking',
        '     * HDR10 static metadata (Master Peak/MaxCLL/MaxFALL)',
        '     * Home page clearing, building adaptation and other customizations of this warehouse',
        '',
        '   This version is built based on the "local existing SDK": including NVIDIA NR (DLSSNR), DLSS SR, DLSS FG, NVOF, and VFG;',
        '   Does not include Remote Play / Moonlight / Xbox / FSR / XeSS (there is no local source code for them).',
        '   The PS5/Xbox related dialog box in the interface will display a missing attribute prompt because the corresponding function has not been compiled, which is an existing phenomenon.',
        '',
        '   VFG (video frame interpolation) description: compile-time switch, requires CUDA driver development header',
        '   (CMake variable VEYRA_CUDA_DRIVER_INCLUDE_DIR, points to the directory containing cuda.h).',
        '   Actual measurement recommendations: Use 2X–4X for VFG multiples (6X will trigger a large number of timeline resets); materials with audio tracks must be used to diagnose frame interpolation.',
        '',
        '',
        '2) Start-Author\'s full version.cmd ← Used when streaming and other functions are needed',
        '   ------------------------------------------------',
        '   Author\'s release as is, fully functional (including PS5 Remote Play / Moonlight / Xbox Streaming / FSR / XeSS).',
        '   It does not contain any customization in this warehouse: no P5 conversion (playing P5 will appear green), no HDR brightness curve, etc.',
        '',
        '',
        '3) The relationship between the two (important: each version uses its own data directory)',
        '   ------------------------------------------------',
        '   The same set of program directories and the same set of runtime (runtime\\ and runtime_local\\ are shared and cannot be switched between them);',
        '   The two exes are based on the same source code baseline of the author, and the difference lies in the compilation options and the customization of this repository.',
        '',
        '   Settings and sessions are stored separately, and both scripts are specified with --data-dir:',
        '',
        '     Customized version of this warehouse runtime_local\\user-data-2.0.0-p5',
        '     Author full version runtime_local\\user-data-2.0.0-author',
        '',
        '   Why it must be separated: This warehouse has expanded fields and occupied new version numbers for chain sessions (mode sessions) and default libraries**.',
        '   The upstream decoder cannot read the file we wrote. If the two share a directory, the conversation we wrote will be read when switching to the author version.',
        '   Field misalignment causes parsing failure. The author version will determine that the file is damaged and refuse to save, and the interface will pop up.',
        '   "The current modification has not been saved: the mode session is damaged and overwriting of the original file has been refused." They will not interfere with each other after being stored separately.',
        '   The price is that the settings of the two versions are independent (the formats are different, and they are not interoperable).',
        '   Please always start with both.cmds - double-clicking veyra_qml_ui.exe will revert to the shared default directory.',
        '',
        '',
        '4) when something goes wrong',
        '   ------------------------------------------------',
        '   * The script will first check whether the program is running; if it is running, it will prompt and exit directly without touching any files.',
        '     This is to avoid replacing only half (exe/shader/interface mismatch). Please exit Veyra completely before running it again.',
        '   * If the prompt "Unable to write" is still displayed, use Task Manager to end veyra_qml_ui.exe and try again.',
        '   * To know which version you have: look at the size of veyra_qml_ui.exe (custom version is about 5.6 MB, author version is larger).',
        '   * If you want to manually restore the author\'s original version: copy each *.orig back to its original name, and use qml.orig\\Veyra to overwrite qml\\Veyra.',
        '',
        '',
        'The build information can be found in the same directory as "Native Build Instructions.txt"; the complete customization and pitfall records can be found in the source code warehouse CUSTOM_LEDGER.md.',
    ]
    return '\n'.join(lines) + '\n'


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument('--package', required=True)
    ap.add_argument('--build', required=True)
    ap.add_argument('--repo', required=True)
    ap.add_argument('--apply', action='store_true')
    ap.add_argument('--pkg-label', default='', help='The version tag written into the documentation, such as "NVIDIA 2.0.4"')
    args = ap.parse_args()

    for label, p in (('program directory', args.package), ('Build directory', args.build), ('Source code directory', args.repo)):
        if not os.path.isdir(p):
            print('%s not found: %s' % (label, p))
            return 2

    live = os.path.join(args.package, 'veyra_qml_ui.exe')
    built = os.path.join(args.build, 'veyra_qml_ui.exe')
    if os.path.isfile(live) and os.path.isfile(built) and sha(live) == sha(built):
        print('Reminder: The current exe in the program directory is already the same as the build product (it looks like a customized version).')
        print('      If this is not the state you expected, please use *.orig to restore to the author\'s original version before running this tool.')
        print()

    other, qml_diff, notes = collect_diff(args.package, args.build, args.repo)
    print('=' * 78)
    print('Difference comparison results')
    print('=' * 78)
    for n in notes:
        print('  ' + n)
    print()
    print('  The files that will go into the switch collection:')
    for rel, a, b in other:
        print('     %-38s Author %9d B / Customized %9d B' % (rel, size(a), size(b)))
    print('     %-38s %d files are different (whole directory synchronization)' % ('qml\\Veyra\\', len(qml_diff)))
    for rel, a, b in qml_diff:
        print('        %-32s Author %7d / Customized %7d' % (rel, size(a), size(b)))

    if not args.apply:
        print()
        print('(No --apply added, no files changed)')
        return 0

    print()
    print('=' * 78)
    print('Perform backup and script generation')
    print('=' * 78)
    for rel, a, b in other:
        if not (a and os.path.isfile(a) and os.path.isfile(b)):
            print('  ★ Skip (missing file): %s' % rel)
            continue
        shutil.copy2(a, os.path.join(args.package, rel + '.orig'))
        shutil.copy2(b, os.path.join(args.package, rel + '.p5'))
        print('  %-38s -> .orig / .p5' % rel)

    qo = os.path.join(args.package, 'qml.orig', 'Veyra')
    qp = os.path.join(args.package, 'qml.p5', 'Veyra')
    for target, src in ((qo, os.path.join(args.package, 'qml', 'Veyra')),
                        (qp, os.path.join(args.repo, 'qml', 'Veyra'))):
        if os.path.isdir(target):
            shutil.rmtree(target)
        shutil.copytree(src, target)
        print('  %-38s -> %d files' % (os.path.relpath(target, args.package), len(os.listdir(target))))

    write_gbk_crlf(os.path.join(args.package, 'Start-P5 repair version.cmd'), build_cmd(True, other, qml_diff))
    write_gbk_crlf(os.path.join(args.package, 'Start-author full version.cmd'), build_cmd(False, other, qml_diff))
    write_utf8(os.path.join(args.package, 'Version switching instructions.txt'),
               build_switch_doc(other, qml_diff, args.pkg_label or 'Author releases'), bom=True)
    print('  Generated startup-P5 repair version.cmd / startup-author\'s full version.cmd / version switching instructions.txt')

    for rel, _a, b in other:
        if os.path.isfile(b):
            shutil.copy2(b, os.path.join(args.package, rel))
    if os.path.isdir(qp):
        shutil.rmtree(os.path.join(args.package, 'qml', 'Veyra'))
        shutil.copytree(qp, os.path.join(args.package, 'qml', 'Veyra'))
    print('  The effective document has been set to a customized version')
    return 0


if __name__ == '__main__':
    sys.exit(main())
