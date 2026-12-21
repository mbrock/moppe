#pragma once

#include <moppe/render/renderer.hh>

namespace moppe::render {
  // A single actor can mix retained meshes and streamed geometry. Scale
  // both about the same world point, keeping the arithmetic camera-local.
  class ModelScale {
  public:
    ModelScale (position_t pivot, scale_factor_t factor)
        : m_previous (s_active), m_pivot (pivot), m_factor (factor) {
      s_active = factor == 1.f * scale_factor[one] ? nullptr : this;
    }
    ~ModelScale () {
      s_active = m_previous;
    }
    ModelScale (const ModelScale&) = delete;
    ModelScale& operator= (const ModelScale&) = delete;

    void apply (DrawList& dl) const {
      if (s_active != this)
        return;
      dl.translate (m_pivot);
      dl.scale (m_factor);
      dl.translate (-position_value (m_pivot));
    }

    static MeshTransform placed (MeshTransform model) {
      if (s_active) {
        const auto pivot = s_active->m_pivot;
        const auto factor = s_active->m_factor.numerical_value_in (one);
        model.local = Mat4::scaling (Vec3 (factor, factor, factor)) *
                      model.relative_to (position_value (pivot));
        model.origin = pivot;
      }
      return model;
    }

  private:
    inline static thread_local const ModelScale* s_active = nullptr;
    const ModelScale* m_previous;
    position_t m_pivot;
    scale_factor_t m_factor;
  };
}
