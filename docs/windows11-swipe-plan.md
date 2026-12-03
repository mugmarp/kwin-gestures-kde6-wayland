# Windows 11 swipe implementation

Scope: touchpad swipes only. Do not change tapping, hold, pinch, device settings,
the installed plugin, or the user's live configuration in this implementation phase.
Baseline: local commit `23bf63a` (KWin/kwin-dev 6.6.7).
Implementation branch: `codex/windows11-stateful-swipes`. Work is kept separate
from `main` and `fix/stateful-gestures-comprehensive`; no merge or push is part
of this implementation.

## Phase 1: completed vertical swipes

Add an opt-in native action, `desktop_swipe: up` or `desktop_swipe: down`.
It runs on gesture end, after the configured distance threshold, and selects one
operation using actual compositor state. No swipe history or cached desktop flag.

| Current state | UP | DOWN |
| --- | --- | --- |
| Workspace | Open Overview | Enable Show Desktop |
| Show Desktop | Restore windows | No-op |
| Overview | No-op | Close Overview |
| Grid, transition, other fullscreen effect, locked or unavailable | No-op | No-op |

The four non-no-op transitions follow the Windows 11 manual below. Repeated same
direction no-ops are a conservative implementation policy pending Windows reference
testing, not a claim of verified Windows behavior. Grid has no direct Windows
equivalent and is deliberately guarded in this phase.

Use `Workspace::showingDesktop()` and `setShowingDesktop(bool)`, preserving windows
that were already minimized. Obtain Overview with `effects->findEffect("overview")`;
use its Qt properties to distinguish Overview, Grid, and gesture transitions, and
its `activate`/`deactivate` slots for explicit actions. Defer execution until outside
input dispatch; re-read state there. Pending requests must be cancelled when the
controller is destroyed. Missing Overview must fail without toggling unrelated effects.

Acceptance: down/up restores only; up/down closes Overview only; keyboard/panel
state changes and config reload are respected; short/cancelled swipes do nothing;
each accepted swipe dispatches at most one native operation. Unit tests use a fake
compositor through the real YAML parser and gesture recognizer. Compile the real
KWin adapter as well. Live validation is separate from mocked tests.

## Phase 2: compositor integration and motion

Status: isolated-compositor integration implemented and exercised. See the
[runner instructions](../tests/integration/README.md) and results below. Continuous
motion, physical-device checks, and Windows reference checks remain outstanding.

Validate the candidate build in a controlled session before installing. Cover
Overview opened by keyboard, Show Desktop opened externally, pre-minimized windows,
search text, missing Overview, rapid swipes, effect shutdown, and locking. Native
KWin Overview state switches before its visual animation completes, so exact
animation-busy detection needs further validation; property checks do not establish
that all visual animations have settled.

Audit interaction with the native gesture recognizer: unclaimed four-finger swipes
must retain built-in behavior, claimed three-finger swipes must cancel built-in
desktop switching. Evaluate continuous progress/reversal separately; phase 1 only
implements completed-swipe outcomes. Do not relabel shortcut-based animation as
finger-tracked animation. Verify Windows repeated/rapid gesture semantics against
a real Windows reference before claiming full parity.

## Phase 3: horizontal swipes

Implement directional three-finger app switching after verifying Windows selection,
hold/release and reversal behavior. Preserve native four-finger desktop navigation
where it matches the reference. Do not map both horizontal directions to the same
forward-only shortcut. Separate gesture behavior from app-switcher visual style.

## Phase 4: compatibility and release

Build the KWin adapter in CI against supported KWin versions. The 6.3/6.5
event-API boundary is now corrected and checked with separate 6.3.4, 6.4.5 and
6.6.7 builds; see the compatibility results below. Remote CI execution, a dedicated
6.5 package build and runtime checks on older versions remain outstanding.
Ship a reviewable config
migration that replaces conflicting vertical bindings and leaves all other input
behavior alone. Installation/live configuration is a separate step.

## Evidence

- [Microsoft touchpad defaults](https://support.microsoft.com/en-us/windows/hardware/input-devices/touch-gestures-for-windows)
- [Acer Windows 11 manual, printed page 21](https://global-download.acer.com/GDFiles/Document/User%20Manual%20W11/User%20Manual%20W11_Acer_1.0_A_A.pdf?BC=ACER&LC=en&OS=ALL&SC=EMEA_27&Step1=ULTRA-THIN&Step2=SWIFT&Step3=SF114-34&acerid=637691112630418014): UP opens Task View; DOWN exits Task View; DOWN shows desktop; UP restores windows.
- [KWin 6.6.7 Overview slots and properties](https://github.com/KDE/kwin/blob/v6.6.7/src/plugins/overview/overvieweffect.h)
- [KWin Overview state transitions](https://github.com/KDE/kwin/blob/v6.6.7/src/plugins/overview/overvieweffect.cpp)
- [Native virtual desktop swipes](https://github.com/KDE/kwin/blob/v6.6.7/src/virtualdesktops.cpp#L827)
- [Show Desktop implementation](https://github.com/KDE/kwin/blob/v6.6.7/src/workspace.cpp#L1703)

## Candidate configuration

See `examples/kwingestures-windows11-swipes.yml`. Replace the old three-finger
vertical bindings; do not append these to conflicting existing entries. Distance
20 is a starting value in recognizer delta units, not a measured Windows threshold.
`desktop_swipe` only accepts `up`/`down`, `on: end`, and no repeat interval.
It must be the only action in a swipe gesture with the same direction.
The parser also rejects other swipe bindings whose finger ranges and directions
overlap a `desktop_swipe` binding, including `any` and `up_down` aliases. Conditions
and speed are not treated as proof of exclusion. Consolidate these entries instead
of relying on their order; legacy bindings without `desktop_swipe` keep their
existing overlap behavior. Rejected reloads retain the last valid configuration.
Swipe recognition now waits for five units of net movement before selecting an
axis, discarding directional candidates, or emitting updates. It delivers buffered
movement once when the axis settles. This prevents tiny sideways/zero/opposite
initial updates from disabling a later vertical swipe, at the cost of that initial
deadband for custom swipe updates. Hold and pinch recognition are unchanged.

## Phase 1 validation

The native plugin and `testDesktopSwipe` build against the installed KWin 6.6.7
and Qt 6.10.2. The new QtTest suite reports 16 passes (including setup/cleanup),
covering the real YAML-to-recognizer path with a fake desktop controller. These
are not live-compositor or Windows-reference results. No plugin was installed or
loaded and the user's configuration was not changed. The legacy test suite has
not been validated by this phase.

```sh
cmake -S . -B build-stateful-swipes -DBUILD_TESTS=ON -DBUILD_KWIN_EFFECT=ON -DCMAKE_BUILD_TYPE=Debug -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build-stateful-swipes --target testDesktopSwipe kwin_gestures -j 3
ctest --test-dir build-stateful-swipes -R '^desktop_swipe$' --output-on-failure
```

## Initial phase 2 integration results (2026-12-01)

The opt-in driver sends synthetic swipe events through the real input spies and
filters in a virtual KWin 6.6.7 instance. A private D-Bus session and separate XDG
directories isolate it from the user's compositor. The runner verifies the staged
candidate binary in the compositor's process mappings. Neither the candidate nor
the driver is installed; the normal configuration is unchanged.

The candidate passed 14 integration checks:

- DOWN shows desktop without changing the virtual desktop; UP restores only.
- A window minimized before Show Desktop stays minimized after restoration.
- UP opens real Overview; DOWN closes it with nonempty, matching window-search
  text and does not also show the desktop.
- Externally set Show Desktop survives config reload and is respected by UP.
- Externally opened Overview closes on DOWN.
- Cancelled and below-threshold swipes do nothing.
- A queued action uses compositor state changed after input dispatch.
- Three-finger swipes leave Grid View alone; native four-finger Grid View works.
- Unloading the candidate cancels its queued action; reloading succeeds.
- Unclaimed native four-finger horizontal desktop navigation still works.
- Missing Overview fails without toggling unrelated effects.
- Unready Overview QML does not leave the effect falsely marked active.

The readiness check exposed a startup edge case: Overview updates its toggle
state before constructing views, and activation while its asynchronous QML is not
ready can leave state active without visible views. The native controller now
checks the QML delegate before activation; a failed-delegate integration test
exercises that guard.

A separate baseline run opens and closes stock Overview without the candidate.
The isolated environment must keep activities enabled. A no-match search that
launched KRunner services aborted inside Qt's cross-thread QML handling; that path
remains unvalidated and is not included in the passing search check. Physical
touchpad/libinput behavior, lockscreen integration, visual animation timing and
continuous reversal still need validation. No claim of complete Windows parity.

Reproduce using `tests/integration/README.md`. The original 16-pass unit suite was
also rerun successfully. The legacy tests are still outside this validation.

## Audit hardening results (2026-12-01)

Following the audit of commit `5411d94`:

- Reject duplicate or overlapping desktop swipe bindings during YAML loading,
  including legacy shortcut entries, direction aliases and finger ranges. Reject
  rather than assuming that speed or application conditions are mutually exclusive.
- Retain swipe candidates through sub-five-unit initial movement and deliver the
  buffered displacement when the axis settles. Regression cases cover zero,
  sideways, opposite-direction and diagonal preludes, small-update accumulation,
  cancellation/reset and jitter that never leaves the deadband.
- Exercise irregular streams over separate D-Bus calls with pauses, verify
  release-only execution/cancellation, and reject a conflicting reload while
  retaining the last valid native bindings. The compositor suite now passes
  17 checks rather than the original 14.
- Update legacy tests to the current provider, independent condition-negation,
  action lifecycle, threshold-range and signal APIs. Preserve their condition,
  interval, direction and early-blocking coverage without changing production
  hold/pinch behavior. All six CTest targets pass after a complete native build
  and in a fresh library-only build. The desktop-swipe QtTest binary reports
  31 passes including setup/cleanup.
- Add an Ubuntu 26.04 CI job that compiles the native plugin and integration
  fixtures and runs unit tests. The existing library-only job remains. The
  workflow parses locally but has not been pushed or executed on GitHub; virtual
  compositor checks remain explicit local runs, not implied CI results.

No merge, push, installation or live configuration change was performed. The
initial deadband changes when custom swipe updates begin; it is documented above.
Thresholds still accumulate absolute travel after recognition, so full reversal
semantics and net-displacement thresholds remain a Windows-reference decision.
Continuous animation, directional app switching, four-finger vertical parity,
physical-device/lockscreen validation, version compatibility and the no-match
KRunner search issue remain unfinished. These results establish the repaired
vertical-swipe paths, not complete Windows gesture parity.

## Compatibility results and horizontal investigation (2026-12-01)

Separate the KWin 6.3 keyboard/device API check from the gesture event API check,
which starts at 6.5 beta (6.4.90). Repair the older cancellation dispatch to use
callables with timestamps, as required by 6.3/6.4. This adapts existing hold,
swipe and pinch cancellation calls without changing their behavior or adding
new input mappings. Use headers from the selected KWin include directory.

The complete native build and all six unit suites pass against staged Ubuntu
KWin 6.3.4 and 6.4.5 headers and libraries, using the current host's dependencies.
The installed KWin 6.6.7 native build and six unit suites also pass, and all
17 isolated-compositor checks pass after the compatibility changes. The pinned
[compatibility runner](../tests/compatibility/run.py) checks for accidental
installed-header use. Its 6.4.5 build supplements one missing development-package
header with the exact upstream source. This is a build check, not compositor
runtime validation on either older desktop. The CI matrix is added but unpushed.
See [technical details](technical-changes.md).

Horizontal swipe implementation remains pending. Microsoft's current touchpad
reference documents app switching with three fingers left/right but does not
define held selection, release or reversal. No Windows reference device is
available from the user. Do not invent those semantics or label a shortcut
approximation as parity.

[KWin 6.6.7 TabBox source](https://github.com/KDE/kwin/blob/v6.6.7/src/tabbox/tabbox.cpp)
confirms that `navigatingThroughWindows` performs a single step when the
shortcut's modifier is not depressed. Calling the shortcut does not itself
establish a gesture-owned persistent switcher. The installed development package
does not export TabBox headers. The public effects API exposes current selection,
selection changes and closing, but no matching switcher-opening method. These
facts rule out assuming that the existing shortcut action already provides the
required lifecycle. No horizontal binding or synthetic held modifier was added.

## Lock acquisition and remote CI (2026-12-02)

The first pushed branch check passed all four GitHub Actions jobs:
[Test run for 9f34d6a](https://github.com/mugmarp/kwin-gestures-kde6-wayland/actions/runs/46886039044).
The user explicitly authorized enabling the previously manually disabled `Test`
workflow. Other workflows were left unchanged, and a manual-run trigger was added.
No merge or installation took place.

Further isolated testing found that `EffectsHandler::isScreenLocked()` reports
only `Locked`, while `WaylandServer::isScreenLocked()` includes `AcquiringLock`.
A completed DOWN queued before lock acquisition could therefore enable Show
Desktop after input was already blocked. The new regression failed on that exact
state change before the fix. The desktop controller now checks the input lock
as well as the effects lock, suppressing actions throughout acquisition.

The separate lock-acquisition mode exercises actual native locking and real queued
plugin work without faking lock state. It has three passing checks: input locking
precedes the effects locked flag, the queued desktop action stays blocked, and
additional native input swipes have no desktop/effect side effects. Both the
private KWin and its D-Bus-activated services use the private system-bus address,
so this test cannot change the host logind session's locked hint.

Full displayed-lockscreen, authentication and unlock recovery checks remain
outstanding: the greeter's layer-shell integration failed in the private session.
The passing checks dispatch work during acquisition before greeter I/O and then
terminate the private session. No keyboard/tap events or password changes are
involved. See the [runner instructions](../tests/integration/README.md).

Primary source distinction:
[effects locked state](https://github.com/KDE/kwin/blob/v6.6.7/src/effect/effecthandler.cpp),
[native input locked state](https://github.com/KDE/kwin/blob/v6.6.7/src/wayland_server.cpp).

## Interrupted swipe and reload fixes (2026-12-03)

The re-audit reproduced two lifecycle failures despite the existing passing
suites. A missing end event left old recognition active: a new one-unit
three/four-finger gesture could execute the old three-finger DOWN action. A real
effect reload during an UP stream discarded its custom ownership and let the
remaining movement switch from virtual desktop 1 to 3. The original successful
reload check used general KWin reconfiguration, which did not force this effect
to reload.

A fresh swipe begin now cancels unfinished swipe recognition before evaluating
the new finger count. The native filter keeps separate physical swipe state
through release, independently of the currently loaded recognizer. Reload
cancels recognition while retaining any existing claim; lock acquisition
cancels recognition and blocks the interrupted stream. A new begin cancels the
old native stream before starting afresh. Orphaned recognition therefore cannot
turn a short or four-finger gesture into an old three-finger action.

Claimed streams stay consumed even if their candidates disappear. Initial
deadband buffering remains tentative: it does not permanently capture an
unbound horizontal stream. Unclaimed native four-finger streams continue across
reload. Hold and pinch method bodies, tapping settings and the installed plugin
are unchanged. Cancellation actions belonging to interrupted custom swipes
receive their normal cancellation notification.

The three new recognizer regression rows fail before the fix and pass afterward.
The desktop-swipe QtTest suite now reports 34 passes including setup/cleanup.
The isolated candidate suite passes 21 checks, the acquisition suite passes its
three checks, and stock Overview passes its baseline. All six unit targets and
the native builds against KWin 6.3.4, 6.4.5 and 6.6.7 pass locally.

The reload check now explicitly reloads the effect, raises UP's threshold,
verifies the changed binding, then restores the original threshold and verifies
restoration. It retains the rejected-reload regression as a separate case.
Reversal selection and accumulated-travel thresholds remain the documented
motion limitations; no unverified Windows policy was introduced in this fix.
Physical-device, full lockscreen authentication/unlock and horizontal Windows
reference validation remain outstanding. No merge or installation is part of
these fixes.
