# Configurable PSG hardware

The Phase 2 baseline is `c408700510ded80598d27a9f38eb77e77e8289c2` (`virtual-hardware-mixer-stable`). The shared PSG remains in `Ay38912`. Chip identity and effective clock are independent of device gains, file cadence, and Z80/ULA timing.

## DAC data and references

The AY DAC table is unchanged from the baseline. The YM2149 data comes from Peter Sovietov's [Ayumi `YM_dac_table`](https://github.com/true-grue/ayumi/blob/07c08b4874c359169e4a028edf73f046d8b763e2/ayumi.c#L23-L39), under the [MIT license](../third_party/ayumi/LICENSE). Convert each upstream decimal to an integer with `floor(value * 4096 + 0.5)`. Envelope values address all 32 entries directly. Fixed volume `v` uses entry `2*v+1`, precomputed into a 16-entry table. Both curves peak at 4096, and the renderer retains its existing DC coupling model. No Ayumi synthesis code is shipped.

The independent behavioral reference is [MAME AY/YM](https://github.com/mamedev/mame/blob/1073be57f4c08071ecca0901a80e2d09c8ddf638/src/devices/sound/ay8910.cpp), whose PSG implementation is BSD-3-Clause. MAME's load-dependent DAC model differs from Ayumi's normalized data, so amplitude equality with MAME is not expected. [General Instrument](https://amigan.yatho.com/AY-3-8910.pdf) and [Yamaha](https://bitsavers.trailing-edge.com/components/yamaha/YM2149_199209.pdf) establish 16 and 32 envelope levels, respectively. Yamaha's SEL divider precedes the effective PSG clock used here.

## Envelope timing

One state machine runs at 16 AY or 32 YM levels. A step takes `16 × period` effective master clocks for AY or `8 × period` for YM2149, so a repeating segment takes `256 × period` clocks for either. Both models treat zero as one and every R13 write indicated by the decoder resets the divider and envelope shape. YM/VTX's no-write sentinel stays in the decoder. MAME's divider does not reset in `set_shape`, and its AY zero period can step faster than period one. Ayumi clamps zero to one and resets its divider on a shape write. These two choices are compatibility policies, rather than claims about all physical revisions.

The renderer keeps elapsed whole master clocks and an exact fractional remainder with denominator `4 × output rate`. It precomputes the whole steps per oversample and the remaining clocks when the period changes. The sample loop needs no division to advance the envelope. A shortened period preserves elapsed clocks and queues any elapsed steps. A repeating segment wraps with a mask and uses segment parity to choose direction; a hold terminates at the first segment boundary. This also handles several segments in one update. The largest interval is `65535 × 16 = 1048560` clocks. The steady clock accumulator stays below twice this value, and the fractional accumulator below twice the oversample rate; all arithmetic fits in 32 bits. Relative to the baseline, AY envelopes can intentionally differ where the former single-step Q32 path missed transitions or rounded the tick boundary. Tone, noise, beeper and output processing are unchanged.

## Selection and settings

Manual chip selection wins over explicit VTX metadata, reliable machine or format evidence, and the configured fallback. Executable `.ay` uses the emulated Spectrum/CPC machine configuration as AY evidence. YM3/3b supply no native clock metadata and use the existing 2 MHz playback convention. YM5/6 provide their stored clock. Both YM families use the fallback when the chip is unidentified: the clock and `.ym` signature are not proof of YM2149. PT3, SQT and STC currently have no reliable chip identity in their parsed data and use the same fallback. Auto clock keeps the original exact source value. The selectable clock presets apply to the PSG only.

Settings version 6 adds requested chip, fallback and clock before the existing playlist payload. Version 5 retains its mixer levels and defaults to automatic chip, AY fallback and automatic clock. Playback takes a snapshot before starting its worker; the active model and clock are published together in one word for `File → PSG properties`. The driver log also records requested, detected and inferred identities and the reason. Changing settings while playing changes only the pending snapshot. The `.ay` machine retains the existing CPC detection and clock transition. Register writes remain applied at the existing synthesis slice boundary; actual R13 events are explicitly delivered in order, while YM/VTX no-write sentinels keep the running shape.

## Verification

- Host AY parser/player tests passed the 226-file corpus. The forced-AY baseline comparison used one second of filtered 16 kHz rendering per file, measured as A-law output. 205 hashes matched the stable tag exactly. All 21 differences were in tracks that used the hardware envelope during that interval. The synthetic golden hash and MOD regression hashes remained unchanged. UBSan passed the eight selected files. The Z80 quick suite matched 20,000 programs against the pristine core, and port regeneration was identical.
- The raw-envelope comparison ran 36,000 oversamples per case at a 2.048 MHz effective clock, using both output rates, both models, all shapes, and periods 0, 1, 2, 7 and 65535. 320 cases matched pinned Ayumi and 288 matched the pinned MAME counter. MAME's 32 AY zero-period combinations were excluded from equality because of the approved compatibility policy. Register-change and repeated-write timing are tested separately against the documented PatiSonic policy. Analogue modeling and resampling were outside the reference comparison.
- The ER5 app/SIS and AyBench object/link gate passed. ER5 ABI measurements showed `AyPlayer` 70,016 → 70,088 bytes and `Ay38912` 120 → 180 bytes. Both chip models use those same sizes. The output buffer object remains 156 bytes and MOD remains 964 bytes. The YM tables add 96 bytes of read-only entries.

Nine paired host runs per model measured the CPU time to render ten seconds through the output path. The short-period fixture enables a shared repeating envelope on all three channels and runs a tight Z80 ULA toggle loop. It is an artificial stress test.

| Output mode and fixture | Stable AY | Phase 2 AY | Phase 2 YM2149 |
| --- | ---: | ---: | ---: |
| 8 kHz direct, short-period stress | 39.86 ms | 40.44 ms | 41.41 ms |
| 8 kHz direct, `192cf5f5` | 48.61 ms | 49.29 ms | 48.11 ms |
| 8 kHz direct, `aac46e38` | 41.89 ms | 41.72 ms | 42.01 ms |
| 16 kHz filtered, short-period stress | 51.12 ms | 52.09 ms | 53.98 ms |
| 16 kHz filtered, `192cf5f5` | 61.98 ms | 58.94 ms | 59.51 ms |
| 16 kHz filtered, `aac46e38` | 53.48 ms | 55.95 ms | 54.08 ms |

The worst median increase in this host run was 5.6% for the filtered YM stress fixture. Its oscillator and Z80 work are unchanged; it advances twice as many envelope levels as AY without iterating over them. These are host CPU-time measurements, not estimated StrongARM utilization.

## Physical netBook verification

A separate test copy used the real player and settings code with an isolated settings path and a 12-second stop hook. The native Settings command handler changed pending model/clock during each run. The active renderer word was unchanged before and after the edit, and its next playback used the saved override. The v5 migration and v6 save preserved the 100/33 mixer pair.

| Fixture | Effective hardware | Max render | Driver result |
| --- | --- | ---: | ---: |
| Real VTX, automatic | AY, exact 1,773,400 Hz, metadata | 3 ticks | 0 |
| Same VTX, manual override | YM2149, 2,000,000 Hz | 2 ticks | 0 |
| Same VTX, restart with saved pending settings | AY, 1,000,000 Hz | 3 ticks | 0 |
| YM6 hardware-envelope fixture | YM2149, 1,789,773 Hz | 5 ticks | 0 |
| Executable `.ay`, shared envelope with ULA beeper | YM2149, 1,000,000 Hz | 8 ticks | 0 |

These are playback and configuration diagnostics. The project owner reported good listening results on the netBook. Broader song coverage, individual buffer underrun detection, and physical Series 5 checks remain open. The YM6 fixture exercises hardware envelopes and R13 retriggering; unsupported MFP timer emulation remains outside this phase.

The netBook also completed a 35-second period-one YM2149 envelope stress run with all three PSG voices, an active Z80 and ULA beeper, and a 1 MHz PSG override. At 30 seconds the audio heap was 3,104 bytes free, minimum and largest block all equal. Worst render and driver wait were 8 and 2 ticks. It returned zero without a driver timeout. This log does not count individual underruns.

## Phase 2 closure and Atari ST YM limitations

The project owner accepted the implementation and technical verification. Initial netBook listening was good, with more song feedback expected. Explicit acoustic sign-off and the stable Phase 2 tag are tracked in the [release roadmap](ROADMAP.md). Physical Series 5 testing and direct underrun measurement remain open.

PatiSonic plays ordinary register dumps in YM3/YM3b and the supported subset of YM5/YM6. Native PSG hardware envelopes, shape writes, repeated R13 writes, and the no-write sentinel are supported. These are PSG events and do not require Atari ST MFP timers.

YM5/YM6 digidrum playback is unsupported. The parser rejects a file with a nonzero digidrum sample count. It also checks the two extended effect slots and rejects timer events it recognizes from the slot trigger, prescaler and timer data. MFP-driven SID-style effects, sinus-SID, and sync-buzzer are outside the supported subset. The parser's check is a detector for those encoded events, so an effect encoding that escapes detection may play only its ordinary register writes. The renderer's internal override and retrigger hooks do not amount to file-level support for these effects. MOD sample playback is separate from YM digidrums.
