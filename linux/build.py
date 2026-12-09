#!/usr/bin/env python3
# Linux build of the host (the counterpart of android/host/CMakeLists.txt): the same host, NVN → Vulkan replay and codec sources, built with clang for arm64
# glibc (aarch64-linux-gnu) as one executable, with linux/ in place of the Android launcher: an SDL3 front end (front_linux.c), AAudio on SDL3 audio
# (aaudio_sdl.c), the Android platform calls the host makes (android_shim.c: ANativeWindow and its Vulkan surface on SDL3, no platform codecs, no phone
# sensors), the glibc thread slot the rewritten game code reads (tls_slot.c) and no companion runtime (peanuts_rt_stub.c).
#   linux/build.py --game <title ID> [--out <dir>] [--jobs N] [--only-compile] [--keep-going] [-O 1]
# Needs: clang, lld, llvm-readelf, python3, pkg-config, SDL3-devel, zlib-devel (an arm64 Fedora toolbox on the device works). Output: <out>/peanuts-linux
# (default linux/out/<title ID>), started as `peanuts-linux <game folder>` (front_linux.c).
# The game code is the pack's, rewritten for Android (pack_android.py): its thread slot read, [tpidr_el0 + 0x10], is linux/tls_slot.c's word on glibc.
# The host's sources are compiled as Android's (__ANDROID__ defined: the platform layer, the replay and the codec paths are those of Android), against
# linux/include's stand-ins for the Android headers; linux/*.c are plain Linux (SDL3 must not see __ANDROID__).
import argparse, concurrent.futures as cf, hashlib, os, re, shutil, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DM, LX = ROOT / 'dm', ROOT / 'linux'
ap = argparse.ArgumentParser()
ap.add_argument('--game', required=True)
ap.add_argument('--out')
ap.add_argument('--cc', default=os.environ.get('CC', 'clang'))
ap.add_argument('--jobs', type=int, default=os.cpu_count() or 8)
ap.add_argument('--only-compile', action='store_true')
ap.add_argument('--keep-going', action='store_true')
ap.add_argument('-O', default='1', help='the host\'s level (the replay is -O2 whatever this says, as on Android)')
a = ap.parse_args()

CC, TARGET = a.cc, '--target=aarch64-linux-gnu'
out = Path(a.out) if a.out else LX / 'out' / a.game
obj, gen = out / 'obj', out / 'gen'
obj.mkdir(parents=True, exist_ok=True); (gen / a.game).mkdir(parents=True, exist_ok=True)

# the generated headers, as android/host/CMakeLists.txt makes them (nxhost_add)
subprocess.run([sys.executable, str(DM / 'games/game.py'), 'header', a.game, str(gen / a.game / 'game_profile.h')], check=True)
subprocess.run([sys.executable, str(DM / 'games/game.py'), 'seed', a.game, str(gen / a.game / 'vk_prewarm_seed.h')], check=True)
# Mach-O assembly → ELF (android/host/macho_asm_to_elf.py)
for s in ('host/entry.S', 'gfx/nvn/nvn_entry.S', 'gfx/nvn/nvn_thunks.S'):
    src, dst = DM / s, gen / 'asm' / Path(s).name
    dst.parent.mkdir(exist_ok=True)
    if not dst.exists() or dst.stat().st_mtime < src.stat().st_mtime:
        subprocess.run([sys.executable, str(ROOT / 'android/host/macho_asm_to_elf.py'), str(src), str(dst)], check=True)

def g(*globs): return [p for pat in globs for p in sorted(ROOT.glob(pat))]
HOST = [p for p in g('dm/host/*.c') if p.name != 'hle_movie_avc.c'] + g('dm/host/plat/plat_android.c', 'dm/host/plat/movie_avc_android.c')
HOST += [p for p in g('dm/host/android/*.c') if p.name != 'jni_android.c']   # JNI: no Java VM here
HOST += g(*(f'dm/peanuts/{n}.c' for n in ('peanuts', 'peanuts_nup', 'peanuts_services', 'peanuts_graph', 'peanuts_frametime', 'peanuts_audiosync', 'peanuts_audiovoice', 'peanuts_gpufloor')))
NSP = g('dm/peanuts/peanuts_nsp.c', 'dm/peanuts/import/nx_nca.c', 'dm/peanuts/import/nx_crypto.c', 'dm/peanuts/import/nx_lz4.c')   # the RomFS read from a .nup (DM_NSP_DIRECT)
GFX = g('dm/gfx/*.c', 'dm/gfx/nvn/*.c', 'dm/gfx/tex/*.c')
VKA = g('dm/gfx/vk_android/*.c')   # the NVN → Vulkan replay; Lossless Scaling frame generation (lsfg/, GPL) is left out: vka_framegen.c says "not in this build"
ASM = sorted((gen / 'asm').glob('*.S'))
TLS_FIRST = LX / 'tls_slot.c'   # linked first: its .tdata word is [tpidr_el0 + 0x10] (tls_slot.c)
LINUX = [TLS_FIRST] + [p for p in g('linux/*.c') if p != TLS_FIRST]
VPX = g('dm/third_party/libvpx/**/*.c')
ZSTD = g('dm/third_party/zstd/zstddeclib.c')
DAV1D = [p for p in g('dm/third_party/dav1d/src/*.c', 'dm/third_party/dav1d/config/tmpl/*.c') if not p.name.endswith('_tmpl.c')] + g('dm/third_party/dav1d/src/arm/cpu.c')
DAV1D += [p for p in g('dm/third_party/dav1d/src/arm/64/*.S') if not re.search(r'(_tmpl|/util)\.S$', str(p))]

def pkg(flag, name):
    r = subprocess.run(['pkg-config', flag, name], capture_output=True, text=True)
    if r.returncode: sys.exit(f'pkg-config {name}: not found (install SDL3-devel)')
    return r.stdout.split()
SDL_CFLAGS, SDL_LIBS = pkg('--cflags', 'sdl3'), pkg('--libs', 'sdl3')

TP = DM / 'third_party'
COMMON = [TARGET, '-g', '-fPIC', '-ffixed-x18', '-fno-omit-frame-pointer', '-D_GNU_SOURCE', '-DDM_LINUX=1']   # x18: reserved as on Android (Bionic's shadow call stack register)
HOST_INC = [f'-I{LX / "include"}', f'-I{gen / a.game}', f'-I{DM / "gfx/nvn/include"}', f'-I{TP / "vulkan-headers/include"}', f'-I{TP / "libvpx"}', f'-I{TP / "libvpx/config"}',
            f'-I{TP / "dav1d/include"}', f'-I{TP / "stb_vorbis"}', f'-I{DM / "host"}']
HOST_FLAGS = COMMON + ['-D__ANDROID__=1', '-D__ANDROID_API__=33', '-DDM_NUP_ZSTD', '-DDM_NSP_DIRECT', '-DNX_COOP_VENDOR=0', '-Wall', '-Wno-unused-function', '-Wno-format',
                       '-Wno-unused-variable', '-Wno-unused-but-set-variable', '-Wno-deprecated-declarations', '-Werror=implicit-function-declaration', '-Werror=return-type',
                       '-Werror=incompatible-pointer-types', '-Werror=int-conversion', '-Wno-error=incompatible-pointer-types-discards-qualifiers', '-fvisibility=hidden', '-include', 'stdbool.h'] + HOST_INC
LINUX_FLAGS = COMMON + ['-O2', '-Wall', '-Werror=implicit-function-declaration', f'-I{LX / "include"}', f'-I{TP / "vulkan-headers/include"}'] + SDL_CFLAGS
VPX_FLAGS = COMMON + ['-O2', '-w', f'-I{TP / "libvpx"}', f'-I{TP / "libvpx/config"}']
ZSTD_FLAGS = COMMON + ['-O2', '-w', '-fvisibility=hidden']
DAV1D_FLAGS = COMMON + ['-O2', '-w', '-fvisibility=hidden', f'-I{ROOT / "android/host/dav1d_config"}', f'-I{TP / "dav1d"}', f'-I{TP / "dav1d/include"}', f'-I{TP / "dav1d/config"}']

def flags_of(s):
    r = str(s.relative_to(ROOT))
    if s in LINUX: return LINUX_FLAGS
    if 'third_party/libvpx' in r: return VPX_FLAGS
    if 'third_party/zstd' in r: return ZSTD_FLAGS
    if 'third_party/dav1d' in r: return DAV1D_FLAGS
    if s.suffix == '.S': return COMMON
    f = HOST_FLAGS + (['-O2'] if s in VKA or s in NSP else [f'-O{a.O}'])
    if r == 'dm/host/main.c': f = f + ['-Dmain=dm_host_main']   # the front end owns main (front_linux.c)
    return f

stamp = obj / 'flags.stamp'; fid = hashlib.sha256(repr((HOST_FLAGS, LINUX_FLAGS, VPX_FLAGS, ZSTD_FLAGS, DAV1D_FLAGS, CC, a.O)).encode()).hexdigest()
if not stamp.exists() or stamp.read_text() != fid: shutil.rmtree(obj, ignore_errors=True); obj.mkdir(parents=True); stamp.write_text(fid)

def stale(o, d, s):
    if not o.exists() or o.stat().st_mtime < s.stat().st_mtime or not d.exists(): return True
    t = o.stat().st_mtime; txt = d.read_text(errors='replace').replace('\\\n', ' ')
    for f in re.split(r'(?<!\\)\s+', txt.split(':', 1)[1] if ':' in txt else ''):
        f = f.replace('\\ ', ' ').strip()
        if f and Path(f).exists() and Path(f).stat().st_mtime > t: return True
    return False

def compile_one(s):
    rel = s.relative_to(ROOT) if s.is_relative_to(ROOT) else s.name
    o = obj / (str(rel).replace('/', '_') + '.o'); d = o.with_suffix('.d')
    if not stale(o, d, s): return s, o, 0, ''
    p = subprocess.run([CC] + flags_of(s) + ['-MMD', '-MF', str(d), '-c', str(s), '-o', str(o)], capture_output=True, text=True, errors='replace')
    return s, o, p.returncode, p.stderr

files = LINUX + HOST + NSP + GFX + VKA + ASM + VPX + ZSTD + DAV1D   # LINUX first: tls_slot.o leads the link
objs, failed = [], []
with cf.ThreadPoolExecutor(a.jobs) as ex:
    for s, o, rc, err in ex.map(compile_one, files):
        objs.append(o)
        if rc: failed.append(s); print(f'--- {s}\n{err.strip()}\n', file=sys.stderr)
print(f'compiled {len(files)} sources, {len(failed)} failed' + (': ' + ', '.join(s.name for s in failed) if failed else ''))
if failed and not a.keep_going: sys.exit(1)
if a.only_compile: sys.exit(1 if failed else 0)

exe = out / 'peanuts-linux'
r = subprocess.run([CC, TARGET, '-fuse-ld=lld', '-pie', '-Wl,--error-limit=0', '-Wl,--build-id', '-Wl,-z,nostart-stop-gc', '-o', str(exe)]
                   + [str(o) for o in objs] + SDL_LIBS + ['-lz', '-lm', '-ldl', '-lpthread'], capture_output=True, text=True, errors='replace')
if r.returncode: print(r.stderr.strip(), file=sys.stderr); sys.exit(1)
# The executable's PT_TLS alignment must be at most 16, or its TLS block starts past tpidr_el0 + 16 and [tpidr_el0 + 0x10] is not dm_tls_slot (tls_slot.c)
ro = subprocess.run(['llvm-readelf', '-lW', str(exe)], capture_output=True, text=True)
m = re.search(r'^\s*TLS\s+\S+\s+\S+\s+\S+\s+\S+\s+\S+\s+\S+\s+(0x[0-9a-f]+)', ro.stdout, re.M)
if m and int(m.group(1), 16) > 16: sys.exit(f'{exe}: PT_TLS alignment {m.group(1)} > 16: the guest thread slot would not be [tpidr_el0 + 0x10] (tls_slot.c)')
print(f'linked {exe}' + (f' (PT_TLS alignment {m.group(1)})' if m else ''))
