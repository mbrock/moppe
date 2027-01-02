"""Time Luv source regions with SPV_KHR_shader_clock on RADV."""

from collections import Counter, defaultdict
import json
import os
from pathlib import Path
import re
import struct
import subprocess


def instrument(assembly, source, requested):
    lines = [s.strip() for s in assembly.splitlines() if not s.startswith(';')]
    files = {}
    locations = defaultdict(list)
    types = {}
    main = location = entry = None
    for i, line in enumerate(lines):
        if ' = OpString ' in line:
            files[line.split()[0]] = Path(line.split('"')[1])
        if ' = OpType' in line:
            name, spec = line.split(' = ')
            types[spec] = name
        if line.startswith('OpEntryPoint '):
            main = line.split()[2]
        if line.startswith(f'{main} = OpFunction '):
            entry = i + 2  # after the entry label and any function variables
            while ' = OpVariable ' in lines[entry]:
                entry += 1
        if line.startswith('OpLine '):
            _, file, number, _ = line.split()
            location = int(number) if files[file].name == source else None
        elif line == 'OpNoLine' or line.endswith(' = OpLabel'):
            location = None
        elif location and ' = Op' in line:
            locations[location].append(i)

    if not locations or entry is None:
        raise ValueError(f'no SPIR-V line information for {source}')
    path, = {p for p in files.values() if p.name == source}
    text = path.read_text().splitlines()
    # Take the span of lowered instructions, including nested selections.
    # spirv-val checks that the start dominates the stop before any GPU run.
    regions = [(entry, entry, dict(line=0, source='empty clock pair'))]
    for number in requested:
        indices = locations[number]
        if not indices:
            raise ValueError(f'no mapped result at {source}:{number}')
        start, end = indices[0], indices[-1] + 1
        span = lines[start:end]
        if ('OpFunctionEnd' in span or ' = OpPhi ' in lines[start]
                or any(s.startswith('OpLoopMerge') for s in span)):
            raise ValueError(f'{source}:{number} needs a narrower region')
        if any(start < b and a < end for a, b, _ in regions):
            raise ValueError(f'overlapping probes at {source}:{number}')
        ops = Counter(s.split(' = ')[1].split()[0] for s in span if ' = ' in s)
        row = dict(line=number, source=text[number - 1].strip(),
                   static_ops=dict(ops))
        regions.append((start, end, row))

    # At a shared boundary, record the earlier span before timing the next.
    regions.sort(key=lambda region: region[0])

    # Reuse scalar and vector types. SPIR-V forbids duplicate declarations.
    declarations = []

    def declare(name, spec):
        if spec in types:
            return types[spec]
        declarations.append(f'%{name} = {spec}')
        return '%' + name

    uint = declare('uint', 'OpTypeInt 32 0')
    pair = declare('pair', f'OpTypeVector {uint} 2')
    boolean = declare('bool', 'OpTypeBool')
    void = types['OpTypeVoid']
    signature = declare('signature', f'OpTypeFunction {void} {uint} {uint}')
    pointer = declare('pointer', f'OpTypePointer StorageBuffer {uint}')
    insert = defaultdict(list)
    for n, (start, end, _) in enumerate(regions):
        declarations.append(f'%slot{n} = OpConstant {uint} {4*n}')
        insert[start].append(f'%before{n} = OpReadClockKHR {pair} %one')
        insert[end].append(f'''
%after{n} = OpReadClockKHR {pair} %one
%diff{n} = OpISub {pair} %after{n} %before{n}
%ticks{n} = OpCompositeExtract {uint} %diff{n} 0
%record{n} = OpFunctionCall {void} %record %slot{n} %ticks{n}''')

    # Only one active lane per wave writes. Accumulate the 32-bit deltas
    # as a 64-bit sum without requiring 64-bit shader atomics.
    function = next(i for i, s in enumerate(lines) if ' = OpFunction ' in s)
    insert[function][:0] = declarations + [f'''
%zero = OpConstant {uint} 0
%one = OpConstant {uint} 1
%two = OpConstant {uint} 2
%subgroup = OpConstant {uint} 3
%array = OpTypeRuntimeArray {uint}
%block = OpTypeStruct %array
%storage = OpTypePointer StorageBuffer %block
%counters = OpVariable %storage StorageBuffer
%record = OpFunction {void} None {signature}
%slot = OpFunctionParameter {uint}
%elapsed = OpFunctionParameter {uint}
%begin = OpLabel
%active = OpGroupNonUniformIAdd {uint} %subgroup Reduce %one
%leader = OpGroupNonUniformElect {boolean} %subgroup
OpSelectionMerge %done None
OpBranchConditional %leader %write %done
%write = OpLabel
%lanes = OpIAdd {uint} %slot %one
%lo = OpIAdd {uint} %slot %two
%hi = OpIAdd {uint} %slot %subgroup
%p0 = OpAccessChain {pointer} %counters %zero %slot
%p1 = OpAccessChain {pointer} %counters %zero %lanes
%p2 = OpAccessChain {pointer} %counters %zero %lo
%p3 = OpAccessChain {pointer} %counters %zero %hi
%oldWaves = OpAtomicIAdd {uint} %p0 %one %zero %one
%oldLanes = OpAtomicIAdd {uint} %p1 %one %zero %active
%oldLo = OpAtomicIAdd {uint} %p2 %one %zero %elapsed
%sum = OpIAdd {uint} %oldLo %elapsed
%overflow = OpULessThan {boolean} %sum %oldLo
%carry = OpSelect {uint} %overflow %one %zero
%oldHi = OpAtomicIAdd {uint} %p3 %one %zero %carry
OpBranch %done
%done = OpLabel
OpReturn
OpFunctionEnd''']
    insert[0][:0] = ['OpCapability ShaderClockKHR',
                     'OpCapability GroupNonUniform',
                     'OpCapability GroupNonUniformArithmetic']
    extension = next(i for i, s in enumerate(lines) if not s.startswith('OpCapability'))
    insert[extension].append('OpExtension "SPV_KHR_shader_clock"')
    annotations = next(i for i, s in enumerate(lines) if s.startswith('OpDecorate'))
    insert[annotations].append('''OpDecorate %array ArrayStride 4
OpDecorate %block Block
OpMemberDecorate %block 0 Offset 0
OpDecorate %counters DescriptorSet 0
OpDecorate %counters Binding 15''')
    body = '\n'.join(s for i, line in enumerate(lines) for s in [*insert[i], line])
    return body, [region[2] for region in regions]


def prepare(root, build, scratch, shader, numbers):
    if not re.fullmatch(r'\w+\.(vertex|fragment|compute)', shader):
        raise ValueError('expected PROGRAM.STAGE, e.g. water.vertex')
    if not 1 <= len(numbers) <= 63:
        raise ValueError('select 1 to 63 lines')
    program = shader.split('.')[0]
    path = scratch / f'{shader}.spv'

    def stripped(module):
        return subprocess.check_output(['spirv-opt', '--strip-debug',
                                        '--compact-ids', module, '-o', '-'])

    reference = build / 'nhal-world'
    host = reference / path.name
    if json.loads((reference / f'{program}.json').read_text())['generator'] == 'ftlc':
        # A Luv line probe replaces just one stage. Its varyings must
        # match the FTLC neighbour as well as the host bindings.
        from ftlc.port import interface, stage_io
        subprocess.run(['cmake', '--build', build, '--target',
                        'moppe_nhal_world_reference_spirv'], check=True)
        reference = build / 'nhal-world-reference'
        meta = json.loads((reference / f'{program}.json').read_text())
        module = reference / path.name
        if (interface(module, meta['resources']) != interface(host)
                or stage_io(module) != stage_io(host)):
            raise ValueError(f'{shader}: Luv probe incompatible with FTLC host')
        print(f'{shader}: measuring the Luv reference stage in the FTLC renderer')
    # Use the same batch as the reference build, with line records enabled.
    batch, = [p.stem for p in reference.glob('*.cmake')
              if f'program({program} ' in p.read_text()]
    env = dict(os.environ, MOPPE_BATCH=batch, MOPPE_OUT=str(scratch),
               MOPPE_SOURCE=str(root / 'moppe/renderer/shaders/world.lisp'),
               MOPPE_STAMP=str(scratch / f'{batch}.stamp'))
    subprocess.run([os.getenv('MOPPE_LUV_SHADERC', 'luv-shaderc'), '--spirv-lines',
                    '--target', 'spirv', '--out', scratch,
                    root / 'cmake/manifest.lisp'], env=env, check=True)
    source = json.loads((scratch / f'{program}.json').read_text())['source']
    if stripped(path) != stripped(reference / path.name):
        raise ValueError(f'{shader} differs from the build; rebuild moppe')
    asm = subprocess.check_output(['spirv-dis', '--raw-id', path], text=True)
    body, regions = instrument(asm, source, numbers)
    subprocess.run(['spirv-as', '--target-env', 'spv1.3', '-o', path],
                   input=body, text=True, check=True)
    subprocess.run(['spirv-val', '--target-env', 'vulkan1.3', path], check=True)
    return path, dict(shader=shader, file=source, regions=regions)


def summarize(path, report, serials):
    data = Path(str(path) + '.bin').read_bytes()
    frames = dict(struct.iter_unpack('<Q1024s', data))
    print(' waves/frame  lanes/frame  ticks/wave  source')
    for index, row in enumerate(report['regions']):
        samples = [struct.unpack_from('<IIQ', frames[s], index * 16)
                   for s in serials]
        waves, lanes, ticks = map(sum, zip(*samples))
        row.update(waves=waves, lanes=lanes, ticks=ticks,
                   ticks_per_wave=ticks / waves if waves else None)
        cost = f'{ticks / waves:.1f}' if waves else 'n/a'
        print(f'{waves / len(serials):12.1f} {lanes / len(serials):12.1f} '
              f'{cost:>11}  {report["file"]}:{row["line"]} {row["source"]}')
