# Dynamic frequency policy

清理后的 QEMU 时序和跑分回归通过。虚拟时序用于验证软件路径，电流和走线时序仍需实机测量。目标板当前的烧录状态及尚待测量的电池电流见 [维护交接](../DOCUMENTATION.md#验证与实机记录)。

## 静置作答、绘图和关机（2026-11-20）

- 结果静置后，控制工程挂起 5 ms 轮询。按键和未画完的曲线会继续推进。前台在两次诊断采样
  之间等待输入或最近的定时工作，诊断采样间隔为 100 ms。光标、存储和三分钟自动关机继续按期限执行。
- 实机无键时，开漏行保持低电平，列上拉通过打开的按键触点与行隔开。首次拉低后保留 10 µs
  稳定时间，后续 1 ms 节拍各读一次列线。发现列为低电平后同拍开始原来的全扫描。
  连发计时只由中断里的物理按键消抖结果更新，合成的重复事件保持已加速的周期，确认释放后停止。
- 固定关机图停留及 LCD 休眠静默期间用 4 MHz 和 WFI。Flash 快照只在空白位置写入，
  跳过已经全为 1 的字。进入关机状态前隔离 LCD、停 SysTick，按选项字节优先进入 Standby，
  其次使用低功耗 Stop，两个模式都配置为入睡复位时使用浅睡眠。三个路径都可用 NRST 开机。

预检 25 项 CTest、Rust 工作区和 F407 布局通过，QEMU core/CLI 回归通过。静置原生结果页的
720 ms 虚拟时间内观察到 7 轮前台执行。将同一结果页的无键时长置到超时前 1 秒后，QEMU
按期自动熄屏。实机未烧录，待机电流尚未实测。

时钟切换异常时，板级代码按 RCC 的实际时钟源和分频重新同步 `SystemCoreClock` 和 SysTick。
开机 PLL 配置失败时尝试使用 16 MHz HSI 继续启动。

## Less repeated work during input and drawing

- The ASCII linear editor finds each row break by accumulating glyph advances
  in a single pass. For a fitting 30-character row, that replaces 465 glyph
  measurements from successive prefixes with 30. The same text engine chooses
  glyph widths, and non-ASCII expressions retain the original wrap path.
- Step responses prepare damping coefficients once for the viewport. The Rust
  solver keeps the original time samples and floating-point arithmetic. The
  fixed observation value is also shared by the marker and readout.
- Bode and step plots keep their title and static readout pixels across slices.
  Bode phase readouts still track phase as it unwraps. Root-locus ticks are
  drawn once for the viewport, including when all 257–1025 gain points are
  calculated. Plot workspaces reuse the existing document scratch allocation.

## Skip work on an unchanged idle screen

Once the switch to the configured quiet frequency succeeds, the foreground loop stops evaluating
the clock policy until input, rendering, storage or compute work requests
a working clock. Static pages also skip the caret timer. A failed clock
switch is retried.

The scheduler leaves the native extension dormant until submission or
input requests a step. An active extension retains the 5 ms cadence.
When the pool's allocation generation and both byte totals match the
prior snapshot, the 100 ms diagnostic check skips all six 96-slot scans.
This retains the published usage and high-water counters and removes 5760
object-slot inspections per unchanged second. The SysTick and keypad
cadence remain 1 kHz.

## Powered-off and on-screen idle (2026-11-18)

After the existing 250 ms lease, the default quiet setting runs at **4 MHz HCLK** from the
16 MHz HSI divided by four, with the PLL off. The 1 kHz SysTick reload is
3999. Sleep gating stops the GPIO A–E and PWR peripheral clocks during WFI;
GPIO levels remain held and the normal clocks are available after wake.
The input event, LCD rendering, storage and calculation paths still select
their working clock before doing work. All three settings allow 4 MHz or
16–168 MHz and apply to the current session. The calculator's Device Tools
benchmark takes all three rates from that menu at the start of each run.

Power-off stops keypad scanning, commits the existing calculator shutdown
state and sends LCD commands `AE A9` with 100 ms bus silence. It then
disables both LCD level shifters, stops SysTick and clears its pending
interrupt. The board disables PA0 wake and Standby debug, clears PWR WUF,
and sets PDDS and SLEEPDEEP before WFI. If WFI returns without entering
Standby it retries the wait. ON resets the MCU through NRST.
[ST RM0090](https://www.st.com/resource/en/reference_manual/rm0090-stm32f4xx-reference-manual-stmicroelectronics.pdf)
describes the Sleep clock gating, Standby entry conditions and high-impedance
GPIO states. The external LCD /OE pull-ups retain the disabled state.

计算器在全局连续 3 分钟没有按键活动后自动关机。普通界面、设置和 ROM 控制工程共用计时；
按键事件刷新计时，光标闪烁、绘图和后台任务本身不刷新。超时沿用手动关机的固定关机图、
状态保存和 LCD 休眠流程。

Validate current at J_BAT on battery power with the probe disconnected.
Record static result-screen current after the clock lease has expired and
power-off current after the panel has slept, at the same battery voltage.
Press ON and use the matching ELF with `screen` to check
`d991_debug_boot_from_standby=1`. The same dump includes HCLK, SysTick
reload, RCC clock registers and FLASH option control. The decoded
`power.standby_entry_enabled` (nRST_STDBY, bit 7) must be 1 for Standby
entry to avoid a reset. The two board regulators
stay enabled. Their typical quiescent figures are 55 µA
([AP2112](https://www.diodes.com/part/view/AP2112)) and 31 µA
([TLV700](https://www.ti.com/product/TLV700)), before the MCU, LCD and other
board loads. These are component specifications; board current remains
unmeasured.

## Less work at idle and during root plots (2026-11-18)

- The 1 kHz keyboard interrupt first checks all open-drain rows together
  when no press or release is being tracked. A quiet tick uses one 10 µs
  settle interval and one column read, down from nine of each. A positive
  probe runs the regular scan in the same tick. Active keys still use the
  full matrix, the 3/30 scan debounce thresholds, and direction-key repeat.
  The full scan now switches rows with one BSRR write and reads all columns
  from one GPIOC snapshot per row. SWD reports the probe count separately;
  the row diagnostics continue to describe the most recent full scan.
- The renderer reports whether a caret can blink on the current frame.
  The 500 ms blink no longer schedules a redraw or an interactive PLL boost
  on static pages such as HOME and completed results. Input, actual caret
  redraws and compute jobs keep their existing timing and frequency policy.
- Root plots reuse the sine and cosine of the initial root directions for
  every gain sample of the same degree. A three-pole, 257-point sweep uses
  six trigonometric calls for this setup instead of 1542 in the sampling
  loop. Each sample still computes its own radius and solves and checks
  the original characteristic polynomial. The seeds share the control
  app's document scratch space, so the 40 KiB context budget is retained.

Preflight passed (24 CTest cases, Rust workspace and F407 layout gates).
All 219 control-engineering captures matched byte for byte. QEMU passed
the core/CLI tests, four course guides, parameter/zoom workflow, and a
257-point root plot redrawn after closing help. Battery current and
physical matrix timing require measurement on the board.

## Battery operation: eliminate repeated work (2026-11-17)

Q03 now has no fields, numerical model, coefficient generation or transfer
answer. It is only the requested eight-row symbol conversion table under zero
initial conditions, composed in Rust and scrolled at native LCD resolution.
The new derivative dots and long math-array support are intentional display
semantics, covered by the C/Rust zero-tolerance reference tests.

Root-locus and Nyquist static titles/readouts are now rendered once per
viewport, instead of at every sample slice. Progress only redraws on an integer
percentage change or completion. For a default 257-point root plot: fixed HUD
257 -> 1 calls; progress 257 -> 101 calls. At N=1025 the same 101 progress draws
are enough. Tests count actual calls and verify the complete grid is still
visited; the final image comparison only changes Q03's requested pages.
Plots with evolving Bode phase readouts retain their existing updates.

This reduces formatting, text metrics, glyph lookup, repeated readout response
evaluation (Nyquist) and unnecessary pixel writes; it does not infer a battery
life improvement from clock frequency. Frequency defaults, sleep policy,
keyboard timing, mathematical precision, sample count and LCD bus timing are
unchanged. New cumulative diagnostics `d991_debug_control_plot_hud_count` and
`d991_debug_control_plot_badge_count` are exposed by the standard SWD dump.

Acceptance: 24/24 CTest and Rust workspace/preflight passed; updated parity is
455 lines, 440 formulas, 1329 frames and 14720 fragment cases, all exact. Final
frame comparison changes only four Q03 pages; three extra screenshots cover
the new table's top/middle/bottom. QEMU core/CLI passed 2/2, and dedicated
physical-key flows passed Q03/Q13/Q14/general analysis. Q03 enters the result
directly with zero fields and two document items, and scrolls to the table end.

The image was flashed completely at 4 MHz with the explicit probe UID, then
reset/run. Real-board default root locus completed all 257 points and read back
HUD=1, badge=101. Q03 entered directly in document mode (category 7/type 2),
top and bottom frames were visually inspected, and the idle clock returned to
16 MHz. CFSR/HFSR=0, no stack overflow or input queue drops; native-poll maximum
remained 40 ms in the combined test. Final `screen` handed the core back to
WFI sleep/run. Evidence: `tmp/battery_hardware/report.json`,
`tmp/battery_hardware/q03_device_review.png`, and
`tmp/battery_hardware/final/diagnostic.txt`. This verifies reduced work and
correct operation, not battery current or lifetime.

## Measured 142 ms pause optimization (2026-11-17)

The old 142 ms was the maximum inclusive native poll, not a separately timed
boot or numerical preparation step. New `CN_PHASE_*` millisecond counters split
events, document generation, layout, drawing, blitting, LCD present, root setup
and samples. `tools/dump_d991_swd.py` reports the two eight-word last/max arrays
and `d991_debug_native_poll_max_ms`. The order is declared in
`control_native_internal.h`; event/document/layout are nested, so their maxima
must **not** be added together.

Two firmware versions with the same counters were tested on PROBE_UID at
the same 160 MHz compute setting, following the default root-locus form through
document display and plot entry (`tmp/check_power.py`).

| Measurement | Before | After |
|---|---:|---:|
| Maximum inclusive native poll | 142 ms | 40 ms |
| Document generation (includes layout) | 81 ms | 17 ms |
| Whole-document layout | 79 ms | 15 ms |
| Maximum drawing phase across the workflow | 51 ms | 26 ms |
| Maximum framebuffer blit | 4 ms | 1 ms |
| Maximum LCD present | 7 ms | 7 ms |

The document's first render itself measured 17 ms after the change; the 26 ms
drawing maximum includes initial root-plot setup. These are maxima for this
specific workflow, not global guarantees for all formulas or polynomial orders.
SWD polling pauses the CPU; the millisecond counters measure target execution
time and are not an uninterrupted wall-clock plot benchmark. No tolerance,
clock setting, sample count or final-pixel acceptance was relaxed.

Changes:

- Rust `line::line_width` retains all width/fallback semantics but omits plain
  text ink-height scans that a width query never consumes.
- Rust `fragment.rs` replaces the C prefix wrapper. A complete short fitting
  line is measured once; over-width, capacity-bound, malformed/empty/unclosed
  math and invalid UTF-8 retain the historical unit scan. Closed `$...$` runs
  stay indivisible and oversized first units remain horizontally pannable.
- Document layout reuses the width already returned with line height.
- Rust `d991_ui_lcd_or` merges the same 1536-byte page buffer bytewise instead
  of testing 12288 individual pixels. The existing sent-frame cache is unchanged.

Acceptance: 14624 wrapping cases against the frozen old scan/typesetter,
452 lines / 438 formulas / 1322 zero-tolerance frames, 204 complete control UI
images byte-identical and visually checked, all 24 CTest + Rust workspace,
F407 preflight/layout gates, and QEMU core/CLI 2/2 passed. A standalone host
comparison (`driver/tests/build_windows/typeset_parity_tests.exe --benchmark`)
measured 30000 short mixed/plain lines: frozen C 1000 ms, new Rust 81 ms. This
compares complete wrapping implementations, not an MCU speed estimate.
No heap or context growth; profiling adds 64 bytes of static counters.

Both measurement and optimized images were flashed via `d991.ps1`, explicit
UID and 4 MHz programming. Optimized diagnostics are
`tmp/control_profile_after.json`, the baseline is
`tmp/control_profile_before.json`. The optimized firmware was reset/run and
readback showed CFSR/HFSR=0; quiet 16 MHz/PLL-off, input 100 MHz and work
160 MHz remained intact. Real battery-current savings remain unmeasured.

## Work leases and quiet idle (2026-11-17)

The two settings below now select **interactive** and **compute** clocks;
defaults remain 100/160 MHz. After 250 ms without work the main loop selects
16 MHz HSI and disables the unused main PLL. SysTick/keypad remain at 1 kHz,
with unchanged debounce/repeat, and the scheduler still uses shallow WFI.
This follows the HSI-before-PLL-disable ordering in ST's
[RM0090](https://www.st.com/resource/en/reference_manual/rm0090-stm32f407-advanced-armbased-32bit-mcus-stmicroelectronics.pdf).

- Input processing and normal frame rendering restore the interactive clock
  **before** doing work. Cursor-only rendering does not renew the 250 ms lease.
- Actual control-app events and dirty rendering select the configured compute
  clock. Idle native polls do not renew a lease. A 40 ms compute lease bridges
  adjacent 5 ms plot slices; long slices renew it after returning as well.
- Incremental solve/calculus jobs keep the compute clock until completion.
  User-selected values remain authoritative, including compute below interactive.
- Startup stays on its existing path. No STOP/tickless mode, voltage-scaling
  change, Flash layout change, menu redesign, or icon-row drawing change.

The pure policy is `d991-ui/src/power_policy.rs`, with scalar C contract
`driver/d991_power_policy.h`; `main.c` owns timestamps and clock changes.
Boundary/rollover tests and a control-app test ensure idle polls do not boost.
This replaces the older description of a permanently configured idle clock;
the frequency page still edits the same two session values.

Native full-canvas presents now use `d991_lcd_refresh_changed` and its existing
sent cache. Partial requests retain region semantics. Bus replay regression:
an identical frame writes zero bytes; a two-byte sparse change writes 12 bus
bytes instead of 6146, with exactly identical controller RAM; partial presents
and return to the ordinary UI remain coherent. This is a sparse test case,
not a measured average energy saving.

Control plot grid sampling is now in Rust `clib_plot_log_grid`: share logs
within a 32-point Bode slice while retaining each point's old arithmetic order.
No recurrence or lower sample count is used. Tests compare all samples bitwise
at N=257/513/1025 across four ranges, including extreme magnitudes. A host
release benchmark (100000 batches of 32) measured 44.25 ms before / 11.02 ms
after for this grid calculation alone; this is not an end-to-end plot speedup.
204 control UI images before/after are byte-identical and representative
Bode/root/step frames were visually checked (`tmp/power_after/plot_review.png`).
Preflight: 24/24 CTest, Rust workspace, F407, SRAM/stack and Flash gates passed.
Board current consumption still requires an ammeter measurement.

Hardware verification (2026-11-17, PROBE_UID): the initial 10 MHz programming
attempt stalled and required USB replug. The complete current image was then
programmed at 4 MHz through `d991.ps1`; a separate reset/go succeeded after the
post-flash reset attempt failed. Coherent halted reads from that exact ELF:

| Scene | MHz | SysTick LOAD | PLL |
|---|---:|---:|---|
| Quiet | 16 | 15999 | off |
| 25/155 ms after input | 100 | 99999 | on |
| 405 ms after input | 16 | 15999 | off |
| Root-locus calculation | 160 | 159999 | on |
| Plot complete, index=257, dirty=0 | 16 | 15999 | off |

CFSR/HFSR remained zero; final diagnostics reported no stack overflow and no
input queue drops. The observed native-poll maximum was 142 ms during entry/
document preparation, and maximum queued-input latency was 143 ms; a single
long operation can still block the main context. This iteration does not claim
to eliminate that latency. SWD polling itself halts the core, so the sampled
wall times are not an end-to-end plot benchmark. Diagnostics/screens are in
`tmp/power_hardware.json`, `tmp/power_final_snapshot.json`, and
`tmp/power_device_final/`; final `screen -Uid PROBE_UID` handed the core back
to sleep/run with a lossless CLI go. No further probe replug is currently needed.
QEMU core/CLI tests passed 2/2 after rebuilding; validation also exposed and
fixed an extra JSON closing brace that put `control` outside the snapshot, and
three GUI calls to the obsolete reset(bool) signature. These are host fixes.

### Why plotting can appear slow at the beginning

The framebuffer is exactly 192x64 bits, with no hidden high-resolution image.
Most analysis curves use x=4..188 and y=13..51 (39 pixel rows); headers and
readouts use the remaining rows. The current Nyquist path shares y=13..51.
Sampling is mathematical rather than one solve per pixel: N=257 by default,
513/1025 at higher zoom. Step/Bode connect samples; root locus plots each
computed root. Increasing N cannot increase LCD resolution.

The first slice clears the canvas and draws axes/markers; root locus also
solves open-loop roots before the first closed-loop point. Root locus solves
one gain per slice to keep input responsive, using up to 128 Durand-Kerner
iterations per gain. Near repeated/clustered roots these solves can cost much
more; this is a possible source of uneven progress, not a measurement of the
user's unspecified plot. Log-frequency samples can also spend many early
points outside the viewport or in the same pixel, so visible change is not a
linear progress indicator. Formerly every slice transferred the entire LCD
and native work did not boost to the compute scene. This change removes those
two costs without reducing sampling precision or relaxing root tolerances.

Root locus now visits the **same** grid in dyadic order: low endpoint, high
endpoint, midpoint, quarter points, then successive gaps. The pure Rust mapping
is `d991_ui_plot_sample_index` in `plot_nav.rs`, with the scalar contract in
`d991_plot_nav.h`. It is a proven permutation of each supported 257/513/1025-point
grid, with no duplicates or dropped samples. Root solves are independent, and
the completed plot remains byte-identical (204 control UI frames rechecked).
This spreads early preview across the gain range instead of spending its first
half only on K=0.001..1 out of K=0.001..1000. It does **not** claim a lower total
solve count or equal time per point; difficult roots can still take longer.
Bode/Nyquist retain ordered sampling to preserve their line connections.

Spatial density is still not screen-adaptive. A future screen-error refinement
would need explicit discontinuity handling and separate image acceptance;
it must not be described as complete in this iteration.

The idle, compute and quiet clock settings are edited under System Settings →
Device Tools → Frequency and are saved to internal Flash. The defaults are
100 MHz, 160 MHz and 4 MHz respectively.

The idle clock covers normal expression entry, keypad handling, result display,
and built-in extension pages waiting for input or showing output. The compute
clock is applied only around evaluation and built-in extension math work. After
each operation the clock returns to idle, so a long-running extension cannot
leave the user interface at the compute setting while it waits for input.

Accepted values are **16..168 MHz continuously** (2026-11-16: the old
"16 or 48..168" gap was removed). 16 MHz runs directly from HSI; every other
value uses the PLL from HSI, with a 2 MHz or 1 MHz PLL input and the output
divider chosen so the VCO stays inside the STM32F407's 100..432 MHz range:

| SYSCLK | PLLM | PLLP | PLLN | VCO |
|---:|---:|---:|---:|---:|
| 16 | HSI direct | - | - | - |
| 17..24 | 8 | 8 | 4 x MHz | 136..192 |
| 25..49 | 8 | 4 | 2 x MHz | 100..196 |
| 50..168 | 16 | 2 | 2 x MHz | 100..336 |

The frequency editor also accepts 4 MHz on all three scenes. It divides HSI
for a 4 MHz HCLK. The quiet scene only applies outside the work leases.

## Risk of lowering the frequency

The frequency change is safe for the clock tree itself (the PLL constraints
above are enforced by `HAL_RCC_OscConfig`), but the following timing and UX
effects are real:

- **LCD refresh scales with CPU clocks.** The per-byte 8080 bus delay is
  DWT-based and stays at ~300 ns, but the instruction and HAL overhead does not.
  Full-frame time is about 7.1 ms at 160 MHz, 23.8 ms at 48, 47.5 ms at 24 and
  71 ms at 16. One-page partial refreshes are about 0.15 ms at 160 and 1.0 ms at
  16. Full-screen page transitions at 16..24 MHz are visibly slower; typing and
  cursor updates remain usable.
- **SysTick/keypad.** SysTick is re-armed for 1 kHz after every clock change;
  the DWT-based settle wait is 10 µs in the quiet probe and 10 µs per row in
  a full scan. The tick that first finds a key can do both.
- **Flash.** Wait states follow the existing bands (0 WS up to 30 MHz, 1 up to
  60, ...). Internal-flash save/erase timeouts are millisecond-based, and
  `HAL_Delay` follows the updated `SystemCoreClock`.
- **Compute jobs.** A long numerical/control job takes roughly 7-10x longer at
  16 MHz than at 160. Jobs are polled from the main loop and there is no
  watchdog, so the UI stays alive but the job wall time grows; keep the compute
  scene high when doing heavy work.
- **SWD.** The probe drives SWD; a 16 MHz core still answers, and halt/resume
  semantics are unchanged.
- **Boot.** The boot path still starts at 160 MHz, so reset/first-frame timing
  does not depend on the configured idle value.

The residual risk is the new PLL bands themselves (17..49 MHz): a wrong
M/P/N combination would hang the core while switching, not damage the board.
Validate at least the band edges (17, 24, 25, 49, 50) and re-read the LCD DWT cycle counters plus
`sched.tick_count` after each switch.

### Hardware verification (2026-11-16, probe PROBE_UID)

Switched the idle scene through the real Settings -> Frequency key path and read
RCC / SysTick / DWT back over SWD inside one open session:

| Idle MHz | Path | PLL M/N/P | VCO MHz | SystemCoreClock | SysTick LOAD | 2 s tick | CFSR/HFSR |
|---:|---|---|---:|---:|---:|---:|---|
| 16 | HSI direct | - | - | 16 000 000 | 15999 | ~1991 | 0/0 |
| 17 | PLL | 8/68/8 | 136 | 17 000 000 | 16999 | ~1998 | 0/0 |
| 24 | PLL | 8/96/8 | 192 | 24 000 000 | 23999 | ~2004 | 0/0 |
| 46 | PLL | 8/92/4 | 184 | 46 000 000 | 45999 | ~1946 | 0/0 |
| 100 | PLL (default) | 16/200/2 | 200 | 100 000 000 | 99999 | 1 kHz | 0/0 |

SysTick runs at exactly 1 kHz in every band; the left/right step is continuous
(16 -> 17 -> 18 -> 19 ... with no jump to 48). All three PLL bands and the HSI
floor are therefore confirmed on the board, not just by construction.

### SWD session caveat (pre-existing, not a frequency regression) — now handled

`pyocd commander ... go ... exit` (the CLI path used by `flash`/`reset`) leaves
the core running after the session closes. The Python API path used by
`screen`/`dump_d991_swd.py` (`session.close()`) stops the core on disconnect:
SysTick only advances while a session is open, so cross-session `uwTick` deltas
look like ~13 Hz even though the in-session rate is a correct 1 kHz. This
reproduces identically at the unchanged 100 MHz default, so it is a probe/tool
behaviour, not a clock bug.

Fixed 2026-11-17: `d991.ps1` `Invoke-Dump` now appends a lossless CLI `go`
(`Invoke-TargetGo`) after every `screen`/`dump` read, which resumes the halted
core WITHOUT reset, so the board keeps running and the UI scene survives
(verified: `uwTick` continues from where it stopped, not rebooted to ~0). Only
if the `go` command itself fails does it fall back to `Invoke-TargetReset
-BestEffort`. No manual reset is needed after a normal `screen` read anymore.
Note: reading `uwTick` over SWD must halt first — this probe returns corrupted
words (often 0) when reading while the core is running.

## Shallow idle (single scheduler)

Numerical optimization and the control-engineering Rust migration plan are
tracked in `CONTROL_ENGINEERING_RUST_PLAN.md`. The 2026-11-16 changes eliminate
stagnant bisection evaluations and unused state-space work without changing
output precision or the default clock settings. Host timings establish the
kernel improvement; a lower F407 operating frequency still requires device
cycle and input-latency measurements.

`d991_sched_run()` calls `stm32_board_idle()` (DSB/WFI on F407) when no step is
due. This is shallow interrupt wait, with the 1 kHz SysTick and peripheral
clocks still running. It does not enable tickless idle, STOP or Standby, change
the idle/compute frequencies, or alter keypad scan/debounce/repeat intervals.
The scheduler refreshes the tick/loop scalars of
`d991_sched_diagnostics_snapshot` each iteration; the stack watermark scan
still only happens in `d991_sched_get_diagnostics()` (it walks the filled stack
pattern), so an SWD read of the free/used words is a snapshot from the last
explicit query.

LCD change planning is in Rust `d991-ui/src/lcd_diff.rs`, with the fixed C ABI
`driver/d991_lcd_diff.h`. Each raw 192-byte page gets its own dirty interval;
equal adjacent intervals merge into one transfer. Searching inwards from the
two ends compares each page byte at most once; dense changed pages can stop
after the endpoints. All 64 raw rows, including icons, participate. C retains
the existing bus addressing, refresh mode and timing. Cache ranges update only
after their transfer succeeds. There is no new static framebuffer or heap use;
the plan is 32 bytes of call-local storage.
