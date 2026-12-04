#include "vtx_engine.h"

// LH5 decoder adapted from QL32-mod/src/music/lh5.cpp.
namespace {
const unsigned DictionaryBits = 13;
const unsigned DictionarySize = 1u << DictionaryBits;
const unsigned MaxMatch = 256;
const unsigned Threshold = 3;
const unsigned Nc = 256 + MaxMatch - Threshold + 1;
const unsigned Nt = 19;
const unsigned Np = DictionaryBits + 1;
const unsigned CBits = 9;
const unsigned TBits = 5;
const unsigned PBits = 4;
const unsigned MaxCodeBits = 16;

class Bits {
public:
    Bits(const Byte* bytes, unsigned size)
        : bytes_(bytes), size_(size), position_(0), bit_(0) {}

    bool get(unsigned count, unsigned& result) {
        result = 0;
        for (unsigned i = 0; i < count; ++i) {
            if (position_ == size_) return false;
            result = (result << 1) | ((bytes_[position_] >> (7 - bit_)) & 1u);
            if (++bit_ == 8) {
                bit_ = 0;
                ++position_;
            }
        }
        return true;
    }

private:
    const Byte* bytes_;
    unsigned size_, position_, bit_;
};

struct Huffman {
    unsigned count[MaxCodeBits + 1];
    unsigned first[MaxCodeBits + 1];
    unsigned index[MaxCodeBits + 1];
    unsigned short symbols[Nc];
    unsigned symbolCount;
    unsigned constant;
    bool isConstant;

    bool build(const unsigned* lengths, unsigned size) {
        fillArray(count, 0u);
        fillArray(first, 0u);
        fillArray(index, 0u);
        symbolCount = 0;
        isConstant = false;
        for (unsigned i = 0; i < size; ++i) {
            const unsigned length = lengths[i];
            if (length > MaxCodeBits) return false;
            if (length != 0) ++count[length];
        }
        unsigned code = 0;
        unsigned total = 0;
        for (unsigned length = 1; length <= MaxCodeBits; ++length) {
            code = (code + count[length - 1]) << 1;
            first[length] = code;
            index[length] = total;
            total += count[length];
        }
        for (unsigned length = 1; length <= MaxCodeBits; ++length)
            for (unsigned symbol = 0; symbol < size; ++symbol)
                if (lengths[symbol] == length) symbols[symbolCount++] = static_cast<unsigned short>(symbol);
        return total != 0;
    }

    bool decode(Bits& bits, unsigned& symbol) const {
        if (isConstant) {
            symbol = constant;
            return true;
        }
        unsigned code = 0;
        for (unsigned length = 1; length <= MaxCodeBits; ++length) {
            unsigned bit;
            if (!bits.get(1, bit)) return false;
            code = (code << 1) | bit;
            const unsigned offset = code - first[length];
            if (code >= first[length] && offset < count[length]) {
                const unsigned at = index[length] + offset;
                if (at >= symbolCount) return false;
                symbol = symbols[at];
                return true;
            }
        }
        return false;
    }
};

bool readPtLengths(Bits& bits, unsigned count, unsigned countBits,
                   int special, Huffman& tree) {
    unsigned used;
    if (!bits.get(countBits, used) || used > count) return false;
    unsigned lengths[Nt];
    fillArray(lengths, 0u);
    if (used == 0) {
        unsigned symbol;
        if (!bits.get(countBits, symbol) || symbol >= count) return false;
        tree.isConstant = true;
        tree.constant = symbol;
        return true;
    }
    unsigned i = 0;
    while (i < used) {
        unsigned length;
        if (!bits.get(3, length)) return false;
        if (length == 7) {
            unsigned bit;
            do {
                if (!bits.get(1, bit)) return false;
                if (bit) ++length;
            } while (bit && length <= MaxCodeBits);
        }
        if (length > MaxCodeBits) return false;
        lengths[i++] = length;
        // LHA inserts the special zero run after the entry at i_special - 1.
        // The reference decoder tests the cursor after incrementing it.
        if (static_cast<int>(i) == special) {
            unsigned zeros;
            if (!bits.get(2, zeros) || zeros > used - i) return false;
            i += zeros;
        }
    }
    return tree.build(lengths, count);
}

bool readCodeLengths(Bits& bits, const Huffman& pt, Huffman& ctree) {
    unsigned used;
    if (!bits.get(CBits, used) || used > Nc) return false;
    unsigned lengths[Nc];
    fillArray(lengths, 0u);
    if (used == 0) {
        unsigned symbol;
        if (!bits.get(CBits, symbol) || symbol >= Nc) return false;
        ctree.isConstant = true;
        ctree.constant = symbol;
        return true;
    }
    unsigned i = 0;
    while (i < used) {
        unsigned code;
        if (!pt.decode(bits, code)) return false;
        if (code <= 2) {
            unsigned zeros = 0;
            if (code == 0) zeros = 1;
            else if (code == 1) {
                unsigned value;
                if (!bits.get(4, value)) return false;
                zeros = value + 3;
            } else {
                unsigned value;
                if (!bits.get(9, value)) return false;
                zeros = value + 20;
            }
            if (zeros > used - i) return false;
            i += zeros;
        } else {
            lengths[i++] = code - 2;
        }
    }
    return ctree.build(lengths, Nc);
}
} // namespace

bool decodeLh5(const Byte* compressed, unsigned size, Byte* output, unsigned outputSize) {
    Bits bits(compressed, size);
    unsigned produced = 0;
    Byte dictionary[DictionarySize];
    fillArray(dictionary, Byte(0x20));
    unsigned write = DictionarySize - MaxMatch;
    Huffman pt, ctree, position;
    while (produced < outputSize) {
        unsigned blockSize;
        if (!bits.get(16, blockSize) || blockSize == 0) {
            return false;
        }
        if (!readPtLengths(bits, Nt, TBits, 3, pt) ||
            !readCodeLengths(bits, pt, ctree) ||
            !readPtLengths(bits, Np, PBits, -1, position)) {
            return false;
        }
        while (blockSize-- != 0 && produced < outputSize) {
            unsigned code;
            if (!ctree.decode(bits, code)) {
                return false;
            }
            if (code < 256) {
                const Byte byte = static_cast<Byte>(code);
                output[produced++] = byte;
                dictionary[write] = byte;
                write = (write + 1) & (DictionarySize - 1);
                continue;
            }
            const unsigned length = code - 256 + Threshold;
            unsigned pcode;
            if (length < Threshold || length > MaxMatch ||
                !position.decode(bits, pcode) || pcode >= Np) {
                return false;
            }
            unsigned distance = pcode == 0 ? 0 : (1u << (pcode - 1));
            if (pcode != 0) {
                unsigned extra;
                if (!bits.get(pcode - 1, extra)) {
                    return false;
                }
                distance += extra;
            }
            for (unsigned i = 0; i < length && produced < outputSize; ++i) {
                const unsigned source = (write - distance - 1) & (DictionarySize - 1);
                const Byte byte = dictionary[source];
                output[produced++] = byte;
                dictionary[write] = byte;
                write = (write + 1) & (DictionarySize - 1);
            }
        }
    }
    return true;
}


bool decodeVtx(const VtxHeader& header, Byte* output) {
    return decodeLh5(header.compressed, header.compressedSize, output, header.registerBytes);
}
