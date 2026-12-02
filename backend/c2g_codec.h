#ifndef C2G_CODEC_H
#define C2G_CODEC_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

namespace C2GCodec {

namespace detail {

constexpr uint32_t blockSize = 64 * 1024;
constexpr uint32_t maxMatchLength = 258;
constexpr uint32_t ransLowerBound = 1U << 23;
constexpr unsigned int ransScaleBits = 12;
constexpr uint32_t ransScale = 1U << ransScaleBits;
constexpr size_t maxFilenameSize = 1024;
constexpr size_t maxMatchCandidates = 64;

struct Match {
    uint16_t length = 0;
    uint16_t distance = 0;
};

struct Model {
    std::array<uint16_t, 257> frequencies = {};
    std::array<uint16_t, 257> cumulative = {};
    std::array<uint16_t, ransScale> symbolsBySlot = {};
    uint16_t symbolCount = 0;
};

inline void appendU16(std::string& output, uint16_t value) {
    output.push_back(static_cast<char>(value & 0xff));
    output.push_back(static_cast<char>((value >> 8) & 0xff));
}

inline void appendU32(std::string& output, uint32_t value) {
    for (unsigned int shift = 0; shift < 32; shift += 8) {
        output.push_back(static_cast<char>((value >> shift) & 0xff));
    }
}

inline void appendU64(std::string& output, uint64_t value) {
    for (unsigned int shift = 0; shift < 64; shift += 8) {
        output.push_back(static_cast<char>((value >> shift) & 0xff));
    }
}

inline bool readU16(const std::string& input, size_t& position,
                    uint16_t& value) {
    if (position > input.size() || input.size() - position < 2) return false;
    value =
        static_cast<uint16_t>(
            static_cast<unsigned char>(input[position])
        ) |
        static_cast<uint16_t>(
            static_cast<unsigned char>(input[position + 1]) << 8
        );
    position += 2;
    return true;
}

inline bool readU32(const std::string& input, size_t& position,
                    uint32_t& value) {
    if (position > input.size() || input.size() - position < 4) return false;
    value = 0;
    for (unsigned int shift = 0; shift < 32; shift += 8) {
        value |= static_cast<uint32_t>(
            static_cast<unsigned char>(input[position++])
        ) << shift;
    }
    return true;
}

inline bool readU64(const std::string& input, size_t& position,
                    uint64_t& value) {
    if (position > input.size() || input.size() - position < 8) return false;
    value = 0;
    for (unsigned int shift = 0; shift < 64; shift += 8) {
        value |= static_cast<uint64_t>(
            static_cast<unsigned char>(input[position++])
        ) << shift;
    }
    return true;
}

inline void writeVarint(std::string& output, uint32_t value) {
    while (value >= 0x80) {
        output.push_back(static_cast<char>((value & 0x7f) | 0x80));
        value >>= 7;
    }
    output.push_back(static_cast<char>(value));
}

inline bool readVarint(const std::string& input, size_t& position,
                       size_t end, uint32_t& value) {
    value = 0;
    for (unsigned int i = 0; i < 5; ++i) {
        if (position >= end) return false;
        const unsigned char byte =
            static_cast<unsigned char>(input[position++]);
        if (i == 4 && (byte & 0xf0) != 0) return false;
        value |= static_cast<uint32_t>(byte & 0x7f) << (7 * i);
        if ((byte & 0x80) == 0) return true;
    }
    return false;
}

inline unsigned int varintSize(uint32_t value) {
    unsigned int size = 1;
    while (value >= 0x80) {
        value >>= 7;
        ++size;
    }
    return size;
}

inline uint32_t checksum(const std::string& data, size_t start, size_t length) {
    uint32_t value = 0xffffffffU;
    for (size_t i = 0; i < length; ++i) {
        value ^= static_cast<unsigned char>(data[start + i]);
        for (unsigned int bit = 0; bit < 8; ++bit) {
            value = (value >> 1) ^
                (0xedb88320U & (0U - (value & 1U)));
        }
    }
    return ~value;
}

inline uint32_t hashAt(const std::string& data, size_t position) {
    uint32_t hash = static_cast<unsigned char>(data[position]);
    hash = (hash * 251U) ^
        static_cast<unsigned char>(data[position + 1]);
    hash = (hash * 251U) ^
        static_cast<unsigned char>(data[position + 2]);
    return hash & 0xffffU;
}

inline std::vector<Match> findMatches(const std::string& block) {
    std::vector<Match> matches(block.size());
    if (block.size() < 3) return matches;

    std::array<int32_t, 65536> heads;
    heads.fill(-1);
    std::vector<int32_t> previous(block.size(), -1);

    for (size_t position = 0; position + 2 < block.size(); ++position) {
        const uint32_t hash = hashAt(block, position);
        int32_t candidate = heads[hash];
        uint32_t bestLength = 0;
        uint32_t bestDistance = 0;
        size_t examined = 0;
        const size_t maxLength = std::min<size_t>(
            maxMatchLength, block.size() - position
        );

        while (candidate >= 0 && examined < maxMatchCandidates) {
            const size_t candidatePosition =
                static_cast<size_t>(candidate);
            const size_t distance = position - candidatePosition;
            if (distance > 65535) break;
            ++examined;

            if (std::memcmp(
                    block.data() + candidatePosition,
                    block.data() + position,
                    3
                ) != 0) {
                candidate = previous[candidatePosition];
                continue;
            }

            size_t length = 3;
            while (length < maxLength &&
                   block[candidatePosition + length] ==
                       block[position + length]) {
                ++length;
            }
            if (length > bestLength) {
                bestLength = static_cast<uint32_t>(length);
                bestDistance = static_cast<uint32_t>(distance);
                if (length == maxLength) break;
            }
            candidate = previous[candidatePosition];
        }

        if (bestLength >= 3) {
            matches[position].length =
                static_cast<uint16_t>(bestLength);
            matches[position].distance =
                static_cast<uint16_t>(bestDistance);
        }

        previous[position] = heads[hash];
        heads[hash] = static_cast<int32_t>(position);
    }
    return matches;
}

inline void buildTokens(
    const std::string& block,
    const std::vector<Match>& matches,
    std::vector<uint16_t>& tokens,
    std::string& extras
) {
    std::vector<uint64_t> costs(block.size() + 1, 0);
    std::vector<uint16_t> choices(block.size(), 1);
    for (size_t position = block.size(); position > 0; --position) {
        const size_t index = position - 1;
        costs[index] = 8 + costs[index + 1];
        const Match& match = matches[index];
        if (match.length < 3) continue;

        for (uint32_t length = 3; length <= match.length; ++length) {
            const uint64_t matchCost =
                8ULL * (
                    1 + varintSize(length) + varintSize(match.distance)
                ) +
                costs[index + length];
            if (matchCost < costs[index]) {
                costs[index] = matchCost;
                choices[index] = static_cast<uint16_t>(length);
            }
        }
    }

    tokens.clear();
    extras.clear();
    for (size_t position = 0; position < block.size();) {
        const uint16_t length = choices[position];
        if (length == 1) {
            tokens.push_back(
                static_cast<unsigned char>(block[position])
            );
            ++position;
        } else {
            tokens.push_back(256);
            writeVarint(extras, length);
            writeVarint(extras, matches[position].distance);
            position += length;
        }
    }
}

inline bool buildModel(const std::vector<uint16_t>& tokens, Model& model) {
    if (tokens.empty()) return false;
    std::array<uint64_t, 257> counts = {};
    uint64_t total = 0;
    for (uint16_t symbol : tokens) {
        if (symbol > 256) return false;
        ++counts[symbol];
        ++total;
    }

    std::vector<std::pair<uint64_t, uint16_t>> remainders;
    uint32_t activeCount = 0;
    for (uint16_t symbol = 0; symbol <= 256; ++symbol) {
        if (counts[symbol] != 0) ++activeCount;
    }
    if (activeCount == 0 || activeCount > ransScale) return false;
    const uint32_t distributable = ransScale - activeCount;

    uint32_t assigned = 0;
    for (uint16_t symbol = 0; symbol <= 256; ++symbol) {
        if (counts[symbol] == 0) continue;
        const uint64_t scaled = counts[symbol] * distributable;
        const uint32_t extra = static_cast<uint32_t>(scaled / total);
        model.frequencies[symbol] =
            static_cast<uint16_t>(1 + extra);
        assigned += 1 + extra;
        remainders.push_back({scaled % total, symbol});
    }

    std::sort(
        remainders.begin(),
        remainders.end(),
        [](const auto& left, const auto& right) {
            if (left.first != right.first) return left.first > right.first;
            return left.second < right.second;
        }
    );
    for (uint32_t i = 0; i < ransScale - assigned; ++i) {
        ++model.frequencies[remainders[i].second];
    }

    uint16_t cumulative = 0;
    model.symbolCount = static_cast<uint16_t>(activeCount);
    for (uint16_t symbol = 0; symbol <= 256; ++symbol) {
        model.cumulative[symbol] = cumulative;
        const uint16_t frequency = model.frequencies[symbol];
        for (uint32_t slot = cumulative;
             slot < static_cast<uint32_t>(cumulative) + frequency;
             ++slot) {
            model.symbolsBySlot[slot] = symbol;
        }
        cumulative = static_cast<uint16_t>(cumulative + frequency);
    }
    return cumulative == ransScale;
}

inline bool encodeRans(
    const std::vector<uint16_t>& tokens,
    const Model& model,
    std::string& encoded
) {
    uint32_t state = ransLowerBound;
    std::vector<unsigned char> renormalized;
    renormalized.reserve(tokens.size());

    for (size_t i = tokens.size(); i > 0; --i) {
        const uint16_t symbol = tokens[i - 1];
        const uint32_t frequency = model.frequencies[symbol];
        if (frequency == 0) return false;
        const uint64_t maxState =
            static_cast<uint64_t>(ransLowerBound >> ransScaleBits) *
            256 * frequency;
        while (state >= maxState) {
            renormalized.push_back(static_cast<unsigned char>(state));
            state >>= 8;
        }
        const uint64_t nextState =
            (static_cast<uint64_t>(state / frequency) << ransScaleBits) +
            (state % frequency) +
            model.cumulative[symbol];
        if (nextState > std::numeric_limits<uint32_t>::max()) {
            return false;
        }
        state = static_cast<uint32_t>(nextState);
    }

    encoded.clear();
    appendU32(encoded, state);
    for (auto byte = renormalized.rbegin();
         byte != renormalized.rend();
         ++byte) {
        encoded.push_back(static_cast<char>(*byte));
    }
    return true;
}

inline bool decodeRans(
    const std::string& encoded,
    size_t start,
    size_t length,
    uint32_t tokenCount,
    const Model& model,
    std::vector<uint16_t>& tokens
) {
    if (length < 4 || start > encoded.size() ||
        length > encoded.size() - start) {
        return false;
    }
    size_t statePosition = start;
    uint32_t state = 0;
    if (!readU32(encoded, statePosition, state) ||
        state < ransLowerBound) {
        return false;
    }

    const size_t end = start + length;
    tokens.clear();
    tokens.reserve(tokenCount);
    for (uint32_t i = 0; i < tokenCount; ++i) {
        const uint32_t slot = state & (ransScale - 1);
        const uint16_t symbol = model.symbolsBySlot[slot];
        const uint32_t frequency = model.frequencies[symbol];
        if (frequency == 0) return false;

        tokens.push_back(symbol);
        state =
            frequency * (state >> ransScaleBits) +
            slot - model.cumulative[symbol];
        while (state < ransLowerBound) {
            if (statePosition >= end) return false;
            state = (state << 8) |
                static_cast<unsigned char>(encoded[statePosition++]);
        }
    }
    return statePosition == end && state == ransLowerBound;
}

inline void appendBlockHeader(
    std::string& output,
    uint32_t uncompressedSize,
    unsigned char mode,
    uint32_t tokenCount,
    uint16_t modelCount,
    uint32_t ransSize,
    uint32_t extrasSize,
    uint32_t blockChecksum
) {
    appendU32(output, uncompressedSize);
    output.push_back(static_cast<char>(mode));
    appendU32(output, tokenCount);
    appendU16(output, modelCount);
    appendU32(output, ransSize);
    appendU32(output, extrasSize);
    appendU32(output, blockChecksum);
}

inline bool compressBlock(const std::string& block, std::string& output) {
    const std::vector<Match> matches = findMatches(block);
    std::vector<uint16_t> tokens;
    std::string extras;
    buildTokens(block, matches, tokens, extras);

    Model model;
    std::string rans;
    const bool encoded =
        buildModel(tokens, model) && encodeRans(tokens, model, rans);

    size_t modelBytes = 0;
    if (encoded) {
        modelBytes = static_cast<size_t>(model.symbolCount) * 4;
    }
    const size_t compressedBytes =
        modelBytes + rans.size() + extras.size();

    if (!encoded || compressedBytes >= block.size()) {
        appendBlockHeader(
            output,
            static_cast<uint32_t>(block.size()),
            0,
            0,
            0,
            0,
            0,
            checksum(block, 0, block.size())
        );
        output += block;
        return true;
    }

    appendBlockHeader(
        output,
        static_cast<uint32_t>(block.size()),
        1,
        static_cast<uint32_t>(tokens.size()),
        model.symbolCount,
        static_cast<uint32_t>(rans.size()),
        static_cast<uint32_t>(extras.size()),
        checksum(block, 0, block.size())
    );
    for (uint16_t symbol = 0; symbol <= 256; ++symbol) {
        const uint16_t frequency = model.frequencies[symbol];
        if (frequency == 0) continue;
        appendU16(output, symbol);
        appendU16(output, frequency);
    }
    output += rans;
    output += extras;
    return true;
}

inline bool decodeBlock(
    const std::string& input,
    size_t& position,
    uint32_t expectedSize,
    unsigned char mode,
    uint32_t tokenCount,
    uint16_t modelCount,
    uint32_t ransSize,
    uint32_t extrasSize,
    uint32_t expectedChecksum,
    std::string& output
) {
    if (expectedSize == 0 || expectedSize > blockSize) return false;
    if (mode == 0) {
        if (tokenCount != 0 || modelCount != 0 ||
            ransSize != 0 || extrasSize != 0 ||
            expectedSize > input.size() - position) {
            return false;
        }
        const size_t blockStart = output.size();
        output.append(input, position, expectedSize);
        position += expectedSize;
        return checksum(output, blockStart, expectedSize) == expectedChecksum;
    }
    if (mode != 1 || tokenCount == 0 ||
        tokenCount > expectedSize ||
        modelCount == 0 || modelCount > 257 ||
        ransSize < 4) {
        return false;
    }

    Model model;
    uint32_t cumulative = 0;
    uint16_t previousSymbol = 0;
    bool firstSymbol = true;
    for (uint16_t i = 0; i < modelCount; ++i) {
        uint16_t symbol = 0;
        uint16_t frequency = 0;
        if (!readU16(input, position, symbol) ||
            !readU16(input, position, frequency) ||
            symbol > 256 || frequency == 0 ||
            (!firstSymbol && symbol <= previousSymbol) ||
            cumulative + frequency > ransScale) {
            return false;
        }
        firstSymbol = false;
        previousSymbol = symbol;
        model.frequencies[symbol] = frequency;
        model.cumulative[symbol] = static_cast<uint16_t>(cumulative);
        for (uint32_t slot = cumulative;
             slot < cumulative + frequency;
             ++slot) {
            model.symbolsBySlot[slot] = symbol;
        }
        cumulative += frequency;
    }
    if (cumulative != ransScale ||
        ransSize > input.size() - position ||
        extrasSize > input.size() - position - ransSize) {
        return false;
    }

    std::vector<uint16_t> tokens;
    if (!decodeRans(
            input, position, ransSize, tokenCount, model, tokens
        )) {
        return false;
    }
    position += ransSize;
    const size_t extrasEnd = position + extrasSize;
    const size_t blockStart = output.size();
    for (uint16_t symbol : tokens) {
        if (symbol < 256) {
            if (output.size() - blockStart >= expectedSize) return false;
            output.push_back(static_cast<char>(symbol));
            continue;
        }
        if (symbol != 256) return false;

        uint32_t length = 0;
        uint32_t distance = 0;
        if (!readVarint(input, position, extrasEnd, length) ||
            !readVarint(input, position, extrasEnd, distance) ||
            length < 3 || distance == 0 ||
            distance > output.size() - blockStart ||
            length > expectedSize - (output.size() - blockStart)) {
            return false;
        }
        for (uint32_t i = 0; i < length; ++i) {
            output.push_back(output[output.size() - distance]);
        }
    }
    if (position != extrasEnd ||
        output.size() - blockStart != expectedSize ||
        checksum(output, blockStart, expectedSize) != expectedChecksum) {
        return false;
    }
    return true;
}

inline bool validFilename(const std::string& filename) {
    if (filename.empty() || filename.size() > maxFilenameSize) return false;
    for (unsigned char ch : filename) {
        if (ch < 32 || ch == 127 || ch == '/' || ch == '\\' || ch == '"') {
            return false;
        }
    }
    return true;
}

} // namespace detail

inline bool compress(
    const std::string& input,
    const std::string& filename,
    std::string& output,
    std::string& error
) {
    output.clear();
    error.clear();
    if (!detail::validFilename(filename)) {
        error = "The source filename is invalid or too long.";
        return false;
    }

    try {
        output.append("C2G1", 4);
        detail::appendU64(output, static_cast<uint64_t>(input.size()));
        detail::appendU16(
            output, static_cast<uint16_t>(filename.size())
        );
        output += filename;

        for (size_t position = 0; position < input.size();) {
            const size_t length = std::min<size_t>(
                detail::blockSize, input.size() - position
            );
            const std::string block = input.substr(position, length);
            if (!detail::compressBlock(block, output)) {
                output.clear();
                error = "Could not encode a custom compression block.";
                return false;
            }
            position += length;
        }
    } catch (const std::bad_alloc&) {
        output.clear();
        error = "Insufficient memory while creating the custom archive.";
        return false;
    } catch (const std::length_error&) {
        output.clear();
        error = "Input is too large for the custom archive.";
        return false;
    }
    return true;
}

inline bool decompress(
    const std::string& input,
    std::string& output,
    std::string& filename,
    std::string& error
) {
    output.clear();
    filename.clear();
    error.clear();

    try {
        if (input.size() < 14 || input.compare(0, 4, "C2G1") != 0) {
            error = "Invalid C2G archive header.";
            return false;
        }

        size_t position = 4;
        uint64_t originalSize = 0;
        uint16_t filenameSize = 0;
        if (!detail::readU64(input, position, originalSize) ||
            !detail::readU16(input, position, filenameSize) ||
            filenameSize == 0 ||
            filenameSize > detail::maxFilenameSize ||
            filenameSize > input.size() - position) {
            error = "Invalid C2G archive metadata.";
            return false;
        }
        filename.assign(input, position, filenameSize);
        position += filenameSize;
        if (!detail::validFilename(filename) ||
            originalSize > output.max_size()) {
            error = "Unsupported C2G archive metadata.";
            filename.clear();
            return false;
        }

        while (output.size() < originalSize) {
            uint32_t uncompressedSize = 0;
            uint32_t tokenCount = 0;
            uint16_t modelCount = 0;
            uint32_t ransSize = 0;
            uint32_t extrasSize = 0;
            uint32_t blockChecksum = 0;
            if (!detail::readU32(input, position, uncompressedSize) ||
                position >= input.size()) {
                error = "Truncated C2G block header.";
                output.clear();
                filename.clear();
                return false;
            }
            const unsigned char mode =
                static_cast<unsigned char>(input[position++]);
            if (!detail::readU32(input, position, tokenCount) ||
                !detail::readU16(input, position, modelCount) ||
                !detail::readU32(input, position, ransSize) ||
            !detail::readU32(input, position, extrasSize) ||
            !detail::readU32(input, position, blockChecksum) ||
                uncompressedSize == 0 ||
                uncompressedSize > detail::blockSize ||
                uncompressedSize > originalSize - output.size()) {
                error = "Invalid C2G block metadata.";
                output.clear();
                filename.clear();
                return false;
            }
            if (!detail::decodeBlock(
                    input,
                    position,
                    uncompressedSize,
                    mode,
                    tokenCount,
                    modelCount,
                    ransSize,
                    extrasSize,
                    blockChecksum,
                    output
                )) {
                error = "Invalid or corrupted C2G compressed block.";
                output.clear();
                filename.clear();
                return false;
            }
        }

        if (position != input.size()) {
            error = "Unexpected trailing bytes in C2G archive.";
            output.clear();
            filename.clear();
            return false;
        }
    } catch (const std::bad_alloc&) {
        output.clear();
        filename.clear();
        error = "Insufficient memory while restoring the custom archive.";
        return false;
    } catch (const std::length_error&) {
        output.clear();
        filename.clear();
        error = "Restored data exceeds the supported file size.";
        return false;
    }
    return true;
}

} // namespace C2GCodec

#endif
