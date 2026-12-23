#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

// The bytes of a save (track C2, sim/village/world.h): values one after the other, without names or padding. Whoever reads asks
// for the same types in the same order. Only for the same program: no conversion between versions or byte orders.

namespace throng {

class ByteWriter {
public:
    template <typename T>
    void put(const T& value) {
        static_assert(std::is_arithmetic_v<T> || std::is_enum_v<T>, "structures go field by field: their padding is not defined");
        std::memcpy(room(sizeof(T)), &value, sizeof(T));
    }
    template <typename... T>
    void all(const T&... values) {
        (put(values), ...);
    }
    template <typename T>
    void list(std::span<const T> values) {
        static_assert(std::is_arithmetic_v<T> || std::is_enum_v<T>);
        put(static_cast<std::uint32_t>(values.size()));
        const std::size_t size = values.size() * sizeof(T);
        if (size > 0) std::memcpy(room(size), values.data(), size);
    }
    template <typename T>
    void list(const std::vector<T>& values) {
        list(std::span<const T>(values));
    }
    // A list that is mostly zeros: runs of zeros are only counted.
    void sparse(std::span<const std::uint16_t> values);

    std::size_t size() const { return size_; }
    // What was written; nothing is left here.
    std::vector<std::uint8_t> take() {
        bytes_.resize(size_);
        size_ = 0;
        return std::move(bytes_);
    }

    std::size_t mapBytes = 0; // part of them about the map (flow fields, crowd), counted by those who write it

private:
    std::uint8_t* room(std::size_t size) {
        if (size > bytes_.size() - size_) bytes_.resize(std::max(size_ + size, bytes_.size() * 2));
        size_ += size;
        return bytes_.data() + (size_ - size);
    }
    std::vector<std::uint8_t> bytes_; // the first size_ are written
    std::size_t size_ = 0;
};

// Throws std::runtime_error past the end.
class ByteReader {
public:
    explicit ByteReader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

    template <typename T>
    T get() {
        static_assert(std::is_arithmetic_v<T> || std::is_enum_v<T>);
        T value;
        std::memcpy(&value, take(sizeof(T)), sizeof(T));
        return value;
    }
    template <typename... T>
    void all(T&... values) {
        ((values = get<T>()), ...);
    }
    template <typename T>
    void list(std::vector<T>& values) {
        const std::size_t count = get<std::uint32_t>();
        const std::uint8_t* from = take(count * sizeof(T));
        values.resize(count);
        if (count > 0) std::memcpy(values.data(), from, count * sizeof(T));
    }
    void sparse(std::span<std::uint16_t> values);
    std::size_t left() const { return bytes_.size() - at_; }

private:
    const std::uint8_t* take(std::size_t size) {
        if (size > left()) throw std::runtime_error("the save is cut");
        at_ += size;
        return bytes_.data() + (at_ - size);
    }
    std::span<const std::uint8_t> bytes_;
    std::size_t at_ = 0;
};

// Eight bytes at a time. Finds accidents, not attacks.
std::uint64_t checksum(std::span<const std::uint8_t> bytes);

} // namespace throng
