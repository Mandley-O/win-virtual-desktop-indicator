# Windows 11 Virtual Desktop Name Indicator

A lightweight Windows 11 utility that displays the current virtual desktop name in two ways:

- **System tray icon** -- shows the first 2-3 characters (or desktop number) in a small rendered icon
- **Floating overlay** -- a larger, always-visible label in the bottom-right corner showing the full desktop name

Both update automatically when you switch desktops or rename them.

## Requirements

- Windows 11 (22H2 or later, tested on 24H2)
- Visual Studio 2019/2022 or Build Tools with the C++ workload

The app uses undocumented COM interfaces (`IVirtualDesktopManagerInternal`, `IVirtualDesktopNotification`, etc.) to read virtual desktop names. These interfaces are version-specific and may break on future Windows updates.

## Building

### Quick build (recommended)

```
build.bat
```

Run from a **Developer Command Prompt**, or the script will attempt to locate VS Build Tools automatically.

### CMake

```
cmake -B build -G "Visual Studio 17 2022"
cmake --build build --config Release
```

### What gets linked

`ole32.lib`, `shell32.lib`, `user32.lib`, `gdi32.lib`, `gdiplus.lib` (via `#pragma comment`).

Single source file: `main.cpp`. No external dependencies.

## Usage

Run `DesktopNameDisplay.exe`. Only one instance is allowed (enforced via a global mutex).

- The **tray icon** appears in the notification area with a tooltip showing `Desktop N: Name`
- The **overlay** appears in the bottom-right corner above the taskbar
- **Drag** the overlay to reposition it; the position is preserved across desktop switches
- **Right-click** the tray icon and select **Exit** to quit

### Auto-start on login

```powershell
powershell -ExecutionPolicy Bypass -File create-shortcut.ps1
```

This creates a shortcut in the Windows Startup folder.

## Architecture

Everything lives in `main.cpp` (~1040 lines). Key components:

### COM bootstrap

The app creates an `ImmersiveShell` instance and queries for two undocumented services:

| Interface | GUID | Purpose |
|---|---|---|
| `IVirtualDesktopManagerInternal` | `53F5CA0B-158F-4124-900C-057158060B27` | Get current desktop, list desktops, read names |
| `IVirtualDesktopNotificationService` | `0CD45E71-D927-4F15-8B0A-8FEF525337BF` | Register for desktop change callbacks |

HSTRING functions are loaded dynamically from `combase.dll` to avoid WinRT header dependencies.

### Change detection

Two mechanisms run simultaneously:

1. **Notification sink** -- a COM callback (`VirtualDesktopNotificationSink`) registered with the notification service. Fires on desktop switch, create, destroy, rename, and move. Posts `WM_DESKTOP_CHANGED` to the message window.
2. **Polling timer** -- fires every 300ms and calls `RefreshDesktopInfo()`. Acts as a fallback since the undocumented notification vtable may not match the current Windows build.

Both paths converge on `RefreshDesktopInfo()`, which compares the current desktop name/number against the cached values and updates the UI only on actual changes.

### Tray icon rendering

`CreateTextIcon()` uses GDI+ to render text into a 32-bit ARGB bitmap at 2x the system small icon size (typically 32x32). Features a dark rounded-rectangle background with white bold Segoe UI text and a subtle shadow.

### Floating overlay

The overlay is a separate window class (`DesktopNameOverlayClass`) with these extended styles:

| Style | Purpose |
|---|---|
| `WS_EX_LAYERED` | Per-pixel alpha transparency via `UpdateLayeredWindow` |
| `WS_EX_TOPMOST` | Always on top of normal windows |
| `WS_EX_TOOLWINDOW` | Hidden from Alt+Tab and taskbar |
| `WS_EX_NOACTIVATE` | Never steals focus |
| `WS_POPUP` | No border or title bar |

`UpdateOverlay()` renders the desktop name with GDI+ (18px bold Segoe UI on a semi-transparent dark rounded rectangle), measures the text to auto-size the window, and calls `UpdateLayeredWindow` for proper alpha blending.

**Positioning:**
- Defaults to bottom-right of the work area (12px margin, avoids taskbar)
- Draggable via `WM_NCHITTEST` returning `HTCAPTION`
- User-dragged position is preserved across desktop switches (`g_bOverlayMoved` flag)
- Position resets on display configuration change (`WM_DISPLAYCHANGE`)
- The poll timer re-asserts `HWND_TOPMOST` every cycle to recover from Task View or other immersive UI overriding z-order

### Explorer crash recovery

Listens for the `TaskbarCreated` window message and re-adds the tray icon when Explorer restarts.

## Logging

A log file is written to `DesktopNameDisplay.log` alongside the exe. Contains COM interface results, desktop GUID matching, and change detection events. Useful for debugging interface breakage on new Windows builds.

## Known limitations

- The COM interface GUIDs are specific to Windows 11 24H2. A major Windows update may change them, causing the app to fail at startup with an error dialog.
- The notification sink vtable alignment may not match all Windows builds, which is why polling is always enabled as a fallback.
- The overlay position is not persisted to disk -- it resets to bottom-right on each app launch.

## Files

| File | Purpose |
|---|---|
| `main.cpp` | Entire application source |
| `build.bat` | MSVC command-line build script |
| `CMakeLists.txt` | CMake build configuration |
| `create-shortcut.ps1` | Creates a Windows Startup folder shortcut |
