"""Offline SXP1 codec for Strike HD XB. The caller chooses all input and output paths."""

import hashlib
import struct
from pathlib import Path


# The order is part of the on-disk format. Keep in sync with src/core/sxp.c.
GAMES = ("desert", "jungle", "urban")
EXTENSIONS = (".bin", ".gen", ".rom", ".md", ".smd")
SIZES = {"desert": 1048576, "jungle": 2097152, "urban": 2097152}
SHA1 = {
    "desert": "d7e7d8c358eb845b84fb08f904cc0b95d0a4053d",
    "jungle": "7a7568e39341b1bb218280ee05c2b37c273317b5",
    "urban": "897a8f6a08d6d7d6e5316f8047532b3e4603e705",
}

_PAGE = 32768
_HEADER = struct.Struct("<4sBB2xII40s8x")


def _check_game(game):
    if game not in GAMES:
        raise ValueError("Unknown title: " + str(game))


def _identify(image):
    # SHA-1 is the cartridge revision identifier required by the runtime.
    digest = hashlib.sha1(image).hexdigest()
    for game in GAMES:
        if len(image) == SIZES[game] and digest == SHA1[game]:
            return game
    return None


def normalize(data):
    """Return (game, canonical ROM bytes) for a supported raw or SMD dump."""
    if len(data) - 512 in SIZES.values():
        data = data[512:]
    if len(data) not in SIZES.values():
        raise ValueError("Unsupported cartridge length: %d bytes" % len(data))
    game = _identify(data)
    if game:
        return game, bytes(data)

    # SMD stores odd bytes first, then even bytes, in each 16 KiB bank.
    image = bytearray(len(data))
    for i in range(0, len(data), 16384):
        image[i + 1:i + 16384:2] = data[i:i + 8192]
        image[i:i + 16384:2] = data[i + 8192:i + 16384]
    game = _identify(image)
    if game:
        return game, bytes(image)
    raise ValueError("Unsupported cartridge revision or damaged dump")


def read_rom(path):
    """Read one dump without modifying it. Reject oversized input."""
    with Path(path).open("rb") as src:
        return normalize(src.read(max(SIZES.values()) + 513))


def _header(game, total):
    return _HEADER.pack(b"SXP1", GAMES.index(game), 15, SIZES[game], total,
                        SHA1[game].encode("ascii"))


def _literals(out, src, start, end):
    while start < end:
        size = min(128, end - start)
        out.append(size - 1)
        out.extend(src[start:start + size])
        start += size


def _encode_page(src):
    # Match StrikePack's single-candidate search and literal boundaries.
    last = [-1] * 65536
    out = bytearray()
    start = i = 0
    while i + 3 < _PAGE:
        key = ((src[i] * 251 + src[i + 1]) * 251 + src[i + 2]) & 65535
        prev = last[key]
        last[key] = i
        n = 0
        if prev >= 0:
            while n < 130 and i + n < _PAGE and src[prev + n] == src[i + n]:
                n += 1
        if n < 4:
            i += 1
            continue
        _literals(out, src, start, i)
        distance = i - prev
        out.extend((128 + n - 3, distance & 255, distance >> 8))
        start = i = i + n
    _literals(out, src, start, _PAGE)
    return src if len(out) >= _PAGE else out


def _decode_page(src):
    if len(src) == _PAGE:
        return src
    out = bytearray()
    i = 0
    while i < len(src):
        tag = src[i]
        i += 1
        if tag < 128:
            n = tag + 1
            if i + n > len(src) or len(out) + n > _PAGE:
                raise ValueError("Invalid SXP literal length")
            out.extend(src[i:i + n])
            i += n
        else:
            n = (tag & 127) + 3
            if i + 2 > len(src) or len(out) + n > _PAGE:
                raise ValueError("Invalid SXP back-reference length")
            distance = src[i] + 256 * src[i + 1]
            i += 2
            if not 1 <= distance <= len(out):
                raise ValueError("Invalid SXP back-reference distance")
            # References may overlap the bytes being expanded.
            start = len(out) - distance
            block = out[start:start + n]
            out.extend((block * ((n + distance - 1) // distance))[:n])
    if len(out) != _PAGE:
        raise ValueError("Incomplete SXP page")
    return out


def _limit(game):
    return _HEADER.size + SIZES[game] // _PAGE * (_PAGE + 2)


def unpack(game, package):
    """Decode and validate the header, every page and the cartridge revision."""
    _check_game(game)
    if not _HEADER.size < len(package) <= _limit(game):
        raise ValueError("Invalid SXP file size")
    if package[:_HEADER.size] != _header(game, len(package)):
        raise ValueError("Invalid SXP header or wrong title")
    i = _HEADER.size
    image = bytearray()
    for _ in range(SIZES[game] // _PAGE):
        if i + 2 > len(package):
            raise ValueError("Missing SXP page length")
        n = package[i] + 256 * package[i + 1]
        i += 2
        if not 1 <= n <= _PAGE or i + n > len(package):
            raise ValueError("Invalid SXP page length")
        image.extend(_decode_page(package[i:i + n]))
        i += n
    if i != len(package):
        raise ValueError("Trailing SXP data")
    if _identify(image) != game:
        raise ValueError("SXP cartridge checksum mismatch")
    return bytes(image)


def read_package(game, path):
    """Return a verified package's canonical ROM bytes."""
    _check_game(game)
    with Path(path).open("rb") as src:
        return unpack(game, src.read(_limit(game) + 1))


def pack(game, image):
    """Create a verified SXP1 package from normalized cartridge bytes."""
    _check_game(game)
    if len(image) != SIZES[game] or _identify(image) != game:
        raise ValueError("Expected a verified %s cartridge" % game)
    out = bytearray(_HEADER.size)
    for i in range(0, len(image), _PAGE):
        page = _encode_page(image[i:i + _PAGE])
        out.extend(struct.pack("<H", len(page)))
        out.extend(page)
    out[:_HEADER.size] = _header(game, len(out))
    package = bytes(out)
    if unpack(game, package) != image:
        raise ValueError("SXP verification failed")
    return package
