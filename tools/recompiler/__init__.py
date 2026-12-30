"""Produce the private RXDK translation units from one normalized local ROM."""
import hashlib
import json
from pathlib import Path
from tempfile import TemporaryDirectory


def generate(game, rom, out_dir):
    """Generate five files under out_dir. Return their Path objects in name order."""
    profiles = json.loads(Path(__file__).with_name("profiles.json").read_text(encoding="utf-8"))
    if game not in profiles:
        raise ValueError(f"Unknown game ID: {game}")
    profile = profiles[game]
    if hashlib.sha1(rom).hexdigest() != profile["sha1"]:
        raise ValueError(f"Expected a normalized, supported {game} cartridge")

    try:
        from .recomp import compile_sources
    except (ImportError, OSError) as exc:
        raise RuntimeError("The local recompiler requires capstone==5.0.6") from exc

    # Normalize newlines via binary writes, independently of host OS settings.
    files = {name: text.encode("utf-8") for name, text in compile_sources(rom, profile).items()}
    fingerprint = hashlib.sha256()
    for name in sorted(files):
        fingerprint.update(name.encode("ascii") + b"\0" + files[name] + b"\0")
    if fingerprint.hexdigest() != profile["output_sha256"]:
        raise ValueError(f"{game} code generation mismatch. Verify capstone==5.0.6 and the build tools.")

    destination = Path(out_dir)
    destination.mkdir(parents=True, exist_ok=True)
    outputs = [destination / name for name in sorted(files)]
    # Preserve timestamps of unchanged files to avoid a costly recompile.
    with TemporaryDirectory(dir=str(destination)) as stage:
        for output in outputs:
            data = files[output.name]
            if output.is_file() and output.read_bytes() == data:
                continue
            candidate = Path(stage) / output.name
            candidate.write_bytes(data)
            candidate.replace(output)
    return outputs
