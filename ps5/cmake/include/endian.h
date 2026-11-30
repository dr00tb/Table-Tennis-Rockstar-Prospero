// <endian.h> for the PS5 build. The console's SDK has <sys/endian.h> only,
// and clang ships an <endian.h> of its own from version 22 on: use that when
// it is there, so older compilers (19 to 21) build the same code.
#ifndef TT_PS5_ENDIAN_H
#define TT_PS5_ENDIAN_H
#if __has_include_next(<endian.h>)
#include_next <endian.h>
#else
#include <sys/endian.h>
#ifndef __LITTLE_ENDIAN
#define __LITTLE_ENDIAN __ORDER_LITTLE_ENDIAN__
#endif
#ifndef __BIG_ENDIAN
#define __BIG_ENDIAN __ORDER_BIG_ENDIAN__
#endif
#ifndef __BYTE_ORDER
#define __BYTE_ORDER __BYTE_ORDER__
#endif
#endif
#endif
