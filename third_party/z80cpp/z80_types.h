/* z80_types.h -- fixed-width types and byte-order guarantee for the EPOC32 R5 (GCC 3.0) port of z80cpp.
 * Hand-written, part of the PatiSonic port (not upstream code). The names match <cstdint> so that the core bodies are
 * unchanged. No dependency on PatiSonic or on any hardware. */
#ifndef Z80_TYPES_H
#define Z80_TYPES_H

#if defined(__SYMBIAN32__) || defined(__EPOC32__)
/* GCC 3.0 has no <stdint.h>/<cstdint>. ARM EPOC: char 8, short 16, int/long 32 bits. */
typedef unsigned char uint8_t;
typedef signed char int8_t;
typedef unsigned short uint16_t;
typedef short int16_t;
typedef unsigned int uint32_t;
typedef int int32_t;
#define Z80_LITTLE_ENDIAN 1 /* EPOC32 R5 on ARM runs little-endian */
#else
#include <stdint.h>
#if defined(__BYTE_ORDER__) && defined(__ORDER_LITTLE_ENDIAN__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define Z80_LITTLE_ENDIAN 1
#endif
#endif

#ifndef Z80_LITTLE_ENDIAN
#error "z80cpp port: little-endian byte order could not be established; extend z80_types.h"
#endif

/* Compile-time size checks (C++98: no static_assert). */
typedef char z80_assert_u8[(sizeof(uint8_t) == 1) ? 1 : -1];
typedef char z80_assert_u16[(sizeof(uint16_t) == 2) ? 1 : -1];
typedef char z80_assert_i16[(sizeof(int16_t) == 2) ? 1 : -1];
typedef char z80_assert_u32[(sizeof(uint32_t) == 4) ? 1 : -1];
typedef char z80_assert_i32[(sizeof(int32_t) == 4) ? 1 : -1];

#endif /* Z80_TYPES_H */
