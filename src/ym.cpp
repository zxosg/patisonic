#include "vtx_engine.h"

// Bounded register-dump subset of the QL32 YM loader.
namespace {
bool matches(const Byte* data, const char* text) {
    while (*text) {
        if (*data++ != Byte(*text++))
            return false;
    }
    return true;
}

Word integer(const Byte* p, bool littleEndian) {
    if (littleEndian)
        return p[0] | Word(p[1]) << 8 | Word(p[2]) << 16 | Word(p[3]) << 24;
    return Word(p[0]) << 24 | Word(p[1]) << 16 | Word(p[2]) << 8 | p[3];
}

unsigned big16(const Byte* p) {
    return (unsigned(p[0]) << 8) | p[1];
}
}

LhaMethod inspectLha(const Byte*& data, unsigned& size, unsigned& unpacked) {
    if (size < 7)
        return LhaNone;
    const bool stored = matches(data + 2, "-lh0-");
    if (!stored && !matches(data + 2, "-lh5-"))
        return LhaNone;
    const unsigned head = unsigned(data[0]) + 2;
    if (head < 24 || head > size || data[20] != 0)
        return LhaInvalid;
    const unsigned packed = integer(data + 7, true);
    unpacked = integer(data + 11, true);
    if (!packed || packed > size - head || !unpacked || unpacked > MaxVtxRegisters ||
            (stored && unpacked != packed))
        return LhaInvalid;
    data += head;
    size = packed;
    return stored ? LhaStored : LhaLh5;
}

bool parseYm(const Byte* data, unsigned size, RegisterTrack& track) {
    if (size < 4)
        return false;
    if (matches(data, "YM3!") || matches(data, "YM3b")) {
        const unsigned overhead = data[3] == 'b' ? 8 : 4;
        if (size <= overhead)
            return false;
        const unsigned length = size - overhead;
        const unsigned frames = divideWide(length, 14);
        if (frames * 14 != length)
            return false;
        track.data = data + 4;
        track.frames = frames;
        track.rate = 50;
        track.clock = 2000000;
        track.stride = 14;
        track.planar = true;
        return true;
    }

    if (size < 34 || !(matches(data, "YM5!") || matches(data, "YM6!")) ||
            !matches(data + 4, "LeOnArD!"))
        return false;
    const unsigned frames = integer(data + 12, false);
    const unsigned attributes = integer(data + 16, false);
    if (big16(data + 20) != 0)
        return false; // Digi-drum synthesis is outside this prototype.
    const Word clock = integer(data + 22, false);
    const unsigned rate = big16(data + 26);
    unsigned offset = 34 + big16(data + 32);
    if (!frames || frames > (size >> 4) || !clock || clock > 10000000 ||
            !rate || rate > 1000 || offset > size)
        return false;
    for (unsigned field = 0; field < 3; ++field) {
        while (offset < size && data[offset] != 0)
            ++offset;
        if (offset == size)
            return false;
        ++offset;
    }
    if (frames * 16 > size - offset)
        return false;
    const bool planar = (attributes & 1) != 0;
    for (unsigned frame = 0; frame < frames; ++frame) {
        const Byte* row = data + offset + (planar ? frame : frame * 16);
        const unsigned step = planar ? frames : 1;
        for (unsigned slot = 0; slot < 2; ++slot) {
            if ((row[(1 + slot * 2) * step] & 0x30) &&
                    (row[(6 + slot * 2) * step] & 0xe0) &&
                    row[(14 + slot) * step])
                return false; // SID, buzzer and other MFP effects require their own renderer.
        }
    }
    track.data = data + offset;
    track.frames = frames;
    track.rate = rate;
    track.clock = clock;
    track.stride = 16;
    track.planar = planar;
    return true;
}
