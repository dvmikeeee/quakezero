# Sound Device Selection

Lets the player choose which audio output device the game uses, from **Settings →
Sound → Sound Device**, the console (`s_device`), or configs, without restarting.

## Usage

- **Settings → Sound → Sound Device** — dropdown with `Default` plus every
  playback device the OS reports. Selecting an entry applies immediately and is
  saved in the config (`s_device "<device name>"`).
- Console:
  - `s_deviceList` — prints the enumerated playback devices and marks the
    selected one.
  - `set s_device "<name>"` — switch to a device by its enumerated name.
  - `set s_device ""` — return to the system default.
- The empty value (or `Default`) means "let the backend pick the system default".

## Behaviour

- Selecting a device stores its UTF-8 name in `s_device`
  (`CVAR_ARCHIVE | CVAR_USERSAVE`). Devices are matched by name, so hotplug order
  changes do not break the saved choice.
- The switch happens on the next sound update, before the audio buffer is locked:
  the old stream/buffer is shut down and the new device opened.
- If the selected device cannot be opened, a message is logged and the game falls
  back to the system default; sound keeps working.
- The list is rebuilt every time Settings opens and every time the dropdown is
  opened, so devices connected after launch appear.

## Backends

- **Windows (MSVC and MinGW): DirectSound** (`code/sys/win_snd.c`) — devices
  enumerated with `DirectSoundEnumerateW`, converted to UTF-8; the selected
  device's GUID is passed to `IDirectSound_Initialize` (NULL for default).
- **Linux / macOS / Emscripten: SDL3** (`code/sdl/sdl_snd.c`) — devices
  enumerated with `SDL_GetAudioPlaybackDevices`, opened with
  `SDL_OpenAudioDeviceStream`; falls back to `SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK`.

## Files

| File | Purpose |
|---|---|
| `code/client/snd_main.c`, `snd_local.h` | `s_device` cvar, `s_deviceList` command, backend prototypes |
| `code/sys/win_snd.c` | DirectSound enumeration, selection, runtime switch |
| `code/sdl/sdl_snd.c` | SDL3 enumeration, selection, runtime switch |
| `code/ui/ui_public.h`, `ui_local.h`, `ui_syscalls.c`, `cl_ui.c` | `UI_SND_PLAYBACK_DEVICE` engine→UI bridge |
| `code/ui/ui_settings.h`, `ui_settings.c`, `ui_settings_table.h` | `ST_AUDIODEVICE` widget, dynamic option list, Sound tab row |
| `Makefile` | `-ldsound` for MinGW client link |

Porting/specification document for AI agents: [`PORTING.md`](PORTING.md).
