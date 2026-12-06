"""Exercise the streaming setting and renderer restart in a private staged app."""
import argparse
import json
import os
import shutil
import subprocess
import time
from pathlib import Path

import psutil


QML = r"""
    function obsFind(item, name) {
        if (item.objectName === name) return item
        const children = item.children || []
        for (let i = 0; i < children.length; ++i) {
            const match = obsFind(children[i], name)
            if (match) return match
        }
        return null
    }
    Timer {
        interval: 2200; running: true
        onTriggered: {
            const mode = EXPECTED_MODE
            const enabled = mode === "on"
            if (CASE !== "dismiss" && veyra.obsGameCaptureActive === enabled
                    && veyra.softwareUiActive === enabled && veyra.preferences.obsCompat === mode) {
                veyra.logUi("restart-test", "CHILD_PASS mode=" + mode)
                Qt.quit()
                return
            }
            const selector = root.obsFind(root.contentItem, "set-obs-compat")
            if (!selector) { veyra.logUi("restart-test", "FAIL selector missing"); Qt.quit(); return }
            selector.picked(mode)
            const dialog = root.obsFind(root.contentItem, "obs-restart-confirm")
            if (!dialog || !dialog.shown || veyra.preferences.obsCompat !== mode
                    || veyra.obsCompatActive !== enabled) {
                veyra.logUi("restart-test", "FAIL modal/persistence"); Qt.quit(); return
            }
            veyra.logUi("restart-test", "MODAL_PASS saved=" + mode)
            const btn = root.obsFind(root.contentItem, "obs-restart-confirm-" + (CASE === "dismiss" ? "reject" : "accept"))
            if (!btn) { veyra.logUi("restart-test", "FAIL button missing"); Qt.quit(); return }
            btn.clicked()
            if (CASE === "dismiss") {
                if (dialog.shown || veyra.obsGameCaptureActive || veyra.softwareUiActive)
                    veyra.logUi("restart-test", "FAIL dismissal")
                else veyra.logUi("restart-test", "DISMISS_PASS")
                Qt.quit()
            }
        }
    }
"""


def owned_processes(executable, profile):
    found = []
    for proc in psutil.process_iter(["exe", "cmdline"]):
        exe = proc.info["exe"]
        if exe and Path(exe) == executable and str(profile) in (proc.info["cmdline"] or []):
            found.append(proc)
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--stage", type=Path, required=True)
    ap.add_argument("--output", type=Path, required=True)
    args = ap.parse_args()
    stage, out = args.stage.resolve(), args.output.resolve()
    tests = Path("E:/projects/Veyra/tests").resolve()
    if not stage.is_relative_to(tests) or not out.is_relative_to(tests):
        ap.error("stage and output must belong to Veyra's private test directory")
    executable = stage / "veyra_qml_ui.exe"
    main_qml = stage / "qml/Veyra/Main.qml"
    pristine = main_qml.with_name("Main.qml.pristine")
    changed = main_qml.with_name("Main.qml.obs-test-new")
    if not executable.is_file() or pristine.exists() or changed.exists():
        ap.error("staged app missing or a QML driver is already active")
    out.mkdir(parents=True, exist_ok=False)
    original = main_qml.read_text(encoding="utf-8").rstrip()
    if not original.endswith("}"):
        raise RuntimeError("unexpected Main.qml structure")
    results = []
    shutil.copy2(main_qml, pristine)
    try:
        for case, previous, mode in [("dismiss","off","on"),("enable","off","on"),("disable","on","off")]:
            run = out / case
            profile = run / "profile"
            temp = run / "temp"
            profile.mkdir(parents=True)
            temp.mkdir()
            prefs = profile / "qml-preferences.v1.json"
            prefs.write_text(json.dumps({"obsCompat":previous,"uiRenderer":"gpu","overlayCompat":"off",
                                         "autoResume":False,"introMusic":False}),encoding="utf-8")
            code = QML.replace("EXPECTED_MODE", json.dumps(mode)).replace("CASE", json.dumps(case))
            changed.write_text(original[:-1] + code + "\n}\n", encoding="utf-8")
            os.replace(changed,main_qml)
            env = {k:v for k,v in os.environ.items() if not k.upper().startswith(("VEYRA_","QML_","QT_","QSG_"))}
            log = run / "engine.log"
            env.update(TEMP=str(temp), TMP=str(temp), QML_DISABLE_DISK_CACHE="1",
                       VEYRA_TEST_IGNORE_OBS="1", VEYRA_LOG_FILE=str(log))
            with (run / "console.log").open("wb") as console:
                proc = subprocess.Popen([str(executable),"--data-dir",str(profile),"--page","set","--exit-after","16000"],
                                        cwd=stage,env=env,stdout=console,stderr=subprocess.STDOUT)
                try:
                    status = proc.wait(timeout=30)
                    marker = "DISMISS_PASS" if case == "dismiss" else "CHILD_PASS"
                    deadline = time.monotonic()+25
                    while time.monotonic()<deadline:
                        data = log.read_text(encoding="utf-8",errors="replace") if log.exists() else ""
                        if (marker in data or "FAIL " in data) and not owned_processes(executable,profile):
                            break
                        time.sleep(.2)
                    saved = json.loads(prefs.read_text(encoding="utf-8"))
                    passed = status==0 and marker in data and "FAIL " not in data and saved.get("obsCompat")==mode
                    result = dict(case=case, exitCode=status, saved=saved.get("obsCompat"), passed=passed)
                    results.append(result)
                    print(json.dumps(result), flush=True)
                finally:
                    for owned in owned_processes(executable,profile):
                        owned.terminate()
                        owned.wait(timeout=5)
    finally:
        os.replace(pristine,main_qml)
    (out / "results.json").write_text(json.dumps(results,indent=2)+"\n",encoding="utf-8")
    return 0 if all(item["passed"] for item in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
