// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-present The Bitcoin Core developers
// Span-based adaptation of Bitcoin Core's serialization architecture.
// https://github.com/bitcoin/bitcoin/blob/master/src/serialize.h
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
#ifndef PLAN10_SPAN_SERIALIZE_H
#define PLAN10_SPAN_SERIALIZE_H

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace ser {

// Cursors are dynamic-extent spans. Successful operations consume their prefix.
// On failure, public operations preserve the cursor, but may modify output
// bytes or decoded fields. Discard a failed object/frame; do not transmit it.
template<class B>
concept Byte = std::is_same_v<B, std::uint8_t> || std::is_same_v<B, std::byte>;

template<class T>
concept Integer = std::is_integral_v<T> && !std::is_same_v<T, bool> &&
    (sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 || sizeof(T) == 8);

template<class T>
concept Length = Integer<T> && std::is_unsigned_v<T>;

struct SizeComputer { std::size_t size = 0; };

template<Byte B>
bool WriteRaw(std::span<B>& out, const void* data, std::size_t count)
{
    if (count > out.size()) return false;
    if (count) std::memmove(out.data(), data, count);
    out = out.subspan(count);
    return true;
}

inline bool WriteRaw(SizeComputer& out, const void*, std::size_t count)
{
    if (count > std::numeric_limits<std::size_t>::max() - out.size) return false;
    out.size += count;
    return true;
}

template<Byte B>
bool ReadRaw(std::span<const B>& in, void* data, std::size_t count)
{
    if (count > in.size()) return false;
    if (count) std::memmove(data, in.data(), count);
    in = in.subspan(count);
    return true;
}

// Explicit byte order; no unaligned load, host-endian assumption, or compat header.
template<bool BigEndian = false, class Out, Integer T>
bool WriteInteger(Out& out, T value)
{
    using U = std::make_unsigned_t<T>;
    U bits = static_cast<U>(value);
    std::uint8_t bytes[sizeof(T)]{};
    for (std::size_t i = 0; i < sizeof(T); ++i)
        bytes[BigEndian ? sizeof(T) - 1 - i : i] = static_cast<std::uint8_t>(bits >> (i * 8));
    return WriteRaw(out, bytes, sizeof(bytes));
}

template<bool BigEndian = false, Byte B, Integer T>
bool ReadInteger(std::span<const B>& in, T& value)
{
    if (in.size() < sizeof(T)) return false;
    std::uint64_t bits = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i)
        bits |= std::uint64_t(static_cast<std::uint8_t>(in[BigEndian ? sizeof(T) - 1 - i : i])) << (i * 8);
    value = static_cast<T>(bits); // C++20 integral conversion, modulo 2^N.
    in = in.subspan(sizeof(T));
    return true;
}

template<Length L, class Out>
bool WriteLength(Out& out, std::size_t count)
{
    if (count > std::numeric_limits<L>::max()) return false;
    return WriteInteger(out, static_cast<L>(count));
}

template<Length L, Byte B>
bool ReadLength(std::span<const B>& in, std::size_t& count)
{
    L n{};
    if (!ReadInteger(in, n) || n > std::numeric_limits<std::size_t>::max()) return false;
    count = static_cast<std::size_t>(n);
    return true;
}

// Codec customization point. User-defined types may supply Serialize/Unserialize
// through SERIALIZE_METHODS, or specialize Codec<T>.
template<class T> struct Codec {
    template<class Out>
    static bool Write(Out& out, const T& value) { return value.Serialize(out); }
    template<class In>
    static bool Read(In& in, T& value) { return value.Unserialize(in); }
};

template<Integer T> struct Codec<T> {
    template<class Out>
    static bool Write(Out& out, T value) { return WriteInteger(out, value); }
    template<class In>
    static bool Read(In& in, T& value) { return ReadInteger(in, value); }
};

template<> struct Codec<bool> {
    template<class Out>
    static bool Write(Out& out, bool value) { return WriteInteger(out, std::uint8_t(value)); }
    template<class In>
    static bool Read(In& in, bool& value) {
        std::uint8_t n{};
        if (!ReadInteger(in, n) || n > 1) return false;
        value = n != 0;
        return true;
    }
};

template<> struct Codec<std::byte> {
    template<class Out>
    static bool Write(Out& out, std::byte value) { return WriteInteger(out, static_cast<std::uint8_t>(value)); }
    template<class In>
    static bool Read(In& in, std::byte& value) {
        std::uint8_t n{};
        if (!ReadInteger(in, n)) return false;
        value = static_cast<std::byte>(n);
        return true;
    }
};

template<class T> requires std::is_enum_v<T> && (!std::is_same_v<T, std::byte>)
struct Codec<T> {
    using U = std::underlying_type_t<T>;
    template<class Out>
    static bool Write(Out& out, T value) { return WriteInteger(out, static_cast<U>(value)); }
    template<class In>
    static bool Read(In& in, T& value) {
        U n{};
        if (!ReadInteger(in, n)) return false;
        value = static_cast<T>(n); // Protocol-specific enum validation belongs to caller.
        return true;
    }
};

template<class Out, class T>
bool Serialize(Out& out, const T& value)
{
    auto cursor = out;
    if (!Codec<T>::Write(cursor, value)) return false;
    out = cursor;
    return true;
}

template<Byte B, class T>
bool Unserialize(std::span<const B>& in, T&& value)
{
    auto cursor = in;
    if (!Codec<std::remove_cvref_t<T>>::Read(cursor, value)) return false;
    in = cursor;
    return true;
}

template<class Out, class... Args>
bool SerializeMany(Out& out, const Args&... args)
{
    auto cursor = out;
    if (!(Serialize(cursor, args) && ...)) return false;
    out = cursor;
    return true;
}

template<Byte B, class... Args>
bool UnserializeMany(std::span<const B>& in, Args&&... args)
{
    auto cursor = in;
    if (!(Unserialize(cursor, std::forward<Args>(args)) && ...)) return false;
    in = cursor;
    return true;
}

template<class T>
bool GetSerializeSize(const T& value, std::size_t& size)
{
    SizeComputer counter;
    if (!Serialize(counter, value)) return false;
    size = counter.size;
    return true;
}

// Bitcoin-style actions: same field declaration, statically selected direction.
struct ActionSerialize {
    bool ok = true;
    static constexpr bool ForRead() { return false; }
    template<class Out, class... Args>
    bool SerReadWriteMany(Out& out, const Args&... args) {
        return ok = ok && SerializeMany(out, args...);
    }
};

struct ActionUnserialize {
    bool ok = true;
    static constexpr bool ForRead() { return true; }
    template<class In, class... Args>
    bool SerReadWriteMany(In& in, Args&&... args) {
        return ok = ok && UnserializeMany(in, std::forward<Args>(args)...);
    }
};

// Field-specific formatter wrapper. Holds a reference, never owns the field.
template<class Formatter, class T> struct Wrapper {
    T& object;
    template<class Out>
    bool Serialize(Out& out) const { return Formatter::Ser(out, object); }
    template<class In>
    bool Unserialize(In& in) { return Formatter::Unser(in, object); }
};

template<class Formatter, class T>
auto Using(T& value) { return Wrapper<Formatter, T>{value}; }

template<bool BigEndian> struct IntegerFormatter {
    template<class Out, Integer T>
    static bool Ser(Out& out, T value) { return WriteInteger<BigEndian>(out, value); }
    template<class In, Integer T>
    static bool Unser(In& in, T& value) { return ReadInteger<BigEndian>(in, value); }
};
using LittleEndian = IntegerFormatter<false>;
using BigEndian = IntegerFormatter<true>;

// Length-prefixed string. The view variant borrows the input storage.
template<Length L, std::size_t Max = std::numeric_limits<L>::max()>
struct StringFormatter {
    template<class Out>
    static bool Ser(Out& out, std::string_view value) {
        return value.size() <= Max && WriteLength<L>(out, value.size()) &&
               WriteRaw(out, value.data(), value.size());
    }
    template<Byte B>
    static bool Unser(std::span<const B>& in, std::string_view& value) {
        std::size_t n{};
        if (!ReadLength<L>(in, n) || n > Max || n > in.size()) return false;
        value = n ? std::string_view(reinterpret_cast<const char*>(in.data()), n) : std::string_view{};
        in = in.subspan(n);
        return true;
    }
    template<Byte B>
    static bool Unser(std::span<const B>& in, std::string& value) {
        std::string_view view;
        if (!Unser(in, view) || view.size() > value.max_size()) return false;
        if (view.empty()) value.clear();
        else value.assign(view.data(), view.size());
        return true;
    }
};
using String16 = StringFormatter<std::uint16_t>;

// 9P defaults: string length is u16, not Bitcoin CompactSize.
template<> struct Codec<std::string> {
    template<class Out>
    static bool Write(Out& out, const std::string& value) { return String16::Ser(out, value); }
    template<class In>
    static bool Read(In& in, std::string& value) { return String16::Unser(in, value); }
};
template<> struct Codec<std::string_view> {
    template<class Out>
    static bool Write(Out& out, std::string_view value) { return String16::Ser(out, value); }
    template<class In>
    static bool Read(In& in, std::string_view& value) { return String16::Unser(in, value); }
};

// Fixed array, no prefix. Elements are encoded individually (no padding).
template<class T, std::size_t N> struct Codec<std::array<T, N>> {
    template<class Out>
    static bool Write(Out& out, const std::array<T, N>& value) {
        for (const auto& element : value) if (!Serialize(out, element)) return false;
        return true;
    }
    template<class In>
    static bool Read(In& in, std::array<T, N>& value) {
        for (auto& element : value) if (!Unserialize(in, element)) return false;
        return true;
    }
};

// Explicit array count prefix. MaxCount is mandatory to bound untrusted input.
// Decode appends only successfully decoded elements; no count-sized preallocation.
template<Length L, std::size_t MaxCount> struct ArrayFormatter {
    template<class Out, class T> requires (!std::is_same_v<T, bool>)
    static bool Ser(Out& out, const std::vector<T>& value) {
        if (value.size() > MaxCount || !WriteLength<L>(out, value.size())) return false;
        for (const auto& element : value) if (!Serialize(out, element)) return false;
        return true;
    }
    template<class In, class T> requires (!std::is_same_v<T, bool>)
    static bool Unser(In& in, std::vector<T>& value) {
        std::size_t count{};
        if (!ReadLength<L>(in, count) || count > MaxCount || count > value.max_size()) return false;
        std::vector<T> tmp;
        for (std::size_t i = 0; i < count; ++i) {
            T element{};
            if (!Unserialize(in, element)) return false;
            tmp.push_back(std::move(element));
        }
        value = std::move(tmp);
        return true;
    }
};

// Bytes: byte-count prefix, contiguous copy or borrowed view. No field tags.
template<Length L, std::size_t Max = std::numeric_limits<L>::max()>
struct BytesFormatter {
    template<class Out, class Range> requires Byte<typename Range::value_type>
    static bool Ser(Out& out, const Range& value) {
        return value.size() <= Max && WriteLength<L>(out, value.size()) &&
               WriteRaw(out, value.data(), value.size());
    }
    template<Byte B, Byte D> requires std::is_same_v<B, D>
    static bool Unser(std::span<const B>& in, std::span<const D>& value) {
        std::size_t n{};
        if (!ReadLength<L>(in, n) || n > Max || n > in.size()) return false;
        value = n ? in.first(n) : std::span<const D>{};
        in = in.subspan(n);
        return true;
    }
    template<Byte B, Byte D>
    static bool Unser(std::span<const B>& in, std::vector<D>& value) {
        std::span<const B> view;
        if (!Unser(in, view) || view.size() > value.max_size()) return false;
        value.resize(view.size());
        if (!view.empty()) std::memmove(value.data(), view.data(), view.size());
        return true;
    }
};
using Bytes16 = BytesFormatter<std::uint16_t>;
using Bytes32 = BytesFormatter<std::uint32_t>;

// As in Bitcoin Core, explicit base-class serialization preserves constness.
template<class Base, class Derived>
decltype(auto) AsBase(Derived& value)
{
    using B = std::conditional_t<std::is_const_v<Derived>, const Base, Base>;
    static_assert(std::is_base_of_v<Base, std::remove_const_t<Derived>>);
    return static_cast<B&>(value);
}

} // namespace ser

// Bitcoin-style syntax: READWRITE(...); not return READWRITE(...).
// SerializationOps is void; the action records failures and stops processing.
#define READWRITE(...) do { if (!ser_action.SerReadWriteMany(s, __VA_ARGS__)) return; } while (false)
#define SER_FAIL() do { ser_action.ok = false; return; } while (false)

#define FORMATTER_METHODS(cls, obj) \
    template<class Cursor> \
    static bool Ser(Cursor& out, const cls& obj) { \
        auto s = out; ::ser::ActionSerialize action; \
        SerializationOps(obj, s, action); \
        if (!action.ok) return false; \
        out = s; return true; \
    } \
    template<class Cursor> \
    static bool Unser(Cursor& in, cls& obj) { \
        auto s = in; ::ser::ActionUnserialize action; \
        SerializationOps(obj, s, action); \
        if (!action.ok) return false; \
        in = s; return true; \
    } \
    template<class Cursor, class Type, class Operation> \
    static void SerializationOps(Type& obj, Cursor& s, Operation& ser_action)

#define BASE_SERIALIZE_METHODS(cls) \
    template<class Cursor> bool Serialize(Cursor& s) const { \
        static_assert(std::is_same_v<const cls&, decltype(*this)>); \
        return Ser(s, *this); \
    } \
    template<class Cursor> bool Unserialize(Cursor& s) { \
        static_assert(std::is_same_v<cls&, decltype(*this)>); \
        return Unser(s, *this); \
    }

#define SERIALIZE_METHODS(cls, obj) \
    BASE_SERIALIZE_METHODS(cls) \
    FORMATTER_METHODS(cls, obj)

#endif // PLAN10_SPAN_SERIALIZE_H
