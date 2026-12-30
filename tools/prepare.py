"""Build private game files from explicitly selected dumps. No network access."""
import argparse
import hashlib
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import sys

from packer import EXTENSIONS, GAMES, SIZES, pack, read_package, read_rom
from recompiler import generate

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "generated"
PROFILES = json.loads((ROOT / "tools/recompiler/profiles.json").read_text(encoding="utf-8"))
SUFFIXES = ("0.c", "1.c", "2.c", "decls.h", "table.c")


def units(game):
    stem = ("" if game == "desert" else game + "_") + "recomp_"
    return [stem + suffix for suffix in SUFFIXES]


def placeholders(game):
    # The executable always has three lookup slots. An omitted game has no code.
    files = {name: b"typedef int strike_unavailable;\n" for name in units(game)}
    prefix = PROFILES[game]["prefix"]
    files[units(game)[-1]] = (
        '#include "runtime/cpu.h"\n'
        f'recomp_fn {prefix}recomp_lookup(uint32_t pc) {{ (void)pc; return 0; }}\n'
    ).encode("ascii")
    return files


def header(selected):
    flags = ", ".join("1" if game in selected else "0" for game in GAMES)
    return (f"#pragma once\nstatic const bool strikeCompiled[SP_COUNT] = {{ {flags} }};\n").encode("ascii")


def plain(path):
    # Follow neither symlinks nor Windows directory junctions when publishing.
    if path.is_symlink() or (path.exists() and getattr(path.stat(), "st_file_attributes", 0) & 0x400):
        raise ValueError(f"Use a regular file or directory instead of a link: {path}")
    return path


def layout(folder, directories, files):
    plain(folder)
    if not folder.exists():
        return
    for path in folder.iterdir():
        plain(path)
        if (path.name in directories and path.is_dir()) or (path.name in files and path.is_file()):
            continue
        raise ValueError(f"Unexpected entry. Move it out of the build folder first: {path}")


def inspect_tree(folder):
    layout(folder, (*GAMES, "data"), ("collection.h",))
    layout(folder / "data", (), [g + ".sxp" for g in GAMES])
    for game in GAMES:
        layout(folder / game, (), units(game))


def check(folder):
    inspect_tree(folder)
    selected = [g for g in GAMES if (folder / "data" / (g + ".sxp")).is_file()]
    if not selected:
        raise ValueError("No games prepared. Run tools\\Prepare.cmd with your own dump first.")
    for game in GAMES:
        source = folder / game
        if game in selected:
            read_package(game, folder / "data" / (game + ".sxp"))
            digest = hashlib.sha256()
            for name in sorted(units(game)):
                digest.update(name.encode("ascii") + b"\0" + (source / name).read_bytes() + b"\0")
            if digest.hexdigest() != PROFILES[game]["output_sha256"]:
                raise ValueError(f"Generated source mismatch for {game}. Run Prepare again.")
        else:
            for name, data in placeholders(game).items():
                if (source / name).read_bytes() != data:
                    raise ValueError(f"Incomplete selection for {game}. Run Prepare again.")
    if (folder / "collection.h").read_bytes() != header(selected):
        raise ValueError("Collection has changed. Run Prepare again and rebuild.")
    return selected


def input_files(paths):
    for name in paths:
        path = Path(name).resolve(strict=True)
        if path == OUTPUT or OUTPUT in path.parents:
            raise ValueError("Keep your input dumps outside generated/.")
        if path.is_file():
            yield path
        elif path.is_dir():
            for item in sorted(path.iterdir()):
                if item.is_file() and item.suffix.lower() in EXTENSIONS:
                    # Avoid treating ordinary Markdown in a dump folder as a cartridge.
                    if item.suffix.lower() == ".md" and item.stat().st_size not in (
                        *SIZES.values(), *(size + 512 for size in SIZES.values())
                    ):
                        continue
                    yield item
        else:
            raise ValueError(f"Expected a file or directory: {path}")


def install(source, dest):
    dest.parent.mkdir(parents=True, exist_ok=True)
    if not dest.exists() or dest.read_bytes() != source.read_bytes():
        source.replace(dest)


def prepare(paths, replace):
    inspect_tree(OUTPUT)
    images = {}
    for path in input_files(paths):
        try:
            game, image = read_rom(path)
        except ValueError as exc:
            raise ValueError(f"{path.name}: {exc}") from exc
        images[game] = image
    if not images:
        raise ValueError("Supply at least one supported cartridge dump.")
    # Default to adding games. A smaller build requires an explicit --replace.
    if not replace:
        for game in GAMES:
            current = OUTPUT / "data" / (game + ".sxp")
            if game not in images and current.exists():
                images[game] = read_package(game, current)

    with TemporaryDirectory(prefix=".strike-", dir=str(ROOT)) as temp:
        staging = Path(temp) / "generated"
        (staging / "data").mkdir(parents=True)
        for game in GAMES:
            dest = staging / game
            dest.mkdir()
            if game in images:
                print("Preparing", game, flush=True)
                generate(game, images[game], dest)
                (staging / "data" / (game + ".sxp")).write_bytes(pack(game, images[game]))
            else:
                for name, data in placeholders(game).items():
                    (dest / name).write_bytes(data)
        (staging / "collection.h").write_bytes(header(images))
        check(staging)
        # Publish only after every input, translation and round trip passed.
        for game in GAMES:
            for name in units(game):
                install(staging / game / name, OUTPUT / game / name)
            package = Path("data") / (game + ".sxp")
            if game in images:
                install(staging / package, OUTPUT / package)
            elif (OUTPUT / package).exists():
                (OUTPUT / package).unlink()
        install(staging / "collection.h", OUTPUT / "collection.h")
    return check(OUTPUT)


def stage(destination, selected):
    # Restrict writes to the solution's two disposable install trees.
    dest = Path(destination).absolute()
    if dest not in [ROOT / c / "Build" / "StrikeHD-XB" for c in ("Debug", "Release")]:
        raise ValueError("Unexpected staging path. Use the solution's default output directory.")
    plain(dest.parent.parent)
    plain(dest.parent)
    layout(dest, ("ui", "data"), ("default.xbe",))
    layout(dest / "ui", (), ("launch.rgb",))
    layout(dest / "data", (), [game + ".sxp" for game in GAMES])
    art = plain(ROOT / "images/launch.rgb").read_bytes()
    if len(art) != 3 * 128 * 128 * 3:
        raise ValueError("Restore images/launch.rgb before building.")
    (dest / "ui").mkdir(parents=True, exist_ok=True)
    (dest / "data").mkdir(exist_ok=True)
    with TemporaryDirectory(dir=str(dest.parent)) as temp:
        candidate = Path(temp) / "output"
        candidate.write_bytes(art)
        candidate.replace(dest / "ui/launch.rgb")
        for game in GAMES:
            target = dest / "data" / (game + ".sxp")
            if game in selected:
                candidate.write_bytes((OUTPUT / "data" / target.name).read_bytes())
                read_package(game, candidate)
                candidate.replace(target)
            elif target.exists():
                target.unlink()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--check", action="store_true", help="verify a previously prepared collection")
    modes.add_argument("--replace", action="store_true", help="keep only the titles supplied this time")
    modes.add_argument("--stage", metavar="DEST", help="copy verified content into the RXDK output")
    parser.add_argument("inputs", nargs="*", help="one or more cartridge files or directories")
    args = parser.parse_args()
    if args.check or args.stage:
        if args.inputs:
            parser.error("Check and stage take no cartridge inputs.")
        games = check(OUTPUT)
        if args.stage:
            stage(args.stage, games)
    else:
        if not args.inputs:
            parser.error('Pass your own game file or folder, e.g. "D:\\Cartridges". See INSTALL.md.')
        games = prepare(args.inputs, args.replace)
    print("Verified private collection:", ", ".join(games))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, RuntimeError) as error:
        sys.exit(f"Strike HD XB: {error}")
