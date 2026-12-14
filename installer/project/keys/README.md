# Keys

Two different kinds of key live here. One is tracked; the others must never be.

## Tracked: the project signing key

- `gx80_custom_p256.json` — the project's own ECDSA P-256 key pair. It is the project's own key, not Panasonic's,
  so it is committed. It signs the rebuilt update packages; the matching public key is in every camera after the
  first flash and in `installer/data/targets.json`.

## Never tracked: per-model content keys (`*.key`)

The AES-5 **content key** decrypts Panasonic's own firmware so a package can be rebuilt. It is Panasonic's, not
ours, so it is copyright-sensitive:

- The **GX80 family** (MC262: GX80 / GX85 / GX7 Mk II) key is already public upstream and ships built into the
  installer. No file is needed.
- Every **other model** (G80 = MC361, and later TZ90 / GX7 / GF7) needs its key in a local file here. These files
  are git-ignored (`*.key`, `*_aes5.key`) and are **never** committed and **never** put in a release download.

### For a beta tester

The maintainer sends you the key for your camera **privately** (not through GitHub, not in the installer
download). Save it here with the name the installer asks for, for example:

```
installer/project/keys/g80_aes5.key
```

The file is just the 16-byte key as 32 hexadecimal characters on one line, for example:

```
0123456789abcdef0123456789abcdef
```

The installer reads it only to rebuild the two bootstrap packages from Panasonic's official firmware **on your own
computer**. The key never leaves your machine and is never written anywhere else.

### Where the installer looks

For a profile with an `aes5` block in `targets.json`, the installer searches (first hit wins):

1. the paths listed in that profile's `aes5.search`
2. `installer/project/keys/<key_file>`

If none exists, it stops with a message naming the file and these locations. It never continues with a wrong or
guessed key, and it never creates one.
