![Strike HD for the original Xbox](images/strike-hd.png)

# Strike HD XB

**r0.3.8** · Original Xbox · 64 MB target · Title ID `54520026`

[Build and install](INSTALL.md) · [Prepare your cartridges](tools/README.md) · [What's new](#whats-new-in-r038) · [Controls](#controls) · [Credits](#credits)

Play **Desert Strike – Return to the Gulf**, **Jungle Strike** and **Urban Strike** from one launcher. Pick a game, change the display settings and switch titles without going back to the dashboard.

**Bring your own cartridge dumps.** You can build with one, two or all three games. The repository contains the Xbox port, the PC tools and original launcher artwork. It contains no ROMs, SXP packages, translated game code or playable builds.

![The Strike HD XB launcher with all three games prepared](images/launcher.png)

*Launcher preview with all three slots marked ready. Your build shows which titles you prepared.*

## What's new in r0.3.8

This update cuts the work the Xbox does on each game tick across all three titles. The 68000 core counts down to the next hardware event and accesses work RAM directly. The Z80 can now advance through repeated sound driver loops while respecting interrupts and FM timers. The game clock and audio queue stay the same.

The Sharp and HD Edges scaling paths now use alpha-capable intermediate render targets. Diagnostics writes to `strike-r038.log` on a writable install.

**Updating from r0.3.7?** Keep your prepared collection and [rebuild the solution](INSTALL.md#updating-from-r037). The shared CPU headers changed. The SXP format and title ID are unchanged.

See [validation and performance notes](VALIDATION.md) for the comparison, tests and console checklist.

## Getting started

1. Make a local working copy and set up [Visual Studio, RXDK and Python](INSTALL.md#what-you-need).
2. Run the commands below from the solution folder in Command Prompt. Replace the example path with your own file or a folder containing just your supported dumps.
3. Copy the entire `Release\Build\StrikeHD-XB` folder to your Xbox, or load `Release\XISO\StrikeHD-XB.iso` in xemu.

```bat
py -3 -m pip install -r tools\requirements.txt
tools\Prepare.cmd "D:\Cartridges\Strike"
Build-Release.cmd
```

The [installation guide](INSTALL.md) covers supported revisions, the Visual Studio build, HDD installation and troubleshooting. Keep your generated files, Xbox executables and disc images private.

## What's in the port

The PC tools translate each game's 68000 code to C for the Xbox build and pack the cartridge into an SXP file. The three games share the video renderer, sound engine and a single 2 MiB cartridge buffer. Only the selected game loads into that buffer.

- **Widescreen** expands live gameplay to 432 × 224 where supported. Menus and fixed screens keep their original framing. Choose 4:3 for the original view.
- **Video output** follows your dashboard and cable settings, up to 720p. The launcher draws at the output resolution. Game graphics keep their original pixel grid.
- **Scaling** includes Full, 90% Safe and Integer. Choose HD Edges, Sharp, Smooth or Pixels in Options.
- **Audio** uses 48 kHz stereo. The pause menu includes frame timing, audio gap tracking and a stereo test.

## Controls

| Where | Controls |
| --- | --- |
| Launcher | D-pad or left stick selects a game. A or Start plays, X rescans and Y opens Options. |
| In game | D-pad or left stick moves. A or RT sends Genesis C, B or LT sends B, and X sends A. Start opens the game's menu or map. |
| Pause | Tap Back for Resume, Options, Diagnostics or Return to Launcher. B resumes. |
| Options | Use up and down to select a row. A or left and right change it. B returns. |
| Diagnostics | Left or right switches between Stats and Stalls. Y tests stereo and rumble. B clears timings. Back returns to pause. |
| Dashboard | Hold Back and Start together for about a second. |

Write down your mission password before switching games. Returning to the launcher ends the current session.

## Credits

- [Icedomega13 and contributors](https://github.com/Icedomega13/StrikeHDCollection/tree/3ae09922811675ebad07696de2efdb32a31119c8) built StrikeHDCollection, the foundation for the runtime, recompiler and widescreen support.
- The Xbox shell, controller support, audio worker and build layout draw on [PokeRBXB](https://github.com/Darkone83/PokeRBXB). The x86 conversion helper comes from [DarkDash](https://github.com/Darkone83/DarkDash). Thanks to [Team Resurgent](https://github.com/Team-Resurgent/RXDK-VS20XX) for RXDK.
- [SMS Plus GX](https://github.com/libretro/smsplus-gx) and [PicoDrive](https://github.com/notaz/picodrive) helped guide tile caching, rendering and timing. HD Edges uses Andrea Mazzoleni's [Scale2x rules](https://www.scale2x.it/algorithm) on the NV2A.
- The launcher uses the proportional font approach from [EOS](https://github.com/Darkone83/EOS), with [Inter](licenses/inter-OFL.txt) and [Barlow Condensed](licenses/barlow-OFL.txt). The banner and launcher illustrations were created for this project.

## License

The Xbox port is released under [GPL v3](LICENSE). The repository retains the upstream notices for [StrikeHDCollection](licenses/strike-MIT.txt), [Z80](licenses/z80-MIT.txt), [ymfm](licenses/ymfm-BSD.txt) and both fonts. Game names belong to their respective owners. The source license grants no rights to the games or their assets.

<p align="center"><a href="https://github.com/Darkone83"><img src="images/darkone83.webp" alt="Darkone83" width="280"></a></p>
