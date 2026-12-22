/* NOVA release version, G80 (20 Dec 2026): (major << 16) | (minor << 8) | patch. Written into the last 16 bytes of
 * NOVAG80.BIN (fw.c nova_ver_trailer, g80_payload.ld .nver) so a running NOVA can tell an older NOVA on a card.
 * tools/release/make_release.py checks it matches --version. Raise it with every G80 release. */
#ifndef NOVA_VER_H
#define NOVA_VER_H
#define NOVA_G80_VER 0x01000Cu   /* 1.0.12 */
#endif
