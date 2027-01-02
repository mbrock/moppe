"""Reflect stage interfaces and build C++ entry signatures."""
import json
import re
import subprocess as sp


TYPES = {'float': 'float', 'uint': 'unsigned', 'vec2': 'float2', 'vec3': 'float3',
         'vec4': 'float4', 'mat4': 'float4x4', 'uvec4': 'uint4'}
RESOURCES = {'uniform_block': 'Uniform', 'texture_2d': 'Texture2D',
             'depth_texture_2d': 'Depth2D', 'sampler': 'Sampler',
             'comparison_sampler': 'Sampler', 'storage_buffer': 'Storage',
             'read_write_storage_buffer': 'RWStorage'}


def shader_command(compiler, source, entries, work):
    # Use identical flags for the embedded and live modules. Contraction
    # affects even coverage for tiny triangles such as snowflakes.
    flags = [compiler / 'build/ftlc', '-ffp-contract=fast',
             '-I' + str(compiler / 'examples/fragment')]
    outputs = {s: work / f'{source.stem}.{s}.spv' for s in entries}
    output = work / source.stem if len(entries) > 1 else next(iter(outputs.values()))
    stages = [f'--{s}={entry}' for s, entry in entries.items()]
    return [*flags, *stages, source, '-o', output], outputs, [*flags, '-MM', '-MT', 'deps', source]


def metal_source(path, stage, resources):
    # SPIRV-Cross can drop unused arguments. Preserve sparse Vulkan slots
    # and map each surviving argument to the host's Metal declaration.
    flags = ['--flip-vert-y'] if stage == 'vertex' else []
    source = sp.check_output(['spirv-cross', path, '--msl', '--msl-version',
                              '30000', '--msl-decoration-binding', *flags], text=True)
    slots = {(r['family'], r['spirv'].split()[-1]): r['msl']
             for r in resources if stage in r['stages']}

    def binding(match):
        if match.groups() not in slots:
            raise ValueError(f'{path.name}: unexpected Metal argument {match[0]}')
        return slots[match.groups()]

    return re.sub(r'\[\[(buffer|texture|sampler)\((\d+)\)\]\]', binding, source).encode()


def reflect(path, reflection=None):
    if reflection is None:
        reflection = sp.check_output(['spirv-cross', path, '--reflect'])
    info = json.loads(reflection)
    if not info.get('separate_images'):
        return info
    # Cross reports both Texture2D and Depth2D as texture2D. Follow the
    # depth bit through the pointer and variable to its set-zero binding.
    words = memoryview(path.read_bytes()).cast('I')
    bindings, depth = {}, set()
    i = 5
    while i < len(words):
        count, op = words[i] >> 16, words[i] & 65535
        if not count or i + count > len(words):
            raise ValueError(f'{path}: malformed SPIR-V')
        if op == 54:  # OpFunction: end of globals
            break
        if op == 71 and words[i+2] == 33:  # OpDecorate Binding
            bindings[words[i+1]] = words[i+3]
        elif op == 25 and words[i+4] == 1:  # OpTypeImage Depth
            depth.add(words[i+1])
        elif op == 32 and words[i+3] in depth:  # OpTypePointer
            depth.add(words[i+1])
        elif op == 59 and words[i+1] in depth:  # OpVariable
            depth.add(words[i+2])
        i += count
    slots = {binding for var, binding in bindings.items() if var in depth}
    for image in info['separate_images']:
        image['depth'] = image['binding'] in slots
    return info


def interface(path, resources=None, *, reflection=None):
    """Keep layout, uniform field names and access, not private types or IDs."""
    info = reflect(path, reflection)
    types = info.pop('types', {})
    for group, items in info.items():
        if group == 'entryPoints':
            continue
        for item in items:
            item.pop('name', None)
            if item.get('type') in types:
                members = types[item.pop('type')]['members']
                item['members'] = [{k: v for k, v in m.items() if k != 'name' or group == 'ubos'}
                                   for m in members]
        items.sort(key=lambda i: (i.get('set'), i.get('binding'), i.get('location')))
    if resources is not None:
        # Luv strips debug names. Recover them so swapping two float4
        # fields fails the same check as a change in their offsets.
        uniforms = {r['binding']: r['members'] for r in resources
                    if r['kind'] == 'uniform_block'}
        for block in info.get('ubos', []):
            for field, host in zip(block['members'], uniforms[block['binding']]):
                field['name'] = host['name']
    return info


def stage_io(path):
    # SPIRV-Cross JSON omits Flat and built-ins. Compute always exposes
    # global coordinates and the local index through one Invocation tag.
    info = interface(path)
    locations, flat, builtins = {}, set(), set()
    for line in sp.check_output(['spirv-dis', '--raw-id', path], text=True).splitlines():
        words = line.split()
        if not words or words[0] != 'OpDecorate':
            continue
        if words[2] == 'Location':
            locations[words[1]] = int(words[3])
        elif words[2] == 'Flat':
            flat.add(words[1])
        elif words[2] == 'BuiltIn' and info['entryPoints'][0]['mode'] != 'comp':
            builtins.add(words[3])
    return (info.get('inputs', []), info.get('outputs', []),
            {locations[v] for v in flat}, builtins)


def starter(manifest, *, probe):
    meta = json.loads(manifest.read_text())
    lines = [f'// Port of {meta["source"]}']
    if not probe:
        lines.append('#error Implement the shader before enabling it')
    lines.append('#include "gpu.hh"')
    for r in meta['resources']:
        if r['kind'] == 'uniform_block':
            lines.extend(['', 'struct ' + r['struct'] + ' {'])
            for m in r['members']:
                lines.append(f'  {TYPES[m["type"]]} {m["name"]};')
            lines.append('};')

    for stage in meta['stages']:
        kind = stage['stage']
        inputs, outputs, flat, builtins = stage_io(manifest.parent / stage['spirv'])
        args, result, values = [], [], []
        if kind == 'compute':
            x, y, z = meta['workgroup_size']
            args.append(f'Invocation<{x}, {y}, {z}> lane')
        elif kind == 'vertex':
            args.append('unsigned index')
            if 'InstanceIndex' in builtins:
                args.append('unsigned instance')
            result.append('float4 position')
            values.append('{ 0.0f, 0.0f, 0.0f, 1.0f }')
        else:
            for v in inputs:
                i, ty = v['location'], TYPES[v['type']]
                if i in flat:
                    ty = f'Flat<{ty}>'
                args.append(f'{ty} v{i}')
            if 'FragCoord' in builtins:
                args.append('FragCoord pixel')
            if 'FrontFacing' in builtins:
                args.append('FrontFacing facing')
        for r in meta['resources']:
            if kind not in r['stages']:
                continue
            slot = r['spirv'].split()[-1]
            element = r.get('struct') or TYPES.get(r.get('element'))
            tag = RESOURCES[r['kind']]
            params = f'{element}, {slot}' if element else slot
            args.append(f'{tag}<{params}> {r["name"]}')
        for v in outputs:
            i, ty = v['location'], TYPES[v['type']]
            name = f'v{i}' if kind == 'vertex' else meta['fragment_outputs'][i]['name']
            zero = '0.0f' if ty == 'float' else '{ ' + ', '.join(['0.0f'] * int(ty[-1])) + ' }'
            if kind == 'vertex' and i in flat:
                ty, zero = f'Flat<{ty}>', '{ ' + zero + ' }'
            result.append(f'{ty} {name}')
            values.append(zero)
        lines.append('')
        ret = 'void'
        if result:
            ret = kind.title() + 'Out'
            lines += [f'struct {ret} {{', *(f'  {field};' for field in result), '};', '']
        prefix = f'{ret} {stage["entry"]} ('
        lines.append(prefix + (',\n' + ' ' * len(prefix)).join(args) + ') {')
        lines.append('  // TODO: ' + stage['shader'])
        if probe and values:
            lines.append('  return { ' + ', '.join(values) + ' };')
        lines.append('}')
    return '\n'.join(lines)
