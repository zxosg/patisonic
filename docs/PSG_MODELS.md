# Configurable PSG hardware

The Phase 2 baseline is `c408700510ded80598d27a9f38eb77e77e8289c2` (`virtual-hardware-mixer-stable`). The shared PSG remains in `Ay38912`. Chip identity and effective clock are independent of device gains, file cadence, and Z80/ULA timing.

## DAC data and references

The AY DAC table is unchanged from the baseline. The YM2149 data comes from Peter Sovietov's [Ayumi `YM_dac_table`](https://github.com/true-grue/ayumi/blob/07c08b4874c359169e4a028edf73f046d8b763e2/ayumi.c#L23-L39), under the [MIT license](../third_party/ayumi/LICENSE). Convert each upstream decimal to an integer with `floor(value * 4096 + 0.5)`. Envelope values address all 32 entries directly. Fixed volume `v` uses entry `2*v+1`, precomputed into a 16-entry table. Both curves peak at 4096, and the renderer retains its existing DC coupling model. No Ayumi synthesis code is shipped.

The independent behavioral reference is [MAME AY/YM](https://github.com/mamedev/mame/blob/1073be57f4c08071ecca0901a80e2d09c8ddf638/src/devices/sound/ay8910.cpp), whose PSG implementation is BSD-3-Clause. MAME's load-dependent DAC model differs from Ayumi's normalized data, so amplitude equality with MAME is not expected. [General Instrument](https://amigan.yatho.com/AY-3-8910.pdf) and [Yamaha](https://bitsavers.trailing-edge.com/components/yamaha/YM2149_199209.pdf) establish 16 and 32 envelope levels, respectively. Yamaha's SEL divider precedes the effective PSG clock used here.
