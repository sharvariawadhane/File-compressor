#include "../zstd_frame.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace {

bool check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        return false;
    }
    return true;
}

bool writeFile(const char* path, const std::string& data) {
    std::ofstream output(path, std::ios::binary);
    if (!output) {
        std::cerr << "Could not create Zstandard test file.\n";
        return false;
    }
    output.write(data.data(), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(output);
}

bool readFile(const char* path, std::string& data) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "Could not read Zstandard test file.\n";
        return false;
    }
    data.assign(
        (std::istreambuf_iterator<char>(input)),
        std::istreambuf_iterator<char>()
    );
    return !input.bad();
}

bool roundTrip(const std::string& source, std::string& frame) {
    std::string error;
    if (!ZstdFrame::compress(source, frame, error)) {
        std::cerr << "Compression failed: " << error << '\n';
        return false;
    }

    std::string restored;
    if (!ZstdFrame::decompress(frame, restored, error)) {
        std::cerr << "Decompression failed: " << error << '\n';
        return false;
    }
    return check(restored == source, "Round-trip data mismatch.");
}

} // namespace

int main(int argc, char** argv) {
    std::string emptyFrame;
    if (!roundTrip("", emptyFrame)) {
        return 1;
    }

    std::string repeated;
    repeated.reserve(1024 * 1024);
    for (int i = 0; i < 65536; ++i) {
        repeated += "Compress2Go-Zstandard-test-data-";
    }

    std::string repeatedFrame;
    if (!roundTrip(repeated, repeatedFrame) ||
        !check(
            repeatedFrame.size() < repeated.size(),
            "Zstandard did not reduce repetitive input."
        )) {
        return 1;
    }

    std::string diverse;
    diverse.reserve(300000);
    uint32_t state = 0x12345678;
    for (std::size_t i = 0; i < 300000; ++i) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        diverse.push_back(static_cast<char>(state & 0xFF));
    }
    std::string diverseFrame;
    if (!roundTrip(diverse, diverseFrame)) {
        return 1;
    }

    std::string restored;
    std::string error;
    if (!ZstdFrame::decompress(
            repeatedFrame + diverseFrame,
            restored,
            error
        ) ||
        !check(
            restored == repeated + diverse,
            "Concatenated Zstandard frames mismatch."
        )) {
        return 1;
    }

    if (!check(
            !ZstdFrame::decompress("not a frame", restored, error),
            "Invalid Zstandard frame was accepted."
        )) {
        return 1;
    }
    if (!check(
            !ZstdFrame::decompress(
                repeatedFrame.substr(0, repeatedFrame.size() - 1),
                restored,
                error
            ),
            "Truncated Zstandard frame was accepted."
        )) {
        return 1;
    }

    if (argc > 1 && !writeFile(argv[1], diverseFrame)) {
        return 1;
    }
    if (argc > 2 && !writeFile(argv[2], repeated)) {
        return 1;
    }
    if (argc > 3) {
        std::string externalFrame;
        if (!readFile(argv[3], externalFrame) ||
            !ZstdFrame::decompress(externalFrame, restored, error) ||
            !check(restored == repeated, "External Zstandard data mismatch.")) {
            std::cerr << "External decompression failed: " << error << '\n';
            return 1;
        }
    }

    return 0;
}
