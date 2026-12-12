orbis-reframe for Windows
=========================

A video editor for 360-degree camera footage: open a dual-fisheye clip,
stitch it on the graphics card, steer a virtual camera through the sphere
and export a normal flat video.

This Windows build is new and less tested than the Linux one.

Starting it
-----------
Unpack the whole folder anywhere (it needs no installing) and start
orbis-reframe.exe. Keep the files together: the program loads the DLLs and
the share folder beside it.

To see what it writes while running (useful in a bug report), start it
from a terminal (PowerShell or Command Prompt) in this folder:

    .\orbis-reframe.exe

What it needs
-------------
- Windows 10 (version 1903 or newer) or Windows 11, 64-bit.
- A graphics card with Vulkan and its current driver. NVIDIA is what it's
  made for: decoding and the export's encoder (NVENC) come with NVIDIA's
  driver. AMD and Intel cards may open and play clips; their export goes
  through Vulkan video encoding, which hasn't been tried on Windows yet.

Where things are
----------------
- Settings: %APPDATA%\orbis-reframe\orbis-reframe.ini (delete it to start
  over with the defaults).
- The manual: share\doc\orbis-reframe\manual\ (also online on the project's
  site).
- Licences of the program and of everything it bundles:
  share\doc\orbis-reframe\ (licenses\BUNDLED.txt lists each DLL).

Problems and feedback: https://github.com/Schabo/orbis-reframe/issues
