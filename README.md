# KeyLite — native C++ Windows keyboard remapper

KeyLite is a small Win32 desktop utility. It has no Python runtime and no third-party runtime dependencies.

## Features
- Capture source and destination shortcuts by pressing the actual key combination.
- Remap combinations containing Ctrl, Alt, Shift and/or Windows plus one key.
- Store multiple mappings in `%APPDATA%\KeyLite\settings.ini`.
- Enable/pause remapping.
- Optional per-user Windows sign-in startup entry.
- Minimize/close to the system tray; tray menu can reopen or exit.
- Native Win32 UI and `WH_KEYBOARD_LL` keyboard hook.

## Build (Windows)
1. Install **Visual Studio 2022 Build Tools** (or Visual Studio Community) with the **Desktop development with C++** workload.
2. Open **x64 Native Tools Command Prompt for VS 2022**.
3. `cd` to this folder and run `build.bat`.
4. `KeyLite.exe` will be created in this folder.

Alternatively, use CMake with a Visual Studio generator:
```bat
cmake -S . -B build -A x64
cmake --build build --config Release
```

The supplied environment for creating this package is Linux and has no Windows SDK or MSVC compiler, so a Windows `.exe` cannot be compiled and tested here. The source and build script are included; compile on Windows using the steps above.

## Use
- Click **Set source shortcut...**, then press the combination to intercept.
- Click **Set output shortcut...**, then press the combination to send.
- Click **Add mapping**.
- Select a mapping and click **Remove selected** to delete it.
- Use **Enable remapping** to pause/resume all mappings.
- Use **Start with Windows** to add/remove the current executable from the current user's Run registry key.
- Clicking X or **Minimize to tray** hides the window. Right-click the tray icon and choose Exit to quit.

## Notes / limitations
- This version handles a modifier combination plus one main key (e.g. Ctrl+Shift+S). It does not yet support arbitrary multi-key sequences such as `A, then B`, per-application profiles, or remapping a single key to a macro.
- The source shortcut's modifier keys briefly pass through to Windows; the main key is intercepted. Output injection temporarily releases/reinstates source modifiers to avoid modifier overlap. Some complex overlapping source/destination combinations may behave differently across apps.
- Windows security boundaries apply. Elevated apps may require KeyLite to be run elevated. Secure desktop/UAC prompts cannot be remapped.
- The keyboard hook operates globally while KeyLite is running. Use the tray menu's Exit command to fully disable it.


## Build online without installing developer tools locally (GitHub Actions)
1. Create a free GitHub account and a new repository.
2. Upload the contents of this project ZIP to the repository (including the `.github/workflows/build.yml` file).
3. Open the repository's **Actions** tab.
4. Select **Build KeyLite for Windows**, then click **Run workflow**.
5. When the run completes, open it and download the **KeyLite-Windows-x64** artifact.
6. Extract the artifact ZIP; it contains `KeyLite.exe`.

GitHub builds this on a hosted Windows runner, so no compiler or SDK is installed on your PC. The workflow is manually triggered and builds an x64 Windows executable.
