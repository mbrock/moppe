"""Surface-detail tags shared by rigid and skinned Blender exporters.

Set mat["moppe_surface"] to the lower-case surface name. The Principled
BSDF still specifies the bulk material, the tag only adds fine detail.
"""

# Names, not indices. render/surface_detail.hh owns the numeric mapping.
_SURFACES = {name.lower(): name for name in (
    "Plain", "Skin", "Hair", "Linen", "Twill", "Leather", "Canvas",
    "Metal", "Wood",
)}


def surface_detail(mat):
    """The C++ SurfaceDetail enumerator for a Blender material."""
    key = mat.get("moppe_surface", "plain") if mat is not None else "plain"
    if not isinstance(key, str) or key not in _SURFACES:
        raise ValueError(f"{mat.name}: bad moppe_surface {key!r}, "
                         f"expected one of {', '.join(_SURFACES)}")
    return _SURFACES[key]
