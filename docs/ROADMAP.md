# PatiSonic roadmap

## Current release

Phase 2 technical verification is accepted. Its implementation and verification are recorded in [PSG models](PSG_MODELS.md). The configurable AY/YM2149 renderer, device mixer, and audio output path are frozen for this release. The menu and playlist work is tracked separately.

The project owner reported good netBook listening results and planned to try more songs. Explicit Phase 2 acoustic sign-off is pending. The `psg-ay-ym2149-stable` tag will mark the accepted release baseline once that sign-off is recorded. The earlier `virtual-hardware-mixer-stable` tag continues to identify the accepted mixer baseline.

## Remaining verification

- Physical Psion Series 5 playback and UI verification.
- Direct audio underrun measurement. The netBook driver logs report request completion and timeouts. They do not measure whether the hardware buffer ever ran empty.

## Future backlog

1. Multilevel ULA beeper emulation.
2. TurboSound dual PSG support.
3. Commodore 64 SID emulation and playback.
4. Atari POKEY emulation and playback.

These items have no implementation work scheduled for the current release.
