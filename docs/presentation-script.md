# FireWild — Presentation Script (3 presenters)

**Deck:** https://claude.ai/artifact/L5XKJGmJwzRAYd4rgQtBF3
**Course:** PAGP — Parallel Architecture & GPU Programming
**Total run time:** ~12 minutes (10 slides) + Q&A
**Format:** 3 presenters. Hand off on the cue lines in **bold**.

| Presenter | Slides | Theme |
|-----------|--------|-------|
| **P1** | 1 Cover · 2 Introduction · 3 Problem Statement | Hook, the model, why it's hard |
| **P2** | 4 Objective · 5 Architecture · 6 Flowchart · 7 Methodology | What we set out to do + *how* we measured |
| **P3** | 8 Results · 9 Analysis · 10 Conclusion | What we found + the close |

> Every slide also has full speaker notes embedded (press **S** in Present mode). This file is the spoken, timed version with handoffs.

---

## P1 — Slide 1 · Cover  *(~40s)*

"Good morning. Our project is **FireWild** — a wildfire-spread simulation. But the fire is a disguise: the real goal is to show the **performance difference between serial and parallel execution** of one identical workload, on real hardware.

The five labels along the bottom — Serial, OpenMP, std::thread, an OpenGL compute shader, and CUDA — are the five backends we compare, and the trick is that **the same kernel runs behind every one**. I'm [P1]; let's look under the hood."

**Handoff cue:** "…here's the model."

## P1 — Slide 2 · Introduction  *(~70s)*

"FireWild is a **cellular automaton**. The forest is a grid; each cell is Unburnt, Burning, or Charred — you can see the state machine here. Burning spreads to neighbours, biased by wind, slope and moisture; Charred goes inert.

The key property is in the lead line: a cell depends **only on its neighbours**, so the whole grid can update at once — *embarrassingly parallel*.

And that's why it fits this course — the three notes at the bottom: it's **data-parallel**, it's **memory-bandwidth bound**, and it's **deterministic and verifiable**, which is what lets us *prove* the parallel versions are correct. [P1 → stays on] Now, why is making this fast actually hard?"

**Handoff cue:** "…let me set up the problem."

## P1 — Slide 3 · Problem Statement  *(~75s)*

"Here's the core problem, anchored by this number: **49 milliseconds per step** — the serial baseline on a 2048-squared grid, one core doing only ~85 million cells a second. At interactive sizes, serial stalls.

Fixing it is harder than 'add threads', for three reasons. **Big, repeated work** — 4.2 million cells every tick. **Many kinds of parallel** — a 16-thread CPU is MIMD, a GPU is SIMT; same kernel, different machines. And **the gains are capped and over-claimed** — bandwidth, load imbalance, and dispatch overhead all bite, so 'sixteen threads means sixteen times' is false.

So the research question, in the teal box: measure every backend **fairly** from one state — and **prove** they compute the same fire. **[P2]** will take the objective and the method from here."

**Handoff cue:** "…over to [P2]."

---

## P2 — Slide 4 · Objective  *(~55s)*

"Thanks [P1]. Those questions become five objectives. **One — one shared kernel**, so no backend does less work. **Two — measure fairly**: warm up, discard, report a **median with spread**. **Three — prove determinism** with a checksum that must match across all backends. **Four — expose the ceilings**: real bandwidth and load imbalance, not just a speedup number. **Five — keep it visual and live**. Let me show you the architecture those backends run on."

**Handoff cue:** "…one kernel, two machines."

## P2 — Slide 5 · Architecture  *(~70s)*

"Same kernel, two very different machines. On the **CPU — MIMD** — OpenMP and std::thread each take a *tile* of the grid; the orange cells are active threads. The lesson: a few cores already saturate shared memory, so more cores stop helping.

On the **GPU — SIMT**, thousands of lanes — follow the data flow on the right: the grid is uploaded once, two device buffers **ping-pong** every step, a kernel advances the fire, and a second kernel writes render instances **straight into the OpenGL buffer** — zero copy back to the host. The compute shader and CUDA are twins of this flow. Now, how do we turn this into a fair measurement? As a flowchart."

**Handoff cue:** "…read it top to bottom."

## P2 — Slide 6 · Flowchart  *(~70s)*

> Use the legend top-right once, then trace the arrows with your hand.

"This is the benchmark as a formal flowchart — the legend names the symbols. **Start**, then the input parallelogram: load the world. Two process steps — prime the fire and snapshot it, then select a backend. For each backend we run **warm-up plus seven timed trials** and record the metrics — that's the loop curving back on the right, *for each backend*.

Then the decision diamond — our **determinism gate**: is this backend's checksum identical to serial? **No** flags non-determinism — our safety net. **Yes** exports the results and finishes. Next, why each step matters."

**Handoff cue:** "…fair by construction."

## P2 — Slide 7 · Methodology  *(~65s)*

"Quickly, the reasoning. **Prime then freeze** — always time a realistic fire. **One snapshot** — truly apples-to-apples. **Warm-up plus median of seven** — no cold caches, no lucky best; GPU timed on-device.

And the panel on the right is the engine behind the determinism gate: the random number for a cell is a **pure hash** of position, tick and seed — no shared state. So evaluation order can't change the result: Serial, OpenMP and CUDA all produce the **same checksum**. That's how we claim the GPU is correct, not just fast. **[P3]** — the results."

**Handoff cue:** "…[P3], take us to the numbers."

---

## P3 — Slide 8 · Results  *(~70s)*

"Measured on an RTX 3050. Three headlines: CUDA is **88.9 times** faster than serial; it sustains about **242 gigabytes per second** — essentially the memory ceiling; and the determinism gate held — **zero** differing cells.

The bar chart shows the field at 2048-squared. Two things: the best CPU backend tops out near **7.5×**, not 16 — the bandwidth-and-imbalance lesson made concrete. And both GPU backends are a **further order of magnitude** beyond that, CUDA just edging the compute shader on dispatch overhead. Let me explain *why* that gap exists."

**Handoff cue:** "…bandwidth decides."

## P3 — Slide 9 · Analysis  *(~75s)*

"This chart is achieved memory bandwidth, with the card's **rated ~192 GB/s** as the red line. The CPU backends sit at a couple to seventeen gigabytes a second — a few cores saturate the shared bus, which is exactly why CPU speedup caps near 7.5× rather than 16; the extra cores are starved. Both GPU backends push right up to and past the rated line, because the GPU's memory system is far wider — that's the order-of-magnitude win.

The second cause is **load imbalance**: only the thin fire front does costly work, so a **dynamic** schedule beats a static split by 35–40%. One honest caveat — the bandwidth figure is a traffic *model*, not a hardware counter."

**Handoff cue:** "…so, to conclude."

## P3 — Slide 10 · Conclusion  *(~60s)*  — **closing**

"Three takeaways. The **GPU dominates** bandwidth-bound work — 89× via CUDA at the ceiling. The **CPU gains are capped** near 7.5× by bandwidth and imbalance, not thread count. And it's **trustworthy by proof** — every backend bit-identical to serial.

For future work: a **shared-memory tiled** CUDA kernel and a block-size sweep for the on-chip-versus-global story, a CPU **SIMD** backend for parallelism within a core, and eventually MPI. In one line: the same fire, five machines, measured honestly. Thank you — questions welcome."

---

## Q&A — anticipated questions & crisp answers

**Why only ~7.5× on 16 threads — isn't that poor?**
It's the honest result. The kernel is memory-bandwidth bound — a few compares per cell, almost no arithmetic. Once a few cores saturate DRAM, extra cores have nothing to feed them. `dynamic` beats `static` because the hot fire front moves — that isolates the *imbalance* half of the gap from the *bandwidth* half.

**How do you know the GPU result is correct, not approximately right?**
Counter-based randomness — a hash of (x, y, tick, seed), no shared state — so order doesn't matter. We checksum the final grid with FNV-1a; every backend, GPU included, gives the **same** checksum and **zero** diff cells vs serial. Try it: `FIREWILD_VERIFY=512`.

**Why is CUDA barely faster than the OpenGL compute shader?**
Same kernel, same GPU, so both hit the same bandwidth ceiling. CUDA's small edge is lower per-dispatch sync overhead — biggest at small grids, shrinking as the grid grows.

**242 GB/s is above the rated ~192 — how?**
The GB/s is a *traffic model* (compulsory bytes ÷ time), not an instrumented counter — a well-grounded estimate. Its job is to show the kernel is bandwidth-bound, which is why the GPU wins once the grid is large.

**Could it be even faster?**
On a discrete desktop GPU, yes — the crossover comes sooner. Next steps: a shared-memory **tiled** CUDA kernel (stage the stencil on-chip), a block-size/occupancy sweep, and a CPU **SIMD** backend.

**Hardest part to build?**
Keeping every backend bit-identical: one shared header kernel, counter-based RNG, and double-buffered state (read one buffer, write the other, swap) — lock-free *and* provably equal to serial.

---

### Rehearsal checklist
- [ ] VSync **off** before any live benchmark (it caps step time to the refresh rate).
- [ ] NVIDIA GPU: `__NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia ./build-cuda/firewild`
- [ ] Live demo: `FIREWILD_AUTOPLAY=1` starts the fire immediately.
- [ ] Keep `firewild_bench.csv` open as a backup if the live sweep misbehaves.
- [ ] Time one full run — aim for ~12 minutes, leaving buffer for questions.
- [ ] Share the deck link with both co-presenters (Share menu) — it's private until you do.
