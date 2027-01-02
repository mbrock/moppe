"""Build C++ entry signatures from the Luv manifest and stage decorations."""
import json
import subprocess as sp


TYPES = {'float': 'float', 'uint': 'unsigned', 'vec2': 'float2', 'vec3': 'float3',
         'vec4': 'float4', 'mat4': 'float4x4', 'uvec4': 'uint4'}
RESOURCES = {'uniform_block': 'Uniform', 'texture_2d': 'Texture2D',
             'depth_texture_2d': 'Depth2D', 'sampler': 'Sampler',
             'comparison_sampler': 'Sampler', 'storage_buffer': 'Storage',
             'read_write_storage_buffer': 'RWStorage'}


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
