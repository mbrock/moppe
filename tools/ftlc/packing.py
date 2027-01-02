"""Typed host-side packers for the FTLC world uniforms."""

# Each quantity is one C++ argument: lane count, unit factors, character.
# UnitExpr<> is dimensionless but still requires a quantity, not a float.
METRE = 'UnitFactor<"metre", 1>'
PER_METRE = 'UnitFactor<"metre", -1>'
DISTANCE = (1, METRE, 'difference')
INVERSE = (1, PER_METRE, 'difference')
ONE = (1, '', 'difference')
PIXEL = (1, 'UnitFactor<"pixel", 1>', 'difference')
ANGLE = (1, 'UnitFactor<"radian", 1>', 'difference')
FREQUENCY = (1, 'UnitFactor<"second", -1>', 'difference')
DISPLACEMENT = (2, METRE, 'difference')
WAVE_VECTOR = (2, PER_METRE, 'difference')
PLAN_POSITION = (2, METRE, 'point')
POSITION = (3, METRE, 'point')

# None is a required raw float. Omitted trailing lanes default to 0.0f.
REGION = (PLAN_POSITION, INVERSE, DISTANCE)
FIELDS = {
    'Frame': {'room_centre': (DISTANCE,) * 4,
              'room_plan': (None, None, DISTANCE, DISTANCE)},
    'Forest': {'eye': (POSITION,), 'world': (DISPLACEMENT,),
               'wind_eye': (POSITION,)},
    'Grass': {f'size_{i}': (DISTANCE,) * 3 for i in 'abc'},
    'Weather': {
        'rain': (ONE, None, ONE, ONE),
        **{f'span_{i}': (DISTANCE,) * 4 for i in 'abcdefgh'},
        **{f'course_{i}': (DISPLACEMENT,) for i in 'abcdefgh'},
    },
    'Terrain': {
        'tread_window': (DISPLACEMENT, INVERSE),
        'snow_window': REGION,
        **{f'thaw_{i}': (PLAN_POSITION, INVERSE) for i in 'abcdefgh'},
    },
    'Sea': {
        **{f'sea_train_{i}': (WAVE_VECTOR, DISTANCE, ANGLE) for i in range(6)},
        **{f'sea_pace_{i}': (FREQUENCY, DISTANCE, DISTANCE, INVERSE)
           for i in range(6)},
    },
    'Submersion': {'surface': (DISTANCE,) * 3},
    'GroundLight': {'region': REGION},
    'Bounce': {'planes': (DISTANCE, DISTANCE, DISTANCE, ONE),
               'region': REGION},
    'Dof': {'lens': (DISTANCE, PIXEL, DISTANCE, DISTANCE),
            'curve': (ONE, ONE)},
    'Post': {'occlusion': (DISTANCE, ONE, DISTANCE, DISTANCE),
             'shafts': (DISTANCE, INVERSE)},
    'Present': {'heat': (DISTANCE, DISTANCE, DISTANCE, ONE),
                'cut_planes': (DISTANCE, DISTANCE, ONE, ONE)},
    'Smear': {'streak': (ONE, PIXEL, None, PIXEL)},
}


def packers(record, members):
    """Emit pack_* and set_* in declaration order for annotated float4s."""
    fields = FIELDS.get(record, {})
    lines = []
    for field in members:
        if field not in fields:
            continue
        params, args, values, setup = [], [], [], []
        for quantity in fields[field]:
            lane = len(values)
            if quantity is None:
                name = 'xyzw'[lane]
                params.append(f'float {name}')
                values.append(name)
            else:
                width, factors, character = quantity
                name = 'xyzw'[lane:lane + width]
                types = f'UnitExpr<{factors}>, QuantityCharacter::{character}'
                if width == 1:
                    kind = 'ShaderScalarFor'
                    values.append(f'encode_shader_scalar<{types}>({name})')
                else:
                    kind = 'ShaderVectorFor'
                    types += f', {width}'
                    setup.append(f'      const auto {name}_packed = '
                                 f'encode_shader_vector<{types}>({name});')
                    values.extend(f'{name}_packed[{i}]' for i in range(width))
                params.append(f'const {kind}<{types}> auto& {name}')
            args.append(name)
        for name in 'xyzw'[len(values):]:
            params.append(f'float {name} = 0.0f')
            args.append(name)
            values.append(name)
        signature = ', '.join(params)
        lines.extend([
            f'    static constexpr std::array<float, 4> pack_{field} '
            f'({signature}) {{',
            *setup,
            '      return {',
            *(f'        {value},' for value in values),
            '      };',
            '    }',
            f'    constexpr void set_{field} ({signature}) {{',
            f'      this->{field} = pack_{field}({", ".join(args)});',
            '    }',
        ])
    return '\n'.join(lines)
