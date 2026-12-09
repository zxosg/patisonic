#include "ay_file.h"

bool AyFile::resolve(Word field, Word minSize, Word& target) const {
    if (field + 2 > size_ || minSize > size_)
        return false;
    int offset = static_cast<int>(be16(field));
    if (offset >= 0x8000)
        offset -= 0x10000;
    if (offset == 0)
        return false;
    int absolute = static_cast<int>(field) + offset;
    if (absolute < 0 || static_cast<Word>(absolute) > size_ - minSize)
        return false;
    target = static_cast<Word>(absolute);
    return true;
}

AyStatus AyFile::open(const Byte* data, Word size) {
    data_ = 0;
    size_ = 0;
    if (data == 0 || size < kAyHeaderSize)
        return kAyTooSmall;
    if (size > kAyMaxFileSize)
        return kAyBadOffset;
    static const char tag[8] = {'Z', 'X', 'A', 'Y', 'E', 'M', 'U', 'L'};
    for (unsigned i = 0; i < 8; ++i)
        if (data[i] != static_cast<Byte>(tag[i]))
            return kAyBadTag;
    data_ = data;
    size_ = size;
    version_ = data[8];
    authorField_ = 12;
    miscField_ = 14;
    songs_ = Word(data[16]) + 1;
    first_ = data[17] < songs_ ? data[17] : 0;
    if (!resolve(18, songs_ * 4, tracks_)) {
        data_ = 0;
        size_ = 0;
        return kAyBadOffset;
    }
    return kAyOk;
}

AyStatus AyFile::song(Word index, AySong& out) const {
    if (data_ == 0 || index >= songs_)
        return kAyBadSong;
    Word entry = tracks_ + index * 4;
    Word info, points, blocks;
    if (!resolve(entry + 2, 14, info) || !resolve(info + 10, 6, points) || !resolve(info + 12, 8, blocks))
        return kAyBadOffset;
    if (be16(blocks) == 0)
        return kAyNoBlocks;
    out.index = index;
    for (unsigned i = 0; i < 4; ++i)
        out.channelMap[i] = data_[info + i];
    out.length = be16(info + 4);
    out.fade = be16(info + 6);
    out.hiReg = data_[info + 8];
    out.loReg = data_[info + 9];
    out.sp = be16(points);
    out.init = be16(points + 2);
    out.play = be16(points + 4);
    out.blocksOffset = blocks;
    return kAyOk;
}

AyStatus AyFile::firstBlock(const AySong& song, AyBlockIter& it) const {
    if (data_ == 0)
        return kAyBadSong;
    it.offset = song.blocksOffset;
    it.done = false;
    return kAyOk;
}

bool AyFile::nextBlock(AyBlockIter& it, AyBlock& block, Word* warnings) const {
    Word dummy = 0;
    if (warnings == 0)
        warnings = &dummy;
    if (data_ == 0 || it.done)
        return false;
    if (it.offset + 2 > size_) {
        it.done = true;
        *warnings |= kAyWarnBlockMissing;
        return false;
    }
    Word address = be16(it.offset);
    if (address == 0) {
        it.done = true;
        return false;
    }
    Word source;
    if (it.offset + 6 > size_ || !resolve(it.offset + 4, 0, source)) {
        it.done = true;
        *warnings |= kAyWarnBlockMissing;
        return false;
    }
    Word length = be16(it.offset + 2);
    if (address + length > 0x10000) {
        length = 0x10000 - address;
        *warnings |= kAyWarnBlockClamped;
    }
    if (length > size_ - source) {
        length = size_ - source;
        *warnings |= kAyWarnBlockTruncated;
    }
    block.address = address;
    block.length = length;
    block.data = data_ + source;
    it.offset += 6;
    return true;
}

Word AyFile::copyString(Word field, char* out, Word capacity) const {
    if (capacity == 0)
        return 0;
    out[0] = 0;
    Word source;
    if (data_ == 0 || !resolve(field, 1, source))
        return 0;
    Word n = 0;
    while (n + 1 < capacity && source + n < size_ && data_[source + n] != 0) {
        Byte c = data_[source + n];
        out[n] = (c >= 32 && c < 127) ? static_cast<char>(c) : '?';
        ++n;
    }
    out[n] = 0;
    return n;
}

Word AyFile::songName(Word index, char* out, Word capacity) const {
    if (capacity == 0)
        return 0;
    out[0] = 0;
    if (data_ == 0 || index >= songs_)
        return 0;
    return copyString(tracks_ + index * 4, out, capacity);
}
