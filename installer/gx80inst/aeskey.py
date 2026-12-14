"""Per-model AES-5 content key resolution.

The GX80 family (MC262) key is public upstream and ships built in (rebuild.KEY). Every other model (G80/MC361,
TZ90, GX7, GF7) has a copyright-sensitive key that is NEVER committed and NEVER bundled in a release: the installer
reads it from a local file the person supplies. A firmware profile opts in to this with an ``aes5`` block:

    "aes5": {
        "model": "MC361",            # UPD model code (package offset 0x0c; rebuild record parser)
        "key_file": "g80_aes5.key",  # file name the installer looks for locally (never in git)
        "search": ["installer/project/keys/g80_aes5.key", "~/.nova/g80_aes5.key"]
    }

The key file holds the 16-byte content key as 32 hex characters (whitespace/newline ignored). A profile with no
``aes5`` block uses the built-in GX80 key, exactly as before.

Nothing here reaches the network or the camera. The key, once read, stays in memory for the one build and is never
written anywhere.
"""
from __future__ import annotations

from pathlib import Path
from typing import Optional

from . import InstallerError, EXIT_START, EXIT_VERIFY, paths
from . import rebuild as rebuildmod


def profile_uses_builtin_key(prof: dict) -> bool:
    """True for the GX80 family: no per-model key file is needed."""
    return "aes5" not in prof


def _candidates(prof: dict) -> list[Path]:
    a = prof["aes5"]
    out: list[Path] = []
    for s in a.get("search", []):
        p = Path(s).expanduser()
        out.append(p if p.is_absolute() else paths.repo_root() / p)
    # always also look next to the project keys, by the bare file name
    out.append(paths.repo_root() / "installer" / "project" / "keys" / a["key_file"])
    # de-duplicate, keep order
    seen, uniq = set(), []
    for p in out:
        if p not in seen:
            seen.add(p)
            uniq.append(p)
    return uniq


def key_file_for(prof: dict) -> Optional[Path]:
    """The local key file for this profile, or None if it uses the built-in key. Does not read it."""
    if profile_uses_builtin_key(prof):
        return None
    for p in _candidates(prof):
        if p.is_file():
            return p
    return None


def missing_key_text(prof: dict) -> str:
    a = prof["aes5"]
    where = "\n  ".join(str(p) for p in _candidates(prof))
    return (f"The content key for firmware {prof['label']} was not found. This key is not part of NOVA and is "
            f"never shared in the download; the project maintainer sends it to each tester privately. Save it as "
            f"'{a['key_file']}' (32 hex characters) in one of these places and start again:\n  " + where)


def _parse_key(raw: bytes, prof: dict) -> bytes:
    txt = "".join(raw.decode("ascii", "replace").split())
    try:
        key = bytes.fromhex(txt)
    except ValueError:
        raise InstallerError(f"the key file for firmware {prof['label']} is not 32 hex characters", EXIT_VERIFY) from None
    if len(key) != 16:
        raise InstallerError(f"the key file for firmware {prof['label']} decodes to {len(key)} bytes, expected 16",
                             EXIT_VERIFY)
    return key


def resolve(prof: dict) -> tuple[bytes, bytes]:
    """Return (aes_key, model_code) for this profile. GX80 family -> the built-in key. Others -> the local key file.

    Raises InstallerError(EXIT_START) with a where-to-put-it message if a required key file is absent.
    """
    if profile_uses_builtin_key(prof):
        return rebuildmod.KEY, rebuildmod.MODEL
    kf = key_file_for(prof)
    if kf is None:
        raise InstallerError(missing_key_text(prof), EXIT_START)
    key = _parse_key(kf.read_bytes(), prof)
    model = prof["aes5"]["model"].encode("ascii")
    return key, model


def validate_against(prof: dict, official_firmware: bytes) -> bytes:
    """Confirm the resolved key actually decrypts this official file: parse its records with the profile model and
    decrypt the 'program' component, which must begin with a sane ARM image (not high-entropy). Returns the key.

    This catches a wrong key before any package is built, with a clear message instead of a silent bad package.
    """
    key, model = resolve(prof)
    try:
        recs = rebuildmod.records(official_firmware, expected_model=model)
    except Exception as e:  # noqa: BLE001 - surfaced as a friendly installer error
        raise InstallerError(f"the official file is not a {model.decode()} package for firmware {prof['label']} "
                             f"({e})", EXIT_VERIFY) from None
    pr = next((r for r in recs if r["name"] == "program" and r["bytes"]), None)
    if pr is None:
        raise InstallerError(f"the official file has no program component for firmware {prof['label']}", EXIT_VERIFY)
    plain = rebuildmod._decrypt_cached(
        official_firmware[pr["file_offset"]:pr["file_offset"] + pr["bytes"]], pr["field16"], key)
    # a correct key yields clean ARM: the first 64 bytes are low-entropy (few distinct bytes, many zeros). A wrong
    # key yields ciphertext-like noise. This mirrors the PORTING.md 'decrypts clean' check.
    head = plain[:256]
    if len(set(head)) > 200 or head.count(0) < 8:
        raise InstallerError(
            f"the content key for firmware {prof['label']} does not decrypt the official file (the program image "
            f"stays scrambled). Check that the key file is the right one for this camera.", EXIT_VERIFY)
    return key
