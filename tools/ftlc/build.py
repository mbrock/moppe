#!/usr/bin/env python3
"""Build the Apple Silicon game with the Filnix FTLC fork."""
from hashlib import sha256
from pathlib import Path
import os
import re
import shlex
import shutil
import subprocess as sp
import sys

root = Path.cwd()
build = Path(sys.argv[1]).absolute()
fork = Path(os.environ['FTLC_ROOT']).absolute()
example = fork / 'examples/moppe'
out = build / 'ftlc'
out.mkdir(exist_ok=True)
bridge = out / 'bridge'
bridge.mkdir(exist_ok=True)
focus = None
reload = sys.argv[2:3] == ['--live']
if reload or sys.argv[2:3] == ['--edit']:
  focus = Path(sys.argv[3]).resolve().relative_to(root)
  del sys.argv[2:4]


def generate(path, text):
  if not path.exists() or path.read_text() != text:
    path.write_text(text)


def prepare():
  # Derive both sides from Device. Calls take only a pointer and integers:
  # FTLC's dynamic loader cannot marshal aggregates by value.
  header = Path('moppe/nhal/nhal.hh').read_text().split('class Device {')[1]
  header = re.sub(r'//[^\n]*|/\*.*?\*/', '', header, flags=re.S)
  packets, dispatch, methods = [], [], []
  signature = r'virtual ([^()]+?)\s+(\w+)\s*\(([^()]*)\)\s*(const)?'
  for result, name, args, const in re.findall(signature, ' '.join(header.split())):
    if name in ('info', 'capture_frame', 'capture_region', 'pass_timings',
                'frame_progress', 'pipeline_revision', 'supports_temporal_denoise'):
      continue
    op = len(packets)
    types = [re.sub(r' \w+$', '', a.split(' =')[0].strip())
             for a in args.split(', ') if a]
    params = ', '.join(f'{t} a{i}' for i, t in enumerate(types))
    fields = ' '.join(f'{t.replace("&", "*")} a{i};' for i, t in enumerate(types))
    values = ', '.join(('&' if '&' in t else '') + f'a{i}'
                       for i, t in enumerate(types))
    actual = ', '.join(('*' if '&' in t else '') + f'p.a{i}'
                       for i, t in enumerate(types))
    returns = result != 'void'
    if returns:
      fields += f' {result} result;'
    packets.append(f'struct Packet{op} {{ {fields} }};\n')
    dispatch.append(f'''case {op}: {{
    if (size != sizeof(Packet{op})) break;
    [[maybe_unused]] auto& p = *static_cast<Packet{op}*>(data);
    {"p.result = " if returns else ""}device->{name}({actual});
    return nullptr;
  }}\n''')
    methods.append(f'''{result} {name}({params}) {const} override {{
    Packet{op} p {{ {values} }};
    call({op}, &p, sizeof p);
    {"return p.result;" if returns else ""}
  }}\n''')
  # Only this directory is shared. Clang must never see the SDL overlay.
  generate(bridge / 'packets.inc', ''.join(packets))
  generate(bridge / 'dispatch.inc', ''.join(dispatch))
  generate(bridge / 'methods.inc', ''.join(methods))
  sp.run(['ninja', '-C', build, 'moppe-metal', 'moppe-snapshot-build',
          'moppe_site_shaders'], check=True)

  # Resolve each SDL entry point once. Dereferencing a typed pointer keeps
  # callback arguments and uses such as &SDL_DestroySurface intact.
  platform = Path('moppe/platform/sdl')
  calls = {'SDL_DestroyAudioStream', 'SDL_DestroySurface'}
  files = ('host.cc', 'voice.hh', 'services.cc', 'local_file.cc', 'picture.cc')
  for file in files:
    calls.update(re.findall(r'\b(SDL_\w+)\s*\(', (platform / file).read_text()))
  calls -= {'SDL_WindowFlags', 'SDL_VERSION_ATLEAST'}
  (out / 'SDL3').mkdir(exist_ok=True)
  generate(out / 'SDL3/SDL.h', f'''#pragma once
#include "{build}/_deps/sdl3-src/include/SDL3/SDL.h"
void* native_symbol(const char*);
''' + ''.join(f'''inline auto resolve_{s}() {{
  static auto fn = reinterpret_cast<decltype(&{s})>(native_symbol("{s}"));
  return fn;
}}
#define {s} (*resolve_{s}())
''' for s in sorted(calls)))

  # Apply the fork's workarounds to private copies only.
  patch = example / 'moppe.patch'
  patched = re.findall(r'^--- a/(.*)$', patch.read_text(), re.M)
  for name in patched:
    (out / name).parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(name, out / name)
  sp.run(['patch', '-fs', '-p1', '-i', patch], cwd=out, check=True)
  # Ask Ninja for just the game graph, then undo CMake's unity grouping.
  # FTLC shares headers itself and needs each file's private names isolated.
  commands = sp.check_output(['ninja', '-C', build, '-t', 'commands', 'moppe'],
                             text=True).splitlines()
  sources = []
  for line in commands:
    if ' -c ' not in line or '/_deps/' in line.split(' -c ')[-1]:
      continue
    path = Path(shlex.split(line.rsplit(' -c ', 1)[1])[-1])
    if path.suffix not in ('.cc', '.cpp', '.c', '.cxx'):
      continue
    if path.parent.name == 'Unity':
      files = re.findall(r'^#include "(.*)"', path.read_text(), re.M)
      sources.extend(map(Path, files))
    else:
      sources.append(path)
  sources = [p.relative_to(root) for p in sources if p.suffix != '.mm']
  sources.remove(Path('moppe/renderer/world_shaders_metal.cc'))
  sources.append(Path('tools/ftlc/client.cc'))
  return [out / p if str(p) in patched else p for p in sources]


includes = [
  bridge, out, '.', 'nxt/src', 'third_party/box3d/src', 'third_party/box3d/include',
  'third_party/nanoarrow', 'third_party/zstd', build / '_deps/sdl3-src/include',
  build / 'capture', build / 'nhal-world', build / 'site-shaders',
  build / 'nhal-orogeny',
]
if os.environ.get('FTLC_NATIVE') == '1':
  includes.append(example / 'include')
else:
  units_patch = example / 'mp-units.patch'
  units = out / ('units-' + sha256(units_patch.read_bytes()).hexdigest()[:12])
  if not units.exists():
    staging = out / 'units.tmp'
    shutil.copytree(build / '_deps/mp-units-src', staging, dirs_exist_ok=True)
    sp.run(['patch', '-fs', '-p1', '-i', units_patch], cwd=staging, check=True)
    staging.rename(units)
  includes.extend(units / 'src' / part / 'include'
                  for part in ('core', 'systems', 'utility'))

# Use portable math and platform services: FTLC has neither Apple SDK
# headers nor arm_neon.h. The native library still uses the full SDK.
compiler = fork / 'build/ftlc'
output = build / 'moppe-ftlc'
flags = [
  '-std=c++23', '-O0' if focus else '-O3', '-ffp-contract=off', '-DNDEBUG',
  '-DBOX3D_DISABLE_SIMD', '-DMOPPE_GPU_EVOLUTION', '-U__APPLE__',
  '-DBOX3D_DOUBLE_PRECISION', '-DNANOARROW_IPC_WITH_ZSTD',
  '-DCORE_MATH_IGNORE_FLAGS', '-DNXT_RT_ENABLE_TRACE=0',
  f'-DMOPPE_METAL_LIBRARY="{build}/libmoppe-metal.dylib"',
  f'-DMOPPE_SOURCE_DIR="{root}"', *(f'-I{i}' for i in includes),
  *sys.argv[2:],
]
if focus:
  sys.path.insert(0, str(example))
  if reload:
    from session import live
    sys.exit(live(focus, compiler, flags, build / 'moppe-live', prepare))
  from session import edit
  sys.exit(edit(focus, compiler, flags, output, prepare))

sources = prepare()
print(f'Compiling {len(sources)} sources', flush=True)
os.execv(compiler, [compiler, *flags, *sources, '-o', output])
