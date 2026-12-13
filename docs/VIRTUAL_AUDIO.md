# Virtual sound devices and gain staging

`Ay38912` is the shared PSG renderer for ZXAYEMUL, YM, VTX, PT3, SQT and STC. Its nominal maximum is 4,096 per voice. The existing relative DAC curve is scaled to that endpoint. The ZXAYEMUL machine separately timestamps ULA bit 4 transitions. The beeper renderer integrates their duty over the current sample interval at a swing of 12,288. VTX passes its AY or YM hardware identifier into the renderer. The identifier currently leaves the DAC curve and oscillator, noise and envelope behavior unchanged.

The shared PSG renderer and ULA beeper apply their own Q8 gains once. The existing playback callback carries a signed 32-bit sample in nominal PCM units. `.ay` adds the two sources and applies its fade. Other PSG engines supply the PSG output directly. MOD sends its existing four-voice PCM sum through the master path. The filter (if enabled) decimates 16 kHz to 8 kHz, the soft-knee limiter shapes peaks, and the master attenuates the result. The driver receives 8 kHz A-law with the existing buffer configuration and fixed hardware reference. Conversion to signed 16-bit saturates immediately before A-law encoding.

Each ramp moves between Q8 values from 0 to 256. The master advances by at most two units per 8 kHz output sample. Device ramps advance by two units at 8 kHz or one unit at 16 kHz, giving a maximum 16 ms transition in either playback mode. Targets are refreshed at 50 ms audio-chunk boundaries. The profiles store the same two device levels as the manual mixer. Existing version 5 files retain their values and earlier files start at Balanced. VTX metadata does not change mixer settings.

## Arithmetic bounds

The direct PSG override accepts a unipolar DAC level in `0..4096` per voice. Its setter clamps to that range, so inactive, overridden and register-driven voices all obey the same bound. The common output accepts the current producer range of `−32768..32768`. The negative endpoint is reachable by four MOD voices of `−128 × 64`. The positive endpoint is a conservative filter-test bound.

| Operation | Conservative magnitude or range |
| --- | ---: |
| PSG voice sum and running-mean input | 0–12,288 |
| Four PSG oversamples before averaging | 49,152 |
| PSG DC subtraction and signed output | ±12,288 |
| Beeper high-duty scaled product and DC state in Q16 | 805,306,368 |
| Beeper DC rounding intermediate | 805,339,136 |
| Per-device Q8 gain product | 3,145,728 |
| Combined PSG and beeper before fade | ±24,576 |
| Combined sample × maximum fade multiplier 65,535 | 1,610,588,160 |
| FIR pair addition at the common source bound | ±65,536 |
| Q15 FIR accumulator with tap magnitude sum 47,220 | ±1,547,304,960 |
| Post-FIR PCM before peak limiting | ±47,220 |
| Soft knee output at the largest filtered magnitude | ±27,406 |
| Post-filter master gain product with the limiter active | ±7,015,936 |
| Master gain product even if peak limiting were bypassed | ±12,088,320 |

The PSG running mean stays between zero and the maximum unipolar sum. The beeper running mean stays between zero and its maximum Q16 value. Each update adds a truncated fraction of the signed difference toward the new level, so the state cannot overshoot. The duty product is bounded by the nominal swing shifted left 16 bits because the reciprocal is rounded down and the high interval never exceeds the slice width. The gain ramp checks the difference direction before subtracting unsigned values, and clamps each step to the remaining distance. Below the knee threshold of 24,576 the limiter does no peak shaping. With filtering disabled, the raw source remains within 32,768 and its shaped magnitude within 25,600. Saturation still runs after master attenuation, including on the direct path.

The FIR history is the only buffered PCM widened in the app, from 64 to 128 bytes. The renderer and players use wider scalar samples. The device mixer does not add a per-device buffer. The queue of AY register events, music data, 50 ms A-law chunk and driver buffer retain their sizes. Host test capture arrays are wider but do not ship.

## Verification

Run `make -C tests/ay test CORPUS=<local-ay-corpus>` and `python3 tools/port-z80cpp.py --check`. Tests cover overshooting a beeper transition, direct DAC override bounds, PSG register equivalence on AY/YM/VTX input at equal timing, chip identifier propagation, moving device gains, muting, master gain, mixer presets and persisted-value migration, and a signed FIR input that reaches its worst-case magnitude. A four-channel full-level MOD fixture produced identical baseline and final A-law hashes in filtered and direct modes at both 2% and 100% master.

Twelve paired host runs of 30 seconds of filtered audio at unity device gains gave median render times of 187.0 to 188.5 ms on `192cf5f5` and 169.0 to 170.0 ms on `aac46e38`. The other six corpus fixtures measured 2% to 6% faster in this run. These figures are host CPU measurements.

The following ten-second host renders used filtered output and 100% master. Peak and RMS are measured after decoding A-law to nominal PCM units. Code count includes the positive and negative A-law codes actually emitted.

| Tune and profile | Baseline peak / RMS | Final peak / RMS | Final codes used |
| --- | ---: | ---: | ---: |
| `192cf5f5`, Balanced | 26,112 / 12,788 | 6,528 / 1,684 | 171 / 256 |
| `006cf211`, Balanced | 26,112 / 16,296 | 9,984 / 2,281 | 182 / 256 |
| `aac46e38`, Balanced | 8,448 / 773 | 4,224 / 380 | 152 / 256 |
| `aac46e38`, Spectrum 128K | 8,448 / 773 | 12,544 / 1,160 | 203 / 256 |

Baseline uses its prior 100/100 defaults. The reduced PSG amplitude lowers these fixtures by roughly 17–18 dB RMS versus the old renderer, which also clipped internally. Balanced lowers this beeper fixture by about 6 dB RMS relative to the old 100% beeper, while Spectrum 128K raises it by about 3.5 dB. These are digital signal measurements.

The ER5 ARM ABI probe measured `AudioOutput` at 88 → 156 bytes, including 64 bytes of widened FIR history and four bytes of master ramp state. It measured `AyPlayer` at 70,000 → 70,016 bytes and `VtxPlayer` at 140 → 156 bytes. PT3, SQT and STC gained the same 16 bytes from their embedded PSG. `ModPlayer` stayed at 964 bytes. The live renderer-plus-output storage increase is consequently 84 bytes for a PSG track and 68 bytes for MOD. Those figures measure persistent audio objects, not total thread stack high-water usage. Both the application/SIS build and the AyBench ER5 object/link gate passed.

The physical netBook completed `192cf5f5` for 60 seconds plus fade and `aac46e38` for 40 seconds at Balanced and 100% master. Both returned zero and logged stable free heap after 30 seconds. Worst render times were 9 and 8 ticks, respectively. Prior tests on the same fixtures were 9 ticks for both. The playback log establishes that no driver timeout occurred; it does not count individual buffer underruns or measure acoustic output. The Series 5 was not available on the connected PLP link.

A separate netBook test copy called the normal Eikon settings save and load routines using an isolated settings path. After overwriting its live mix with Balanced, it reloaded the saved custom 61% PSG and 43% beeper from disk. The host player tests also passed UBSan on the eight selected benchmark files, and the Z80 quick suite matched the pristine core on 20,000 programs.

### NetBook acoustic acceptance

The project owner tested several songs with mixed AY and beeper audio on the physical netBook. **Acoustic acceptance passed.** Both devices mixed correctly, the owner heard no clipping, and AY playback sounded significantly cleaner than the prior implementation. The accepted configuration uses the existing nominal amplitudes and output processing.

Physical Series 5 validation remains open. Hardware tests beyond the reported listening session remain open, including direct measurement of individual buffer underruns and a dedicated on-device listening check for live mixer transitions.
