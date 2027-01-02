#!/usr/bin/env python3
"""Compile and live-edit C++ shaders against the running Vulkan build's ABI."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import tempfile
import time


def interface(path):
    """Keep layout and access, not SPIR-V IDs, source names or private types."""
    info = json.loads(sp.check_output(['spirv-cross', path, '--reflect']))
    types = info.pop('types', {})
    for group, items in info.items():
        if group == 'entryPoints':
            continue
        for item in items:
            item.pop('name', None)
            if item.get('type') in types:
                members = types[item.pop('type')]['members']
                item['members'] = [{k: v for k, v in m.items() if k != 'name'}
                                   for m in members]
        items.sort(key=lambda i: (i.get('set'), i.get('binding'), i.get('location')))
    return info


def contract(paths):
    info = {s: interface(p) for s, p in paths.items()}
    if 'fragment' in info:
        # Interpolants can change, provided both stages change together.
        if info['vertex'].pop('outputs', []) != info['fragment'].pop('inputs', []):
            raise ValueError('vertex and fragment disagree on varyings')
    return info


class Program:
    def __init__(self, source, reference, compiler, work):
        self.source = source
        self.name = source.stem
        meta = json.loads((reference / (self.name + '.json')).read_text())
        original = {s['stage']: reference / s['spirv'] for s in meta['stages']}
        self.expected = contract(original)
        self.original = {s: p.read_bytes() for s, p in original.items()}
        prefix = work / self.name
        self.outputs = {s: work / f'{self.name}.{s}.spv' for s in original}
        output = prefix if len(original) > 1 else next(iter(self.outputs.values()))
        self.command = [compiler / 'build/ftlc', '-I' + str(compiler / 'examples/fragment')]
        self.command += [f'--{s["stage"]}={s["entry"]}' for s in meta['stages']]
        self.command += [source, '-o', output]
        self.session = None

    def close(self):
        if self.session:
            session = self.session
            self.session = None
            session.communicate()

    def compile(self, watch):
        for path in self.outputs.values():
            path.unlink(missing_ok=True)
        if watch and not self.session:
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
        if not self.session:
            sp.run(self.command, check=True)
        for path in self.outputs.values():
            sp.run(['spirv-val', '--target-env', 'vulkan1.2', path], check=True)
        actual = contract(self.outputs)
        for stage, expected in self.expected.items():
            for key in expected.keys() | actual[stage].keys():
                if actual[stage].get(key) != expected.get(key):
                    raise ValueError(f'{self.name}.{stage}: {key} differ from Luv')
        return {s: p.read_bytes() for s, p in self.outputs.items()}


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


def publish(path, revision, programs, built):
    # See shader_edits.hh. Include the reference itself: never apply an
    # edit validated against a different binary or the other demo's ABI.
    tmp = path.with_suffix('.tmp')
    with tmp.open('wb') as out:
        out.write(f'{revision} {len(programs)}\n'.encode())
        for p in programs:
            version, code = built[p.name]
            stages = ''.join(s[0] for s in code)
            out.write(f'{p.name} {version} {stages}\n'.encode())
            for stage, replacement in code.items():
                for data in (p.original[stage], replacement):
                    out.write(f'{len(data)}\n'.encode())
                    out.write(data)
    tmp.replace(path)


def run(args, work, preview=None):
    root = Path(__file__).resolve().parents[2]
    src = root / ('moppe/nhal/demo' if args.demo else 'moppe/renderer') / 'shaders/ftlc'
    # A disposable edit session. Keep a rejected or unaccepted save out of git.
    if args.scratch:
        if not args.watch or args.demo or args.only != ['present']:
            raise ValueError('use --scratch with --watch --only present')
        src = shutil.copytree(src, work / 'src')
    ref = args.build / ('nhal-shaders' if args.demo else 'nhal-world')
    sources = {p.stem: p for p in sorted(src.glob('*.cc'))}
    if args.only:
        missing = set(args.only) - sources.keys()
        if missing:
            raise ValueError(f'unknown programs: {sorted(missing)}')
        sources = {k: sources[k] for k in dict.fromkeys(args.only)}
    programs = [Program(p, ref, args.compiler, work) for p in sources.values()]
    if not programs:
        raise ValueError('no shader sources')
    snapshot = work / 'shaders.bin'
    def inputs():
        files = [args.compiler / 'examples/fragment/gpu.hh', *src.glob('*.hh'), *sources.values()]
        return {p: p.read_bytes() for p in files}

    seen, good, built = {}, {}, {}
    revision = 0
    child = None
    gameplay = None
    try:
        if args.scratch and (root / 'native/ftlc').is_file():
            try:
                gameplay = Gameplay(root / 'native', work)
            except (ValueError, OSError, sp.CalledProcessError) as err:
                print(f'Native edits unavailable: {err}', file=sys.stderr, flush=True)
        while child is None or child.poll() is None:
            if gameplay:
                gameplay.poll()
            try:
                current = inputs()
            except FileNotFoundError:
                if child is None:
                    raise
                # An editor may unlink the old file before renaming the new one.
                time.sleep(0.04)
                continue
            if current != seen:
                # Invalidate checkpoints even on undo after a failed header edit.
                headers_changed = any(p.suffix == '.hh' and current.get(p) != seen.get(p)
                                      for p in current.keys() | seen.keys())
                seen = current
                start = time.monotonic()
                if headers_changed:
                    for p in programs:
                        p.close()
                try:
                    changes = {}
                    refresh = any(p.suffix == '.hh' and current.get(p) != good.get(p)
                                  for p in current.keys() | good.keys())
                    for p in programs:
                        if refresh or current[p.source] != good.get(p.source):
                            code = p.compile(args.watch)
                            if args.scratch or p.name not in built or code != built[p.name][1]:
                                changes[p.name] = (revision + 1, code)
                    if inputs() != current:
                        # A second save raced the batch. Compile one consistent revision.
                        seen = {}
                        continue
                    if changes:
                        revision += 1
                        candidate = built | changes
                        publish(snapshot, revision, programs, candidate)
                        built = candidate
                        ms = (time.monotonic() - start) * 1000
                        print(f'FTLC {revision}: {", ".join(changes)} ({ms:.1f} ms to publish)', flush=True)
                    good = current
                except (ValueError, OSError, sp.CalledProcessError) as err:
                    if child is None:
                        raise
                    if args.scratch:
                        (work / 'rejected').touch()
                    print(f'Keeping last shaders: {err}', file=sys.stderr, flush=True)
            if args.check:
                return 0
            if child is None:
                exe = args.build / ('nhal-demo' if args.demo else 'moppe')
                env = dict(os.environ, MOPPE_VULKAN_SHADERS=str(snapshot))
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
            time.sleep(0.04)
        return child.returncode
    finally:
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
                        required=not os.getenv('FTLC_SHADER_ROOT'), help='FTLC checkout with build/ftlc')
    parser.add_argument('--build', type=Path, default=Path('build'))
    parser.add_argument('--demo', action='store_true', help='run nhal-demo instead of Moppe')
    parser.add_argument('--scratch', action='store_true', help='watch a private copy of present.cc')
    parser.add_argument('--only', action='append', metavar='PROGRAM', help='select a pass (repeatable)')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--watch', action='store_true', help='keep the compiler running and reload on save')
    mode.add_argument('--check', action='store_true', help='validate without launching')
    parser.add_argument('game', nargs=argparse.REMAINDER, help='pass game options after --')
    options = parser.parse_args()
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
