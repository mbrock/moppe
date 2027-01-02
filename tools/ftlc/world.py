"""Build NHAL's world interface from the C++ shaders and their SPIR-V."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
import subprocess as sp

from packing import packers
from port import metal_source, reflect, shader_command


# Require both entries unless the pass explicitly declares otherwise. A
# misspelled fragment must never silently turn a draw into a shadow caster.
COMPUTE = {
    'boulder_cull', 'cloud_shadow', 'diffuse_rays', 'exposure', 'field_survey',
    'flower_cull', 'forest_copy', 'forest_cull', 'grass_tiles', 'ground_cells',
    'hzb_build', 'hzb_reduce', 'scree', 'shrub_cull', 'shrub_seed',
    'stand_brick_cull', 'sward_cells', 'sward_patches', 'tread_survey',
    'water_cull', 'water_plants',
}
CASTERS = {
    'boulders_shadow', 'forest_far_shadow', 'forest_shadow', 'mesh_shadow',
    'shadow_clear', 'shrub_shadow', 'terrain_shadow',
}


def resource(info, group, item):
    slot = item['binding']
    r = dict(name=item['name'], size=0, spirv=f'set 0, binding {slot}')
    if group == 'ubos':
        block = info['types'][item['type']]
        record = block['name']
        # The shader can include several Draw or Frame layouts. On the
        # host each program already has its own namespace.
        record = {'StandDraw': 'Draw', 'GenesisFrame': 'Frame'}.get(record, record)
        r.update(kind='uniform_block', struct=record, size=item['block_size'],
                 members=block['members'])
    elif group == 'ssbos':
        element, = info['types'][item['type']]['members']
        kind = 'storage_buffer' if item.get('readonly') else 'read_write_storage_buffer'
        r.update(kind=kind, element=element['type'], stride=element['array_stride'])
    elif group == 'separate_images':
        r['kind'] = 'depth_texture_2d' if item['depth'] else 'texture_2d'
    elif group == 'separate_samplers':
        # NHAL's fourth immutable sampler performs the shadow comparison.
        r['kind'] = 'comparison_sampler' if slot == 51 else 'sampler'
    else:
        raise ValueError(f'unsupported shader resource: {group}')
    family, base, count = {
        'ubos': ('buffer', 0, 16), 'ssbos': ('buffer', 0, 16),
        'separate_images': ('texture', 16, 16),
        'separate_samplers': ('sampler', 48, 4),
    }[group]
    if item['set'] != 0 or not base <= slot < base + count:
        raise ValueError(f'invalid NHAL {family} binding: {item}')
    r.update(family=family, binding=slot-base, msl=f'[[{family}({slot-base})]]')
    return r


def manifest(source, outputs):
    stages, resources, colors = [], {}, []
    meta = dict(generator='ftlc', name=source.stem, source=source.name, stages=stages)
    for stage, path in outputs.items():
        info = reflect(path)
        entry, = info['entryPoints']
        stages.append(dict(stage=stage, entry=entry['name'], shader=entry['name'],
                           spirv=path.name))
        if stage == 'compute':
            meta['workgroup_size'] = entry['workgroup_size']
        if stage == 'fragment':
            for output in sorted(info.get('outputs', []), key=lambda o: o['location']):
                colors.append(dict(output, name=f'color{output["location"]}'))
        for group, items in info.items():
            if group in ('entryPoints', 'types', 'inputs', 'outputs'):
                continue
            for item in items:
                slot = item['binding']
                r = resource(info, group, item)
                old = resources.get(slot)
                if old:
                    # Parameter names are local to the stage, field names
                    # belong to the shared host type.
                    r['name'] = old['name']
                    if dict(r, stages=old['stages']) != old:
                        raise ValueError(f'{source}: conflicting declarations at {slot}')
                    old['stages'].append(stage)
                else:
                    resources[slot] = dict(r, stages=[stage])
    meta.update(resources=[resources[i] for i in sorted(resources)],
                fragment_outputs=colors, color_outputs=len(colors))
    return meta


def header(meta):
    name = meta['name']
    lines = ['#pragma once', '#include <moppe/nhal/reflection.hh>',
             f'namespace moppe::nhal::shaders::{name} {{']
    records, bindings = {}, []
    for r in meta['resources']:
        if 'struct' in r:
            record, fields = r['struct'], r['members']
            if records.setdefault(record, fields) != fields:
                raise ValueError(f'{name}: conflicting definitions of {record}')
        mask = ' | '.join('stage_' + s for s in r['stages'])
        bindings.append(f'    {{"{r["name"]}", ResourceKind::{r["kind"]}, '
                        f'{r["binding"]}, {mask}, {r["size"]}}},')
    for record, fields in records.items():
        lines.append(f'  struct {record} {{')
        for field in fields:
            width = {'vec4': 4, 'mat4': 16}[field['type']]
            lines.append(f'    std::array<float, {width}> {field["name"]};')
        lines.append(packers(record, [f['name'] for f in fields]))
        lines.append('  };')
        for field in fields:
            lines.append(f'  static_assert(offsetof({record}, {field["name"]}) == {field["offset"]});')
    for r in meta['resources']:
        if 'struct' in r:
            lines.append(f'  static_assert(sizeof({r["struct"]}) == {r["size"]});')
    if bindings:
        lines.extend(['  inline constexpr Resource resources[] = {', *bindings, '  };'])
    else:
        lines.append('  inline constexpr std::span<const Resource> resources {};')
    entries = {s['stage']: f'"{s["entry"]}"' for s in meta['stages']}
    lines.extend(['  inline constexpr Program program {', f'    .name = "{name}",'])
    for stage in ('vertex', 'fragment', 'compute'):
        lines.append(f'    .{stage}_entry = {entries.get(stage, "nullptr")},')
    lines.extend(['    .resources = resources,', f'    .color_outputs = {meta["color_outputs"]},'])
    if 'workgroup_size' in meta:
        dims = ', '.join(map(str, meta['workgroup_size']))
        lines.append(f'    .workgroup_size = {{{dims}}},')
    return '\n'.join([*lines, '  };', '}', ''])


def build_world(src, compiler, work, out, language):
    def compile_one(source):
        name = source.stem
        stages = (['compute'] if name in COMPUTE else ['vertex'] if name in CASTERS
                  else ['vertex', 'fragment'])
        entries = {s: f'{name}_{s}' for s in stages}
        command, outputs, _ = shader_command(compiler, source, entries, work)
        sp.run(command, check=True)
        for path in outputs.values():
            sp.run(['spirv-val', '--target-env', 'vulkan1.2', path], check=True)
        meta = manifest(source, outputs)
        if language == 'msl':
            for stage, path in outputs.items():
                code = metal_source(path, stage, meta['resources'])
                path.with_suffix('.metal').write_bytes(code)
        (work / f'{name}.hh').write_text(header(meta))
        (work / f'{name}.json').write_text(json.dumps(meta, indent=2) + '\n')
        return name, stages

    with ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 1)) as pool:
        programs = dict(pool.map(compile_one, sorted(src.glob('*.cc'))))
    missing = (COMPUTE | CASTERS) - programs.keys()
    if missing:
        raise ValueError(f'missing shader sources: {sorted(missing)}')
    listing, guides, cmake = [], [], []
    for name, stages in programs.items():
        kind = 'COMPUTE' if name in COMPUTE else 'CASTER' if name in CASTERS else 'DRAWN'
        listing.append(f'MOPPE_WORLD_{kind}({name})\n')
        cmake.append(f'program({name} {" ".join(stages)})\n')
        base, _, suffix = name.rpartition('_')
        if suffix in ('guided', 'overlay'):
            writes = 'true' if suffix == 'guided' else 'false'
            guides.append(f'MOPPE_GUIDED({base}, {name}, {writes})\n')
    (work / 'world_programs.def').write_text(''.join(listing))
    (work / 'world_guides.def').write_text(''.join(guides))
    (work / 'world.cmake').write_text(''.join(cmake))
    # A rejected program leaves the last complete build intact. Preserve
    # unchanged header mtimes so a body edit only recompiles the embed.
    out.mkdir(parents=True, exist_ok=True)
    for path in [*work.iterdir(), *(src / 'layouts').glob('*.hh')]:
        dest = out / path.name
        data = path.read_bytes()
        if not dest.exists() or dest.read_bytes() != data:
            dest.write_bytes(data)
    print(f'FTLC: built {len(programs)} world programs and host layouts in {out}')
