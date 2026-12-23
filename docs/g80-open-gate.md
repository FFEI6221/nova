# Open gate on the Lumix G80 / G81 / G85

**Interactive guide:** [site/g80-open-gate.html](../site/g80-open-gate.html). Pick Rec Quality, Open Gate and Image
Area as on the camera and see what NOVA records: the sensor area on a real test frame, the live-view tag, and a
close-up compared with native 4K or native FHD.

## In short

| Mode | Sensor read | File | Detail (native 4K = 100) |
|---|---|---|---|
| Native 4K (camera) | 4128×2322 | 3840×2160 | 100 |
| Native FHD (camera) | full width, reduced | 1920×1080 | 36 |
| NOVA Crop 4:3, 24p | 4128×3096 | 3328×2496 | 98 |
| NOVA Crop 3:2, 30p | 3792×2528 | 3504×2336 | 92 |
| NOVA Full Sensor 2.3K 4:3, 24/25/30p | 4592×3444, every 2nd pixel | 3328×2496 | 42 |

- **Crop** reads every pixel of the largest area the sensor can deliver in time: 4K detail, a taller picture.
- **Full Sensor 2.3K** reads the whole sensor at half resolution and upscales it: the widest view, a little more
  detail than FHD. It is not true open gate (every pixel of the whole sensor), which the sensor cannot read in video.
- Open gate needs Rec Quality 4K 24p / 25p / 30p (MP4). In FHD it pauses and the tag turns amber.
- Open gate does not work with **E-Stabilization (Video)**: the camera's digital stabilizer is built for the 16:9
  frame and stalls on the 4:3 one (live view freezes, battery pull). From the next release open gate pauses while
  E-Stabilization is on; in 1.0.12 and earlier, switch it off yourself.
- New open gate clips play back in the camera.

How it was measured: 60-frame averages of a static tripod scene, aligned to native 4K, compared by SSIM. Details in
[../developer/docs/G80-STATUS.md](../developer/docs/G80-STATUS.md) ("Open gate quality check").
