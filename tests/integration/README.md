# Isolated KWin swipe checks

This opt-in suite starts a virtual KWin on a private D-Bus session, stages the
candidate binary in a private Qt plugin directory, and uses separate XDG config,
data, state, cache and runtime directories. It never installs a plugin, sends
commands to the user's D-Bus session, or changes the live gesture configuration.
The system-bus address and the private bus's service-activation environment are
also redirected to the private bus, preventing contact with the host's logind
session. The runner does not update systemd's activation environment.

Requires KWin 6.5+ development files, Qt Widgets/QML, Python 3, `qdbus6`,
`dbus-run-session`, `dbus-update-activation-environment`, and a functioning virtual
KWin renderer. Validated on KWin
6.6.7 / Qt 6.10.2. Run from the repository root:

```sh
cmake -S . -B build-stateful-swipes -DBUILD_TESTS=ON -DBUILD_KWIN_EFFECT=ON -DBUILD_KWIN_INTEGRATION_TESTS=ON -DCMAKE_BUILD_TYPE=Debug -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build-stateful-swipes --target kwin_gestures kwin_gestures_test_driver testSwipeWindows -j 3
python3 tests/integration/run.py --build-dir build-stateful-swipes --baseline
python3 tests/integration/run.py --build-dir build-stateful-swipes
python3 tests/integration/run.py --build-dir build-stateful-swipes --lock-acquisition
```

The driver is not installed and refuses loading unless
`KWIN_GESTURES_INTEGRATION_TEST=1`. Do not load it into a normal desktop session.
The runner checks `/proc/<private-kwin-pid>/maps` to verify the staged candidate
was actually loaded, and retains logs under `build-stateful-swipes/integration-*`.
Synthetic events enter KWin's input spies and filters; they do not emulate the
touchpad hardware or libinput recognition. No tap, hold or pinch events are sent.
The irregular-stream regression sends begin/update/end over separate D-Bus calls
with pauses, allowing real event-loop work between updates. It checks initial
sideways jitter, release-only execution, and cancellation. A conflicting-reload
case confirms the parser rejects overlapping bindings and retains the last valid
configuration. The expanded candidate run currently has 21 checks.

The lifecycle checks begin a fresh three/four-finger stream without ending the
old custom swipe, reload midway through a claimed UP swipe, and verify normal
swipes recover. A claimed stream stays blocked through physical release even
when recognition is cancelled or its configuration is replaced. Tentative
deadband buffering does not permanently claim unbound horizontal gestures, and
reload preserves an unclaimed native four-finger desktop swipe.

Successful reload uses `/Effects` `reconfigureEffect("kwin_gestures")`, raises
UP's threshold and proves the changed binding takes effect before restoring it.
A general `/KWin` reconfigure does not force an existing effect to reload.
Rejected reloads still retain the previous valid configuration.

The private compositor keeps activities support enabled: disabling it caused
Overview to crash during QML construction. The search check uses text matching a
real test window. A no-match search activated KRunner services and caused a Qt
cross-thread abort in this private environment; that path is not covered by the
passing check and remains to be investigated. Physical gesture feel, visual
animation timing and Windows reference behavior remain separate tests.

The separate `--lock-acquisition` run has three checks. It uses the real private
screen locker to enter `AcquiringLock`, verifies that KWin's input lock is active
before its effects API reports a completed lock, drains the queued swipe action,
and sends additional swipes through the real native filters. This reproduced a
queued DOWN enabling Show Desktop during lock acquisition before the controller
was changed to check the input lock too. The runner's modes are mutually exclusive.

This is not a complete lock/unlock test. The driver dispatches queued Qt metacalls
while native acquisition is active, before greeter I/O, then the runner terminates
the private session. It does not authenticate, unlock, synthesize keyboard events,
or modify password requirements. The normal greeter failed to initialize its
layer-shell integration in this environment. A displayed lockscreen, authentication,
and gesture recovery after a real unlock therefore remain unvalidated.

Do not register this suite as an ordinary unit test or install the driver. The
explicit invocation and private session are essential to its isolation.
