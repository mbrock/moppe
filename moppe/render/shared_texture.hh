#pragma once

#include <moppe/render/renderer.hh>

#include <algorithm>
#include <memory>
#include <vector>

namespace moppe::render {
  // For assets with a shorter lifetime than the renderer. Unlike
  // cached_texture, only the callers keep a texture resident. Each type
  // of key names one kind of upload and must include its sampling options.
  template <typename Key>
  struct TexturePool {
    struct Entry {
      Key key;
      std::weak_ptr<Texture> texture;
    };
    std::vector<Entry> entries;
    static inline constexpr int tag = 0;
  };

  template <typename Key, typename Build>
  TexturePtr shared_texture (Renderer& r, const Key& key, Build&& build) {
    using Pool = TexturePool<Key>;
    auto& entries =
      r.cached_resource<Pool> (&Pool::tag, [] (auto&) { return Pool {}; })
        .entries;
    for (const auto& entry : entries)
      if (entry.key == key)
        if (auto existing = entry.texture.lock ())
          return existing;
    std::erase_if (entries, [] (auto& e) { return e.texture.expired (); });
    auto texture = build ();
    if (texture)
      entries.push_back ({ key, texture });
    return texture;
  }
}
