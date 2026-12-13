# Windows

orbis-reframe runs on Windows too, as a folder you unpack and start: there's
no installer. Everything else in this manual applies; this page says what's
different on Windows.

> **Experimental.** The Windows build is new. It's tested on one Windows 11
> PC with an NVIDIA card, and its tests run on Linux under Wine. Please
> [report](https://github.com/Schabo/orbis-reframe/issues) what works and what
> doesn't on yours.

## What your computer needs

| | Needed |
|---|---|
| **Windows** | Windows 10 (version 1903 or newer) or Windows 11, 64-bit. |
| **Graphics card** | A card with **Vulkan** and its maker's current driver. **NVIDIA** is what it's made for: the driver brings Vulkan video decoding and the hardware encoder (NVENC) that exporting needs. AMD and Intel cards may open and play clips; their export goes through Vulkan video encoding, which hasn't been tried on Windows yet. VA-API, which decodes on Linux where Vulkan video can't, doesn't exist on Windows: a clip the card's Vulkan video can't decode plays on the processor. |
| **Graphics memory, memory** | As on Linux ([Getting started](getting-started.md#1-check-your-computer)): 6 GB or more on the card for 8K clips, 16 GB RAM. |

## Install

1. Install or update the graphics driver from the card maker's website
   (for NVIDIA: nvidia.com, *Drivers*). Restart.
2. Download `orbis-reframe-<version>-windows-x86_64.zip`.
3. Unpack the whole zip into a folder of your choice, for example
   `C:\Programs\orbis-reframe` or `Documents\orbis-reframe`. Keep its files
   together: the program loads the files beside it.

Windows may warn that the program comes from an unknown publisher (it isn't
signed): choose **More info ▸ Run anyway**.

To remove orbis-reframe, delete the folder (and the files below, if you want
your settings gone too).

## Start it

Double-click `orbis-reframe.exe`. To keep it in the Start menu or the
taskbar, right-click it and choose **Pin to Start** or **Show more options ▸
Pin to taskbar**.

To see the messages it writes (for a bug report), start it from a terminal:
open the folder in Explorer, type `powershell` in the address bar, and run

```
.\orbis-reframe.exe
```

## Files orbis-reframe writes

As on Linux ([Files orbis-reframe writes](getting-started.md#files-orbis-reframe-writes)),
in Windows' own folders:

- `%APPDATA%\orbis-reframe\orbis-reframe.ini`: your settings. Delete it to go
  back to the defaults.
- `%APPDATA%\orbis-reframe\`: the project library's list and the lens
  calibrations you've made.
- `%LOCALAPPDATA%\orbis-reframe\cache\`: the cache for untitled projects.

Type the folder's name (e.g. `%APPDATA%\orbis-reframe`) into Explorer's
address bar to open it.

## If it doesn't start

| Message or symptom | Cause and fix |
|---|---|
| *"…was not found"* naming a `.dll` | A file of the folder is missing: unpack the whole zip again, into an empty folder. |
| *"Vulkan couldn't be started"* or *"Vulkan found no graphics card"* | Install or update the graphics driver from the card maker's website, and restart. |
| At startup: *"Exporting needs a hardware video encoder"* | No encoder was found: on NVIDIA, update the driver. On AMD and Intel, Vulkan video encoding isn't there or doesn't work with this driver. |
| At startup: *"Your graphics card or driver can't decode video on the GPU"* | As on Linux ([If it doesn't start](getting-started.md#if-it-doesnt-start)): update the driver, or play from the camera's preview files. |

Other problems: the rest of [If it doesn't start](getting-started.md#if-it-doesnt-start)
applies.
