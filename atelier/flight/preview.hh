#ifndef MOPPE_FLIGHT_PREVIEW_HH
#define MOPPE_FLIGHT_PREVIEW_HH

#include <atelier/flight/formation.hh>
#include <atelier/flight/scene.hh>

#include <moppe/site/genesis.hh>

namespace moppe::flight {
  // A pair of snapshots is uploaded once. Between arrivals only the
  // interpolation weight, camera and lighting change.
  class Preview {
  public:
    Preview (nhal::Device& device, const Recipe& recipe);
    ~Preview ();
    void release ();
    nhal::Texture snapshot (std::span<const Relief> history,
                            const View& destination,
                            seconds_t time);
    void draw (std::span<const Relief> history,
               proportion_t progress,
               const View& destination,
               seconds_t time,
               nhal::Texture target = {});

  private:
    nhal::Device& m_device;
    site::Genesis m_relief;
    meters_t m_period;
    int m_from = -1, m_to = -1;
    nhal::Texture m_snapshot;
    std::uint32_t m_width = 0, m_height = 0;
  };
}

#endif
