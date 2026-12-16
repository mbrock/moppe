# A range that outlives a decision {#rt_buffer_groups}

A reader can stop caring about an image while a device is still reading
its pixels. Give each a handle. A writer can reuse the storage after both
handles are gone.

```cpp
#include <nxtrt/buffer-group.hpp>

std::array<int, 16> samples{};
nxtrt::buffer_group<int, 2> group{samples}; // eight samples per range

if (auto writer = group.try_borrow()) {
    writer->writable()[0] = 87;
    auto image = std::move(*writer).seal(1);
    auto for_device = image;
    image = {};
    // The device owner can still read for_device.view()[0].
    // Retain for_device until the actual read finishes.
}
```

The caller supplies stable storage of existing objects. A group uses a
`farm` to select a free range and keeps the counters and free indices
inline. Borrowing and returning a range take a mutex. Copies of a sealed
loan adjust an atomic count. There is no allocation per loan.

* A writer has exclusive access. Dropping it abandons the write. Sealing
  consumes the writer and publishes a prefix, possibly of length zero.
  Stop using **all** writable spans before either operation. C++ spans do
  not revoke themselves.
* A loan is a copyable read handle. A view borrows from that handle.
  Keep a loan through the last read, even across a suspended coroutine.
  Transfer handles between threads using ordinary synchronized handoff.
  The reference count alone does not publish writes to a new thread.
* A `buffer_id` identifies the group, slot and incarnation for matching
  and logging. It confers no right to read. A new borrow of the same
  slot has a new generation. Keep the group alive through all returns
  and the backing alive through group destruction. Destroying a busy
  group terminates.
* `try_borrow()` returns an empty optional on exhaustion. The owner
  chooses whether to coalesce updates, wait for a completion, or use a
  previous image. A blocked request in a @ref rt_game keeps its loan.
  Budget for that holder as well as work in flight.

Keep a writer until the system producing the data has finished, including
any asynchronous cancellation. If a submission copies all source bytes
synchronously it can drop its read loan on return. A device that reads the
same backing later needs its own loan in a retirement queue. The device
owner is responsible for fences, visibility and mapping rules.

This is the bounded storage part of the [buffer group
proposal](../rfc/new/rfc-0010-firm-buffer-groups-and-io-land.md).
The current wands still receive ordinary spans. The group neither registers
pages with the kernel nor implements kernel-selected receives. A provider
choosing its own slot would need a way to reserve offered storage and
establish which reservation completed.

The bounded checks and the event/device witness in
[`nxtrt/runtime.rkt`](../nxtrt/runtime.rkt) describe the handoff for one
range. [The C++ tests](../test/buffer-group-test.cpp) also cover partitioning,
reuse, broadcast and handoff across threads.
