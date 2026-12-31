# Build and install Strike HD XB

[Project home](README.md) · [Cartridge preparation](tools/README.md)

Use a local copy of the repository on your PC. Keep your original cartridges and dumps separate from the checkout. Building creates private files that contain game content, so keep the working copy out of any public or shared sync folder.

## Updating from r0.3.7

1. Update the source in your local checkout. Leave the private `generated` folder in place.
2. Run `tools\Prepare.cmd --check`. If it fails, run [Prepare](tools/README.md) again with your own supported dump or dumps.
3. Run `Build-Release.cmd` or choose **Rebuild Solution** with **Release | Win32** selected. The 68000 timing and RAM helpers live in headers used by every translated game. Allow time for a full rebuild.
4. Deploy the complete [HDD folder or XISO](#4-install-and-play). Open **Diagnostics** and look for **R0.3.8** to confirm which build is running.

The SXP1 format and title ID `0x54520026` are unchanged. If you have only the source files, begin with the setup below. The launcher still requires your own cartridge data and the matching locally generated code.

## What you need

- Windows with Visual Studio and the **Desktop development with C++** workload, including the x86 tools and Windows SDK. The solution supports the v142, v143 and v145 toolsets. **Release | Win32** is the usual configuration.
- A working [RXDK setup](https://github.com/Team-Resurgent/RXDK-VS20XX). Supply your own SDK and tools. Point `RXDK_LIBS` at the directory containing `include`, `lib` and `bin`.
- Python 3.12 with pip and the Python launcher. The tools use Capstone 5.0.6 during preparation. The Xbox needs neither Python nor Capstone.
- A dump of at least one [supported USA/Europe cartridge](tools/README.md#supported-dumps).
- For play, an original Xbox set up to launch homebrew or a working xemu installation.

## 1. Check your PC setup

Open Command Prompt in the folder containing `StrikeHD-XB.sln`. If you already set `RXDK_LIBS`, check its value with `echo %RXDK_LIBS%`. To set it for the current prompt, substitute your actual RXDK path below.

```bat
set "RXDK_LIBS=C:\RXDK"
py -3 -m pip install -r tools\requirements.txt
```

Check that this directory contains `include\xtl.h`, `lib\xboxkrnl.lib` and the tools `bin\patchSubsystem.exe`, `bin\imagebld.exe`, `bin\bundler.exe` and `bin\xdvdfs.exe`. To use Visual Studio from the Start menu, set the same environment variable in Windows and reopen Visual Studio. A variable set with `set` only applies to that prompt and its child processes.

## 2. Prepare the games

Run the following commands with the path to your own folder. You can also give the first command a single cartridge file.

```bat
tools\Prepare.cmd "D:\Cartridges\Strike"
tools\Prepare.cmd --check
```

Look for **Verified private collection** followed by your game names. Preparation creates the local sources and packages under `generated\`. The tool never downloads games. A clean checkout without a verified selection stops before compilation.

To add a game later, run Prepare with the new dump and rebuild. The executable and its corresponding packages must travel together. Copying another SXP onto the Xbox cannot add code that was absent from your build.

## 3. Build for Xbox

Run `Build-Release.cmd` for a full rebuild. For incremental builds, open `StrikeHD-XB.sln`, choose **Release** and **Win32**, then choose **Build Solution**. The first compile can sit at *Generating Code* while MSVC works through the translated functions.

From a Visual Studio Developer Command Prompt you can also run MSBuild directly.

```bat
msbuild StrikeHD-XB.sln /m /t:Build /p:Configuration=Release /p:Platform=Win32
```

The release build enables 720p when the console supports it. Append `/p:StrikeAllow720p=0` to that command for an SD or 480p build.

| Output | Use |
| --- | --- |
| `Release\Build\StrikeHD-XB\` | Complete HDD install with `default.xbe`, `ui\launch.rgb` and your selected `data\*.sxp` files |
| `Release\XISO\StrikeHD-XB.iso` | Xbox disc image for xemu |
| `Release\StrikeHD-XB.xbe` | Xbox executable before the deployment copy |
| `Release\StrikeHD-XB.exe` | Intermediate linker output used by the RXDK tools |

Check that the build succeeded before deploying. The Xbox title ID is `0x54520026`. A build includes your game code and data. Keep all outputs private, including the XBE.

## 4. Install and play

### Xbox HDD

1. Copy the **entire** `Release\Build\StrikeHD-XB` folder to your dashboard's games directory, for example `E:\Games\StrikeHD-XB`.
2. Check that `default.xbe`, `data` and `ui` sit side by side. When updating, use a fresh install folder to avoid mixing old packages with a new executable.
3. Launch `default.xbe`. Pick a ready title and press **A**. Press **Y** at the launcher to change the display and audio settings.

### xemu

Load `Release\XISO\StrikeHD-XB.iso` as the disc in your configured xemu installation. Restart the emulated Xbox if needed. Use the same [controller layout](README.md#controls) as on hardware.

### Display and diagnostics

The launcher tries 720p, 480p and then standard definition as supported by your dashboard and cable. If the TV crops the edges, try **Options → Screen Size → 90% Safe**. **HD Edges** falls back to **Sharp** if the extra render targets or shader are unavailable.

For a timing issue, tap **Back**, open **Diagnostics**, press **B** to clear the counters and resume play. After the issue occurs, return to Diagnostics and press **Right** for Stalls. On a writable HDD install, press **Start** to append a record to `D:\strike-r038.log` in the game folder. On a disc image, take a photo of the readout. Include the game, output mode, filter and whether you used hardware or xemu in an issue report.

Use [Stalls and chip timing](VALIDATION.md#capturing-a-stall) to distinguish a late audio refill from a slow display frame. The [host checks](VALIDATION.md#running-the-tests) are optional and add no dependencies to the Xbox build.

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| Python or Capstone missing | Run `py -3 --version` and install the pinned requirements with that interpreter. If you only have `python`, substitute `python` for `py -3`. |
| No games prepared or a missing generated file | Run Prepare with your own supported dump, then run `tools\Prepare.cmd --check` again. |
| Unsupported dump | Check the [revision table](tools/README.md#supported-dumps). Renaming a file does not change its contents. |
| Only an EXE appeared | Read the first failing RXDK post-build step. Check the environment variable, Win32 configuration and all four tools under `bin`. |
| Unexpected entry in the build folder | Move unrelated files out of the named output directory. The build stops if the disc packer would pick up an unrecognized file. |
| Title missing or invalid on Xbox | Rebuild with that game's dump and deploy the entire matching folder. X rescans packages for titles compiled into the current executable. |

For bug reports, leave out the contents of `generated`, `obj`, `Release` and `Debug`. Never attach a ROM, package, compiled executable or disc image.
