/* Native Linux build: the MSVC intrinsics the game uses, on gcc / clang
 * builtins. The _Interlocked* ones work at the width of what they point at
 * (the game's own volatile long counters: 64-bit here, 32-bit on Windows,
 * used consistently either way). */
#ifndef CONKER_POSIX_INTRIN_H
#define CONKER_POSIX_INTRIN_H
#include <x86intrin.h>
#include "compat_msvc.h"

#define _InterlockedExchange(p, v)  __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define _InterlockedIncrement(p)    __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)
#define _InterlockedDecrement(p)    __atomic_sub_fetch((p), 1, __ATOMIC_SEQ_CST)
#define _InterlockedExchangeAdd(p, v) __atomic_fetch_add((p), (v), __ATOMIC_SEQ_CST)
#define _InterlockedAnd(p, v)       __atomic_fetch_and((p), (v), __ATOMIC_SEQ_CST)
#define _InterlockedOr(p, v)        __atomic_fetch_or((p), (v), __ATOMIC_SEQ_CST)
/* _cx_old: the pointed-at type without its volatile (a cast's result is
 * unqualified), so the builtin's "expected" pointer is a plain one. */
#define _InterlockedCompareExchange(p, xchg, cmp) __extension__ ({ \
    __auto_type _cx_old = (__typeof__(*(p)))(cmp); \
    __atomic_compare_exchange_n((p), &_cx_old, (xchg), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); \
    _cx_old; })
#define _ReadWriteBarrier()         __atomic_signal_fence(__ATOMIC_SEQ_CST)
#define _WriteBarrier()             __atomic_signal_fence(__ATOMIC_RELEASE)
#define _ReadBarrier()              __atomic_signal_fence(__ATOMIC_ACQUIRE)
#define __debugbreak()              __builtin_trap()
#endif
