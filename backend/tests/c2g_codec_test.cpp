#include "../c2g_codec.h"

#include <cstdint>
#include <iostream>
#include <string>

namespace {

bool check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        return false;
    }
    return true;
}

bool roundTrip(const std::string& source, const std::string& sourceName,
               std::string& archive) {
    std::string error;
    if (!C2GCodec::compress(source, sourceName, archive, error)) {
        std::cerr << "Compression failed: " << error << '\n';
        return false;
    }

    std::string restored;
    std::string restoredName;
    if (!C2GCodec::decompress(
            archive, restored, restoredName, error
        )) {
        std::cerr << "Decompression failed: " << error << '\n';
        return false;
    }
    return check(restored == source, "Restored bytes do not match.") &&
        check(restoredName == sourceName, "Restored filename mismatch.");
}

}

int main() {
    std::string emptyArchive;
    if (!roundTrip("", "empty.bin", emptyArchive)) return 1;

    std::string repeated;
    repeated.reserve(180000);
    for (size_t i = 0; i < 6000; ++i) {
        repeated += "Compress2Go-modern-rANS-DP-block-test-";
    }
    std::string repeatedArchive;
    if (!roundTrip(repeated, "report.pdf", repeatedArchive) ||
        !check(
            repeatedArchive.size() < repeated.size(),
            "The codec did not reduce repetitive input."
        )) {
        return 1;
    }

    std::string corruptedArchive = repeatedArchive;
    const size_t firstBlock = 14 + std::string("report.pdf").size();
    if (corruptedArchive.size() <= firstBlock + 22) return 1;
    corruptedArchive[firstBlock + 19] ^= 1;
    std::string restored;
    std::string restoredName;
    std::string error;
    if (!check(
            !C2GCodec::decompress(
                corruptedArchive, restored, restoredName, error
            ),
            "A block with a damaged checksum was accepted."
        )) {
        return 1;
    }

    std::string binary;
    binary.reserve(131071);
    uint32_t state = 0x12345678;
    for (size_t i = 0; i < 131071; ++i) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        binary.push_back(static_cast<char>(state & 0xff));
    }
    std::string binaryArchive;
    if (!roundTrip(binary, "pixels.png", binaryArchive)) return 1;

    if (!check(
            !C2GCodec::decompress(
                repeatedArchive.substr(0, repeatedArchive.size() - 1),
                restored,
                restoredName,
                error
            ),
            "A truncated archive was accepted."
        ) ||
        !check(
            !C2GCodec::decompress(
                "not a C2G archive",
                restored,
                restoredName,
                error
            ),
            "An invalid archive header was accepted."
        )) {
        return 1;
    }
    return 0;
}
