/* types.h - Basic type definitions */
#ifndef TYPES_H
#define TYPES_H

typedef unsigned int   uint32_t;
typedef unsigned short uint16_t;
typedef unsigned char  uint8_t;
typedef int            int32_t;
typedef short          int16_t;
typedef char           int8_t;

typedef uint32_t size_t;
typedef int      bool;

#define NULL  ((void*)0)
#define TRUE  1
#define FALSE 0

/* Return codes used by every kernel function */
#define OK    0
#define ERR   (-1)

/* Variable arguments (we cannot include <stdarg.h> because of -nostdinc) */
typedef __builtin_va_list va_list;
#define va_start(ap, last)  __builtin_va_start(ap, last)
#define va_arg(ap, type)    __builtin_va_arg(ap, type)
#define va_end(ap)          __builtin_va_end(ap)

#endif
