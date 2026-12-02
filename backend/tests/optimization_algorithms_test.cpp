#include "../image_optimizer.h"

#include <iostream>
#include <string>
#include <vector>

namespace {

bool decodesToPixels(const std::string& filtered,
                     const std::vector<unsigned char>& expected) {
    std::vector<unsigned char> previous(1, 0);
    size_t position = 0;
    for (size_t row = 0; row < expected.size(); ++row) {
        if (position + 2 > filtered.size()) return false;
        const unsigned char filter =
            static_cast<unsigned char>(filtered[position++]);
        const unsigned char residual =
            static_cast<unsigned char>(filtered[position++]);
        if (filter > 4) return false;
        const unsigned char pixel = static_cast<unsigned char>(
            residual + ImageOptimizer::pngPredictor(
                filter, 0, previous[0], 0
            )
        );
        if (pixel != expected[row]) return false;
        previous[0] = pixel;
    }
    return position == filtered.size();
}

}

int main() {
    const std::vector<PdfOptimizer::Candidate> candidates = {
        {"fast.pdf", 120},
        {"small.pdf", 80},
        {"invalid.pdf", 0},
        {"image.pdf", 95}
    };
    const PdfOptimizer::Candidate selected =
        PdfOptimizer::selectSmallestCandidate(candidates);
    if (selected.path != "small.pdf" || selected.size != 80) {
        std::cerr << "PDF greedy candidate selection failed.\n";
        return 1;
    }

    const std::string decoded = {
        static_cast<char>(0), static_cast<char>(10),
        static_cast<char>(0), static_cast<char>(10)
    };
    std::string greedy;
    std::string dynamic;
    if (!ImageOptimizer::filterPngScanlines(
            decoded, 1, 2, 0, 8, 0, greedy, dynamic
        )) {
        std::cerr << "PNG filter selection failed.\n";
        return 1;
    }

    if (greedy == dynamic ||
        static_cast<unsigned char>(dynamic[0]) != 2 ||
        !decodesToPixels(greedy, {10, 10}) ||
        !decodesToPixels(dynamic, {10, 10})) {
        std::cerr << "PNG strategies were not distinct and lossless.\n";
        return 1;
    }

    return 0;
}
