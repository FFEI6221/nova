# Porting NOVA to another camera

How NOVA stops being GX80-byte-specific, and what it takes to bring up a new body. This is the plan of record; the GX80
v1.2 -> v1.3 port (`tools/port13/`) is the worked precedent, and `hoangphi01/novax9` is an independent proof that the
same code base ports across models (GX80 -> GX9).

## The honest gate

Three things get called "dumps". They are not equally hard, and only the first is needed to START:

1. **Firmware program image** — Panasonic's public `.bin` update, decrypted. The static code NOVA matches against.
   No camera power-on, no service mode. ~80% of the address work needs only this. **Verified reproducible** (see
   "Firmware acquisition" below): the GX80 v1.3 reference workspace was downloaded and decrypted end-to-end with
   `tools/port13/fwdecrypt.py`; its program image matches `src/fwid.h`'s v1.3 words exactly. The catch is the
   per-model **key** (gate 1b), not the download.
2. **RAM dumps** — live memory, pulled over the camera's USB service interface. Needed only to run the emulator
   (`emu.py`) against real memory, i.e. to *validate* a port, after the static work.
3. **Firmware-accept + SD loader** — the per-model patch that makes the camera run project-signed firmware. This is the
   brick-risk step. Last, always human-confirmed, never guessed. Signatures do not help here.

No amount of tooling removes gate 1. The camera-model survey lives in `targets/` (below).

## What makes it GX80-specific today, and the fix

NOVA calls Panasonic's own firmware functions by absolute address (~1100 literals across `src/` and `sdk/gx80.h`).
Those addresses move between firmware versions and do not exist at the same place — or at all — on another model.

The port is **address resolution by function shape, not by offset**:

| layer | file | what it does |
|---|---|---|
| decoders | `tools/port13/fwreloc.py` | Thumb/ARM BL, movw/movt — pure, shared |
| **fingerprint core** | `tools/port13/fwsig.py` | `function_starts` + `norm_hash` (masks every branch/literal/pointer) + `match` (unique-hash pairing, refuses ambiguity). **Model-independent.** |
| same-model relocate | `tools/port13/fwreloc.py` | v1.2->v1.3 via a shift map (assumes near-identical images) |
| cross-model resolve | *`fwresolve.py` (next)* | pairs functions with `fwsig.match`, then anchors data/table/RAM addresses from literals the matched functions reference |
| per-model data | *`targets/<model>/addrs.tsv` (next)* | the resolved addresses as data; the build reads them; C source stops carrying literals |
| gate | `tools/port13/mkv13.py` law (exit 2 on any unresolved) + `emu.py` | **no binary builds until every address NOVA uses is resolved and verified** |

`norm_hash` is the keystone. It identifies a function by the instructions it runs after masking out everything that
differs between builds (call displacements, loaded addresses, absolute pointers). A function the compiler emitted for
two different bodies from the same Panasonic source hashes identically unless its own logic changed. Proven with no
firmware in `test/port/test_fwsig.py` (decoder vs. `fwid.h` ground truth; masking really is branch-independent;
`match` pairs by shape regardless of position and refuses duplicates).

The discipline is non-negotiable and inherited from `port13`: **a function is matched only when its normalised hash is
unique in both images. Everything ambiguous is left unmatched and listed, never guessed.** A wrong address on a camera
is a crash or a brick.

## Bring-up checklist for a new model

1. Get the decrypted `program` image: download Panasonic's `.bin`, then `fwdecrypt.py BIN out/ --key <model key>`
   (gate 1 + 1b). Add a `targets/<model>/` entry: model id, firmware version(s), link base.
2. `fwsig.fingerprint(ref_img)` once for GX80 (the reference NOVA is written against) and for the target image.
3. `fwsig.match` -> function correspondence. Resolve data/table/RAM literals from matched functions.
4. Triage: everything unresolved goes to `targets/<model>/manual.tsv` with disassembly evidence in both images
   (same rule as `port13/manual_v13.tsv`).
5. Build the emulator workspace (gate 2) and run the suite. Require **0 unresolved**.
6. Only then: the firmware-accept + loader work (gate 3), on the bench, reversible, with Remove-NOVA proven first.

## Firmware acquisition (verified 2026-12-10)

Tested, not assumed:

* Panasonic firmware downloads are public and reachable, e.g. `GX80_V13.zip` (75 MB) and `GX7__V13.zip` (32 MB) from
  `av.jpn.support.panasonic.com/support/share/eww/en/dsc/fts/...` (`/win/*.exe`, `/mac/*.zip`). No account.
* `tools/port13/fwdecrypt.py` turns a downloaded `.bin` into the plaintext workspace. For GX80 the decrypt is correct
  and complete (all 21 encMode=3 components; `program` begins `70f09fe5`, an ARM reset vector; v1.3 `fwid` words match).
* **The AES-5 key is per-model.** The GX80 key (`rebuild.py:KEY`) decrypts GX80; on GX7 it produces noise. So each
  target needs its own 16-byte key.
* Public encMode=3 keys are scarce: `iampaulc/open-camera-firmware/keys.json` publishes **only GM1 and GM5**. None of
  GX80, GX7, G80, GF7, TZ90. GX80's key exists only because NOVA's research extracted it.
* encMode=3 is "read-only" in the toolkit sense: flashing a modified build is blocked by an **ECDSA P-256 signature**
  whose private key Panasonic holds. NOVA defeats this for GX80 with its own project signing key + a one-time
  camera-prep step (installer `camera.py` "RAM key"). **That prep is per-model and is gate 3 — the brick-risk step.**

So for the four target bodies the blocker is no longer "find the firmware" — it is **the per-model AES key** (gate 1b),
and that key is extracted from the camera. This is where the physical cameras are actually needed.

## Camera survey (this project's targets)

| model | code base vs GX80 | firmware file | AES key (gate 1b) | realism |
|---|---|---|---|---|
| **GX9** (MC282) | same RTOS/display/Photo-Style (per novax9) | public | — | proven feasible by novax9 |
| **G80/G81/G85** (MC361) | same ARM generation | public | not published; extract from camera (open-camera-firmware #5 did exactly this, 20/20) | best of the four |
| **GX7 mk1** | older engine, no 4K | public (`GX7__V13`, verified downloaded) | not published; GX80 key gives noise | partial: open-gate / 4K features N/A |
| **TZ90** (ZS70) | compact, different sensor/lens | public | not published | unknown |
| **GF7** | older, no 4K | public | not published | unknown |

Features that assume 4K / open gate / V-Log hardware (`opengate.c`, 4K bitrate) are not portable to bodies that lack
them; those degrade to the look/LUT/menu subset. Function resolution is the same problem regardless.

## Next steps (code)

- `fwresolve.py`: wrap `fwsig.match` + literal anchoring; emit `targets/<model>/addrs.tsv`; exit non-zero on any
  unresolved address NOVA actually uses.
- `targets/` data layout + a loader so `sdk/gx80.h` and `src/` literals come from the per-model table.
- Validate `fwresolve` end-to-end against the known GX80 v1.2->v1.3 answer key (`addrmap_v12_v13.tsv`, 918 rows):
  it must reproduce that mapping with zero wrong, as a regression gate before any new model is trusted.
