#ifndef NETBOOK_AY_FILE_H
#define NETBOOK_AY_FILE_H
// ZXAYEMUL (.ay) container parser. No allocation, no recursion, bounded by the buffer it is given.
// Format: ZXAYEMUL description; clamping rules follow Game Music Emu's behaviour (behavioural reference, no code copied).
#include "vtx_engine.h"

enum AyStatus {
    kAyOk = 0,
    kAyTooSmall,     // shorter than the 20-byte header
    kAyBadTag,       // not "ZXAYEMUL"
    kAyBadOffset,    // a self-relative pointer is zero or leaves the buffer
    kAyBadSong,      // song index out of range
    kAyNoBlocks      // first data block missing or has address 0
};

// Non-fatal conditions, OR-ed into AyLoad::warnings.
enum AyWarning {
    kAyWarnVersion = 1,        // fileVersion > 2
    kAyWarnBlockClamped = 2,   // addr + length > 0x10000, length reduced
    kAyWarnBlockTruncated = 4, // block data runs past the end of the file, length reduced
    kAyWarnBlockMissing = 8    // block pointer invalid or table truncated, remaining blocks dropped
};

const Word kAyMaxFileSize = 256 * 1024;
const Word kAyHeaderSize = 20;

struct AySong {
    Word index;
    Byte channelMap[4];     // A, B, C, noise (informational)
    Word length;            // frames at 50 Hz, 0 = unknown
    Word fade;              // frames
    Byte hiReg, loReg;      // initial register pair value
    Word sp, init, play;    // play == 0: interrupt-driven tune
    Word blocksOffset;      // file offset of the block table
};

struct AyBlock {
    Word address;           // load address in the 64 KB space
    Word length;            // clamped: address + length <= 0x10000 and the data lies inside the file
    const Byte* data;
};

// Iterates the block table of one song. Obtain with AyFile::firstBlock().
struct AyBlockIter {
    Word offset;            // file offset of the next table entry
    bool done;
};

class AyFile {
public:
    AyFile() : data_(0), size_(0) {}
    // Validates header and song table only; the buffer must outlive this object.
    AyStatus open(const Byte* data, Word size);
    bool isOpen() const { return data_ != 0; }
    Word songCount() const { return songs_; }
    Word firstSong() const { return first_; }
    Byte fileVersion() const { return version_; }

    AyStatus song(Word index, AySong& out) const;
    // Fills the next block. Returns false at the end of the table. Sets warning bits in *warnings (may be null).
    AyStatus firstBlock(const AySong& song, AyBlockIter& it) const;
    bool nextBlock(AyBlockIter& it, AyBlock& block, Word* warnings) const;

    // Copy a NUL-terminated metadata string into out[] (always terminated; non-printable bytes become '?').
    // Return the length copied, 0 when the field is absent.
    Word songName(Word index, char* out, Word capacity) const;
    Word author(char* out, Word capacity) const { return copyString(authorField_, out, capacity); }
    Word misc(char* out, Word capacity) const { return copyString(miscField_, out, capacity); }

private:
    // Resolve the self-relative signed pointer stored at 'field'; the target must leave minSize bytes in the buffer.
    bool resolve(Word field, Word minSize, Word& target) const;
    Word copyString(Word field, char* out, Word capacity) const;
    Word be16(Word offset) const { return (Word(data_[offset]) << 8) | data_[offset + 1]; }
    const Byte* data_;
    Word size_, songs_, first_, tracks_, authorField_, miscField_;
    Byte version_;
};

#endif
