#include <moppe/nhal/webgpu/webgpu_device.hh>
#include <moppe/site/wiki/simulation.hh>

#include <string_view>
#include <vector>

#include <emscripten/emscripten.h>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
#include "demos.inc"
#pragma clang diagnostic pop

namespace {
  using namespace moppe;
  struct Demo {
    std::string_view name;
    const nhal::Program* program;
    const char* vertex;
    const char* fragment;
    site::Simulation* simulate;
  };
  constexpr Demo demos[] = {
#include "registry.inc"
  };

  struct View {
    std::unique_ptr<nhal::Device> device;
    nhal::Pipeline pipeline;
    site::Simulation* simulate;
    site::Trace samples;
  };
  std::vector<View> views;
}

extern "C" EMSCRIPTEN_KEEPALIVE int
wiki_start (const char* name, const char* canvas, int width, int height) {
  for (const auto& demo : demos) {
    if (demo.name != name)
      continue;
    auto device = nhal::create_webgpu_device (canvas, width, height);
    nhal::RenderPipelineDesc desc;
    desc.program = demo.program;
    desc.vertex.wgsl = demo.vertex;
    desc.fragment.wgsl = demo.fragment;
    desc.color_formats[0] = device->surface_format ();
    desc.label = demo.name.data ();
    auto pipeline = device->create_render_pipeline (desc);
    views.push_back ({ std::move (device), pipeline, demo.simulate, {} });
    return int (views.size ()) - 1;
  }
  return -1;
}

// The next trace or draw on this view reuses the rows. Copy them before then.
extern "C" EMSCRIPTEN_KEEPALIVE int wiki_trace (int index,
                                                const site::Lanes* controls) {
  auto& view = views[index];
  if (!view.simulate)
    return -1;
  view.samples.clear ();
  view.simulate (*controls, view.samples);
  return int (view.samples.size ());
}

extern "C" EMSCRIPTEN_KEEPALIVE const site::Lanes* wiki_trace_data (int index) {
  return views[index].samples.data ();
}

// One vec4 per viewport, passed as bytes from a Float32Array.
extern "C" EMSCRIPTEN_KEEPALIVE bool
wiki_draw (int index, const site::Lanes* controls, int count) {
  auto& view = views[index];
  auto& device = *view.device;
  if (!device.begin_frame ())
    return false;
  nhal::RenderPassDesc pass;
  pass.colors[0] = { .texture = device.backbuffer () };
  pass.color_count = 1;
  device.begin_render_pass (pass);
  device.set_pipeline (view.pipeline);
  const auto width = device.surface_width () / count;
  for (int i = 0; i < count; ++i) {
    device.set_viewport (i * width, 0, width, device.surface_height ());
    device.set_uniforms (0, controls[i]);
    if (wiki_trace (index, &controls[i]) >= 0)
      device.set_buffer (1, device.upload<site::Lanes> (view.samples));
    device.draw (3);
  }
  device.end_render_pass ();
  device.end_frame ();
  return true;
}
