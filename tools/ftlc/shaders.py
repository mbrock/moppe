#!/usr/bin/env python3
"""Compile and live-edit C++ shaders against the running Vulkan build's ABI."""
import argparse
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import time

from port import interface, stage_io, starter


def contract(paths):
    info = {s: interface(p) for s, p in paths.items()}
    if 'fragment' in info:
        # Interpolants can change, provided both stages change together.
        # Some shared vertices export trailing values an overlay ignores.
        inputs = info['fragment'].pop('inputs', [])
        if info['vertex'].pop('outputs', [])[:len(inputs)] != inputs:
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


def run(args, work):
    root = Path(__file__).resolve().parents[2]
    src = root / ('moppe/nhal/demo' if args.demo else 'moppe/renderer') / 'shaders/ftlc'
    ref = args.build / ('nhal-shaders' if args.demo else 'nhal-world')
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
    try:
        while child is None or child.poll() is None:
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
                            if p.name not in built or code != built[p.name][1]:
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
                    print(f'Keeping last shaders: {err}', file=sys.stderr, flush=True)
            if args.check:
                return 0
            if child is None:
                exe = args.build / ('nhal-demo' if args.demo else 'moppe')
                child = sp.Popen([exe, *args.game], env=dict(os.environ, MOPPE_VULKAN_SHADERS=str(snapshot)))
                if not args.watch:
                    return child.wait()
            time.sleep(0.04)
        return child.returncode
    finally:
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
    parser.add_argument('--demo', action='store_true', help='run nhal-demo instead of Moppe')
    parser.add_argument('--only', action='append', metavar='PROGRAM', help='select a pass (repeatable)')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--watch', action='store_true', help='keep the compiler running and reload on save')
    mode.add_argument('--check', action='store_true', help='validate without launching')
    mode.add_argument('--starter', metavar='PROGRAM', help='print a C++ skeleton from the built Luv program')
    mode.add_argument('--check-interfaces', action='store_true', help='compile interface probes for every Luv program')
    parser.add_argument('game', nargs=argparse.REMAINDER, help='pass game options after --')
    options = parser.parse_args()
    if not options.compiler and not options.starter:
        parser.error('set --compiler or FTLC_SHADER_ROOT')
    if options.only and (options.starter or options.check_interfaces):
        parser.error('--only selects runnable programs, not interface probes')
    if options.game[:1] == ['--']:
        options.game.pop(0)
    try:
        with tempfile.TemporaryDirectory() as work:
            sys.exit(run(options, Path(work)))
    except (ValueError, OSError, sp.CalledProcessError) as err:
        sys.exit(str(err))
