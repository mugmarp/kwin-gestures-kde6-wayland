# KWin Gestures Upgrade Breakage & Fix — November 2026

## Incident

**Date:** 2026-11-25  
**Trigger:** `apt upgrade` on Kubuntu 26.04  
**Symptom:** kwin-gestures plugin stopped working after `apt upgrade`

## Root Cause

The `apt upgrade` on **2026-11-25** upgraded KWin from **6.6.6 → 6.6.7**:

| Package | Before | After |
|---------|--------|-------|
| `kwin-wayland` | 4:6.6.6 | 4:6.6.7 |
| `kwin-dev` | 4:6.6.6 | 4:6.6.7 |
| `libkwin6` | 4:6.6.6 | 4:6.6.7 |
| `kwin-common` | 4:6.6.6 | 4:6.6.7 |
| `plasma-workspace` | 4:6.6.6 | 4:6.6.7 |

The custom `kwin_gestures.so` plugin (built **Nov 2 23:33**) was compiled against **KWin 6.6.6 headers** (from old `kwin-dev 6.6.6`). After upgrade, KWin became **6.6.7** but the plugin was **not rebuilt**.

Even minor KWin point releases (6.6.6 → 6.6.7) can change:
- ABI of `libkwin`
- Effect plugin interface
- Input event filter API
- Internal struct layouts

The stale plugin failed to load or communicate with KWin 6.6.7.

---

## Fix Applied

```bash
cd ~/kwin-gestures-fork
rm -rf build
mkdir build && cd build
cmake .. -DCMAKE_INSTALL_PREFIX=/usr
make -j$(nproc)
sudo cp src/kwin/kwin_gestures.so /usr/lib/x86_64-linux-gnu/qt6/plugins/kwin/effects/plugins/
qdbus6 org.kde.KWin /KWin reconfigure
# Or: kwin_wayland --replace &
```

**Key:** Rebuild against new `kwin-dev 6.6.7` headers, then reinstall plugin.

---

## Verification

| Check | Result |
|-------|--------|
| Plugin rebuilt against 6.6.7 headers | ✅ |
| Plugin installed to `/usr/lib/x86_64-linux-gnu/qt6/plugins/kwin/effects/plugins/` | ✅ |
| Effect loaded via D-Bus | ✅ (`isEffectLoaded kwin_gestures` → `true`) |
| Config reloaded | ✅ |
| Gestures working | ✅ (user confirmed) |

---

## Prevention

**After any `apt upgrade` that touches KWin packages**, always rebuild custom KWin plugins:

```bash
# Quick check: did kwin-dev upgrade?
dpkg -l | grep kwin-dev

# If yes, rebuild:
cd ~/kwin-gestures-fork && rm -rf build && mkdir build && cd build
cmake .. -DCMAKE_INSTALL_PREFIX=/usr && make -j$(nproc)
sudo cp src/kwin/kwin_gestures.so /usr/lib/x86_64-linux-gnu/qt6/plugins/kwin/effects/plugins/
qdbus6 org.kde.KWin /KWin reconfigure
```

---

## Config Working (Stateful Toggle)

```yaml
# 3-finger DOWN → Show Desktop (minimize all)
- type: swipe
  fingers: 3
  direction: down
  actions: [plasma_shortcut: kwin,Show Desktop]

# 3-finger UP after DOWN → Restore (toggle)
- type: swipe
  fingers: 3
  direction: up
  conditions:
    - type: previous_swipe_direction
      direction: down
      fingers: 3
  actions: [plasma_shortcut: kwin,Show Desktop]  # Toggle restores
```

**Test sequence:** 3-finger DOWN → wait → 3-finger UP → restores windows.

---

## Known Limitations (Unchanged)

| Limitation | Status |
|------------|--------|
| In Overview, 3-finger down triggers Show Desktop instead of exiting Overview | Known, needs KWin API change |
| Config reload wipes toggle state (`m_lastSwipeDirection` wiped) | Acceptable for now |
| Cancelled gestures update state (may trigger toggle unexpectedly) | Acceptable for now |

---

## Files Modified in Fork

- `src/kwin/metadata.json` — Added `X-KDE-PluginInfo-Name`, `X-KDE-Library`, `X-KDE-ServiceTypes`
- `src/libgestures/libgestures/gestures/gesturerecognizer.cpp` — Physical direction tracking
- `src/libgestures/libgestures/condition.cpp` — Compound direction matching (`LeftRight`/`UpDown`)
- `src/kwin/effect.cpp` — Debug logging, condition recognizer wiring
- `examples/kwingestures-windows11-stateful.yml` — Windows 11 toggle config
- `docs/stateful-gestures.md` — Documentation