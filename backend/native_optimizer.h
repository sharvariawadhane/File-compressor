#ifndef NATIVE_OPTIMIZER_H
#define NATIVE_OPTIMIZER_H

#include "image_optimizer.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace NativeOptimizer {

namespace fs = std::filesystem;

struct Result {
    bool success = false;
    bool supported = false;
    bool reduced = false;
    std::string output;
    std::string message;
    std::string error;
};

struct TemporaryFiles {
    std::vector<fs::path> paths;
    ~TemporaryFiles() {
        for (const fs::path& path : paths) {
            std::error_code ec;
            fs::remove(path, ec);
        }
    }
};

inline std::string nextTemporaryToken() {
    static std::atomic<uint64_t> sequence(0);
    const uint64_t time = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count()
    );
    return std::to_string(time) + "_" +
        std::to_string(sequence.fetch_add(1));
}

inline bool writeFile(const fs::path& path, const std::string& data) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) return false;
    output.write(data.data(), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(output);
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

inline Result optimizePdf(
    const std::string& source,
    const fs::path& tempDirectory
) {
    Result result;
    result.supported = true;

    std::error_code ec;
    fs::create_directories(tempDirectory, ec);
    if (ec) {
        result.error = "Could not create the PDF optimization directory.";
        return result;
    }

    const std::string token = nextTemporaryToken();
    const fs::path inputPath = tempDirectory / (token + "_input.pdf");
    const fs::path outputPath = tempDirectory / (token + "_output.pdf");
    TemporaryFiles cleanup{{inputPath, outputPath}};

    if (!writeFile(inputPath, source)) {
        result.error = "Could not write the restored PDF for optimization.";
        return result;
    }

    const PdfOptimizer::Result optimized =
        PdfOptimizer::optimize(inputPath, outputPath, tempDirectory);
    if (!optimized.success) {
        result.error = optimized.error;
        return result;
    }
    if (!readFile(outputPath, result.output)) {
        result.error = "Could not read the optimized PDF output.";
        result.output.clear();
        return result;
    }

    if (!optimized.reduced || result.output.size() >= source.size()) {
        result.output.clear();
        result.error =
            "No smaller PDF could be produced. Exact restore is still available.";
        return result;
    }

    result.success = true;
    result.reduced = true;
    result.message =
        "Created a smaller, validated PDF using qpdf optimization.";
    return result;
}

inline Result optimizeImage(
    const std::string& source,
    const fs::path& tempDirectory,
    const std::string& extension
) {
    Result result;
    result.supported = true;

    std::error_code ec;
    fs::create_directories(tempDirectory, ec);
    if (ec) {
        result.error = "Could not create the image optimization directory.";
        return result;
    }

    const std::string token = nextTemporaryToken();
    const fs::path inputPath =
        tempDirectory / (token + "_input" + extension);
    const fs::path outputPath =
        tempDirectory / (token + "_output" + extension);
    TemporaryFiles cleanup{{inputPath, outputPath}};

    if (!writeFile(inputPath, source)) {
        result.error = "Could not write the restored image for optimization.";
        return result;
    }

    const ImageOptimizer::Result optimized = ImageOptimizer::optimize(
        inputPath, outputPath, tempDirectory, extension
    );
    if (!optimized.success) {
        result.error = optimized.error;
        return result;
    }
    if (!readFile(outputPath, result.output)) {
        result.error = "Could not read the optimized image output.";
        result.output.clear();
        return result;
    }

    if (!optimized.reduced || result.output.size() >= source.size()) {
        result.output.clear();
        result.error =
            "No smaller image could be produced. Exact restore is still available.";
        return result;
    }

    result.success = true;
    result.reduced = true;
    result.message = "Created an optimized native-format image.";
    return result;
}

inline Result optimize(
    const std::string& source,
    const std::string& filename,
    const fs::path& tempDirectory
) {
    std::string extension = fs::path(filename).extension().string();
    std::transform(
        extension.begin(),
        extension.end(),
        extension.begin(),
        [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        }
    );

    if (extension == ".pdf") {
        return optimizePdf(source, tempDirectory);
    }

    if (extension == ".jpg" || extension == ".jpeg" ||
        extension == ".png" || extension == ".svg") {
        return optimizeImage(
            source, tempDirectory, extension
        );
    }

    Result result;
    result.error =
        "Optimized restore supports PDF, JPG, JPEG, PNG, and SVG files.";
    return result;
}

} // namespace NativeOptimizer

#endif
