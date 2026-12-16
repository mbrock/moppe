# Who can use these bytes?

A preview of an evolving landscape has several lives. A solver writes a
height field. Its result waits for a decision. A view interpolates two
fields. A device may still be reading a field the view has discarded.

The common question is **what allows the next writer to start?** Give
each independent reader a way to hold the range until its own last use.
Keep the proof of that last use with the subsystem that can observe it.

## Four questions for a buffer

| Question | Examples |
| --- | --- |
| Who owns the storage? | A caller's array, an arena, a device allocation |
| Who picks the range? | A writer taking a free slot, a kernel picking an offered receive buffer |
| Who may touch it now? | One producer, a device filling it, several readers of a sealed prefix |
| What proves each use is over? | A copy returning, a final I/O completion, a particular queue reaching a value |

There can be a fifth, independent cost. A backend can pin pages, bind
memory, map it, or register resources. Keep expensive setup across many
uses when the backend allows it. Registration alone says nothing about
the last read.

## The small piece in NXT

[Ring geometry](../nxt/src/nxtrt/buffer-core.hpp) locates spans.
[A farm](../nxt/src/nxtrt/farm.hpp) chooses a free index. The new
[buffer group](../nxt/docs/rt-buffer-groups.md) uses a farm over a fixed
number of equal ranges in existing storage. The next step in each
range's life is always local.

```text
free  →  exclusive writer  →  sealed readers  →  free
             ↓                     ↑     ↓
         abandoned             copy     release
             ↓                         (last one frees)
            free
```

A handle carries a right. An ID consisting of group, slot and generation
can travel in a trace without extending the life of a range. A span alone
keeps nothing alive. In particular no mutable span may escape sealing.
Group capacity bounds bytes held in those ranges. It says nothing about
coroutine frames, command storage, worker scratch space or the size of
the final world.

In a [behavioral game](../nxt/docs/rt-game.md), an exec can offer a loan.
A vetoed event keeps it. Choosing a different event releases that interest
after the exec has drained. If something else already owns a physical use,
such as a pending GPU read, give that use its own handle. A deadline can
change the picture immediately while that handle lives on. An exec that
directly borrows coroutine-local scratch still has to stop and join before
the borrower advances.

## Three examples in the flight atelier

The [survey](../atelier/flight/formation.cc) gives each producer a writer.
A sealed map can sit in the mailbox, as a pending request, or in the
elected history. Genesis copies two maps into its own staging memory.
The original maps are independent of the command buffer by that point.

[The terrain draw lists](../atelier/flight/scene.cc) have different
lifetimes. One persistent upload buffer holds three ranges of four lists.
A worker does not need a driver object to write a range. In this case the
host fills it during culling. It seals all four lists together and binds
the corresponding offsets directly. Before encoding a read, the host
puts a loan in the device queue's retirement list. Only selection of the
matching [frame retirement](../moppe/renderer/core/frames.cc) or a final device
drain ends that hold. The group picks the slot. The frame serial orders
releases. The presentation image and the command allocator identify
neither the range nor its incarnation.

The [walking companion](../atelier/flight/radio.cc) borrows a range only
after the socket is readable. A successful receive seals exactly the
bytes delivered. The [clock rule](../atelier/flight/trail.cc) can veto
the packet through many render polls. The request keeps the entire
range occupied while it waits. Once elected, the listener decodes the
packet into a small history of poses. Playback no longer needs those
bytes, even though it may show the result for another second. Stopping
at a veto releases the request before closing its socket and storage.

## What the different systems actually do

* NXT's [Linux backend](../nxt/src/nxtrt/raw_uring.hpp) issues ordinary
  reads and receives with addresses supplied by the caller. The older
  [provided-buffer](../nxt/rfc/new/rfc-0009-wishes-urges-and-provided-buffers.md)
  and [firm ownership](../nxt/rfc/new/rfc-0010-firm-buffer-groups-and-io-land.md)
  RFCs describe additional mechanisms. The new group works with existing
  wands without a Linux-specific fast path.
* With [registered buffers](https://man7.org/linux/man-pages/man3/io_uring_register_buffers.3.html)
  the application can name an already registered region for fixed I/O.
  With a [provided ring](https://man7.org/linux/man-pages/man3/io_uring_register_buf_ring.3.html)
  it offers a group and the kernel can select a particular buffer. A future
  adapter would hold one writer per offered ID. Look for an actual
  selection in each completion, correlate it to that reservation, validate
  the byte count, then seal. Re-offer only after the last consumer lets
  go. Never give two allocators concurrent authority to select the same
  slot.
* A [multishot receive](https://man7.org/linux/man-pages/man3/io_uring_prep_recv_multishot.3.html)
  can stay armed through many selections. The request's `F_MORE` and an
  incremental buffer's [`F_BUF_MORE`](https://man7.org/linux/man-pages/man3/io_uring_buf_ring_add.3.html)
  concern different lifetimes. Start with whole-buffer selection. A
  producer that still owns a suffix needs a finer contract. Resource
  [registration tags](https://man7.org/linux/man-pages/man2/io_uring_register.2.html)
  give another completion for a retired registration.
* Luv's [GPU arena](https://github.com/mbrock/luv/blob/dcd49b332c41360b3f451fe16cab5d80e96bd402/hal/buffer-arena.lisp#L142)
  handles variable-sized slices, backing growth and coalescing. A freed
  slice can carry `ready-after` before it rejoins the free list. The
  [terrain arenas](https://github.com/mbrock/luv/blob/dcd49b332c41360b3f451fe16cab5d80e96bd402/luft/render/renderer-residency.lisp#L245)
  sample one completion frontier for related streams. A separate
  [per-slot cache](https://github.com/mbrock/luv/blob/dcd49b332c41360b3f451fe16cab5d80e96bd402/hal/frame-resources.lisp)
  relies on that canvas's acquire contract. A swapchain image number in
  general cannot identify CPU staging space.
* Moppe's [Metal queue](../moppe/nhal/metal/metal_device.mm) signals a
  [shared event](https://developer.apple.com/documentation/metal/mtlsharedevent).
  The [Vulkan queue](../moppe/nhal/vulkan/vulkan_device.cc) uses a
  [timeline semaphore](https://docs.vulkan.org/samples/latest/samples/extensions/timeline_semaphore/README.html).
  For an ordered queue, retain a read handle in
  [`nhal::Retirement`](../moppe/nhal/table.hh) in submission order and
  collect through that queue's completed prefix. A second independent
  queue needs its own hold or an explicit dependency. Never compare two
  queues' serial numbers. Completion also leaves any API-specific memory
  visibility and cache management rules in force.
* The [WebGPU backend](../moppe/nhal/webgpu/webgpu_device.cc) copies a
  CPU arena with [`writeBuffer`](https://www.w3.org/TR/webgpu/#dom-gpuqueue-writebuffer).
  CPU bytes can be reused after that copy. The destination participates in
  queue order. For readback, [mapping](https://www.w3.org/TR/webgpu/#buffer-mapping)
  grants CPU access to a buffer until unmap, which invalidates mapped
  views. GPU use requires an unmapped buffer. Multiple host ranges of
  one mapped buffer cannot stand in for independent GPU buffers here.

The first useful test of a new backend is a delayed reader. Hold one loan
past cancellation, exhaust the group, deliver an unrelated completion,
then deliver the right completion. Only that last step may admit another
writer to the held slot. The [bounded model](../nxt/nxtrt/runtime.rkt)
checks exclusion and reuse for a single range. The backend still has to
show that it releases its own hold at the right moment.
