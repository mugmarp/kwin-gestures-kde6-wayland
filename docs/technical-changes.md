# KWin API compatibility

KWin's input APIs changed in separate releases. Keyboard and virtual-device
changes in 6.3 must not select the gesture event API introduced in 6.5.

| API | Version check | Adaptation |
| --- | --- | --- |
| Ordered input filters | `KWIN_6_2_OR_GREATER`, from 6.1.90 | Install before the global shortcut filter; older versions use a prepended filter with explicit lock checks. |
| Keyboard/button enums and virtual-device methods | `KWIN_6_3_OR_GREATER`, from 6.2.90 | Use namespace-level key/button states and the newer `InputDevice` interface. |
| Gesture event structs and dispatch | `KWIN_6_5_OR_GREATER`, from 6.4.90 | Use `Pointer*Gesture*Event` pointers and member-function dispatch. |

KWin 6.3 and 6.4 still declare gesture callbacks with finger counts, deltas and
`std::chrono::microseconds` arguments. Their `processSpies` and `processFilters`
accept a callable taking one spy/filter. Cancellation therefore uses lambdas that
pass the timestamp by value. KWin 6.5 uses the event pointer instead. The same
API adaptation is required for hold, swipe and pinch cancellation; it does not
change recognition rules, timing, configured actions or tapping settings.

Headers use the include directory exported by `KWin::kwin`, such as
`<input_event.h>`, rather than assuming `/usr/include/kwin` is the selected KWin.
This matters when checking another version in a private staging directory.

The existing hold-update timer is unchanged. It is an internal plugin mechanism,
not a KWin `holdGestureUpdate` callback. Existing screen-lock/filter ordering is
also unchanged. These build checks do not establish lockscreen behavior.

## Reproducible checks

Install the normal build dependencies, including Python 3 and `dpkg-deb`, then run:

```sh
python3 tests/compatibility/run.py --version 6.3
python3 tests/compatibility/run.py --version 6.4
```

The runner downloads checksum-pinned Ubuntu `kwin-dev` and `libkwin6` packages
for 6.3.4 and 6.4.5, extracts them under the ignored
`build-stateful-swipes/compatibility` directory, configures separate native
builds, builds all targets and runs all six unit suites. It checks compiler
dependency files for accidental use of the installed KWin headers. Nothing is
installed, and neither older plugin is loaded into a compositor.

Ubuntu's 6.4.5 development package omits `a11ykeyboardmonitor.h`, which its
`keyboard_input.h` includes. The runner supplements it with the exact upstream
6.4.5 header, also checksum-pinned, only in that isolated build. Normal builds
receive no fallback header or packaging workaround.

These are builds against older KWin headers and libraries using the host's newer
Qt, KDE Frameworks and compiler. They are not full older-distribution tests or
runtime compositor tests. KWin 6.5 is source-checked at the API boundary but has
not received its own package build. Versions below 6.3 have not been validated
by this phase, and future versions are not implied supported.

The CI matrix runs those two checks alongside the normal Ubuntu 26.04 native
build. Remote results require a push; local success is not a GitHub CI result.
For native runtime checks on the installed 6.6.7 version, see the separate
[isolated-compositor runner](../tests/integration/README.md).

## Primary sources

- [KWin 6.3.4 input callbacks and callable dispatch](https://github.com/KDE/kwin/blob/v6.3.4/src/input.h)
- [KWin 6.4.5 input callbacks and callable dispatch](https://github.com/KDE/kwin/blob/v6.4.5/src/input.h)
- [KWin 6.5 beta gesture event callbacks](https://github.com/KDE/kwin/blob/v6.4.90/src/input.h)
- [KWin 6.2.5 virtual input device](https://github.com/KDE/kwin/blob/v6.2.5/src/core/inputdevice.h)
- [KWin 6.3.0 virtual input device](https://github.com/KDE/kwin/blob/v6.3.0/src/core/inputdevice.h)
- [KWin 6.4.5 omitted accessibility header](https://github.com/KDE/kwin/blob/v6.4.5/src/a11ykeyboardmonitor.h)
