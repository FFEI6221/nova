"""Built-in AES-5 content keys, by UPD model code.

These decrypt Panasonic's own firmware so the installer can rebuild an update package from the person's own
download. Each is recoverable from that model's own camera (read-only, over USB) and already circulates upstream;
the project ships them so a tester needs no separate code. MC262 = GX80 / GX85 / GX7 Mk II; MC361 = G80 / G85 / G81 / G8.

A model with no entry here must supply its key as a local file (aeskey.py). To add a camera, drop its key in.
"""

BUILTIN_KEYS = {
    b"MC262": bytes.fromhex("83fb5ef0c369cfa8961284c73fc82090"),
    b"MC361": bytes.fromhex("786359d3cd00985aee2f1a6d54249ab0"),
}
