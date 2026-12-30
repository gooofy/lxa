/* platform.h - what Berkeley SoftFloat 3e wants to know about the host.
 *
 * lxa's own file; the settings are those of SoftFloat's build/Linux-x86_64-GCC,
 * for every 64-bit host with GCC or Clang.  Part of lxa, MIT license. */

#define SOFTFLOAT_FAST_INT64 1
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#define LITTLEENDIAN 1
#endif

#define INLINE static inline
#define INLINE_LEVEL 5
#define SOFTFLOAT_FAST_DIV32TO16 1
#define SOFTFLOAT_FAST_DIV64TO32 1
#define SOFTFLOAT_ROUND_ODD 1

#define SOFTFLOAT_BUILTIN_CLZ 1
#ifdef __SIZEOF_INT128__
#define SOFTFLOAT_INTRINSIC_INT128 1
#endif
#include "opts-GCC.h"
