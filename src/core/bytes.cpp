#include "core/bytes.h"

#include <algorithm>

namespace throng {

// Pairs (zeros, others), then the others, up to the length that the reader knows.
void ByteWriter::sparse(std::span<const std::uint16_t> values) {
    for (std::size_t i = 0; i < values.size();) {
        std::size_t begin = i;
        while (begin < values.size() && values[begin] == 0) ++begin;
        std::size_t end = begin;
        while (end < values.size() && end - begin < 0xFFFF && values[end] != 0) ++end;
        put(static_cast<std::uint32_t>(begin - i));
        put(static_cast<std::uint16_t>(end - begin));
        for (std::size_t k = begin; k < end; ++k) put(values[k]);
        i = end;
    }
}

void ByteReader::sparse(std::span<std::uint16_t> values) {
    for (std::size_t i = 0; i < values.size();) {
        const std::size_t zeros = get<std::uint32_t>(), others = get<std::uint16_t>();
        if (zeros + others == 0 || zeros + others > values.size() - i) throw std::runtime_error("the save is damaged");
        std::fill_n(values.begin() + static_cast<std::ptrdiff_t>(i), zeros, std::uint16_t{0});
        i += zeros;
        for (std::size_t k = 0; k < others; ++k) values[i++] = get<std::uint16_t>();
    }
}

std::uint64_t checksum(std::span<const std::uint8_t> bytes) {
    std::uint64_t h = 14695981039346656037ull ^ bytes.size();
    const auto mix = [&](std::uint64_t word) {
        h = (h ^ word) * 1099511628211ull;
        h ^= h >> 32;
    };
    std::size_t at = 0;
    for (std::uint64_t word; at + sizeof(word) <= bytes.size(); at += sizeof(word)) {
        std::memcpy(&word, &bytes[at], sizeof(word));
        mix(word);
    }
    for (; at < bytes.size(); ++at) mix(bytes[at]);
    return h;
}

} // namespace throng
