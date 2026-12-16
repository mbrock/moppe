#include <moppe/nhal/buffer_page.hh>
#include <moppe/nhal/table.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <limits>
#include <random>
#include <type_traits>
#include <utility>
#include <vector>

using moppe::nhal::BufferPage;

static_assert (!std::is_copy_constructible_v<BufferPage::Lease>);
static_assert (!std::is_copy_assignable_v<BufferPage::Lease>);
static_assert (std::is_nothrow_move_constructible_v<BufferPage::Lease>);
static_assert (!std::is_move_constructible_v<BufferPage>);

MOPPE_TEST (buffer_page_keeps_padding_and_joins_both_neighbours) {
  BufferPage page (48);
  MOPPE_CHECK (!page.take (0, 1));
  MOPPE_CHECK (!page.take (1, 0));
  MOPPE_CHECK (!page.take (1, 3));
  auto first = page.take (5, 1);
  auto middle = page.take (16, 16);
  auto gap = page.take (11, 1);
  auto last = page.take (16, 32);
  MOPPE_CHECK (first && gap && middle && last);
  MOPPE_CHECK (gap.offset () == 5 && middle.offset () == 16);
  MOPPE_CHECK (page.available () == 0 && !page.take (1, 1));
  first = std::move (last);
  MOPPE_CHECK (!last && first.offset () == 32);
  middle = {};
  MOPPE_CHECK (page.available () == 21 && !page.take (17, 1));
  gap = {};
  MOPPE_CHECK (page.take (32, 1).size () == 32);
  first = {};
  MOPPE_CHECK (page.empty () && page.take (48, 1).size () == 48);
}

MOPPE_TEST (buffer_page_never_wraps_an_aligned_end) {
  constexpr auto limit = std::numeric_limits<std::uint64_t>::max ();
  BufferPage page (limit);
  auto prefix = page.take (limit - 3, 1);
  MOPPE_CHECK (prefix && !page.take (1, 8));
  MOPPE_CHECK (!page.take (4, 1));
  auto end = page.take (3, 2);
  MOPPE_CHECK (end && end.offset () == limit - 3);
  prefix = {};
  end = {};
  MOPPE_CHECK (page.take (limit, 1).size () == limit);
}

MOPPE_TEST (buffer_page_outlives_the_handle_until_the_gpu_retires_it) {
  using namespace moppe::nhal;
  BufferPage page (64);
  Table<BufferPage::Lease> buffers;
  Retirement<BufferPage::Lease> pending;
  const auto a = buffers.insert<Buffer> (page.take (32, 16));
  pending.retire (70, buffers.take (a));
  const auto b = buffers.insert<Buffer> (page.take (32, 16));
  MOPPE_CHECK (a.index == b.index && a.generation != b.generation);
  MOPPE_CHECK (buffers[b].offset () == 32);
  pending.collect (69, [] (auto&) { MOPPE_CHECK (false); });
  MOPPE_CHECK (!page.take (1, 1));
  pending.collect (70, [&] (const auto& lease) {
    MOPPE_CHECK (lease.offset () == 0 && !page.take (1, 1));
  });
  const auto c = page.take (32, 16);
  MOPPE_CHECK (c && c.offset () == 0);
}

MOPPE_TEST (buffer_page_matches_byte_occupancy_through_fragmentation) {
  constexpr std::size_t capacity = 503;
  BufferPage page (capacity);
  std::array<bool, capacity> bytes {};
  std::vector<BufferPage::Lease> live;
  std::mt19937 rng (3364);
  for (int i = 0; i < 20000; ++i) {
    if (!live.empty () && rng () % 5 < 2) {
      auto& lease = live[rng () % live.size ()];
      std::fill_n (bytes.begin () + lease.offset (), lease.size (), false);
      if (&lease != &live.back ())
        lease = std::move (live.back ());
      live.pop_back ();
    } else {
      const auto size = rng () % 43 + 1;
      const auto alignment = 1u << (rng () % 7);
      std::size_t at = 0;
      while (at + size <= capacity &&
             std::find (bytes.begin () + at,
                        bytes.begin () + at + size,
                        true) != bytes.begin () + at + size)
        at += alignment;
      auto lease = page.take (size, alignment);
      if (at + size <= capacity) {
        MOPPE_CHECK (lease && lease.offset () == at && lease.size () == size);
        std::fill_n (bytes.begin () + at, size, true);
        live.push_back (std::move (lease));
      } else {
        MOPPE_CHECK (!lease);
      }
    }
    const auto free = std::count (bytes.begin (), bytes.end (), false);
    MOPPE_CHECK (page.available () == std::uint64_t (free));
  }
  live.clear ();
  MOPPE_CHECK (page.empty () && page.take (capacity, 1).size () == capacity);
}
