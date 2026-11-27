#ifndef HUFFMAN_H
#define HUFFMAN_H

#include <array>
#include <queue>
#include <vector>
#include <string>
#include <fstream>
#include <memory>
#include <cstdint>
#include <cstdio>
#include <filesystem>

namespace Huffman {

struct Node {
    unsigned char byte;
    uint64_t frequency;
    std::shared_ptr<Node> left;
    std::shared_ptr<Node> right;

    Node(unsigned char b, uint64_t f)
        : byte(b), frequency(f), left(nullptr), right(nullptr) {}

    Node(std::shared_ptr<Node> l, std::shared_ptr<Node> r)
        : byte(0), frequency(l->frequency + r->frequency),
          left(l), right(r) {}

    bool isLeaf() const { return !left && !right; }
};

struct Compare {
    bool operator()(const std::shared_ptr<Node>& a,
                    const std::shared_ptr<Node>& b) const {
        return a->frequency > b->frequency;
    }
};

inline void buildCodes(const std::shared_ptr<Node>& node,
                       const std::string& prefix,
                       std::array<std::string, 256>& codes) {
    if (!node) return;
    if (node->isLeaf()) {
        codes[node->byte] = prefix.empty() ? "0" : prefix;
        return;
    }
    buildCodes(node->left, prefix + "0", codes);
    buildCodes(node->right, prefix + "1", codes);
}

// HUF2 tree format: 0 = internal node; 1 = leaf followed by symbol byte.
inline bool writeTree(std::ofstream& output,
                      const std::shared_ptr<Node>& node) {
    if (!node) return false;
    if (node->isLeaf()) {
        output.put(1);
        output.put(static_cast<char>(node->byte));
    } else {
        output.put(0);
        if (!writeTree(output, node->left)) return false;
        if (!writeTree(output, node->right)) return false;
    }
    return static_cast<bool>(output);
}

inline std::shared_ptr<Node> readTree(std::ifstream& input) {
    int marker = input.get();
    if (marker == EOF) return nullptr;

    if (marker == 1) {
        int symbol = input.get();
        if (symbol == EOF) return nullptr;
        return std::make_shared<Node>(static_cast<unsigned char>(symbol), 0);
    }
    if (marker == 0) {
        auto left = readTree(input);
        if (!left) return nullptr;
        auto right = readTree(input);
        if (!right) return nullptr;
        return std::make_shared<Node>(left, right);
    }
    return nullptr;
}

inline bool getFileSize(const std::string& path, uint64_t& size) {
    std::error_code ec;
    auto n = std::filesystem::file_size(path, ec);
    if (ec) return false;
    size = static_cast<uint64_t>(n);
    return true;
}

inline bool copyFileBytes(const std::string& sourcePath,
                          std::ofstream& output) {
    std::ifstream source(sourcePath, std::ios::binary);
    if (!source) return false;

    char buffer[64 * 1024];
    while (source) {
        source.read(buffer, sizeof(buffer));
        std::streamsize count = source.gcount();
        if (count > 0) output.write(buffer, count);
    }
    return !source.bad() && static_cast<bool>(output);
}

inline bool writeRawFile(const std::string& inputPath,
                         const std::string& outputPath,
                         uint64_t originalSize) {
    std::ofstream output(outputPath, std::ios::binary | std::ios::trunc);
    if (!output) return false;

    // HUR0 = raw/uncompressed payload. The original size follows the signature.
    output.write("HUR0", 4);
    output.write(reinterpret_cast<const char*>(&originalSize),
                 sizeof(originalSize));

    if (!copyFileBytes(inputPath, output)) {
        output.close();
        return false;
    }
    output.close();
    return static_cast<bool>(output);
}

inline bool compressFile(const std::string& inputPath,
                         const std::string& outputPath,
                         uint64_t& originalSize,
                         uint64_t& compressedSize) {
    originalSize = 0;
    compressedSize = 0;

    std::array<uint64_t, 256> frequency{};
    std::ifstream input(inputPath, std::ios::binary);
    if (!input) return false;

    char ch;
    while (input.get(ch)) {
        ++frequency[static_cast<unsigned char>(ch)];
        ++originalSize;
    }
    if (input.bad()) return false;
    input.close();

    // Empty file: raw mode avoids writing an unnecessary Huffman tree.
    if (originalSize == 0) {
        if (!writeRawFile(inputPath, outputPath, originalSize)) return false;
        return getFileSize(outputPath, compressedSize);
    }

    std::priority_queue<std::shared_ptr<Node>,
                        std::vector<std::shared_ptr<Node>>, Compare> pq;

    for (int i = 0; i < 256; ++i) {
        if (frequency[i] > 0) {
            pq.push(std::make_shared<Node>(
                static_cast<unsigned char>(i), frequency[i]));
        }
    }

    // Greedy Huffman construction: repeatedly merge the two least-frequent nodes.
    while (pq.size() > 1) {
        auto left = pq.top(); pq.pop();
        auto right = pq.top(); pq.pop();
        pq.push(std::make_shared<Node>(left, right));
    }

    auto root = pq.top();
    std::array<std::string, 256> codes{};
    buildCodes(root, "", codes);

    const std::string tempPath = outputPath + ".huffman_tmp";
    {
        std::ofstream output(tempPath, std::ios::binary | std::ios::trunc);
        if (!output) return false;

        output.write("HUF2", 4);
        output.write(reinterpret_cast<const char*>(&originalSize),
                     sizeof(originalSize));

        if (!writeTree(output, root)) {
            output.close();
            std::remove(tempPath.c_str());
            return false;
        }

        // Second pass: encode without holding the whole input in memory.
        input.open(inputPath, std::ios::binary);
        if (!input) {
            output.close();
            std::remove(tempPath.c_str());
            return false;
        }

        unsigned char buffer = 0;
        int bitCount = 0;
        while (input.get(ch)) {
            unsigned char byte = static_cast<unsigned char>(ch);
            for (char bit : codes[byte]) {
                buffer = static_cast<unsigned char>(
                    (buffer << 1) | (bit == '1' ? 1 : 0));
                ++bitCount;
                if (bitCount == 8) {
                    output.put(static_cast<char>(buffer));
                    buffer = 0;
                    bitCount = 0;
                }
            }
        }

        bool readOk = !input.bad();
        input.close();

        if (bitCount > 0) {
            buffer = static_cast<unsigned char>(buffer << (8 - bitCount));
            output.put(static_cast<char>(buffer));
        }
        output.close();

        if (!readOk || !output) {
            std::remove(tempPath.c_str());
            return false;
        }
    }

    uint64_t huffmanSize = 0;
    if (!getFileSize(tempPath, huffmanSize)) {
        std::remove(tempPath.c_str());
        return false;
    }

    // Compare total output sizes, including the HUF2 header and tree.
    // If HUF2 is not smaller than the original, choose raw mode instead.
    // Raw mode is lossless, but its header means it can still be larger by 12 bytes.
    if (huffmanSize < originalSize) {
        std::error_code ec;
        std::filesystem::remove(outputPath, ec);
        ec.clear();
        std::filesystem::rename(tempPath, outputPath, ec);
        if (ec) {
            std::remove(tempPath.c_str());
            return false;
        }
    } else {
        std::remove(tempPath.c_str());
        if (!writeRawFile(inputPath, outputPath, originalSize)) return false;
    }

    return getFileSize(outputPath, compressedSize);
}

inline bool decompressFile(const std::string& inputPath,
                           const std::string& outputPath) {
    std::ifstream input(inputPath, std::ios::binary);
    if (!input) return false;

    char signature[4];
    input.read(signature, 4);
    if (!input) return false;

    const std::string format(signature, 4);
    if (format != "HUF2" && format != "HUR0") return false;

    uint64_t originalSize = 0;
    input.read(reinterpret_cast<char*>(&originalSize), sizeof(originalSize));
    if (!input) return false;

    std::ofstream output(outputPath, std::ios::binary | std::ios::trunc);
    if (!output) return false;

    // Raw mode: copy exactly originalSize bytes from the payload.
    if (format == "HUR0") {
        char buffer[64 * 1024];
        uint64_t copied = 0;
        while (copied < originalSize) {
            uint64_t remaining = originalSize - copied;
            std::streamsize want = static_cast<std::streamsize>(
                remaining < sizeof(buffer) ? remaining : sizeof(buffer));
            input.read(buffer, want);
            std::streamsize got = input.gcount();
            if (got <= 0) {
                output.close();
                return false;
            }
            output.write(buffer, got);
            if (!output) {
                output.close();
                return false;
            }
            copied += static_cast<uint64_t>(got);
        }
        output.close();
        return static_cast<bool>(output);
    }

    if (originalSize == 0) {
        output.close();
        return static_cast<bool>(output);
    }

    auto root = readTree(input);
    if (!root) {
        output.close();
        return false;
    }

    if (root->isLeaf()) {
        for (uint64_t i = 0; i < originalSize; ++i) {
            output.put(static_cast<char>(root->byte));
            if (!output) {
                output.close();
                return false;
            }
        }
        output.close();
        return static_cast<bool>(output);
    }

    uint64_t decodedSize = 0;
    auto current = root;
    char ch;
    while (decodedSize < originalSize && input.get(ch)) {
        unsigned char byte = static_cast<unsigned char>(ch);
        for (int bit = 7; bit >= 0 && decodedSize < originalSize; --bit) {
            bool one = ((byte >> bit) & 1) != 0;
            current = one ? current->right : current->left;
            if (!current) {
                output.close();
                return false;
            }
            if (current->isLeaf()) {
                output.put(static_cast<char>(current->byte));
                if (!output) {
                    output.close();
                    return false;
                }
                ++decodedSize;
                current = root;
            }
        }
    }

    output.close();
    return decodedSize == originalSize && static_cast<bool>(output);
}

} // namespace Huffman

#endif
