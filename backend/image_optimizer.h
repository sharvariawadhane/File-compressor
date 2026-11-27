#ifndef IMAGE_OPTIMIZER_H
#define IMAGE_OPTIMIZER_H

#include "pdf_optimizer.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>
#include <zlib.h>

namespace ImageOptimizer {

namespace fs = std::filesystem;

struct Result {
    bool success = false;
    bool reduced = false;
    uint64_t originalSize = 0;
    uint64_t outputSize = 0;
    std::string error;
};

inline bool getFileSize(const fs::path& path, uint64_t& size) {
    std::error_code ec;
    const auto value = fs::file_size(path, ec);
    if (ec) return false;
    size = static_cast<uint64_t>(value);
    return true;
}

inline bool copyFile(const fs::path& source, const fs::path& destination) {
    std::error_code ec;
    fs::copy_file(
        source,
        destination,
        fs::copy_options::overwrite_existing,
        ec
    );
    return !ec;
}

inline bool readFile(const fs::path& path, std::string& data) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;

    data.assign(
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>()
    );
    return !input.bad();
}

inline bool writeFile(const fs::path& path, const std::string& data) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) return false;
    output.write(data.data(), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(output);
}

inline bool addPreservedJpegMarkers(
    const fs::path& sourcePath,
    const fs::path& optimizedPath
) {
    std::string source;
    std::string optimized;

    if (!readFile(sourcePath, source) || !readFile(optimizedPath, optimized) ||
        source.size() < 4 || optimized.size() < 2 ||
        static_cast<unsigned char>(source[0]) != 0xff ||
        static_cast<unsigned char>(source[1]) != 0xd8 ||
        static_cast<unsigned char>(optimized[0]) != 0xff ||
        static_cast<unsigned char>(optimized[1]) != 0xd8) {
        return false;
    }

    std::string markers;
    size_t position = 2;

    while (position < source.size()) {
        const size_t markerStart = position;
        if (static_cast<unsigned char>(source[position]) != 0xff) return false;

        while (position < source.size() &&
               static_cast<unsigned char>(source[position]) == 0xff) {
            ++position;
        }
        if (position >= source.size()) return false;

        const unsigned char marker =
            static_cast<unsigned char>(source[position++]);

        if (marker == 0xda || marker == 0xd9) break;
        if (marker == 0x01 || (marker >= 0xd0 && marker <= 0xd7)) continue;
        if (position + 2 > source.size()) return false;

        const size_t length =
            (static_cast<unsigned char>(source[position]) << 8) |
            static_cast<unsigned char>(source[position + 1]);
        if (length < 2 || position + length > source.size()) return false;

        const bool applicationMarker =
            (marker >= 0xe1 && marker <= 0xed) || marker == 0xef;
        const bool commentMarker = marker == 0xfe;

        // Keep EXIF, ICC, XMP, and comments; the encoder supplies its own JFIF.
        if (applicationMarker || commentMarker) {
            markers.append(source, markerStart, position + length - markerStart);
        }

        position += length;
    }

    optimized.insert(2, markers);
    return writeFile(optimizedPath, optimized);
}

inline bool compressJpeg(
    const fs::path& input,
    const fs::path& output,
    const fs::path& tempDirectory,
    uint64_t originalSize,
    Result& result
) {
    if (std::system("djpeg -version > NUL 2>&1") != 0 ||
        std::system("cjpeg -version > NUL 2>&1") != 0) {
        result.error =
            "JPEG optimization requires djpeg and cjpeg to be available in PATH.";
        return false;
    }

    const std::string prefix = input.filename().string();
    const fs::path ppmPath = tempDirectory / (prefix + "_decoded.ppm");
    const fs::path candidatePath = tempDirectory / (prefix + "_optimized.jpg");

    std::error_code ec;
    fs::remove(ppmPath, ec);
    fs::remove(candidatePath, ec);

    const std::string decodeCommand =
        "djpeg -outfile " + PdfOptimizer::quoteArgument(ppmPath.string()) +
        " " + PdfOptimizer::quoteArgument(input.string()) + " > NUL 2>&1";

    if (std::system(decodeCommand.c_str()) != 0) {
        fs::remove(ppmPath, ec);
        result.error = "Could not decode the uploaded JPEG.";
        return false;
    }

    const std::string encodeCommand =
        "cjpeg -quality 75 -optimize -progressive -outfile " +
        PdfOptimizer::quoteArgument(candidatePath.string()) + " " +
        PdfOptimizer::quoteArgument(ppmPath.string()) + " > NUL 2>&1";

    const int encodeResult = std::system(encodeCommand.c_str());
    fs::remove(ppmPath, ec);

    if (encodeResult != 0 || !fs::exists(candidatePath)) {
        fs::remove(candidatePath, ec);
        result.error = "Could not encode the optimized JPEG.";
        return false;
    }

    if (!addPreservedJpegMarkers(input, candidatePath)) {
        fs::remove(candidatePath, ec);
        result.error = "Could not preserve JPEG metadata.";
        return false;
    }

    const std::string validateCommand =
        "djpeg -outfile NUL " +
        PdfOptimizer::quoteArgument(candidatePath.string()) +
        " > NUL 2>&1";
    if (std::system(validateCommand.c_str()) != 0) {
        fs::remove(candidatePath, ec);
        result.error = "The optimized JPEG did not pass decoder validation.";
        return false;
    }

    uint64_t candidateSize = 0;
    if (!getFileSize(candidatePath, candidateSize) || candidateSize == 0) {
        fs::remove(candidatePath, ec);
        result.error = "The optimized JPEG output is empty.";
        return false;
    }

    if (candidateSize < originalSize) {
        if (!copyFile(candidatePath, output)) {
            fs::remove(candidatePath, ec);
            result.error = "Could not save the optimized JPEG.";
            return false;
        }
        result.outputSize = candidateSize;
        result.reduced = true;
    } else {
        if (!copyFile(input, output)) {
            fs::remove(candidatePath, ec);
            result.error = "Could not copy the original JPEG.";
            return false;
        }
        result.outputSize = originalSize;
    }

    fs::remove(candidatePath, ec);
    return true;
}

struct PngChunk {
    std::string type;
    std::string data;
};

inline uint32_t readPngUInt32(const std::string& data, size_t position) {
    return
        (static_cast<uint32_t>(
            static_cast<unsigned char>(data[position])) << 24) |
        (static_cast<uint32_t>(
            static_cast<unsigned char>(data[position + 1])) << 16) |
        (static_cast<uint32_t>(
            static_cast<unsigned char>(data[position + 2])) << 8) |
        static_cast<uint32_t>(
            static_cast<unsigned char>(data[position + 3]));
}

inline void appendPngUInt32(std::string& output, uint32_t value) {
    output.push_back(static_cast<char>((value >> 24) & 0xff));
    output.push_back(static_cast<char>((value >> 16) & 0xff));
    output.push_back(static_cast<char>((value >> 8) & 0xff));
    output.push_back(static_cast<char>(value & 0xff));
}

inline void appendPngChunk(
    std::string& output,
    const std::string& type,
    const std::string& data
) {
    appendPngUInt32(output, static_cast<uint32_t>(data.size()));
    const size_t checksumStart = output.size();
    output += type;
    output += data;

    const uLong checksum = crc32(
        crc32(0L, Z_NULL, 0),
        reinterpret_cast<const Bytef*>(output.data() + checksumStart),
        static_cast<uInt>(type.size() + data.size())
    );
    appendPngUInt32(output, static_cast<uint32_t>(checksum));
}

inline bool validPngBitDepth(unsigned char colorType, unsigned char bitDepth) {
    switch (colorType) {
        case 0:
            return bitDepth == 1 || bitDepth == 2 || bitDepth == 4 ||
                   bitDepth == 8 || bitDepth == 16;
        case 2:
            return bitDepth == 8 || bitDepth == 16;
        case 3:
            return bitDepth == 1 || bitDepth == 2 || bitDepth == 4 ||
                   bitDepth == 8;
        case 4:
        case 6:
            return bitDepth == 8 || bitDepth == 16;
        default:
            return false;
    }
}

inline bool getPngDecodedSize(
    uint32_t width,
    uint32_t height,
    unsigned char colorType,
    unsigned char bitDepth,
    unsigned char interlace,
    uint64_t& decodedSize
) {
    unsigned int channels = 0;
    switch (colorType) {
        case 0:
        case 3: channels = 1; break;
        case 2: channels = 3; break;
        case 4: channels = 2; break;
        case 6: channels = 4; break;
        default: return false;
    }
    if (!validPngBitDepth(colorType, bitDepth) || interlace > 1) {
        return false;
    }

    static const std::array<std::array<uint32_t, 4>, 7> adam7Passes = {{
        {{0, 0, 8, 8}},
        {{4, 0, 8, 8}},
        {{0, 4, 4, 8}},
        {{2, 0, 4, 4}},
        {{0, 2, 2, 4}},
        {{1, 0, 2, 2}},
        {{0, 1, 1, 2}}
    }};

    const uint64_t bitsPerPixel =
        static_cast<uint64_t>(channels) * bitDepth;
    decodedSize = 0;
    const size_t passCount = interlace == 0 ? 1 : adam7Passes.size();

    for (size_t i = 0; i < passCount; ++i) {
        const uint64_t startX = interlace == 0 ? 0 : adam7Passes[i][0];
        const uint64_t startY = interlace == 0 ? 0 : adam7Passes[i][1];
        const uint64_t stepX = interlace == 0 ? 1 : adam7Passes[i][2];
        const uint64_t stepY = interlace == 0 ? 1 : adam7Passes[i][3];
        const uint64_t passWidth = width <= startX
            ? 0
            : (width - startX + stepX - 1) / stepX;
        const uint64_t passHeight = height <= startY
            ? 0
            : (height - startY + stepY - 1) / stepY;

        if (passWidth == 0 || passHeight == 0) continue;

        const uint64_t rowBytes =
            (passWidth * bitsPerPixel + 7) / 8;
        const uint64_t rowSize = rowBytes + 1;
        constexpr uint64_t maxDecodedSize = 256ULL * 1024 * 1024;
        if (passHeight > (maxDecodedSize - decodedSize) / rowSize) {
            return false;
        }
        decodedSize += passHeight * rowSize;
    }

    return decodedSize > 0;
}

inline unsigned char paethPredictor(
    unsigned char left,
    unsigned char above,
    unsigned char upperLeft
) {
    const int estimate =
        static_cast<int>(left) + static_cast<int>(above) -
        static_cast<int>(upperLeft);
    const int leftDistance = std::abs(estimate - static_cast<int>(left));
    const int aboveDistance = std::abs(estimate - static_cast<int>(above));
    const int upperLeftDistance =
        std::abs(estimate - static_cast<int>(upperLeft));

    if (leftDistance <= aboveDistance && leftDistance <= upperLeftDistance) {
        return left;
    }
    return aboveDistance <= upperLeftDistance ? above : upperLeft;
}

inline bool filterPngScanlines(
    const std::string& decoded,
    uint32_t width,
    uint32_t height,
    unsigned char colorType,
    unsigned char bitDepth,
    unsigned char interlace,
    std::string& filtered
) {
    unsigned int channels = 0;
    switch (colorType) {
        case 0:
        case 3: channels = 1; break;
        case 2: channels = 3; break;
        case 4: channels = 2; break;
        case 6: channels = 4; break;
        default: return false;
    }

    static const std::array<std::array<uint32_t, 4>, 7> adam7Passes = {{
        {{0, 0, 8, 8}},
        {{4, 0, 8, 8}},
        {{0, 4, 4, 8}},
        {{2, 0, 4, 4}},
        {{0, 2, 2, 4}},
        {{1, 0, 2, 2}},
        {{0, 1, 1, 2}}
    }};

    const uint64_t bitsPerPixel =
        static_cast<uint64_t>(channels) * bitDepth;
    const size_t bytesPerPixel = static_cast<size_t>(
        std::max<uint64_t>(1, (bitsPerPixel + 7) / 8)
    );
    const size_t passCount = interlace == 0 ? 1 : adam7Passes.size();
    size_t inputPosition = 0;
    filtered.clear();
    filtered.reserve(decoded.size());

    for (size_t pass = 0; pass < passCount; ++pass) {
        const uint64_t startX = interlace == 0 ? 0 : adam7Passes[pass][0];
        const uint64_t startY = interlace == 0 ? 0 : adam7Passes[pass][1];
        const uint64_t stepX = interlace == 0 ? 1 : adam7Passes[pass][2];
        const uint64_t stepY = interlace == 0 ? 1 : adam7Passes[pass][3];
        const uint64_t passWidth = width <= startX
            ? 0
            : (width - startX + stepX - 1) / stepX;
        const uint64_t passHeight = height <= startY
            ? 0
            : (height - startY + stepY - 1) / stepY;
        if (passWidth == 0 || passHeight == 0) continue;

        const uint64_t rowBytes64 =
            (passWidth * bitsPerPixel + 7) / 8;
        if (rowBytes64 > 16ULL * 1024 * 1024) return false;
        const size_t rowBytes = static_cast<size_t>(rowBytes64);

        std::vector<unsigned char> previous(rowBytes, 0);
        std::vector<unsigned char> current(rowBytes);
        std::vector<unsigned char> best(rowBytes);
        std::vector<unsigned char> candidate(rowBytes);

        for (uint64_t row = 0; row < passHeight; ++row) {
            if (inputPosition >= decoded.size() ||
                rowBytes > decoded.size() - inputPosition - 1) {
                return false;
            }

            const unsigned char filterType =
                static_cast<unsigned char>(decoded[inputPosition++]);
            if (filterType > 4) return false;

            for (size_t x = 0; x < rowBytes; ++x) {
                const unsigned char encoded =
                    static_cast<unsigned char>(decoded[inputPosition++]);
                const unsigned char left =
                    x >= bytesPerPixel ? current[x - bytesPerPixel] : 0;
                const unsigned char above = previous[x];
                const unsigned char upperLeft =
                    x >= bytesPerPixel ? previous[x - bytesPerPixel] : 0;

                unsigned char predictor = 0;
                if (filterType == 1) {
                    predictor = left;
                } else if (filterType == 2) {
                    predictor = above;
                } else if (filterType == 3) {
                    predictor = static_cast<unsigned char>(
                        (static_cast<unsigned int>(left) + above) / 2
                    );
                } else if (filterType == 4) {
                    predictor = paethPredictor(left, above, upperLeft);
                }
                current[x] = static_cast<unsigned char>(encoded + predictor);
            }

            uint64_t bestCost = std::numeric_limits<uint64_t>::max();
            unsigned char bestFilter = 0;
            for (unsigned char candidateFilter = 0;
                 candidateFilter <= 4;
                 ++candidateFilter) {
                uint64_t cost = 0;
                for (size_t x = 0; x < rowBytes; ++x) {
                    const unsigned char left =
                        x >= bytesPerPixel ? current[x - bytesPerPixel] : 0;
                    const unsigned char above = previous[x];
                    const unsigned char upperLeft =
                        x >= bytesPerPixel ? previous[x - bytesPerPixel] : 0;
                    unsigned char predictor = 0;

                    if (candidateFilter == 1) {
                        predictor = left;
                    } else if (candidateFilter == 2) {
                        predictor = above;
                    } else if (candidateFilter == 3) {
                        predictor = static_cast<unsigned char>(
                            (static_cast<unsigned int>(left) + above) / 2
                        );
                    } else if (candidateFilter == 4) {
                        predictor = paethPredictor(left, above, upperLeft);
                    }

                    candidate[x] =
                        static_cast<unsigned char>(current[x] - predictor);
                    const int signedValue = candidate[x] < 128
                        ? candidate[x]
                        : static_cast<int>(candidate[x]) - 256;
                    cost += static_cast<uint64_t>(std::abs(signedValue));
                }

                if (cost < bestCost) {
                    bestCost = cost;
                    bestFilter = candidateFilter;
                    best = candidate;
                }
            }

            filtered.push_back(static_cast<char>(bestFilter));
            filtered.append(
                reinterpret_cast<const char*>(best.data()),
                best.size()
            );
            previous.swap(current);
        }
    }

    return inputPosition == decoded.size() && filtered.size() == decoded.size();
}

inline bool compressPng(
    const fs::path& input,
    const fs::path& output,
    uint64_t originalSize,
    Result& result
) {
    static const std::array<unsigned char, 8> signature = {
        0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a
    };

    std::string source;
    if (!readFile(input, source) || source.size() < signature.size() ||
        !std::equal(signature.begin(), signature.end(), source.begin(),
            [](unsigned char expected, char actual) {
                return expected == static_cast<unsigned char>(actual);
            })) {
        result.error = "The uploaded file is not a valid PNG.";
        return false;
    }

    std::vector<PngChunk> chunks;
    std::string idat;
    size_t idatInsertIndex = 0;
    size_t position = signature.size();
    bool hasHeader = false;
    bool hasImageData = false;
    bool imageDataEnded = false;
    bool hasEnd = false;
    uint32_t width = 0;
    uint32_t height = 0;
    unsigned char colorType = 0;
    unsigned char bitDepth = 0;
    unsigned char interlace = 0;

    while (position < source.size()) {
        if (source.size() - position < 12) {
            result.error = "The PNG contains a truncated chunk.";
            return false;
        }

        const uint32_t chunkLength = readPngUInt32(source, position);
        const size_t available = source.size() - position - 12;
        if (chunkLength > available) {
            result.error = "The PNG contains an invalid chunk length.";
            return false;
        }

        const std::string type = source.substr(position + 4, 4);
        const size_t dataStart = position + 8;
        const uint32_t expectedChecksum =
            readPngUInt32(source, dataStart + chunkLength);
        const uLong actualChecksum = crc32(
            crc32(0L, Z_NULL, 0),
            reinterpret_cast<const Bytef*>(source.data() + position + 4),
            static_cast<uInt>(chunkLength + 4)
        );
        if (static_cast<uint32_t>(actualChecksum) != expectedChecksum) {
            result.error = "The PNG contains a chunk with an invalid checksum.";
            return false;
        }

        const std::string chunkData = source.substr(dataStart, chunkLength);

        if (chunks.empty() && type != "IHDR") {
            result.error = "The PNG header chunk is missing or misplaced.";
            return false;
        }
        if (type == "IHDR") {
            if (hasHeader || chunks.size() != 0 || chunkLength != 13) {
                result.error = "The PNG header chunk is invalid.";
                return false;
            }
            hasHeader = true;
            width = readPngUInt32(chunkData, 0);
            height = readPngUInt32(chunkData, 4);
            bitDepth = static_cast<unsigned char>(chunkData[8]);
            colorType = static_cast<unsigned char>(chunkData[9]);
            if (width == 0 || height == 0 ||
                static_cast<unsigned char>(chunkData[10]) != 0 ||
                static_cast<unsigned char>(chunkData[11]) != 0) {
                result.error = "The PNG header fields are invalid.";
                return false;
            }
            interlace = static_cast<unsigned char>(chunkData[12]);
            uint64_t decodedSize = 0;
            if (!getPngDecodedSize(
                    width,
                    height,
                    colorType,
                    bitDepth,
                    interlace,
                    decodedSize
                )) {
                result.error =
                    "The PNG uses unsupported parameters or exceeds the optimization size limit.";
                return false;
            }
        }

        if (type == "IDAT") {
            if (!hasHeader || imageDataEnded) {
                result.error = "The PNG image data chunks are invalid.";
                return false;
            }
            if (!hasImageData) idatInsertIndex = chunks.size();
            hasImageData = true;
            idat += chunkData;
        } else {
            if (hasImageData) imageDataEnded = true;
            if (type == "IEND") {
                if (!hasImageData || chunkLength != 0) {
                    result.error = "The PNG end chunk is invalid.";
                    return false;
                }
                hasEnd = true;
            }
            chunks.push_back({type, chunkData});
        }

        position += static_cast<size_t>(chunkLength) + 12;
        if (hasEnd) break;
    }

    if (!hasHeader || !hasImageData || !hasEnd || position != source.size()) {
        result.error = "The PNG is incomplete or has trailing data.";
        return false;
    }

    uint64_t decodedSize = 0;
    if (!getPngDecodedSize(
            width,
            height,
            colorType,
            bitDepth,
            interlace,
            decodedSize
        )) {
        result.error = "The PNG dimensions or color format are unsupported.";
        return false;
    }

    if (idat.size() > std::numeric_limits<uLong>::max()) {
        result.error = "The PNG compressed data is too large to optimize.";
        return false;
    }

    std::string decoded(static_cast<size_t>(decodedSize), '\0');
    uLongf decodedLength = static_cast<uLongf>(decoded.size());
    const int inflateResult = uncompress(
        reinterpret_cast<Bytef*>(decoded.data()),
        &decodedLength,
        reinterpret_cast<const Bytef*>(idat.data()),
        static_cast<uLong>(idat.size())
    );
    if (inflateResult != Z_OK || decodedLength != decoded.size()) {
        result.error = "The PNG image data could not be decoded.";
        return false;
    }

    std::string optimizedRows;
    if (!filterPngScanlines(
            decoded,
            width,
            height,
            colorType,
            bitDepth,
            interlace,
            optimizedRows
        )) {
        result.error = "The PNG scanlines could not be safely optimized.";
        return false;
    }

    uLongf optimizedRowsLength =
        static_cast<uLongf>(optimizedRows.size());
    uLongf compressedLength = compressBound(optimizedRowsLength);
    std::string compressed(
        static_cast<size_t>(compressedLength),
        '\0'
    );
    const int deflateResult = compress2(
        reinterpret_cast<Bytef*>(compressed.data()),
        &compressedLength,
        reinterpret_cast<const Bytef*>(optimizedRows.data()),
        optimizedRowsLength,
        Z_BEST_COMPRESSION
    );
    if (deflateResult != Z_OK) {
        result.error = "The PNG image data could not be recompressed.";
        return false;
    }
    compressed.resize(static_cast<size_t>(compressedLength));

    std::string optimized(source, 0, signature.size());
    for (size_t i = 0; i < chunks.size(); ++i) {
        if (i == idatInsertIndex) {
            appendPngChunk(optimized, "IDAT", compressed);
        }
        appendPngChunk(optimized, chunks[i].type, chunks[i].data);
    }

    if (optimized.size() < originalSize) {
        if (!writeFile(output, optimized)) {
            result.error = "Could not save the optimized PNG.";
            return false;
        }
        result.outputSize = optimized.size();
        result.reduced = true;
    } else {
        if (!copyFile(input, output)) {
            result.error = "Could not copy the original PNG.";
            return false;
        }
        result.outputSize = originalSize;
    }

    return true;
}

inline bool isXmlWhitespace(char value) {
    return value == ' ' || value == '\t' || value == '\r' || value == '\n';
}

inline bool whitespaceOnly(const std::string& value) {
    for (char ch : value) {
        if (!isXmlWhitespace(ch)) return false;
    }
    return true;
}

inline std::string localName(const std::string& qualifiedName) {
    const size_t separator = qualifiedName.rfind(':');
    return separator == std::string::npos
        ? qualifiedName
        : qualifiedName.substr(separator + 1);
}

inline bool preservesTextWhitespace(const std::vector<std::string>& stack) {
    for (const std::string& element : stack) {
        const std::string name = localName(element);
        if (name == "text" || name == "tspan" || name == "textPath" ||
            name == "title" || name == "desc" || name == "style" ||
            name == "script" || name == "foreignObject" ||
            name == "metadata" || name == "flowPara" ||
            name == "flowSpan" || name == "a") {
            return true;
        }
    }
    return false;
}

inline bool findMarkupEnd(
    const std::string& source,
    size_t start,
    size_t& end
) {
    char quote = 0;
    size_t bracketDepth = 0;

    for (size_t i = start; i < source.size(); ++i) {
        const char ch = source[i];
        if (quote != 0) {
            if (ch == quote) quote = 0;
            continue;
        }
        if (ch == '"' || ch == '\'') {
            quote = ch;
        } else if (ch == '[') {
            ++bracketDepth;
        } else if (ch == ']' && bracketDepth > 0) {
            --bracketDepth;
        } else if (ch == '>' && bracketDepth == 0) {
            end = i + 1;
            return true;
        }
    }
    return false;
}

inline bool minifySvg(
    const std::string& source,
    std::string& output,
    std::string& error
) {
    std::vector<std::string> stack;
    bool rootFound = false;
    bool rootClosed = false;
    size_t position = 0;
    output.clear();

    while (position < source.size()) {
        if (source[position] != '<') {
            size_t end = source.find('<', position);
            if (end == std::string::npos) end = source.size();

            const std::string text = source.substr(position, end - position);
            if (!rootFound && !whitespaceOnly(text)) {
                error = "Invalid SVG XML: text appears before the root element.";
                return false;
            }
            if (!whitespaceOnly(text) || preservesTextWhitespace(stack)) {
                if (rootClosed && !whitespaceOnly(text)) {
                    error = "Invalid SVG XML: text appears after the root element.";
                    return false;
                }
                output += text;
            }
            position = end;
            continue;
        }

        if (source.compare(position, 4, "<!--") == 0) {
            const size_t end = source.find("-->", position + 4);
            if (end == std::string::npos) {
                error = "Invalid SVG XML: unterminated comment.";
                return false;
            }
            output.append(source, position, end + 3 - position);
            position = end + 3;
            continue;
        }

        if (source.compare(position, 9, "<![CDATA[") == 0) {
            const size_t end = source.find("]]>", position + 9);
            if (end == std::string::npos || stack.empty()) {
                error = "Invalid SVG XML: invalid CDATA section.";
                return false;
            }
            output.append(source, position, end + 3 - position);
            position = end + 3;
            continue;
        }

        if (source.compare(position, 2, "<?") == 0) {
            const size_t end = source.find("?>", position + 2);
            if (end == std::string::npos) {
                error = "Invalid SVG XML: unterminated processing instruction.";
                return false;
            }
            output.append(source, position, end + 2 - position);
            position = end + 2;
            continue;
        }

        size_t end = 0;
        if (!findMarkupEnd(source, position + 1, end)) {
            error = "Invalid SVG XML: unterminated tag.";
            return false;
        }

        const std::string tag = source.substr(position, end - position);
        if (tag.compare(0, 2, "<!") == 0) {
            output += tag;
            position = end;
            continue;
        }

        const bool closing = tag.compare(0, 2, "</") == 0;
        const size_t nameStart = closing ? 2 : 1;
        size_t nameEnd = nameStart;
        while (nameEnd < tag.size() &&
               !isXmlWhitespace(tag[nameEnd]) &&
               tag[nameEnd] != '/' && tag[nameEnd] != '>') {
            ++nameEnd;
        }
        if (nameEnd == nameStart) {
            error = "Invalid SVG XML: empty element name.";
            return false;
        }
        const std::string name = tag.substr(nameStart, nameEnd - nameStart);

        if (closing) {
            if (stack.empty() || stack.back() != name) {
                error = "Invalid SVG XML: mismatched closing tag.";
                return false;
            }
            stack.pop_back();
            if (rootFound && stack.empty()) rootClosed = true;
        } else {
            const bool selfClosing =
                tag.size() >= 2 &&
                tag[tag.size() - 2] == '/';
            if (!rootFound) {
                if (localName(name) != "svg") {
                    error = "The uploaded file does not have an SVG root element.";
                    return false;
                }
                rootFound = true;
            } else if (rootClosed) {
                error = "Invalid SVG XML: multiple root elements.";
                return false;
            }

            if (!selfClosing) {
                stack.push_back(name);
            } else if (stack.empty()) {
                rootClosed = true;
            }
        }

        output += tag;
        position = end;
    }

    if (!rootFound || !rootClosed || !stack.empty()) {
        error = "Invalid SVG XML: incomplete document.";
        return false;
    }
    return true;
}

inline bool compressSvg(
    const fs::path& input,
    const fs::path& output,
    uint64_t originalSize,
    Result& result
) {
    std::string source;
    std::string minified;

    if (!readFile(input, source)) {
        result.error = "Could not read the uploaded SVG.";
        return false;
    }

    if (!minifySvg(source, minified, result.error)) return false;

    if (minified.size() < originalSize) {
        if (!writeFile(output, minified)) {
            result.error = "Could not save the optimized SVG.";
            return false;
        }
        result.outputSize = minified.size();
        result.reduced = true;
    } else {
        if (!copyFile(input, output)) {
            result.error = "Could not copy the original SVG.";
            return false;
        }
        result.outputSize = originalSize;
    }

    return true;
}

inline Result optimize(
    const fs::path& input,
    const fs::path& output,
    const fs::path& tempDirectory,
    const std::string& extension
) {
    Result result;
    if (!getFileSize(input, result.originalSize) ||
        result.originalSize == 0) {
        result.error = "The uploaded image is empty or could not be read.";
        return result;
    }

    bool success = false;
    if (extension == ".jpg" || extension == ".jpeg") {
        success = compressJpeg(
            input,
            output,
            tempDirectory,
            result.originalSize,
            result
        );
    } else if (extension == ".png") {
        success = compressPng(input, output, result.originalSize, result);
    } else if (extension == ".svg") {
        success = compressSvg(input, output, result.originalSize, result);
    } else {
        result.error = "Supported image formats are JPG, JPEG, PNG, and SVG.";
        return result;
    }

    if (!success) {
        std::error_code ec;
        fs::remove(output, ec);
        return result;
    }

    if (!getFileSize(output, result.outputSize)) {
        std::error_code ec;
        fs::remove(output, ec);
        result.error = "Could not determine the optimized image size.";
        return result;
    }

    result.success = true;
    return result;
}

} // namespace ImageOptimizer

#endif
