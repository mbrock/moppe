#!/usr/bin/env python3
"""Compile and live-edit C++ shaders against the Vulkan or Metal build's ABI."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import select
import shlex
import shutil
import struct
import subprocess as sp
import sys
import tempfile
import time

from port import interface, metal_source, shader_command, stage_io, starter


def contract(info):
    if 'fragment' in info and 'vertex' in info:
        # Interpolants can change, provided both stages change together.
        # Some shared vertices export trailing values an overlay ignores.
        # Keep them in the cached interfaces for the next pair check.
        info = {s: stage.copy() for s, stage in info.items()}
        inputs = info['fragment'].pop('inputs', [])
        if info['vertex'].pop('outputs', [])[:len(inputs)] != inputs:
            raise ValueError('vertex and fragment disagree on varyings')
    return info


def reference_contract(paths, resources):
    return contract({s: interface(p, resources) for s, p in paths.items()})


def slots(resources):
    # The SPIR-V contract alone cannot catch a wrong Metal remapping.
    return {r['spirv']: (r['kind'], r['msl'], r['size'], sorted(r['stages']))
            for r in resources}


class Program:
    def __init__(self, source, reference, compiler, work, metal=None):
        self.source = source
        self.name = source.stem
        meta = json.loads((reference / (self.name + '.json')).read_text())
        original = {s['stage']: reference / s['spirv'] for s in meta['stages']}
        self.resources = meta['resources']
        self.metal = metal
        self.original = {s: (metal / p.with_suffix('.metal').name if metal else p).read_bytes()
                         for s, p in original.items()}
        self.expected = reference_contract(original, self.resources)
        self.validated = {}
        entries = {s['stage']: s['entry'] for s in meta['stages']}
        self.command, self.outputs, self.scan = shader_command(compiler, source, entries, work)
        self.headers = set()
        self.session = None

    def close(self):
        if self.session:
            session = self.session
            self.session = None
            session.communicate()

    def scan_headers(self):
        rule = sp.check_output(self.scan, text=True).replace('\\\n', ' ')
        self.headers = {Path(p.replace('$$', '$')).resolve()
                        for p in shlex.split(rule)[2:]}

    def compile(self, watch, inspector=None):
        for path in self.outputs.values():
            path.unlink(missing_ok=True)
        # FTLC checks the include prefix on every warm build and refuses
        # new includes in the editable body. Only a fresh parse needs -MM.
        if watch and not self.session:
            self.scan_headers()
            # Sources defining macros cannot be checkpointed.
            if b'#define' not in self.source.read_bytes():
                self.session = sp.Popen(self.command + ['--edit'], text=True,
                                        stdin=sp.PIPE, stdout=sp.PIPE)
                if self.session.stdout.readline().strip() != 'ready':
                    self.close()
        if self.session:
            try:
                self.session.stdin.write('build\n')
                self.session.stdin.flush()
                result = self.session.stdout.readline().strip()
            except BrokenPipeError:
                self.close()
                raise
            if result == 'result 1':
                raise ValueError(f'{self.name}: compilation failed')
            if result != 'result 0':
                # A changed include prefix needs a fresh parse.
                self.close()
                self.scan_headers()
        if not self.session:
            sp.run(self.command, check=True)
        # A fragment edit usually emits the exact same vertex module. Keep
        # just the last validated module per stage, scoped to this host ABI.
        info, code = {}, {}
        for stage, path in self.outputs.items():
            data = path.read_bytes()
            cached = self.validated.get(stage)
            if cached is None or cached[0] != data:
                reflection = None
                if inspector and inspector.poll() is None:
                    inspector.stdin.write(f'{len(data)}\n'.encode() + data)
                    inspector.stdin.flush()
                    size = int(inspector.stdout.readline() or 0)
                    reflection = inspector.stdout.read(size)
                    if not size or len(reflection) != size:
                        raise ValueError(f'{path.name}: SPIR-V inspection failed')
                else:
                    sp.run(['spirv-val', '--target-env', 'vulkan1.2', path], check=True)
                cached = (data, interface(path, reflection=reflection),
                          metal_source(path, stage, self.resources) if self.metal else data)
                self.validated[stage] = cached
            _, info[stage], code[stage] = cached
        actual = contract(info)
        for stage, expected in self.expected.items():
            for key in expected.keys() | actual[stage].keys():
                if actual[stage].get(key) != expected.get(key):
                    raise ValueError(f'{self.name}.{stage}: {key} differ from the built shader')
        return code

    def check_targets(self):
        profiles = {'vertex': 'vs_6_0', 'fragment': 'ps_6_0', 'compute': 'cs_6_0'}
        for stage, path in self.outputs.items():
            entry = self.expected[stage]['entryPoints'][0]['name']
            if not self.metal:
                metal_source(path, stage, self.resources)
            # Fold wrapping uint products before WGSL sees them as constant
            # expressions, where overflow is a validation error. Keep the
            # original SPIR-V untouched for Vulkan.
            folded = path.with_suffix('.fold.spv')
            sp.run(['spirv-opt', '--ccp', '--simplify-instructions', path,
                    '-o', folded], check=True)
            wgsl, hlsl = path.with_suffix('.wgsl'), path.with_suffix('.hlsl')
            sp.run(['naga', folded.name, wgsl.name, hlsl.name], cwd=path.parent, check=True)
            sp.run(['naga', wgsl.name], cwd=path.parent, check=True, stdout=sp.DEVNULL)
            sp.run(['dxc', '-T', profiles[stage], '-E', entry, '-Wno-parentheses-equality',
                    hlsl, '-Fo', path.with_suffix('.dxil')], check=True)


class Gameplay:
    """FTLC --live session for the private kit's native rules, not SPIR-V."""
    def __init__(self, native, work):
        self.work = work
        self.revision = 0
        self.source = work / 'rules.cc'
        self.source.write_text('float rule(int channel, int conditions) { return 1.0f; }\n')
        self.linker = native.parent / 'bin/ld'
        self.obj = work / 'gameplay.o'
        self.session = sp.Popen([native / 'ftlc', '--live', '--native-object',
            '-std=c++23', '-O0', f'-I{native}', f'-DFTLC_LIVE_DIR="{work}"',
            native / 'gameplay.cc', self.source, '-o', self.obj],
            stdin=sp.PIPE, stdout=sp.PIPE, text=True)
        try:
            if self.session.stdout.readline() != 'ready\n' or not self.send('build'):
                raise ValueError('native host build failed')
            sp.run([self.linker, '-shared', '-Bsymbolic', self.obj,
                    native / 'loader.o', '-o', work / 'gameplay.so'], check=True)
        except Exception:
            self.session.communicate()
            raise

    def send(self, command):
        self.session.stdin.write(command + '\n')
        self.session.stdin.flush()
        return self.session.stdout.readline() == 'result 0\n'

    def poll(self):
        # The editor submits one atomic save at a time. Even refused builds
        # consume a number, as in FTLC's examples/moppe/session.py.
        request = self.work / f'rules-{self.revision + 1}.cc'
        if not request.exists():
            return
        self.revision += 1
        start = time.monotonic()
        try:
            request.replace(self.source)
            if not self.send('update'):
                raise ValueError('native update failed')
            image = self.work / str(self.revision)
            sp.run([self.linker, '-shared', '-z', 'defs', str(self.obj) + '.update',
                    '-o', image], check=True)
            link = self.work / 'next'
            link.symlink_to(image.name)
            link.replace(self.work / 'current')
            print(f'Published revision {self.revision}: {1000*(time.monotonic()-start):.1f} ms', flush=True)
        except (ValueError, OSError, sp.CalledProcessError) as err:
            print(f'Keeping gameplay: {err}', file=sys.stderr, flush=True)
            (self.work / f'refused-{self.revision}').touch()


def publish(path, revision, programs, built, changes):
    # The manifest is a complete snapshot even if the game skips saves.
    # Keep each program immutable until its replacement is visible.
    candidate = built | changes
    retired = []
    tmp = path.with_suffix('.tmp')
    with tmp.open('w') as manifest:
        print(revision, len(programs), file=manifest)
        for i, p in enumerate(programs):
            version, code = candidate[p.name]
            stages = ''.join(s[0] for s in code)
            print(p.name, version, stages, file=manifest)
            if p.name not in changes:
                continue
            if p.name in built:
                retired.append(Path(f'{path}.{i}.{built[p.name][0]}'))
            with Path(f'{path}.{i}.{version}').open('wb') as out:
                # Compare the reference bytes with the executable at load.
                for stage, replacement in code.items():
                    for data in (p.original[stage], replacement):
                        out.write(f'{len(data)}\n'.encode())
                        out.write(data)
    tmp.replace(path)
    built.update(changes)
    for old in retired:
        old.unlink(missing_ok=True)


def watch_directories(directories):
    # Watch directories rather than files: editors often rename on save.
    # Notifications tell us when to look. Bytes still decide what changed.
    if sys.platform != 'linux':
        return None
    try:
        import ctypes
        libc = ctypes.CDLL(None)
        add = libc.inotify_add_watch
        fd = libc.inotify_init1(os.O_CLOEXEC)
    except (ImportError, AttributeError, OSError):
        return None
    if fd < 0:
        return None
    # IN_CLOSE_WRITE | IN_MOVED_FROM | IN_MOVED_TO | IN_CREATE | IN_DELETE
    mask = 0x008 | 0x040 | 0x080 | 0x100 | 0x200
    for directory in directories:
        if add(fd, os.fsencode(directory), mask) < 0:
            os.close(fd)
            return None
    return fd


def run(args, work, preview=None):
    root = Path(__file__).resolve().parents[2]
    src = root / ('moppe/nhal/demo' if args.demo else 'moppe/renderer') / 'shaders/ftlc'
    # A disposable edit session. Keep a rejected or unaccepted save out of git.
    if args.scratch:
        if not args.watch or args.demo or args.only != ['present']:
            raise ValueError('use --scratch with --watch --only present')
        src = shutil.copytree(src, work / 'src')
    ref = args.build / ('nhal-shaders' if args.demo else 'nhal-world')
    producer = ref / 'compiler.txt'
    embedded = producer.exists() and producer.read_text().strip() == 'ftlc'
    if args.emit_world:
        from world import build_world
        if not embedded:
            raise ValueError('this build does not use FTLC for world shaders')
        build_world(src, args.compiler, work, ref, args.emit_world)
        return 0
    # An embedded FTLC build keeps SPIR-V beside its MSL. Don't rebuild
    # either from a pending edit: the original bytes identify the host.
    metal = ref if sys.platform == 'darwin' else None
    if metal and not embedded:
        ref = ref.with_name(ref.name + '-spirv')
        suite = 'demo' if args.demo else 'world'
        # Refresh both references together. Stale host MSL must fail the
        # byte check rather than silently validating against a newer layout.
        msl = 'nhal-demo' if args.demo else 'moppe_nhal_world_msl'
        sp.run(['cmake', '--build', args.build, '--target', msl, f'moppe_nhal_{suite}_spirv'],
               check=True, stdout=sys.stderr)
    # Whole-library checks also compare the independently built Luv
    # renderer. A focused edit only needs the running host's ABI.
    if args.compare and (not embedded or args.only):
        raise ValueError('--compare needs the complete embedded FTLC world')
    check_luv = embedded and not args.only and (args.check or args.check_targets or args.compare)
    if embedded and (check_luv or args.starter or args.check_interfaces):
        targets = ['moppe_nhal_world_reference_spirv']
        if metal and args.compare:
            targets.append('moppe_nhal_world_reference_msl')
        sp.run(['cmake', '--build', args.build, '--target', *targets], check=True, stdout=sys.stderr)
        luv = args.build / 'nhal-world-reference'
        if not check_luv:
            ref = luv
    if args.starter:
        print(starter(ref / (args.starter + '.json'), probe=False))
        return 0
    if args.check_interfaces:
        manifests = sorted(ref.glob('*.json'))
        if not manifests:
            raise ValueError(f'no shader manifests in {ref}')
        count = 0
        for manifest in manifests:
            source = work / (manifest.stem + '.cc')
            source.write_text(starter(manifest, probe=True))
            program = Program(source, ref, args.compiler, work)
            program.compile(False)
            for path in program.outputs.values():
                if stage_io(ref / path.name) != stage_io(path):
                    raise ValueError(f'{path.name}: stage inputs or outputs differ')
                count += 1
        print(f'{count} stage interfaces checked across {len(manifests)} programs (no shader bodies)')
        return 0
    sources = {p.stem: p for p in sorted(src.glob('*.cc'))}
    if args.only:
        missing = set(args.only) - sources.keys()
        if missing:
            raise ValueError(f'unknown programs: {sorted(missing)}')
        sources = {k: sources[k] for k in dict.fromkeys(args.only)}
    elif not embedded and (args.check or args.check_targets):
        missing = {p.stem for p in ref.glob('*.json')} - sources.keys()
        if missing:
            raise ValueError(f'missing FTLC programs: {sorted(missing)}')
    programs = [Program(p, ref, args.compiler, work, metal) for p in sources.values()]
    if not programs:
        raise ValueError('no shader sources')
    snapshot = work / 'shaders.bin'
    game = 'moppe.app/Contents/MacOS/moppe' if metal else 'moppe'
    exe = args.host or args.build / ('nhal-demo' if args.demo else game)
    key = 'MOPPE_METAL_SHADERS' if metal else 'MOPPE_VULKAN_SHADERS'
    if check_luv:
        # Read the registry, not leftover JSON from removed programs.
        for registry in (luv.glob('*_programs.def'), [ref / 'world_programs.def']):
            names = {line.split('(')[1].split(')')[0] for path in registry
                     for line in path.read_text().splitlines() if line.startswith('MOPPE_WORLD_')}
            if names != sources.keys():
                raise ValueError(f'world program lists differ: {sorted(names ^ sources.keys())}')
        replacements = {}
        for p in programs:
            meta = json.loads((luv / f'{p.name}.json').read_text())
            paths = {s['stage']: luv / s['spirv'] for s in meta['stages']}
            if (slots(meta['resources']) != slots(p.resources)
                    or reference_contract(paths, meta['resources']) != p.expected):
                raise ValueError(f'{p.name}: Luv and FTLC shader interfaces differ')
            if args.compare:
                if metal:
                    paths = {s: args.build / 'nhal-world-reference-msl' / path.with_suffix('.metal').name
                             for s, path in paths.items()}
                replacements[p.name] = (1, {s: path.read_bytes() for s, path in paths.items()})
        print(f'{len(programs)} embedded interfaces match Luv')
        if args.compare:
            # Use the same executable, assets and host bindings in both runs.
            # A rejected snapshot must not masquerade as a perfect match.
            publish(snapshot, 1, programs, {}, replacements)
            args.compare.mkdir(parents=True)
            env = os.environ.copy()
            env.pop(key, None)
            # A fixed sun still leaves water and foliage on wall time.
            # Take the still during the recorder's 60 Hz pre-roll, before
            # it opens the encoder. Both runs draw the same history.
            env.update(MOPPE_VIDEO=str(work / 'preroll.mp4'), MOPPE_VIDEO_START='1',
                       MOPPE_VIDEO_FPS='60', MOPPE_VIDEO_SPEED='1', MOPPE_SCREENSHOT_FRAMES='24')
            env.pop('MOPPE_VIDEO_AUDIO', None)
            for name in ('ftlc', 'luv'):
                shot = args.compare / f'{name}.png'
                result = sp.run([exe, *args.game, '--screenshot', shot], env=env,
                                stderr=sp.PIPE, text=True)
                sys.stderr.write(result.stderr)
                result.check_returncode()
                if name == 'luv' and 'with shader revision 1' not in result.stderr:
                    raise ValueError('no frame submitted with the Luv reference')
                if not shot.stat().st_size:
                    raise ValueError(f'empty capture: {shot}')
                env[key] = str(snapshot)
            return 0
    # A stride change can still produce a valid storage-buffer binding.
    # Freeze shared CPU/GPU constants for the lifetime of the host. Only
    # the FTLC build uses these exact headers; Luv emits its own versions.
    layouts = {p: ((ref / p.name) if embedded else p).read_bytes()
               for p in (src / 'layouts').glob('*.hh')}

    gpu = (args.compiler / 'examples/fragment/gpu.hh').resolve()
    next_scan = 0

    def inputs(*, rescan=False):
        nonlocal next_scan
        # A source save doesn't change include lookup. Walk the tree on
        # header or directory events, overflow (no name), and periodically
        # in case a replaced directory is no longer watched.
        if events is not None and poll.poll(0):
            data = os.read(events, 65536)
            offset = 0
            while offset < len(data):
                _, mask, _, size = struct.unpack_from('iIII', data, offset)
                offset += 16
                directory = mask & 0x40000000  # IN_ISDIR
                if not size or directory or b'.hh\0' in data[offset:offset+size]:
                    rescan = True
                    break
                offset += size
            rescan |= bool(poll.poll(0))
        if rescan or events is None or time.monotonic() >= next_scan:
            files = {gpu, *src.rglob('*.hh'), *sources.values()}
            contents = {p: p.read_bytes() for p in files}
            next_scan = time.monotonic() + 0.25
            return contents
        # Recheck the new include list after compiling, so even an edit to
        # a previously unused header forces a retry before publication.
        active = {gpu, *layouts, *sources.values()}
        for p in programs:
            active.update(p.headers)
        return seen | {p: p.read_bytes() for p in active if p in seen}

    seen, built = {}, {}
    pending = set()
    retry = False
    revision = 0
    child = None
    gameplay = None
    events = None
    inspector = None
    try:
        if args.scratch and (root / 'native/ftlc').is_file():
            try:
                gameplay = Gameplay(root / 'native', work)
            except (ValueError, OSError, sp.CalledProcessError) as err:
                print(f'Native edits unavailable: {err}', file=sys.stderr, flush=True)
        if args.watch:
            # A single request stream for single-program edits. Parallel
            # batches and older toolchains use the individual CLI tools.
            tool = args.compiler / 'bin/moppe-inspect-spirv'
            if tool.is_file():
                inspector = sp.Popen([tool], stdin=sp.PIPE, stdout=sp.PIPE)
            directories = {src, gpu.parent, *(p.parent for p in src.rglob('*.hh'))}
            if gameplay:
                directories.add(work)
            events = watch_directories(directories)
            if events is not None:
                poll = select.poll()
                poll.register(events, select.POLLIN)
        while child is None or child.poll() is None:
            try:
                # After a failed include scan, fixing just the new header
                # must wake the batch even though it isn't in p.headers yet.
                current = inputs(rescan=bool(pending))
            except FileNotFoundError:
                if child is None:
                    raise
                # An editor may unlink the old file before renaming the new one.
                next_scan = 0
                time.sleep(0.04)
                continue
            if retry or current != seen:
                retry = False
                edited = {p for p in current.keys() | seen.keys() if current.get(p) != seen.get(p)}
                # A new header may shadow one on the old search path.
                added = current.keys() - seen.keys()
                seen = current
                start = time.monotonic()
                for p in programs:
                    if added or edited & p.headers:
                        p.close()
                        pending.add(p)
                    elif p.source in edited:
                        pending.add(p)
                try:
                    for path, data in layouts.items():
                        if current.get(path) != data:
                            raise ValueError(f'{path.name} changed: rebuild and restart the host')
                    if len(pending) == 1 and not args.check_targets:
                        program = next(iter(pending))
                        results = {program.name: program.compile(args.watch, inspector)}
                    else:
                        # Drain a failed batch before retrying any session.
                        with ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 1)) as pool:
                            jobs = {p.name: pool.submit(p.compile, args.watch)
                                    for p in programs if p in pending}
                            results = {name: job.result() for name, job in jobs.items()}
                            if args.check_targets:
                                list(pool.map(Program.check_targets, programs))
                    changes = {name: (revision + 1, code) for name, code in results.items()
                               if args.scratch or name not in built or code != built[name][1]}
                    if inputs() != current:
                        # Discard the raced batch, not the entire library.
                        # Rescan its includes even if the next save is undo.
                        for p in pending:
                            p.close()
                        retry = True
                        continue
                    if changes:
                        revision += 1
                        publish(snapshot, revision, programs, built, changes)
                        ms = (time.monotonic() - start) * 1000
                        print(f'FTLC {revision}: {", ".join(changes)} ({ms:.1f} ms to publish)', flush=True)
                    # Retry the whole batch after a failure, even on undo.
                    pending.clear()
                except (ValueError, OSError, sp.CalledProcessError) as err:
                    if child is None:
                        raise
                    if args.scratch:
                        (work / 'rejected').touch()
                    print(f'Keeping last shaders: {err}', file=sys.stderr, flush=True)
            if args.check or args.check_targets:
                count = sum(len(p.outputs) for p in programs)
                print(f'{count} FTLC stages across {len(programs)} complete programs')
                if args.check_targets:
                    print('Translated MSL, validated WGSL and compiled DXIL for every stage')
                return 0
            if child is None:
                env = {**os.environ, key: str(snapshot)}
                if args.scratch:
                    env['MOPPE_SHADER_SCRATCH'] = str(work)
                    space = root / 'voice-space'
                    if space.is_file():
                        env['MOPPE_VOICE_SPACE'] = space.read_text().strip()
                    runner = root / 'voice-runner'
                    if runner.is_file() and env.get('MOPPE_EDIT', '').startswith('amp'):
                        env['MOPPE_VOICE_RUNNER'] = runner.read_text().strip()
                        env['MOPPE_STUDIO'] = str(work / 'studio.sock')
                    base = root / 'voice-base'
                    if base.is_file() and not preview:
                        env['MOPPE_VOICE_BASE'] = base.read_text().strip()
                command = [exe]
                if preview:
                    env['MOPPE_VOICE_PREVIEW'] = (preview / 'restart').read_text()
                    lib = root / 'lib'
                    command = [lib / 'ld.so', '--library-path', f'{lib}:/usr/lib:/lib64',
                               preview / 'preview']
                child = sp.Popen([*command, *args.game], env=env)
                if not args.watch:
                    return child.wait()
            # inputs() may have consumed a native save during compilation.
            if gameplay:
                gameplay.poll()
            if events is None:
                time.sleep(0.04)
            else:
                poll.poll(250)
        return child.returncode
    finally:
        if events is not None:
            os.close(events)
        if inspector:
            inspector.communicate()
        if gameplay:
            gameplay.session.communicate()
        for p in programs:
            p.close()
        if child and child.poll() is None:
            child.terminate()
            child.wait()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', type=Path, default=os.getenv('FTLC_SHADER_ROOT'),
                        help='FTLC checkout with build/ftlc')
    parser.add_argument('--build', type=Path, default=Path('build'))
    parser.add_argument('--host', type=Path, help='launch another executable from this build, e.g. moppe-live')
    parser.add_argument('--demo', action='store_true', help='run nhal-demo instead of Moppe')
    parser.add_argument('--scratch', action='store_true', help='watch a private copy of present.cc')
    parser.add_argument('--only', action='append', metavar='PROGRAM', help='select a pass (repeatable)')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--emit-world', choices=['spirv', 'msl'], help='build world shaders and host headers for CMake')
    mode.add_argument('--watch', action='store_true', help='keep the compiler running and reload on save')
    mode.add_argument('--check', action='store_true', help='validate without launching')
    mode.add_argument('--compare', type=Path, metavar='DIR', help='capture FTLC and Luv in a new directory')
    mode.add_argument('--check-targets', action='store_true',
                      help='also translate to MSL, validate WGSL and compile DXIL')
    mode.add_argument('--starter', metavar='PROGRAM', help='print a C++ skeleton from the built Luv program')
    mode.add_argument('--check-interfaces', action='store_true', help='compile interface probes for every Luv program')
    parser.add_argument('game', nargs=argparse.REMAINDER, help='pass game options after --')
    options = parser.parse_args()
    if not options.compiler and not options.starter:
        parser.error('set --compiler or FTLC_SHADER_ROOT')
    if options.emit_world and (options.only or options.demo):
        parser.error('--emit-world builds the complete world renderer')
    if options.only and (options.starter or options.check_interfaces):
        parser.error('--only selects runnable programs, not interface probes')
    if options.game[:1] == ['--']:
        options.game.pop(0)
    try:
        # Steam and the runner can have different /tmp mounts.
        root = Path(__file__).resolve().parents[2]
        shared = root if options.scratch and (root / 'voice-runner').is_file() else None
        with tempfile.TemporaryDirectory(dir=shared) as work:
            session = Path(work)
            status = run(options, session)
            # Only a clean, explicitly requested exit starts the preview. It
            # gets fresh compiler sessions and never replaces the installed kit.
            if options.scratch and not status and (session / 'restart').is_file():
                with tempfile.TemporaryDirectory(dir=shared) as scratch:
                    status = run(options, Path(scratch), session)
                if status:
                    print('Preview failed. Returning to installed game.', file=sys.stderr)
                    with tempfile.TemporaryDirectory(dir=shared) as scratch:
                        status = run(options, Path(scratch))
            sys.exit(status)
    except (ValueError, OSError, sp.CalledProcessError) as err:
        sys.exit(str(err))
