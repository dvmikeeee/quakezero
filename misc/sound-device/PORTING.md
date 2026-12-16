# Sound Device Selection — machine port specification

Audience: an AI agent or developer adding audio output device selection to a
pristine `quakezero` / Quake Live-compatible client build. Read the whole file
before editing; follow the invariants in §0 literally. Paths are relative to the
repository root.

---

## 0. Invariants (break any of these and the feature silently misbehaves)

1. **One setting, name-matched.** The selected output device is stored in the
   cvar `s_device` as the device's UTF-8 name. The empty string (and `"Default"`)
   means "system default". Devices are matched by name, never by index: indices
   are not stable across hotplug, restarts or enumeration order.
2. **Engine owns enumeration; the UI never touches audio APIs.** The UI (VM
   module) runs inside a sandboxed VM. It asks the engine through one new UI
   syscall: `UI_SND_PLAYBACK_DEVICE`, wrapped as
   `trap_Snd_PlaybackDevice(int index, char* name, int size)`. `index < 0`
   returns the total count; `index >= 0` copies that device's name and returns
   the total count.
3. **Both audio backends implement the same contract.** `code/sys/win_snd.c`
   (DirectSound, used by MSVC and MinGW Windows builds) and `code/sdl/sdl_snd.c`
   (SDL3, used by Linux/macOS/Emscripten) each provide `SND_PlaybackDevice()`
   and `SND_DeviceList_f()`. Do not implement only one of them.
4. **Fallback, never silence.** If the selected device cannot be opened, log a
   message and reopen the system default. Never fail sound initialisation
   because of a stale `s_device` value.
5. **Switch on the next sound update, not inside the cvar setter.** Changing a
   cvar must not call shutdown/init synchronously from the setter. The switch
   happens at the top of `SNDDMA_BeginPainting()` when `s_device->modified` is
   set, **before** the stream/buffer is locked for painting.
6. **No double init at startup.** The DirectSound init routine calls
   `SNDDMA_BeginPainting()` while initialising. Only honour `s_device->modified`
   there when audio is already initialised (`dsound_init` / `snd_inited`), clear
   the flag first, then shut down and re-init.
7. **UTF-8 names.** Device names cross the engine→UI boundary and are stored in
   config files; convert wide strings to UTF-8
   (`WideCharToMultiByte(CP_UTF8, ...)`) so the UI font and `.cfg` round-trip
   work for non-ASCII device names.
8. **List is rebuilt, not cached forever.** The UI rebuilds the option list when
   the settings screen opens and when the dropdown is opened, so devices added
   or removed since launch show up. The cvar value is re-read before matching
   the current selection.

---

## 1. Files to touch

| Path | Change |
|---|---|
| `code/client/snd_local.h` | `extern cvar_t* s_device;` plus `SND_PlaybackDevice()` / `SND_DeviceList_f()` declarations |
| `code/client/snd_main.c` | define `cvar_t* s_device;`, register cvar + `s_deviceList` command in `S_Init()` |
| `code/sys/win_snd.c` | DirectSound enumeration, device selection in `IDirectSound_Initialize`, runtime switch, `#pragma comment(lib, "dsound.lib")` |
| `code/sdl/sdl_snd.c` | SDL3 enumeration, device selection in `SDL_OpenAudioDeviceStream`, runtime switch |
| `code/ui/ui_public.h` | new `UI_SND_PLAYBACK_DEVICE` value appended to `uiImport_t` |
| `code/ui/ui_local.h` | `int trap_Snd_PlaybackDevice(int index, char* name, int size);` |
| `code/ui/ui_syscalls.c` | syscall wrapper |
| `code/client/cl_ui.c` | `#include "snd_local.h"`, handle `UI_SND_PLAYBACK_DEVICE` in `CL_UISystemCalls` |
| `code/ui/ui_settings.h` | new widget type `ST_AUDIODEVICE` |
| `code/ui/ui_settings_table.h` | one row in `ST_TAB_SOUND` right after the `Sound` heading |
| `code/ui/ui_settings.c` | dynamic option list for `ST_AUDIODEVICE`, route every option lookup through it |
| `Makefile` | MinGW link needs `-ldsound` in `CLIENT_LIBS` |

No new source files are required; no build project (`.vcxproj`) changes are
needed because every file is already compiled.

---

## 2. Engine layer

### 2.1 Cvar and command (`code/client/snd_main.c`)

- Define `cvar_t* s_device;` next to the other `s_*` cvar globals.
- In `S_Init()`, after the other sound cvars:
  `s_device = Cvar_Get("s_device", "", CVAR_ARCHIVE | CVAR_USERSAVE);`
- After `Cmd_AddCommand("music", ...)`:
  `Cmd_AddCommand("s_deviceList", SND_DeviceList_f);`

`SND_DeviceList_f()` prints:
```
Available audio playback devices:
  0: Default
  1: <name>          (append "  (selected)" to the matching entry)
  ...
s_device is "<value or Default>"
```
Use `Com_Printf`; names are UTF-8.

### 2.2 DirectSound backend (`code/sys/win_snd.c`)

- Static table of up to 32 devices: `{ char name[MAX_CVAR_VALUE_STRING]; GUID guid; qboolean hasGuid; }`.
- Callback signature is **GUID first**:
  `BOOL CALLBACK SND_EnumCallback(LPGUID guid, LPCWSTR description, LPCWSTR module, LPVOID context)`.
  Convert `description` with `WideCharToMultiByte(CP_UTF8, 0, description, -1, name, sizeof(name), NULL, NULL)`;
  skip empty names; store `guid` (NULL means primary/default driver).
- `SND_EnumerateDevices()` resets the count and calls `DirectSoundEnumerateW(SND_EnumCallback, NULL)`.
- `SND_PlaybackDevice(index, name, size)` enumerates, returns the count; when
  `index >= 0 && name && size > 0`, copies that name into `name` (empty on
  out-of-range).
- `SND_SelectedDevice()` returns a `LPGUID` for the cvar value (NULL for
  empty/`Default`/unknown).
- In `SNDDMA_InitDS()`, replace `IDirectSound_Initialize(pDS, NULL)` with
  `IDirectSound_Initialize(pDS, SND_SelectedDevice())`. If that fails while a
  non-NULL GUID was used, print a fallback message and retry with `NULL`; if the
  retry fails, run the existing failure path (`SNDDMA_Shutdown(); return qfalse;`).
  Print `DirectSound device: <name or Default>` before initialising.
- Link `dsound.lib`: `#pragma comment(lib, "dsound.lib")` under `_MSC_VER`.
  For MinGW, add `-ldsound` to `CLIENT_LIBS` in `Makefile`.
- Runtime switch in `SNDDMA_BeginPainting()`, first thing in the function:
  ```c
  if (s_device && s_device->modified) {
      s_device->modified = qfalse;
      if (dsound_init) {
          SNDDMA_Shutdown();
          if (!SNDDMA_Init()) {
              Com_Printf("Could not switch the audio device; sound is unavailable.\n");
              return;
          }
      }
  }
  ```
  The `dsound_init` check is mandatory: `SNDDMA_InitDS()` calls
  `SNDDMA_BeginPainting()` before `dsound_init` becomes true.

### 2.3 SDL backend (`code/sdl/sdl_snd.c`)

- `SND_PlaybackDevice()`: ensure `SDL_INIT_AUDIO` (call `SDL_InitSubSystem` if
  `!SDL_WasInit(SDL_INIT_AUDIO)`), then `SDL_GetAudioPlaybackDevices(&count)`;
  copy `SDL_GetAudioDeviceName(devices[index])`; always `SDL_free(devices)`.
- `SND_FindPlaybackDevice()`: default when cvar is empty/`Default`; otherwise
  enumerate and return the matching `SDL_AudioDeviceID`, else
  `SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK`.
- In `SNDDMA_Init()`, open the resolved device with
  `SDL_OpenAudioDeviceStream(playbackDevice, &spec, SNDDMA_AudioCallback, NULL)`;
  if it fails and a non-default device was requested, print the error and retry
  with `SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK`.
- Runtime switch at the top of `SNDDMA_BeginPainting()`:
  if `s_device && s_device->modified`, clear `modified`; if `snd_inited`,
  `SNDDMA_Shutdown(); if (!SNDDMA_Init()) { Com_Printf(...); return; }`.

---

## 3. UI syscall bridge

- `ui_public.h`: append `UI_SND_PLAYBACK_DEVICE` to the end of `uiImport_t`
  (never insert in the middle — the enum is the VM ABI).
- `ui_local.h`: `int trap_Snd_PlaybackDevice(int index, char* name, int size);`
- `ui_syscalls.c`: `syscall(UI_SND_PLAYBACK_DEVICE, index, name, size);` and
  return the result.
- `cl_ui.c`: include `"snd_local.h"` and add to the `CL_UISystemCallsInner`
  switch: `case UI_SND_PLAYBACK_DEVICE: return SND_PlaybackDevice((int)args[1], VMA(2), (int)args[3]);`
  (`VMA(2)` points at the VM string buffer; the engine writes the name there.)

---

## 4. Settings UI (`code/ui/ui_settings.*`)

- `ui_settings.h`: add `ST_AUDIODEVICE` to `stWidget_t` (end of enum).
- `ui_settings_table.h`: right after the `Sound` heading row:
  ```c
  {ST_TAB_SOUND, "Sound Device", "s_device", ST_AUDIODEVICE, 0.0f, 0.0f, 0.0f, NULL, 0,
   "Audio output device. Default lets SDL pick it; changing the selection reopens the audio device immediately.", 0},
  ```
- `ui_settings.c`:
  - `#define ST_MAX_AUDIO_DEVICES 32`; static `stAudioOptions[ST_MAX_AUDIO_DEVICES + 1]`,
    `stAudioNames[ST_MAX_AUDIO_DEVICES][MAX_CVAR_VALUE_STRING]`, `stAudioDeviceCount`.
  - `ST_BuildAudioDevices()`: option 0 = `{"Default", ""}`; then query
    `trap_Snd_PlaybackDevice(-1, NULL, 0)`, cap at the max, copy each non-empty
    name into `stAudioNames[i]`, and point both `label` and `value` at that
    buffer.
  - `ST_Options(cv)` returns `stAudioOptions` for `ST_AUDIODEVICE`, else
    `cv->options`. Forward-declare `static int ST_OptionCount(int i);` so
    `ST_Options` users compile.
  - Route **all** option list accesses through `ST_Options()` and
    `ST_OptionCount(i)` instead of `cv->options` / `cv->numOptions`:
    `ST_Shown`, `ST_DrawSelect`, `ST_OpenSelect`, `ST_DrawDropdown`, `ST_Click`
    (the final `ST_Set(...options[index].value)`), and `ST_OptionCount` itself
    (`ST_AUDIODEVICE` returns `stAudioDeviceCount`).
  - Treat `ST_AUDIODEVICE` like `ST_SELECT` in `ST_ContentHeight`,
    `ST_DrawRow`, `ST_MenuLayout` (`most = STR_MENU_H`), and the dropdown cell
    alignment check.
  - In `ST_OpenSelect(i)`: when the widget is `ST_AUDIODEVICE`, call
    `ST_BuildAudioDevices(); ST_Read(i);` before matching the current value.
  - In `UI_Settings_Open()`: call `ST_BuildAudioDevices()` before `ST_ReadAll()`.
- Selection writes the option's `value` (device name or `""`) through the normal
  `ST_Set` → `trap_Cvar_Set` path. Reset sets the cvar to its default (`""` =
  Default). The engine switches audio at the next `SNDDMA_BeginPainting()`.

---

## 5. Build

```powershell
# Windows x64 (solution pins v145 / VS 2026; v143 / VS 2022 Build Tools works)
msbuild misc\msvc\quakezero.sln /p:Configuration=Release /p:Platform=x64 /p:PlatformToolset=v143 /m
```

Outputs in `build\Release\x64\`: `quakezero.x86_64.exe`, `baseqz\cgamex86_64.dll`,
`baseqz\qagamex86_64.dll`, `baseqz\uix86_64.dll`, `baseqz\qzbin.pk3`,
`baseqz\pak01.pk3`.

If linking fails with `LNK1104` on `qagamex86_64.dll`, a running game still
holds the file — close it (or check which process has the DLL open) and rerun.

---

## 6. Verification matrix (do all of these)

1. `quakezero.x86_64.exe +s_deviceList +quit` prints the list: `0: Default` plus
   the real playback devices from the OS (non-empty, readable names, no
   mojibake), and `s_device is "Default"`.
2. Start with `+set s_device "<an enumerated name>"`: the log contains
   `DirectSound device: <name>` (DirectSound build) or the selected SDL device
   line, and the game starts with sound working.
3. Config/console switch while running:
   `exec` a cfg containing `set s_device "<device A>"`, `wait 150`,
   `set s_device "<device B>"`, `wait 150`, `s_deviceList`. The log shows the
   device being reopened with B and the list marks B `(selected)`; no crash.
4. `set s_device "does-not-exist"` then trigger the next sound update: the game
   logs the fallback and keeps playing sound on the default device.
5. Settings → Sound → Sound Device: the dropdown lists `Default` + devices;
   picking one stores its name in the `.cfg` (`s_device "<name>"`), reopening
   Settings shows it selected, Reset returns to `Default`.
6. Start a second time with the saved cfg: same device is opened at start.
7. UI opens with no crash when the engine returns zero devices (list shows only
   `Default`).

---

## 7. Known failure modes (each already hit once)

| Symptom | Cause |
|---|---|
| Device names print as random CJK/hex bytes | `DirectSoundEnumerate` callback parameter order: the first parameter is `LPGUID lpGuid`, the second is `description` (`(guid, description, module, context)`). |
| DirectSound initialises twice at startup | `SNDDMA_InitDS()` calls `SNDDMA_BeginPainting()` before `dsound_init` is set; the `s_device->modified` handler must be gated on `dsound_init` (or `snd_inited` in SDL). |
| DirectSound device never changes | `SND_SelectedDevice()` compares CP1251 bytes from `argv`/console with UTF-8 names; convert wide names to UTF-8 consistently and compare like with like. |
| Unresolved `DirectSoundEnumerateW` on MinGW | `#pragma comment(lib, ...)` is MSVC-only; add `-ldsound` to `CLIENT_LIBS` in `Makefile`. |
| Device selection resets after restart | cvar missing `CVAR_ARCHIVE`, or option value stored as the display label only (`value` must point at the same UTF-8 buffer as `label`). |
| Dropdown lists one device only / crashes | Some option access still reads `cv->options` / `cv->numOptions` (NULL/0 for the synthetic widget); route every access through `ST_Options()` / `ST_OptionCount()`. |
| Sound stops after switching | Selected device could not be opened and there is no fallback to the default device in the backend. |
| UI reads a stale list | `ST_BuildAudioDevices()` is only called at init; call it in `UI_Settings_Open()` and `ST_OpenSelect()` as well. |
