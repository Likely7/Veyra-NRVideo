"""Generate a "switch list": automatically find all the files that are different between the customized version and the author version.

usage:
    python tools/diff_surfaces.py --author <Author Package> --custom <build directory> --package <package>

Output: List of files that should be included in the switch script and can directly generate.orig / .p5 backups.
This is a mandatory step in the upgrade process: new files (new shaders, new DLLs, new directories added by the author) will also be discovered.
"""
import argparse
import hashlib
import sys
from pathlib import Path

sys.stdout.reconfigure(encoding="utf-8", errors="replace")

# Path participating in comparison (relative to package root), supports glob
WATCH = [
    "veyra_qml_ui.exe",
    "shaders/**/*.dxil",
    "shaders/**/*.cso",
    "qml/**/*.qml",
    "qml/**/*.js",
    "runtime/config/**/*",
]


def sha(p: Path) -> str:
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for c in iter(lambda: f.read(1 << 20), b""):
            h.update(c)
    return h.hexdigest()


def collect(root: Path) -> dict[str, Path]:
    """Collect all monitored files under root → {relative path: absolute path}"""
    out = {}
    for pattern in WATCH:
        for p in root.glob(pattern):
            if p.is_file():
                out[str(p.relative_to(root)).replace("\\", "/")] = p
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--author", required=True, help="Author's original package directory")
    ap.add_argument("--custom", required=True, help="This warehouse build directory (including customized products)")
    ap.add_argument("--package", required=True, help="The actual running package directory")
    args = ap.parse_args()

    author = Path(args.author).resolve()
    custom = Path(args.custom).resolve()
    pkg = Path(args.package).resolve()

    a_files = collect(author)
    c_files = collect(custom)

    print("=" * 70)
    print("Switch List: Custom Edition vs Author Edition")
    print("=" * 70)
    print(f"Author package: {author} ({len(a_files)} monitored files)")
    print(f"Build directory: {custom} ({len(c_files)} monitored files)")
    print(f"Package: {pkg}")
    print()

    all_paths = sorted(set(a_files) | set(c_files))
    different = []
    only_author = []
    only_custom = []

    for rel in all_paths:
        in_a = rel in a_files
        in_c = rel in c_files
        if in_a and in_c:
            if sha(a_files[rel]) != sha(c_files[rel]):
                different.append(rel)
        elif in_a:
            only_author.append(rel)
        else:
            only_custom.append(rel)

    print(f"[A] The content is different and must be included in the switch: {len(different)} items")
    for r in different:
        print(f"     {r}")

    print(f"\n[B] Only in the author package: {len(only_author)}")
    for r in only_author[:20]:
        print(f"     {r}")
    if len(only_author) > 20:
        print(f"     ... and {len(only_author) - 20} more")

    print(f"\n[C] Only in custom builds: {len(only_custom)}")
    for r in only_custom[:20]:
        print(f"     {r}")
    if len(only_custom) > 20:
        print(f"     ... and {len(only_custom) - 20} more")

    print()
    print("=" * 70)
    print("in conclusion")
    print("=" * 70)
    total = len(different) + len(only_author) + len(only_custom)
    if total == 0:
        print("  Both versions are identical, no need to switch scripts.")
        return 0

    print(f"  There are {len(different)} files that need to be switched (with different contents).")
    print(f"  There are also {len(only_author)} only in the author version, and {len(only_custom)} only in the customized version.")
    print()
    print("  ⚠ The switching script must cover all files in [A].")
    print("  ⚠ [B] and [C] usually do not need to be switched, but make sure they do not cause version mixing")
    print("     (For example, if the shader added by the author is referenced by the customized exe, it must be processed together).")

    # Check if.orig / .p5 backups of these files exist in the package
    print()
    print("=" * 70)
    print("Backup status in package")
    print("=" * 70)
    missing = []
    for r in different:
        base = pkg / r
        for suffix in (".orig", ".p5"):
            bak = base.with_name(base.name + suffix)
            if not bak.exists():
                missing.append(f"{r}{suffix}")
    if missing:
        print(f"  {len(missing)} backups are missing (the switch script will fail because of this):")
        for m in missing[:15]:
            print(f"     {m}")
    else:
        print("  All diff files have.orig / .p5 backup ✓")

    return 0


if __name__ == "__main__":
    sys.exit(main())
