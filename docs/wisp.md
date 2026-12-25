# WISP in a running Moppe

Try editing one encounter while the rider waits at a sign. Can we explain
why guidance lost, replay two answers from the same question, and change a
rule without riding back to the sign? That would make WISP useful before we
compile a single function to native code.

This is a design note, 25 December 2026. The experiments ran outside Moppe.
The [engine atlas](engine-atlas.md#who-gets-the-next-turn) describes the
game that ships.

## A question has an identity, even when its words don't change

[Interaction](../moppe/game/interaction.cc) already runs an NXT election.
Walking away and taking manual control can each withdraw the question.
An answer to the previous sheet must never dismiss the next one. That
makes a better test of live editing than a greeting that prints twice.

The [C++ WISP port](../nxt/docs/wisp.md) shares NXT's scheduler. Its CLI
checkpoints at timers. Upstream [Zig WISP][game] implements behavioral
games in Lisp. This is the question from a standalone Zig WISP experiment:

```lisp
(defun at-sign ()
  (set! *visits* (+ *visits* 1))
  (let ((destination :bastu))
    (ecase (present! *sign* (list :ride-to destination) '(:manual))
      (:ride (list :guide destination))
      (:manual :release-brake))))
```

A second rule vetoed `:ride` until an inbox reported the bars clear or
manual. Restoring a tape at the question let both outcomes run with one
visit. A late reply failed. That tests WISP's own election. A mixed C++
and WISP election remains [a proposal](behavioral-composition.md).

Start with a read-only trace: sheet identity, observed facts, offers,
vetoes, winner and the effect the host actually applied. Give a separate
WISP process the same facts. Compare its decisions with the trace, including
the case where a second identical sheet opens before the first reply lands.
Only then let a guest submit offers to the **one** native election. Two
independent winners could both move the rider.

An agent could ask “which rule stopped this ride?”, fork that turn and
propose a change with the two traces side by side. Give it a bounded
number of steps and permission to edit the fork. Only the host can install
the reviewed definition or turn a winning request into a real effect.

Keep each branch's effects in a log. A WISP tape cannot restore a Box3D
world, retract a postcard or reconstruct a GPU resource. Pair the tape with
the matching [game checkpoint](game-state.md), input cursor and definition
revision. Reject stale edits. [Redefinition][live] changes future calls;
saved closures and already selected callees keep their functions. To retest
an edit to a suspended call, replay from before it selected the callee.

## The boat and the picture should agree

[Simulation](../moppe/terrain/sea_waves.hh) and
[water shading](../moppe/renderer/shaders/world/water.lisp) both square the
wave lane and fade it over four metres. A scratch WISP compiler took this
one expression as data and emitted C++ and Luv shader source:

```lisp
(* (square lane) (fade-in depth (metres 4)))
```

At full amplitude and two metres depth, both returned 0.5. Redefining the
distance to eight metres in the same WISP session and recompiling both
outputs gave 0.15625. Across 4,136 samples the original generated CPU
version matched Moppe exactly. The largest CPU versus Vulkan difference
was about 1.2e-7 in either run. Only SPIR-V ran, on software Vulkan. This
measured the formula, not boat motion, hardware performance or live reload.

Keep Luv's unit checks, reflection and target backends. Generate typed
interfaces on both sides. Follow [Luv's replacement protocol][luv]: build
in isolation, validate both halves, install one revision between frames.
Break one shader deliberately. The old water and old buoyancy must stay
together, and the diagnostic should point to the WISP expression.

Other descriptions earn their keep if they answer a concrete question:

| Author once | Inspect or change while playing | Keep underneath |
| --- | --- | --- |
| Tree suitability | Which factor excluded trees on this hillside? Preview one patch. | [Deterministic CPU bakes](determinism.md) and typed terrain kernels |
| A roof sign, its mount and rotation axis | Swap the sign while keeping its attachment. Compare preview and export anchors. | Blender Python for the finished mesh, simple geometry for the preview |
| A rider's gesture | Replay the same dismount with a different reach or timing. | Skeleton, IK and physics |
| A shot or sound cue | Scrub the event trace without playing a sound twice. | Camera integration and audio mixing |

## Nanofil has two different things called IR here

The [playground worker][worker] runs a compiler **inside** WebAssembly.
It accepts a subset of Fil-C-oriented Nanofil IR and emits x86-64 assembly.
The separate [`anf-lower --wasm` route][wasm] emits **WebAssembly** from
CertiRocq λANF via [SfiIr][ir]. Feeding the first compiler ordinary IR
doesn't give the browser an executable Wasm function.

On 25 December the [published compiler](https://filnix.org/nanofil/play/)
ran under Node 26.15.1 in a Linux orb. With the worker's 32 MiB slab and
2 MiB nursery, `compile-allocated` took a median 4.56 ms for `widths` from
`nanofil/tests/filc/basic.ir` with a changing store constant, and 21.10 ms
for the whole file. Each median covers 25 runs after ten warmups in one
instance. Invalid input followed by a valid edit reproduced the original
assembly. These times stop at assembly text, before loading or execution.

SfiIr gives a frontend 32-bit words, allocation, roots, calls and tail
calls. The native backend confines heap accesses to an arena and checks the
machine code before admission. The [isolation proof and timings][sfi] concern
that native path. They don't establish functional equivalence or give a
new time for [Emacs Comphack][emacs]. The ordinary library and the faster
SFI host are distinct builds.

Try an integer rule first. Compile a bounded tail-recursive WISP function
to SfiIr and use the existing Wasm emitter offline. Compare values and
overflow behavior with interpreted WISP. Then try building the emitter
itself as a resident Wasm module. Measure cold startup, warm compilation,
module installation and execution separately. Swap a definition, reject a
bad replacement and check the old function still runs.

Keep compiler scratch memory separate from persistent gameplay. The
[Wasm runtime][arena] can reset its allocation cursors while retaining its
constant pool. No live closure may point into that discarded memory.
Sharing heaps would require agreement on tags, roots, GC and lifetimes.
Floating-point fields need more than SfiIr's integer operations. Keep the
typed C++ and Luv route available regardless of the JIT experiment.

Before embedding upstream code, distinguish the [CC0 port](../README.md)
from [Zig WISP's distribution terms][license]. A common name also doesn't
make the two tape formats interchangeable.

[game]: https://github.com/mbrock/wisp/blob/7f068b0/core/lisp/game.wisp
[live]: https://github.com/mbrock/wisp/blob/7f068b0/core/step.zig#L1589-L1606
[license]: https://github.com/mbrock/wisp/blob/7f068b0/COPYING
[luv]: https://github.com/mbrock/luv/blob/d2201afe/hal/live-artifact.lisp#L407-L464
[worker]: https://github.com/mbrock/filnix/blob/af72cfac/nanofil/web/play/worker.js
[wasm]: https://github.com/mbrock/filnix/blob/af72cfac/nanofil/anf/lower/SfiWasm.v
[ir]: https://github.com/mbrock/filnix/blob/af72cfac/nanofil/anf/lower/SfiIr.v
[sfi]: https://github.com/mbrock/filnix/blob/af72cfac/nanofil/docs/sfi.md
[emacs]: https://github.com/mbrock/filnix/tree/main/experiments/emacs-comphack-nanofil
[arena]: https://github.com/mbrock/filnix/blob/af72cfac/nanofil/anf/lower/wasm/anf_wasm_rt.mjs
