# Prepare your cartridges

[Project home](../README.md) · [Build and install](../INSTALL.md)

Use a private working copy and supply your own cartridge dumps. The packer reads only the files or directories you name. After installing the Python dependency, preparation and validation run offline.

## Supported dumps

These are the supported Genesis / Mega Drive USA, Europe revisions. The identifiers refer to raw cartridge bytes after normalization.

| Game | Bytes | SHA-1 |
| --- | ---: | --- |
| Desert Strike – Return to the Gulf | 1,048,576 | `d7e7d8c358eb845b84fb08f904cc0b95d0a4053d` |
| Jungle Strike | 2,097,152 | `7a7568e39341b1bb218280ee05c2b37c273317b5` |
| Urban Strike | 2,097,152 | `897a8f6a08d6d7d6e5316f8047532b3e4603e705` |

Use an unpacked file. The tool recognizes raw dumps, an optional 512-byte copier header and interleaved SMD banks. It checks the normalized contents before translating anything. Your input files stay unchanged.

Folder input checks the top level for `.bin`, `.gen`, `.md`, `.rom` and `.smd` files. It skips ordinary Markdown documents whose sizes cannot match a supported cartridge. Keep unrelated ROMs out of that folder or pass individual filenames. An invalid candidate stops preparation.

## Commands

From the solution folder in Command Prompt, install the pinned decoder once.

```bat
py -3 -m pip install -r tools\requirements.txt
```

Prepare one file, several files or a folder. You can also drop your dumps onto `tools\Prepare.cmd`.

```bat
tools\Prepare.cmd "D:\Cartridges\Desert Strike.md"
tools\Prepare.cmd "D:\Cartridges\Jungle Strike.bin" "D:\Cartridges\Urban Strike.smd"
tools\Prepare.cmd --check
```

Each run keeps previously prepared titles by default. Use **--replace** to select a smaller collection. This removes the other titles from the generated collection. The original dumps stay untouched.

```bat
tools\Prepare.cmd --replace "D:\Cartridges\Strike"
```

If you prefer a shell on another platform, run `python3 -B tools/prepare.py` with the same arguments. Building the Xbox executable requires the Windows toolchain in the [installation guide](../INSTALL.md).

## What happens during preparation

- `packer.py` identifies the cartridge, encodes SXP1 pages and verifies a complete decode against the normalized input.
- `recompiler/` translates 68000 instructions into local C files. Its profiles describe supported revisions, control flow and host hooks. It checks each generated set against its expected fingerprint.
- `prepare.py` checks the complete selection before installing it. Unselected games get empty lookup functions so one title can build on its own. A collection with zero games fails validation.
- `--check` verifies the selected packages and generated sources without recompiling. MSBuild runs this check before compilation. The internal `--stage` step copies only the matching packages and launcher art to the deployment folder.

## Private files

| Path | Contents |
| --- | --- |
| `generated/data/` | Personal SXP packages |
| `generated/desert/`, `generated/jungle/`, `generated/urban/` | Translated source for prepared games or empty placeholders |
| `generated/collection.h` | The selection compiled into the launcher |
| `obj/`, `Debug/`, `Release/` | Local build products, including executables and disc images |

Rebuild after changing the selection. Keep these directories out of commits, releases and issue attachments. The repository's [ignore rules](../.gitignore) list individual public paths because a cartridge can use the same `.md` extension as a README. When adding a new public source file, review its contents and add its exact path to that list.
