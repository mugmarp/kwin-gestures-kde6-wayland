#!/usr/bin/env python3
"""Exercise a candidate plugin in a private KWin/D-Bus session. Never installs it."""
import argparse
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tempfile
import time


def call(path, method, *args):
    result = subprocess.run(
        ["qdbus6", "org.kde.KWin", path, method, *(str(arg).lower() if isinstance(arg, bool) else str(arg) for arg in args)],
        capture_output=True, text=True, timeout=5, check=True,
    )
    return result.stdout.strip()


def snapshot():
    return json.loads(call("/SwipeTest", "org.kde.kwin.SwipeTest.snapshot"))


def wait_for(predicate, label, timeout=5):
    deadline = time.monotonic() + timeout
    last = None
    while time.monotonic() < deadline:
        try:
            last = snapshot()
            if predicate(last):
                return last
        except (subprocess.SubprocessError, ValueError):
            pass
        time.sleep(0.05)
    raise AssertionError(f"{label}: timed out; last snapshot: {last}")


def swipe(y=0, *, x=0, fingers=3, cancel=False):
    call("/SwipeTest", "org.kde.kwin.SwipeTest.swipe", fingers, x, y, cancel)


def inactive(s):
    return not s["overviewOwnsScreen"] and "overview" not in s["activeEffects"]


def run_session(root, baseline=False, lock_acquisition=False):
    owner = subprocess.run(["qdbus6", "org.freedesktop.DBus", "/org/freedesktop/DBus",
                            "org.freedesktop.DBus.NameHasOwner", "org.kde.KWin"],
                           capture_output=True, text=True, timeout=2, check=True)
    if owner.stdout.strip() != "false":
        raise RuntimeError("Refusing to run on a bus that already has a compositor")
    if Path(os.environ["XDG_CONFIG_HOME"]) != root / "config":
        raise RuntimeError("Private configuration directory does not match the test session")
    # Prevent the private screen locker and activated services from contacting
    # host logind/UPower over the system bus. The private session bus has neither.
    os.environ["DBUS_SYSTEM_BUS_ADDRESS"] = os.environ["DBUS_SESSION_BUS_ADDRESS"]
    # Update only this private bus's activation environment, never systemd's
    # environment. Otherwise services started by dbus-daemon retain the host bus.
    subprocess.run(["dbus-update-activation-environment", "DBUS_SYSTEM_BUS_ADDRESS"],
                   check=True, timeout=2)
    processes = []
    with (root / "kwin.log").open("w") as log:
        kwin = subprocess.Popen(
            ["kwin_wayland", "--virtual", "--width", "1024", "--height", "768", "--socket", "swipe-integration",
             *([] if lock_acquisition else ["--no-lockscreen"])], stdout=log, stderr=log,
        )
        processes.append(kwin)
        try:
            # Query bus ownership first, avoiding automatic KWin service activation.
            for _ in range(100):
                if kwin.poll() is not None:
                    raise RuntimeError(f"Private KWin exited with {kwin.returncode}")
                owner = subprocess.run(["qdbus6", "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                        "org.freedesktop.DBus.NameHasOwner", "org.kde.KWin"],
                                       capture_output=True, text=True, timeout=2)
                if owner.stdout.strip() == "true":
                    break
                time.sleep(0.1)
            else:
                raise RuntimeError("Private KWin did not register on its private bus")
            for plugin in (("kwin_gestures_test_driver",) if baseline else ("kwin_gestures_test_driver", "kwin_gestures")):
                assert call("/Effects", "org.kde.kwin.Effects.loadEffect", plugin) == "true", f"Could not load {plugin}"
            mappings = Path(f"/proc/{kwin.pid}/maps").read_text()
            if not baseline:
                assert str(root / "plugins/kwin/effects/plugins/kwin_gestures.so") in mappings, "KWin did not load the candidate binary"
            wait_for(lambda s: s["overviewLoaded"] and s.get("delegateStatus") == 1 and s["screens"] > 0,
                     "Overview QML ready")
            if baseline:
                assert call("/SwipeTest", "org.kde.kwin.SwipeTest.setOverview", True) == "true"
                wait_for(lambda s: s["overviewOwnsScreen"], "Baseline Overview activation")
                call("/SwipeTest", "org.kde.kwin.SwipeTest.setOverview", False)
                wait_for(inactive, "Baseline Overview shutdown")
                print("PASS: built-in Overview opens and closes without candidate plugin", flush=True)
                return

            client_env = dict(os.environ, WAYLAND_DISPLAY="swipe-integration", QT_QPA_PLATFORM="wayland")
            processes.append(subprocess.Popen([str(root.parent / "tests/integration/testSwipeWindows")],
                                              env=client_env, stdout=log, stderr=log))
            wait_for(lambda s: len([w for w in s["windows"] if w["caption"].startswith("Swipe ")]) == 2,
                     "Test windows mapped")
            assert call("/SwipeTest", "org.kde.kwin.SwipeTest.minimizeWindow", "Swipe Minimized") == "true"

            if lock_acquisition:
                run_lock_acquisition_checks()
                print("All isolated lock-acquisition checks passed", flush=True)
                return

            # The old stream has no end/cancel; a fresh begin must reset it.
            for fingers in (3, 4):
                call("/SwipeTest", "org.kde.kwin.SwipeTest.beginSwipe", 3)
                call("/SwipeTest", "org.kde.kwin.SwipeTest.updateSwipe", 0, 40)
                call("/SwipeTest", "org.kde.kwin.SwipeTest.beginSwipe", fingers)
                call("/SwipeTest", "org.kde.kwin.SwipeTest.updateSwipe", 0, 1)
                call("/SwipeTest", "org.kde.kwin.SwipeTest.finishSwipe", False)
                state = wait_for(inactive, "Interrupted swipe cancellation settles")
                assert inactive(state) and not state["showingDesktop"] and state["desktop"] == 1, state
            print("PASS: new three/four-finger begins discard an unfinished custom swipe", flush=True)

            # Reload a real effect while its custom UP stream is still active.
            call("/SwipeTest", "org.kde.kwin.SwipeTest.beginSwipe", 3)
            call("/SwipeTest", "org.kde.kwin.SwipeTest.updateSwipe", 0, -40)
            call("/Effects", "org.kde.kwin.Effects.reconfigureEffect", "kwin_gestures")
            for _ in range(10):
                call("/SwipeTest", "org.kde.kwin.SwipeTest.updateSwipe", 0, -40)
            call("/SwipeTest", "org.kde.kwin.SwipeTest.finishSwipe", False)
            time.sleep(.4)
            state = snapshot()
            assert state["desktop"] == 1 and inactive(state) and not state["showingDesktop"], state
            swipe(-400)
            wait_for(lambda s: s["overviewOwnsScreen"], "Fresh UP after interrupted reload")
            swipe(400)
            wait_for(inactive, "Close Overview after reload recovery")
            print("PASS: mid-swipe reload blocks native desktop switching and fresh swipes recover", flush=True)

            call("/SwipeTest", "org.kde.kwin.SwipeTest.beginSwipe", 3)
            call("/SwipeTest", "org.kde.kwin.SwipeTest.updateSwipe", 0, 0)
            for _ in range(10):
                call("/SwipeTest", "org.kde.kwin.SwipeTest.updateSwipe", -40, 0)
            call("/SwipeTest", "org.kde.kwin.SwipeTest.finishSwipe", False)
            wait_for(lambda s: s["desktop"] == 2, "Unclaimed three-finger horizontal after jitter")
            swipe(x=400, fingers=4)
            wait_for(lambda s: s["desktop"] == 1 and "slide" not in s["activeEffects"], "Return from horizontal navigation")
            print("PASS: tentative vertical candidates do not swallow unclaimed horizontal swipes", flush=True)

            call("/SwipeTest", "org.kde.kwin.SwipeTest.beginSwipe", 4)
            call("/SwipeTest", "org.kde.kwin.SwipeTest.updateSwipe", -40, 0)
            call("/Effects", "org.kde.kwin.Effects.reconfigureEffect", "kwin_gestures")
            for _ in range(9):
                call("/SwipeTest", "org.kde.kwin.SwipeTest.updateSwipe", -40, 0)
            call("/SwipeTest", "org.kde.kwin.SwipeTest.finishSwipe", False)
            wait_for(lambda s: s["desktop"] == 2, "Unclaimed native swipe survives reload")
            swipe(x=400, fingers=4)
            wait_for(lambda s: s["desktop"] == 1 and "slide" not in s["activeEffects"], "Return after native reload check")
            print("PASS: reload preserves an unclaimed native four-finger swipe", flush=True)

            # Separate calls allow timers, effects and other events to run between
            # irregular movement updates; timestamps alone do not simulate this.
            call("/SwipeTest", "org.kde.kwin.SwipeTest.beginSwipe", 3)
            for x, y in [(0, 0), (.5, 0), (0, -1), (0, -3), (0, -4), (1, -8), (-1, -24)]:
                call("/SwipeTest", "org.kde.kwin.SwipeTest.updateSwipe", x, y)
                time.sleep(0.01)
            state = snapshot()
            assert inactive(state) and not state["showingDesktop"] and state["desktop"] == 1, state
            call("/SwipeTest", "org.kde.kwin.SwipeTest.finishSwipe", False)
            wait_for(lambda s: s["overviewOwnsScreen"], "Streamed UP after sideways jitter")
            swipe(400)
            wait_for(inactive, "Close streamed Overview")
            print("PASS: irregular streamed UP survives initial jitter and waits for release", flush=True)

            call("/SwipeTest", "org.kde.kwin.SwipeTest.beginSwipe", 3)
            for x, y in [(.5, 0), (0, -10), (0, -30)]:
                call("/SwipeTest", "org.kde.kwin.SwipeTest.updateSwipe", x, y)
                time.sleep(0.01)
            call("/SwipeTest", "org.kde.kwin.SwipeTest.finishSwipe", True)
            time.sleep(0.1)
            assert inactive(snapshot()), snapshot()
            print("PASS: cancelling a streamed swipe prevents its desktop action", flush=True)

            swipe(400)
            state = wait_for(lambda s: s["showingDesktop"], "DOWN shows desktop")
            assert state["desktop"] == 1, state
            windows = {w["caption"]: w for w in state["windows"]}
            assert windows["Swipe Normal"]["hiddenByShowDesktop"], state
            assert windows["Swipe Minimized"]["minimized"], state
            print("PASS: three-finger DOWN shows desktop without switching desktops", flush=True)
            swipe(-400)
            state = wait_for(lambda s: not s["showingDesktop"], "UP restores")
            assert inactive(state), state
            windows = {w["caption"]: w for w in state["windows"]}
            assert not windows["Swipe Normal"]["hiddenByShowDesktop"], state
            assert not windows["Swipe Normal"]["minimized"], state
            assert windows["Swipe Minimized"]["minimized"], state
            print("PASS: UP restores only", flush=True)
            print("PASS: previously minimized window stays minimized", flush=True)
            swipe(-400)
            wait_for(lambda s: s["overviewOwnsScreen"] and s.get("overviewPartialActivationFactor") == 1, "UP opens Overview")
            print("PASS: UP opens real Overview", flush=True)
            # Match a real window, keeping this check about Overview's search state
            # rather than launching unrelated KRunner services in the private session.
            assert call("/SwipeTest", "org.kde.kwin.SwipeTest.setSearch", "Swipe Normal") == "true"
            swipe(400)
            state = wait_for(inactive, "DOWN closes Overview with search text")
            assert not state["showingDesktop"], state
            print("PASS: DOWN closes Overview with search text and does not show desktop", flush=True)

            call("/SwipeTest", "org.kde.kwin.SwipeTest.setShowingDesktop", True)
            # Raise UP's threshold, explicitly reload and prove the changed
            # binding is active before restoring it. Keep UP claimed so native
            # gestures cannot clear Show Desktop independently of this action.
            config_path = root / "config/kwingestures.yml"
            valid_config = config_path.read_text()
            raised_threshold = valid_config.replace("threshold: 20", "threshold: 10000", 1)
            assert raised_threshold != valid_config
            config_path.write_text(raised_threshold)
            call("/Effects", "org.kde.kwin.Effects.reconfigureEffect", "kwin_gestures")
            swipe(-40)
            wait_for(lambda s: s["showingDesktop"] and "slide" not in s["activeEffects"],
                     "Raised UP threshold is effective after explicit reload")
            config_path.write_text(valid_config)
            call("/Effects", "org.kde.kwin.Effects.reconfigureEffect", "kwin_gestures")
            swipe(-400)
            wait_for(lambda s: not s["showingDesktop"] and inactive(s), "External desktop state survives reload")
            print("PASS: external Show Desktop and config reload are respected", flush=True)
            assert call("/SwipeTest", "org.kde.kwin.SwipeTest.setOverview", True) == "true"
            wait_for(lambda s: s["overviewOwnsScreen"], "External Overview")
            swipe(400)
            wait_for(inactive, "Close external Overview")
            print("PASS: externally opened Overview closes", flush=True)

            config_path = root / "config/kwingestures.yml"
            valid_config = config_path.read_text()
            config_path.write_text(valid_config + "\n    - type: swipe\n      fingers: 3\n      direction: up\n      actions: [{ desktop_swipe: up }]\n")
            call("/Effects", "org.kde.kwin.Effects.reconfigureEffect", "kwin_gestures")
            assert "desktop_swipe conflicts with swipe binding" in (root / "kwin.log").read_text()
            call("/SwipeTest", "org.kde.kwin.SwipeTest.setShowingDesktop", True)
            swipe(-400)
            wait_for(lambda s: not s["showingDesktop"], "Restore after rejected reload")
            time.sleep(0.15)
            assert inactive(snapshot()), snapshot()
            config_path.write_text(valid_config)
            call("/Effects", "org.kde.kwin.Effects.reconfigureEffect", "kwin_gestures")
            print("PASS: conflicting reload is rejected and the last valid bindings remain active", flush=True)

            before = snapshot()
            swipe(400, cancel=True)
            swipe(5)
            time.sleep(0.2)
            after = snapshot()
            assert after["showingDesktop"] == before["showingDesktop"] and inactive(after), after
            assert after["desktop"] == before["desktop"], after
            print("PASS: cancelled and short swipes have no effect", flush=True)

            call("/SwipeTest", "org.kde.kwin.SwipeTest.swipeThenShowDesktop")
            wait_for(lambda s: not s["showingDesktop"] and inactive(s), "Deferred state recheck")
            print("PASS: queued action rechecks state after input dispatch", flush=True)

            swipe(400, fingers=4)
            wait_for(lambda s: s["overviewOwnsScreen"] and s.get("gridPartialActivationFactor") == 1,
                     "Native four-finger Grid View")
            swipe(400)
            time.sleep(0.2)
            state = snapshot()
            assert state["gridPartialActivationFactor"] == 1 and state["overviewOwnsScreen"], state
            call("/SwipeTest", "org.kde.kwin.SwipeTest.setOverview", False)
            wait_for(inactive, "Close Grid View")
            print("PASS: Grid View is guarded and native four-finger vertical gesture works", flush=True)

            call("/SwipeTest", "org.kde.kwin.SwipeTest.swipeThenUnload")
            time.sleep(0.2)
            state = snapshot()
            assert not state["showingDesktop"], state
            assert call("/Effects", "org.kde.kwin.Effects.isEffectLoaded", "kwin_gestures") == "false"
            assert call("/Effects", "org.kde.kwin.Effects.loadEffect", "kwin_gestures") == "true"
            print("PASS: unloading cancels queued desktop operation; candidate reloads", flush=True)

            swipe(x=-400, fingers=4)
            wait_for(lambda s: s["desktop"] != before["desktop"], "Native four-finger desktop navigation")
            print("PASS: unclaimed four-finger desktop swipe still works", flush=True)

            # Missing Overview must not load/unload unrelated effects or show the desktop.
            call("/Effects", "org.kde.kwin.Effects.unloadEffect", "overview")
            wait_for(lambda s: not s["overviewLoaded"], "Unload Overview")
            swipe(-400)
            time.sleep(0.2)
            state = snapshot()
            assert not state["overviewLoaded"] and not state["showingDesktop"], state
            print("PASS: missing Overview fails safely", flush=True)
            assert call("/Effects", "org.kde.kwin.Effects.loadEffect", "overview") == "true"
            wait_for(lambda s: s.get("delegateStatus") == 1, "Reload Overview QML")
            assert call("/SwipeTest", "org.kde.kwin.SwipeTest.invalidateOverviewDelegate") == "true"
            swipe(-400)
            time.sleep(0.2)
            state = snapshot()
            assert inactive(state) and state["overviewPartialActivationFactor"] == 0, state
            print("PASS: unready Overview QML does not leave a false active state", flush=True)
            print("All isolated-compositor checks passed", flush=True)
        finally:
            for process in reversed(processes):
                if process.poll() is None:
                    process.terminate()
                    try:
                        process.wait(timeout=3)
                    except subprocess.TimeoutExpired:
                        process.kill()
                        process.wait()


def run_lock_acquisition_checks():
    before = snapshot()
    assert not before["inputLocked"] and inactive(before) and not before["showingDesktop"], before
    result = json.loads(call("/SwipeTest", "org.kde.kwin.SwipeTest.swipeThenLock"))
    assert result.get("lockAccepted"), result
    acquiring = result["beforeDispatch"]
    assert acquiring["inputLocked"] and not acquiring["screenLocked"], result
    print("PASS: real native lock acquisition precedes the effects locked state", flush=True)
    state = result["afterDispatch"]
    assert state["inputLocked"] and not state["showingDesktop"] and inactive(state), result
    print("PASS: queued desktop action is blocked during lock acquisition", flush=True)
    state = result["afterLockedInput"]
    assert state["inputLocked"] and not state["showingDesktop"] and inactive(state), result
    assert state["desktop"] == before["desktop"], result
    print("PASS: native input filters block additional swipes during lock acquisition", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--baseline", action="store_true", help="Check built-in Overview without loading the candidate")
    mode.add_argument("--lock-acquisition", action="store_true", help="Check native lock acquisition before the greeter completes")
    parser.add_argument("--inside-session", type=Path, help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.inside_session:
        assert os.environ.get("KWIN_GESTURES_INTEGRATION_TEST") == "1"
        run_session(args.inside_session, args.baseline, args.lock_acquisition)
        return

    build = args.build_dir.resolve()
    for relative in ("src/kwin/kwin_gestures.so", "tests/integration/kwin_gestures_test_driver.so",
                     "tests/integration/testSwipeWindows"):
        if not (build / relative).is_file():
            parser.error(f"Missing {relative}; build with BUILD_KWIN_INTEGRATION_TESTS=ON first")
    # Keep logs in the ignored build directory for failed-run diagnosis.
    root = Path(tempfile.mkdtemp(prefix="integration-", dir=build))
    for name in ("config", "data", "cache", "state", "runtime", "plugins/kwin/effects/plugins"):
        (root / name).mkdir(parents=True, mode=0o700)
    plugins = root / "plugins/kwin/effects/plugins"
    shutil.copy2(build / "src/kwin/kwin_gestures.so", plugins)
    shutil.copy2(build / "tests/integration/kwin_gestures_test_driver.so", plugins)
    source = Path(__file__).resolve().parents[2]
    shutil.copy2(source / "examples/kwingestures-windows11-swipes.yml", root / "config/kwingestures.yml")
    (root / "config/kwinrc").write_text("[Desktops]\nNumber=4\nRows=2\n[Plugins]\noverviewEnabled=true\n")
    (root / "config/kscreenlockerrc").write_text(
        "[Daemon]\nAutolock=false\nLockOnResume=false\n")
    env = dict(os.environ, XDG_CONFIG_HOME=str(root / "config"), XDG_DATA_HOME=str(root / "data"),
               XDG_CACHE_HOME=str(root / "cache"), XDG_RUNTIME_DIR=str(root / "runtime"),
               XDG_STATE_HOME=str(root / "state"),
               QT_PLUGIN_PATH=str(root / "plugins"), QT_QPA_PLATFORM="offscreen", QT_QPA_PLATFORMTHEME="generic",
               LIBGL_ALWAYS_SOFTWARE="1", KWIN_COMPOSE="O2", KWIN_GESTURES_INTEGRATION_TEST="1")
    for name in ("WAYLAND_DISPLAY", "DISPLAY", "SESSION_MANAGER", "DBUS_SESSION_BUS_ADDRESS",
                 "DBUS_STARTER_ADDRESS", "DBUS_STARTER_BUS_TYPE", "KWIN_DBUS_SERVICE_SUFFIX"):
        env.pop(name, None)
    print(f"Isolated test logs: {root}", flush=True)
    # Regular files prevent activated services from keeping a captured pipe open.
    with (root / "runner.log").open("w") as log:
        command = ["dbus-run-session", "--", sys.executable, str(Path(__file__).resolve()),
                   "--build-dir", str(build), "--inside-session", str(root)]
        if args.baseline:
            command.append("--baseline")
        if args.lock_acquisition:
            command.append("--lock-acquisition")
        process = subprocess.Popen(command,
                                   env=env, stdout=log, stderr=log, start_new_session=True)
        try:
            result = process.wait(timeout=60)
        except subprocess.TimeoutExpired:
            result = 124
        finally:
            # Also clean up private-session descendants, never the user's compositor.
            try:
                os.killpg(process.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
            try:
                process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid, signal.SIGKILL)
                process.wait()
    output = (root / "runner.log").read_text()
    print("\n".join(line for line in output.splitlines() if line.startswith(("PASS:", "All isolated"))))
    if result:
        print(output[-5000:])
        print((root / "kwin.log").read_text()[-6000:])
    raise SystemExit(result)


if __name__ == "__main__":
    main()
