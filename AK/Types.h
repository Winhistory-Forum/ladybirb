/*
 * Copyright (c) 2018-2020, Andreas Kling <andreas@ladybird.org>
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Platform.h>

using u64 = __UINT64_TYPE__;
using u32 = __UINT32_TYPE__;
using u16 = __UINT16_TYPE__;
using u8 = __UINT8_TYPE__;
using i64 = __INT64_TYPE__;
using i32 = __INT32_TYPE__;
using i16 = __INT16_TYPE__;
using i8 = __INT8_TYPE__;

// 16-bit floating point (IEEE 754 binary16).
//
// GCC only supports _Float16 on i386 when SSE2 is enabled (the type's ABI uses XMM registers).
// Windows 95 never sets CR4.OSFXSR, so any SSE instruction faults with #UD regardless of the CPU;
// builds for it must use -mno-sse -mno-sse2. On such targets we fall back to a small software
// binary16 type that stores the raw 16 bits and converts to/from double (round to nearest even).
#if defined(__FLT16_MANT_DIG__) && (!defined(__i386__) || defined(__SSE2__))
using f16 = _Float16;
static_assert(__FLT16_MANT_DIG__ == 11 && __FLT16_MAX_EXP__ == 16);
#else
#    define AK_SOFTWARE_FLOAT16 1
class f16 {
public:
    constexpr f16() = default;
    constexpr explicit f16(float value)
        : m_bits(round_to_bits(static_cast<double>(value)))
    {
    }
    constexpr explicit f16(double value)
        : m_bits(round_to_bits(value))
    {
    }

    static constexpr f16 from_bits(u16 bits)
    {
        f16 value;
        value.m_bits = bits;
        return value;
    }

    constexpr u16 bits() const { return m_bits; }

    constexpr double to_double() const
    {
        u16 const raw = m_bits;
        u64 const sign = (raw & 0x8000u) ? (1ull << 63) : 0ull;
        u32 const exponent = (raw >> 10) & 0x1Fu;
        u32 mantissa = raw & 0x3FFu;

        u64 result = 0;
        if (exponent == 0) {
            if (mantissa == 0) {
                // +/-0
                result = sign;
            } else {
                // Subnormal: value = mantissa * 2^-24. Normalize to a binary64 normal.
                int e = -14;
                while ((mantissa & 0x400u) == 0) {
                    mantissa <<= 1;
                    --e;
                }
                mantissa &= 0x3FFu;
                result = sign | (static_cast<u64>(e + 1023) << 52) | (static_cast<u64>(mantissa) << 42);
            }
        } else if (exponent == 31) {
            // Infinity or quiet NaN (any NaN payload collapses into the canonical quiet NaN).
            result = sign | (0x7FFull << 52) | (mantissa != 0 ? (1ull << 51) : 0ull);
        } else {
            result = sign | (static_cast<u64>(exponent - 15 + 1023) << 52) | (static_cast<u64>(mantissa) << 42);
        }
        return __builtin_bit_cast(double, result);
    }

    constexpr float to_float() const { return static_cast<float>(to_double()); }

    constexpr explicit operator double() const { return to_double(); }
    constexpr explicit operator float() const { return to_float(); }

private:
    // Convert a binary64 value to the nearest binary16 value (ties to even), as ECMAScript requires.
    static constexpr u16 round_to_bits(double value)
    {
        u64 const raw = __builtin_bit_cast(u64, value);
        u16 const sign = (raw >> 63) ? 0x8000u : 0u;
        u32 const exponent = static_cast<u32>((raw >> 52) & 0x7FFu);
        u64 const fraction = raw & ((1ull << 52) - 1);

        if (exponent == 0x7FFu) // Infinity or NaN
            return static_cast<u16>(sign | 0x7C00u | (fraction != 0 ? 0x200u : 0u));
        if (exponent == 0) // +/-0, or a binary64 subnormal: far below the smallest binary16 value
            return sign;

        int e = static_cast<int>(exponent) - 1023;
        if (e > 15)
            return static_cast<u16>(sign | 0x7C00u);

        // The binary64 significand (implicit leading one included) is value = significand * 2^(e - 52).
        u64 const significand = fraction | (1ull << 52);

        // Normal results keep 11 significand bits, i.e. units of 2^(e - 10): shift right by 42.
        // Subnormal results (e < -14) are in units of 2^-24: shift right by 28 - e.
        int const shift = e >= -14 ? 42 : 28 - e;
        if (shift >= 54) // Strictly below half of the smallest subnormal: rounds to zero.
            return sign;

        u64 const half = 1ull << (shift - 1);
        u64 const remainder = significand & ((1ull << shift) - 1);
        u64 q = significand >> shift;
        if (remainder > half || (remainder == half && (q & 1) != 0))
            ++q;

        if (e >= -14) {
            if (q == 2048) { // Rounding carried into the next binade.
                q = 1024;
                ++e;
            }
            if (e > 15)
                return static_cast<u16>(sign | 0x7C00u);
            return static_cast<u16>(sign | (static_cast<u16>(e + 15) << 10) | static_cast<u16>(q & 0x3FFu));
        }
        if (q >= 1024) // Rounded up to the smallest normal value.
            return static_cast<u16>(sign | 0x0400u);
        return static_cast<u16>(sign | static_cast<u16>(q));
    }

    u16 m_bits { 0 };
};
#endif

using f32 = float;
static_assert(__FLT_MANT_DIG__ == 24 && __FLT_MAX_EXP__ == 128);

using f64 = double;
static_assert(__DBL_MANT_DIG__ == 53 && __DBL_MAX_EXP__ == 1024);

#if __LDBL_MANT_DIG__ == 64 && __LDBL_MAX_EXP__ == 16384
#    define AK_HAS_FLOAT_80 1
using f80 = long double;
#elif __LDBL_MANT_DIG__ == 113 && __LDBL_MAX_EXP__ == 16384
#    define AK_HAS_FLOAT_128 1
using f128 = long double;
#endif

namespace AK::Detail {

// MakeSigned<> is here instead of in StdLibExtras.h because it's used in the definition of size_t and ssize_t
// and Types.h must not include StdLibExtras.h to avoid circular dependencies.
template<typename T>
struct __MakeSigned {
    using Type = void;
};
template<>
struct __MakeSigned<signed char> {
    using Type = signed char;
};
template<>
struct __MakeSigned<short> {
    using Type = short;
};
template<>
struct __MakeSigned<int> {
    using Type = int;
};
template<>
struct __MakeSigned<long> {
    using Type = long;
};
template<>
struct __MakeSigned<long long> {
    using Type = long long;
};
template<>
struct __MakeSigned<unsigned char> {
    using Type = char;
};
template<>
struct __MakeSigned<unsigned short> {
    using Type = short;
};
template<>
struct __MakeSigned<unsigned int> {
    using Type = int;
};
template<>
struct __MakeSigned<unsigned long> {
    using Type = long;
};
template<>
struct __MakeSigned<unsigned long long> {
    using Type = long long;
};
template<>
struct __MakeSigned<char> {
    using Type = char;
};

template<typename T>
using MakeSigned = typename __MakeSigned<T>::Type;

// Conditional<> is here instead of in StdLibExtras.h because it's used in the definition of FlatPtr
// and Types.h must not include StdLibExtras.h to avoid circular dependencies.
template<bool condition, class TrueType, class FalseType>
struct __Conditional {
    using Type = TrueType;
};

template<class TrueType, class FalseType>
struct __Conditional<false, TrueType, FalseType> {
    using Type = FalseType;
};

template<bool condition, class TrueType, class FalseType>
using Conditional = typename __Conditional<condition, TrueType, FalseType>::Type;

}

#ifdef AK_OS_SERENITY

using size_t = __SIZE_TYPE__;
using ssize_t = AK::Detail::MakeSigned<size_t>;

using ptrdiff_t = __PTRDIFF_TYPE__;

using intptr_t = __INTPTR_TYPE__;
using uintptr_t = __UINTPTR_TYPE__;

using uint8_t = u8;
using uint16_t = u16;
using uint32_t = u32;
using uint64_t = u64;

using int8_t = i8;
using int16_t = i16;
using int32_t = i32;
using int64_t = i64;

using pid_t = int;

#else
#    include <stddef.h>
#    include <stdint.h>
#    include <sys/types.h>

#    if defined(AK_OS_WINDOWS)
using ssize_t = AK::Detail::MakeSigned<size_t>;
using mode_t = unsigned short;
using pid_t = int;
#    endif
#endif

using FlatPtr = AK::Detail::Conditional<sizeof(void*) == 8, u64, u32>;

constexpr u64 KiB = 1024;
constexpr u64 MiB = KiB * KiB;
constexpr u64 GiB = KiB * KiB * KiB;
constexpr u64 TiB = KiB * KiB * KiB * KiB;
constexpr u64 PiB = KiB * KiB * KiB * KiB * KiB;
constexpr u64 EiB = KiB * KiB * KiB * KiB * KiB * KiB;

namespace AK_REPLACED_STD_NAMESPACE { // NOLINT(cert-dcl58-cpp) nullptr_t must be in ::std:: for some analysis tools

using nullptr_t = decltype(nullptr);

}

namespace AK {

using nullptr_t = AK_REPLACED_STD_NAMESPACE::nullptr_t;

static constexpr FlatPtr explode_byte(u8 b)
{
    FlatPtr value = b;
    if constexpr (sizeof(FlatPtr) == 4)
        return value << 24 | value << 16 | value << 8 | value;
    else if constexpr (sizeof(FlatPtr) == 8)
        return value << 56 | value << 48 | value << 40 | value << 32 | value << 24 | value << 16 | value << 8 | value;
}

static_assert(explode_byte(0xff) == static_cast<FlatPtr>(0xffffffffffffffffull));
static_assert(explode_byte(0x80) == static_cast<FlatPtr>(0x8080808080808080ull));
static_assert(explode_byte(0x7f) == static_cast<FlatPtr>(0x7f7f7f7f7f7f7f7full));
static_assert(explode_byte(0) == 0);

constexpr size_t align_up_to(size_t const value, size_t const alignment)
{
    return (value + (alignment - 1)) & ~(alignment - 1);
}

constexpr size_t align_down_to(size_t const value, size_t const alignment)
{
    return value & ~(alignment - 1);
}

enum class [[nodiscard]] TriState : u8 {
    False,
    True,
    Unknown
};

enum MemoryOrder {
    memory_order_relaxed = __ATOMIC_RELAXED,
    memory_order_consume = __ATOMIC_CONSUME,
    memory_order_acquire = __ATOMIC_ACQUIRE,
    memory_order_release = __ATOMIC_RELEASE,
    memory_order_acq_rel = __ATOMIC_ACQ_REL,
    memory_order_seq_cst = __ATOMIC_SEQ_CST
};

#ifdef AK_OS_WINDOWS
inline void* to_handle(int fd)
{
    return reinterpret_cast<void*>(static_cast<intptr_t>(fd));
}
inline int to_fd(void* handle)
{
    return reinterpret_cast<intptr_t>(handle);
}
#endif

}

#if USING_AK_GLOBALLY
using AK::align_down_to;
using AK::align_up_to;
using AK::explode_byte;
using AK::MemoryOrder;
using AK::nullptr_t;
using AK::TriState;
#    ifdef AK_OS_WINDOWS
using AK::to_fd;
using AK::to_handle;
#    endif
#endif
