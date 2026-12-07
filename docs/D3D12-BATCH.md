# D3D12 optimization experiment 6: opportunistic multi-output replay batching

Authoring baseline: `b56b2b6821e25b15f7b5bafb40fcd7339adc1155`. Integrate after the previous optimization patches; no dependency on dirty-upload retention, Root 1.1 or compact layouts. Graph replay may be present but is deliberately not batched in this version. Production backend and settings unchanged.

## Scope and invariants

Enable both `SHADERWALL_D3D12_REPLAY=1` and `SHADERWALL_D3D12_BATCH=1` for multi-output desktop mode. Batch is disabled by default. Only previously recorded native single-pass lists that are already due, DXGI-reserved, fence-ready and match the live PSO/LUT/target/timing identity are candidates. First frames, cache misses, unbaked LUTs, graphs, occupied timestamp queries, benchmark identity capture, different adapter owners and singleton groups retain ordinary submission. No changes to pacing policy or refresh rates. No timer window, sleeping or spinning to join a batch. Collect eligible outputs during one existing scheduler sweep, submit before sleeping or pumping messages. Later output maintenance in that sweep can delay earlier eligible outputs; compare p95/p99 intervals and missed deadlines, particularly during reload. If harmful, reject or refine this strategy rather than accepting cadence regressions. Different adapter generations never share a submission even if their LUIDs match. No new GPU allocations or additional queues. Bounded stack storage scales with the existing maximum output count; no per-frame heap allocations in the batching code.

Preflight all group members and check for duplicate renderers before modifying mapped constants. Update each output's fence-protected region independently. Submit the existing closed lists in one ExecuteCommandLists call, then signal the shared owner fence once. Assign that fence to every slot and renderer and publish all timestamp metadata before any Present. Per-output Present and error recovery remain independent. If signal fails, mark every participating frame dead and poison the adapter; recorded resources remain owned by their existing caches and teardown follows the existing bounded recovery path. No attempt to continue using an unsignalled allocator. This path only admits already-baked shared LUTs, not initialization/publication work. Read-only shared resources and independent output-local mutable storage are necessary for grouping. Native tests must confirm correctness of the actual device/runtime.

## Integration

From the repository root (cmd.exe):

```
git apply shaderwall-d3d12-batch.patch
python tools\batch_integrate.py > build\batch-integration.patch
git apply --check build\batch-integration.patch
git apply build\batch-integration.patch
python tests\test_batch_integrate.py
```

Use `git apply` with the actual downloaded path. Generator fails on missing/duplicate anchors. Reconcile upstream changes explicitly; preserve current replay, graph replay, profiling, dirty-upload decision, Root 1.1 and specialization. Do not blindly restore older files. Run formatter and verify --quick, then native gates and verify --full.

Portable tests (also work with clang++/g++):

```
clang++ -std=c++17 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -Isrc tests/d3d12_batch_policy_test.cpp -o batch_policy
clang++ -std=c++17 -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -Isrc tests/batch_replay_mock_test.cpp -o batch_mock
```

Run both binaries. The mock compiles the actual production member implementation against minimal API doubles and verifies preflight, two-list call, shared fence, timestamps, independent presentation and signal failure. Not a real D3D12 test. Build the existing DXBC/DXIL replay validators and new policy validator; run WARP and hardware debug and GPU-based validation (including post-teardown messages). Extended replay validators compare 16 full offscreen images with ordinary recording across eight two-output batches, prove shared fence identity, reject duplicates and require each timestamp exactly once. Offscreen batching is test-only; the controller only batches desktop outputs. Test real desktop equal-rate and mixed-rate dual outputs, separate adapters if available, single output, static latch, pause/resume, reload, parameter edits, HDR, surface replacement, stop, occlusion and device recovery. Check independent per-output counters, no warnings/errors, stable cadence, and no forced process termination. Fault injection for signal failure in real device validation only if supported by existing validation infrastructure; do not reset system GPU.

## Measurement

With replay on, compare batch off/on using same executable, no GPU debug instrumentation, same independent outputs, controlled idle machine, counterbalanced order. Same-adapter pair at equal 20/20 and mixed 20/30 Hz, test 60/60 if useful. Compare one output as a null test. No need to synchronize monitor deadlines intentionally. Collect actual batch count, batched frames, singleton count, max width, per-batch ExecuteCommandLists and signal durations, per-output rate, p95/p99 interval, missed deadlines, process CPU, memory, board power, and physical correctness. Measure profiler separately from power tests. Batch counters include successful multi-list calls only. Renderer replay profile records an amortized share of the batch execute/signal duration (not actual individual call latency). Use raw batch counters to avoid double counting. A two-list call may cost more than one; savings are a hypothesis, not a guarantee. Low batch opportunity is a valid result. Keep opt-in until native acceptance and measured benefit; no main merge.

## Author-side evidence

Portable policy: all 6,561 eight-output assignments to three exact owners passed, including duplicate/null/overflow rejection (ASan/UBSan). Production member mock: passed with strict warnings and ASan/UBSan. Generator: focused fixture tests, live anchor checks. Native compilation, real D3D12, scheduler behaviour and performance unverified. No remote writes.
