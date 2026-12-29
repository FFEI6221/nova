#!/usr/bin/env python3
"""Renders the screenshots used by the README, the user guide and the website with the PC simulator.

    python3 host/readme_shots.py [--g80] [outdir] [name-filter]   (run from developer/; default outdir ../docs/images/screens,
                                                                   with --g80 ../docs/images/screens/g80)

Builds host/sim first. Needs out/NOVALUTS.BIN (film and LUT pack: films, LUT previews) and out/NOVALANG.BIN
(python3 gen/mklang.py) for the language shots. Without them the screens still render, with empty previews / in English.
$NOVALUTS / $NOVALANG point the simulator at other packs (the G80 shots: a G80 release package).
--g80: the G80 build of the menus (-DNOVA_G80, host/g80_stubs.c) in the camera's own font, as NOVA draws it on the G80.
The font's outlines come from out/sim/camfont.bin, made here by tools/fontprobe/simfont.py from the G80 firmware image
(firmware/preserved/g80_decrypted, not in the repository) when it is missing.
On Windows without a C compiler, cc and the simulator run in WSL.
Script syntax of the simulator: see the comment at the top of host/sim.c."""
import os, sys, shutil, subprocess
from PIL import Image

MOD = os.path.abspath(os.path.dirname(os.path.abspath(__file__)) + '/..'); os.chdir(MOD)
G80 = '--g80' in sys.argv; ARGS = [a for a in sys.argv[1:] if a != '--g80']
OUT = os.path.abspath(ARGS[0]) if ARGS else os.path.abspath('../docs/images/screens' + ('/g80' if G80 else ''))
FILT = ARGS[1] if len(ARGS) > 1 else ''
PPM = 'out/sim/readme' + ('_g80' if G80 else ''); os.makedirs(PPM, exist_ok=True); os.makedirs(OUT, exist_ok=True)
SRC = ('host/sim.c host/nm_mock.c src/gfx.c src/menu.c src/pages.c src/feat.c src/looks.c src/assets.c src/lut3d.c src/cube.c '
       'src/opengate.c src/ui.c src/can.c src/filmdb.c src/lutc.c src/g9menu.c src/s9menu.c src/i18n.c').split()
WSL = [] if shutil.which('cc') else ['wsl', '-e']      # Windows: build and run in WSL (same folder through /mnt)
if G80 and 'HUDBG' not in os.environ:  # the live view behind the tag-column scenes: the open gate guide's test scene, 4:3
    os.environ['HUDBG'] = os.path.abspath('out/sim/hud_bg.ppm')
    Image.open('../site/assets/g80-open-gate/full.jpg').convert('RGB').resize((640, 480), Image.LANCZOS).save(os.environ['HUDBG'])
if WSL: os.environ['WSLENV'] = ':'.join(v + '/p' for v in ('NOVALUTS', 'NOVALANG', 'CAMFONT', 'HUDBG') if v in os.environ)
SIM = 'host/sim_g80' if G80 else 'host/sim'
FLAGS = ['-DCUBE_HOST']
if G80:
    SRC += 'host/g80_stubs.c src/model_ui.c src/assets_g80.c src/evfont.c'.split()
    FLAGS += ['-DNOVA_G80', '-Isdk', '-fno-pie', '-no-pie']     # non-PIE: the G80 sources pass pointers as u32
    if not os.path.exists('out/sim/camfont.bin'): subprocess.run([sys.executable, '-I', 'tools/fontprobe/simfont.py'], check=True)
subprocess.run(WSL + ['cc', '-O2', '-w'] + FLAGS + ['-o', SIM] + SRC, check=True)

S9 = 'E1 H O '                      # S9 menu option on, leave NOVA's own menu (open at start), short MENU press
FT = 'S b30 K100 b10 D S'           # film shelf -> film detail -> Fine-tune
MY = 'Y3 Y12 Y10 Y50 Y221 Y223 Y277 Y187 Y231 Y35 '   # a few items added to My Menu
SHOTS = [
    # NOVA's own menu
    ('home',            'M1 b2'),
    ('film-shelf',      'S b30'),
    ('film-detail',     'S b30 K100 b10'),
    ('film-finetune',   FT),
    ('tone-tuner',      FT + ' D D S'),
    ('colour-mixer',    FT + ' D D D S'),
    ('adjust-sheet',    'D S M1 b2 t240,129 b10'),
    ('lut',             'R S b20'),
    ('lut-vlog',        'R S b20 D D D D D D D D D D D D D D S b60'),
    ('video',           'T1 M1'),
    ('video-more',      'T1 M1 b2 d240,420,240,150,400 b40'),
    ('video-4k24p',     'T1 D D D D S'),
    ('video-bitrate',   'T1 D D S'),
    ('video-hidden-quality', 'T1 D S'),
    ('exposure',        'T2 M1'),
    ('exposure-picker', 'T2 M1 b2 t240,215 b10'),
    ('overlays',        'T4 M1'),
    ('frame-guides',    'T4 M1 S b10'),
    ('interface',       'T5 M1 b2 d240,420,240,150,400 b40'),
    ('tools',           'T6 M1'),
    # Lumix S9-style menu (short MENU press when enabled)
    ('s9-photo',        S9 + 'V1 Z0,0,3,2'),
    ('s9-popup',        S9 + 'V0 Z0,0,3,2 S'),
    ('s9-mymenu',       S9 + MY + 'Z5,0,0,2'),
    ('s9-video',        S9 + 'V0 Z1,0,0,2'),
    ('s9-nova',         S9 + 'Z4,0,0,2'),
    ('s9-nova-popup',   S9 + 'Z4,2,1,2 S'),
    ('s9-interface',    S9 + 'Z4,5,0,2'),
    # languages (Interface > Language; needs out/NOVALANG.BIN)
    ('it-home',         'Zl2 b20 M1'),
    ('it-s9-nova',      'Zl2 b20 E1 H O b6 Z4,0,0,2 b6'),
    ('de-video',        'Zl3 b20 M1 T1'),
    ('de-shelf',        'Zl3 b20 S b30'),
]
STARTUP = 'H b3 Zi Zp1 b2 !p1 Zp2 b1 !p2 Zp3 b1 !p3 Zr b30 @r1'   # start-up indicator stages (live view, menu closed)
CHIP = (200, 112, 392, 156)                                         # the chip's place in those frames
# G80 build: its own pages (open gate, shutter angle, Smooth ISO, View Assist rows), so its own list
G80_SHOTS = [
    ('home',            'M1 b2'),
    ('film-shelf',      'S b30'),
    ('film-detail',     'S b30 K100 b10'),
    ('lut-vlog',        'R S b20 D D D D D S b60'),
    ('video',           'T1 M1'),
    ('video-open-gate', 'T1 D D S'),
    ('video-shutter',   'T1 M1 b2 d240,420,240,150,400 b40'),
    ('exposure',        'T2 M1'),
    ('exposure-picker', 'T2 M1 b2 t240,215 b10'),
    ('overlays',        'T4 M1'),
    ('frame-guides',    'T4 M1 S b10'),
    ('interface',       'T5 M1 b2 d240,420,240,150,400 b40'),
    ('tools',           'T6 M1'),
    ('s9-photo',        S9 + 'V1 Z0,0,3,2'),
    ('s9-video',        S9 + 'V0 Z1,0,0,2'),
    ('s9-mymenu',       S9 + MY + 'Z5,0,0,2'),
    ('s9-nova',         S9 + 'Z4,0,0,2'),
    ('de-video',        'Zl3 b20 M1 T1'),
    # menu closed: the tag column over a still (sim.c J<n>; the picture itself is not processed by the look). The README
    # uses real camera grabs instead (hud.h SCREEN_GRAB over the same still): these are for layout checks only.
]
if G80:
    SRC += 'host/g80_stubs.c src/model_ui.c src/assets_g80.c src/evfont.c'.split()
    FLAGS += ['-DNOVA_G80', '-Isdk', '-fno-pie', '-no-pie']     # non-PIE: the G80 sources pass pointers as u32
    if not os.path.exists('out/sim/camfont.bin'): subprocess.run([sys.executable, '-I', 'tools/fontprobe/simfont.py'], check=True)
subprocess.run(WSL + ['cc', '-O2', '-w'] + FLAGS + ['-o', SIM] + SRC, check=True)

S9 = 'E1 H O '                      # S9 menu option on, leave NOVA's own menu (open at start), short MENU press
FT = 'S b30 K100 b10 D S'           # film shelf -> film detail -> Fine-tune
MY = 'Y3 Y12 Y10 Y50 Y221 Y223 Y277 Y187 Y231 Y35 '   # a few items added to My Menu
SHOTS = [
    # NOVA's own menu
    ('home',            'M1 b2'),
    ('film-shelf',      'S b30'),
    ('film-detail',     'S b30 K100 b10'),
    ('film-finetune',   FT),
    ('tone-tuner',      FT + ' D D S'),
    ('colour-mixer',    FT + ' D D D S'),
    ('adjust-sheet',    'D S M1 b2 t240,129 b10'),
    ('lut',             'R S b20'),
    ('lut-vlog',        'R S b20 D D D D D D D D D D D D D D S b60'),
    ('video',           'T1 M1'),
    ('video-more',      'T1 M1 b2 d240,420,240,150,400 b40'),
    ('video-4k24p',     'T1 D D D D S'),
    ('video-bitrate',   'T1 D D S'),
    ('video-hidden-quality', 'T1 D S'),
    ('exposure',        'T2 M1'),
    ('exposure-picker', 'T2 M1 b2 t240,215 b10'),
    ('overlays',        'T4 M1'),
    ('frame-guides',    'T4 M1 S b10'),
    ('interface',       'T5 M1 b2 d240,420,240,150,400 b40'),
    ('tools',           'T6 M1'),
    # Lumix S9-style menu (short MENU press when enabled)
    ('s9-photo',        S9 + 'V1 Z0,0,3,2'),
    ('s9-popup',        S9 + 'V0 Z0,0,3,2 S'),
    ('s9-mymenu',       S9 + MY + 'Z5,0,0,2'),
    ('s9-video',        S9 + 'V0 Z1,0,0,2'),
    ('s9-nova',         S9 + 'Z4,0,0,2'),
    ('s9-nova-popup',   S9 + 'Z4,2,1,2 S'),
    ('s9-interface',    S9 + 'Z4,5,0,2'),
    # languages (Interface > Language; needs out/NOVALANG.BIN)
    ('it-home',         'Zl2 b20 M1'),
    ('it-s9-nova',      'Zl2 b20 E1 H O b6 Z4,0,0,2 b6'),
    ('de-video',        'Zl3 b20 M1 T1'),
    ('de-shelf',        'Zl3 b20 S b30'),
]
STARTUP = 'H b3 Zi Zp1 b2 !p1 Zp2 b1 !p2 Zp3 b1 !p3 Zr b30 @r1'   # start-up indicator stages (live view, menu closed)
CHIP = (200, 112, 392, 156)                                         # the chip's place in those frames
# G80 build: its own pages (open gate, shutter angle, Smooth ISO, View Assist rows), so its own list
G80_SHOTS = [
    ('home',            'M1 b2'),
    ('film-shelf',      'S b30'),
    ('film-detail',     'S b30 K100 b10'),
    ('lut-vlog',        'R S b20 D D D D D S b60'),
    ('video',           'T1 M1'),
    ('video-open-gate', 'T1 D D S'),
    ('video-shutter',   'T1 M1 b2 d240,420,240,150,400 b40'),
    ('exposure',        'T2 M1'),
    ('exposure-picker', 'T2 M1 b2 t240,215 b10'),
    ('overlays',        'T4 M1'),
    ('frame-guides',    'T4 M1 S b10'),
    ('interface',       'T5 M1 b2 d240,420,240,150,400 b40'),
    ('tools',           'T6 M1'),
    ('s9-photo',        S9 + 'V1 Z0,0,3,2'),
    ('s9-video',        S9 + 'V0 Z1,0,0,2'),
    ('s9-mymenu',       S9 + MY + 'Z5,0,0,2'),
    ('s9-nova',         S9 + 'Z4,0,0,2'),
    ('de-video',        'Zl3 b20 M1 T1'),
    # menu closed: the tag column over a still (sim.c J<n>; the picture itself is not processed by the look)
    ('hud-all',         'H b3 J1 b4'),
    ('hud-vlog-view',   'H b3 J2 b4'),
    ('hud-smooth-iso',  'H b3 J3 b4'),
    ('hud-rack',        'H b3 J4 b4'),
    ('hud-minimal',     'H b3 J5 b4'),
]
if G80: SHOTS, CHIP = G80_SHOTS, (264, 40, 456, 84)                # the G80 chip sits at the top centre


def save(ppm, name):
    im = Image.open(ppm).convert('RGB')
    im.save(os.path.join(OUT, name + '.png'), optimize=True)


for name, script in SHOTS:
    if FILT and FILT not in name: continue
    r = subprocess.run(WSL + [SIM, PPM, script + ' !' + name], capture_output=True, text=True)
    p = os.path.join(PPM, name + '.ppm')
    if r.returncode or not os.path.exists(p): print('FAILED', name, r.returncode); continue
    save(p, name); print('ok', name)

if not FILT or 'startup' in FILT:
    subprocess.run(WSL + [SIM, PPM, STARTUP], check=True, stdout=subprocess.DEVNULL)
    frames = [Image.open('%s/%s.ppm' % (PPM, n)).convert('RGB') for n in ('p1', 'p2', 'p3', 'r1')]
    frames[1].save(os.path.join(OUT, 'startup-starting.png'), optimize=True)
    frames[3].save(os.path.join(OUT, 'startup-ready.png'), optimize=True)
    # the chip only: a strip of the four stages, 2x nearest neighbour
    crops = [f.crop(CHIP).resize((384, 88), Image.NEAREST) for f in frames]
    strip = Image.new('RGB', (384, 4 * 88 + 3 * 8), (18, 18, 18))
    for i, c in enumerate(crops): strip.paste(c, (0, i * 96))
    strip.save(os.path.join(OUT, 'startup-sequence.png'), optimize=True); print('ok startup')
