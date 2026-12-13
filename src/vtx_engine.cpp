#include "vtx_engine.h"

namespace {
bool matches(const Byte* data, const char* text) {
    while (*text) {
        if (*data++ != Byte(*text++))
            return false;
    }
    return true;
}

Word little32(const Byte* p) {
    return p[0] | Word(p[1]) << 8 | Word(p[2]) << 16 | Word(p[3]) << 24;
}
}

bool parseVtx(const Byte* data, unsigned size, VtxHeader& header) {
    if (!data || size < 22 || size > MaxVtxFile)
        return false;
    if (!matches(data, "ay") && !matches(data, "ym"))
        return false;

    header.chip = data[0] == 'a' ? KPsgChipAy : KPsgChipYm2149;
    header.clock = little32(data + 5);
    header.rate = data[9];
    header.registerBytes = little32(data + 12);
    if (!header.clock || header.clock > 10000000 || !header.rate ||
            header.registerBytes < 14 || header.registerBytes > MaxVtxRegisters)
        return false;

    unsigned offset = 16;
    for (unsigned field = 0; field < 5; ++field) {
        while (offset < size && data[offset] != 0)
            ++offset;
        if (offset == size)
            return false;
        ++offset;
    }
    const Byte* compressed = data + offset;
    unsigned packed = size - offset;
    if (packed >= 7 && matches(compressed + 2, "-lh5-")) {
        const unsigned memberHeader = unsigned(compressed[0]) + 2;
        if (memberHeader < 24 || memberHeader > packed ||
                little32(compressed + 11) != header.registerBytes)
            return false;
        packed = little32(compressed + 7);
        if (packed > size - offset - memberHeader)
            return false;
        compressed += memberHeader;
    }
    header.compressed = compressed;
    header.compressedSize = packed;
    return packed != 0;
}

VtxPlayer::VtxPlayer(const VtxHeader& header, const Byte* registers, unsigned sampleRate,
                     volatile int* channelLevels, const PsgPreferences& preferences)
    : registers_(registers), frames_(divideWide(header.registerBytes, 14)), frame_(0),
      rate_(header.rate), sampleRate_(sampleRate), accumulator_(0), stride_(14), planar_(true), lastShape_(0),
      playing_(true), channelLevels_(channelLevels) {
    ay_.configure(preferences, PsgSource(header.clock, header.chip), sampleRate_);
    loadFrame();
}

VtxPlayer::VtxPlayer(const RegisterTrack& track, unsigned sampleRate,
                     volatile int* channelLevels, const PsgPreferences& preferences)
    : registers_(track.data), frames_(track.frames), frame_(0),
      rate_(track.rate), sampleRate_(sampleRate), accumulator_(0),
      stride_(track.stride), planar_(track.planar), lastShape_(0), playing_(true),
      channelLevels_(channelLevels) {
    ay_.configure(preferences, PsgSource(track.clock), sampleRate_);
    loadFrame();
}

void VtxPlayer::loadFrame() {
    Byte values[14];
    for (unsigned reg = 0; reg < 14; ++reg)
        values[reg] = registers_[planar_ ? reg * frames_ + frame_ : frame_ * stride_ + reg];
    const bool shapeWritten = values[13] != 0xff;
    if (shapeWritten)
        lastShape_ = values[13];
    else
        values[13] = lastShape_;
    ay_.writeRegisters(values, shapeWritten);
}

bool VtxPlayer::next(AudioSample& sample) {
    if (!playing_)
        return false;
    sample = ay_.renderSample();
    if (channelLevels_)
        for (unsigned voice = 0; voice < 3; ++voice)
            channelLevels_[voice] = ay_.channelLevel(voice);
    accumulator_ += rate_;
    if (accumulator_ >= sampleRate_) {
        accumulator_ -= sampleRate_;
        if (++frame_ == frames_)
            playing_ = false;
        else
            loadFrame();
    }
    return true;
}

Byte encodeAlaw(Pcm16 pcm) {
    const unsigned sign = pcm < 0 ? 0 : 0x80;
    const unsigned magnitude = pcm < 0 ? -int(pcm) - 1 : pcm;
    unsigned segment = 0;
    for (unsigned remaining = magnitude >> 8; remaining; remaining >>= 1)
        ++segment;
    const unsigned step = (magnitude >> (segment > 0 ? segment + 3 : 4)) & 15;
    return Byte((sign | (segment << 4) | step) ^ 0x55);
}
