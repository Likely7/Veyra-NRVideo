"""Automated checks before PR submission: Prevent local proprietary content from polluting upstream.

usage:
    python check_pr_ready.py <branch name>

Check items:
    1. Whether the branch is opened from origin/main (not from custom)
    2. Whether to entrain local proprietary files
    3. Is the scale of the changes reasonable?
    4. Whether the existing functions in the upstream have been deleted?
    5. Is the submitted information qualified?
"""
import re
import subprocess
import sys

# Windows consoles default to GBK; force UTF-8 so the report never dies on a symbol.
try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass

REPO = r"D:\Projects\Veyra-NV\Veyra-NRVideo"

# Files that only belong locally and should never go upstream
LOCAL_ONLY = {
    "CUSTOM_LEDGER.md",
    "docs/VeyraNV_LOCAL_BUILD_NOTES.md",
    "docs/DOVI_WORK_HANDOFF.md",
    "docs/DOVI_P5_VERIFICATION.md",
    "docs/DOLBY_BL_EL_COMPOSITING.md",
    "tools/veyra-switch/make_switch.py",
    "tools/dovi_p5_probe/main.cpp",
    "tools/dovi_p5_probe/compare_raw.py",
}

# Locally exclusive setting field/switch name (please be reminded when making changes)
LOCAL_MARKERS = [
    "doviP7Compose",
    "doviFollowAverage",
    "doviFollow",
]


def run(*args, check=False):
    p = subprocess.run(["git", *args], cwd=REPO, capture_output=True, text=True, errors="replace")
    if check and p.returncode != 0:
        print("  git failed:", p.stderr.strip()[:200])
        sys.exit(1)
    return p.stdout


def base_of(branch):
    """Find the actual fork point of this branch."""
    # Merge base with custom vs merge base with origin/main
    mb_custom = run("merge-base", "custom", branch).strip()
    mb_main = run("merge-base", "origin/main", branch).strip()
    return mb_custom, mb_main


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(1)
    branch = sys.argv[1]
    ok = True

    print(f"Check branch: {branch}\n")

    # 1. bifurcation point
    mb_custom, mb_main = base_of(branch)
    main_head = run("rev-parse", "origin/main").strip()
    if mb_custom == mb_main:
        print("[1] [OK] Open cleanly from upstream (excluding customization)")
    else:
        print("[1] [FAIL] The branch is based on custom and will contain local customization!")
        print(f"     merge-base(custom)={mb_custom[:8]}  merge-base(origin/main)={mb_main[:8]}")
        ok = False

    # 2. local proprietary files
    files = [l for l in run("diff", "--name-only", f"origin/main..{branch}").splitlines() if l]
    bad = [f for f in files if f in LOCAL_ONLY]
    if bad:
        print(f"[2] [FAIL] Local proprietary files included: {', '.join(bad)}")
        ok = False
    else:
        print(f"[2] [OK] No local proprietary files ({len(files)} files in total)")

    # 3. scale
    stat = run("diff", "--shortstat", f"origin/main..{branch}").strip()
    print(f"[3] [INFO]  {stat}")
    m = re.search(r"(\d+) insertions", stat)
    ins = int(m.group(1)) if m else 0
    if ins > 800:
        print(f"     [WARN] More than 800 lines of changes require a heavy review burden on the author. Consider splitting.")

    # 4. Whether to delete upstream functions
    deleted = [l for l in run("diff", "--name-status", f"origin/main..{branch}").splitlines()
               if l.startswith("D\t")]
    if deleted:
        print(f"[4] [WARN] Upstream file deleted: {', '.join(l.split(chr(9))[1] for l in deleted)}")
        print("     Removal of upstream features requires explicit consent from the author, otherwise don't mention it.")

    # 5. local distinguished name
    diff_text = run("diff", f"origin/main..{branch}")
    hits = [k for k in LOCAL_MARKERS if k in diff_text]
    if hits:
        print(f"[5] [WARN] A local exclusive switch appears in the change: {', '.join(hits)}")
        print("     Make sure these are not fields that are only available locally.")

    # 6. Submit information
    subjects = [l for l in run("log", "--format=%s", f"origin/main..{branch}").splitlines() if l]
    weak = [s for s in subjects if len(s) < 20 or s.lower() in ("fix", "update", "wip", "Changed it a bit")]
    if weak:
        print(f"[6] [WARN] Submission information is too simple: {weak}")
    else:
        print(f"[6] [OK] {len(subjects)} submissions, information is qualified")

    print()
    if ok:
        print("Conclusion: PR can be raised")
    else:
        print("Conclusion: Don’t mention it, fix the above problems first")
        sys.exit(1)


if __name__ == "__main__":
    main()
