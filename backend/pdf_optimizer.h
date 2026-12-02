
#ifndef PDF_OPTIMIZER_H
#define PDF_OPTIMIZER_H

#include <array>
#include <iostream>
#include <fstream>
#include <string>
#include <filesystem>
#include <cstdlib>
#include <cstdint>
#include <system_error>
#include <vector>

namespace PdfOptimizer {

namespace fs = std::filesystem;

struct Result {
    bool success = false;
    bool reduced = false;
    uint64_t originalSize = 0;
    uint64_t outputSize = 0;
    std::string error;
};

struct Candidate {
    fs::path path;
    uint64_t size = 0;
};

inline Candidate selectSmallestCandidate(
    const std::vector<Candidate>& candidates
) {
    Candidate best;
    for (const Candidate& candidate : candidates) {
        if (candidate.size > 0 &&
            (best.path.empty() || candidate.size < best.size)) {
            best = candidate;
        }
    }
    return best;
}

// Quote file paths for Windows command-line execution.
inline std::string quoteArgument(const std::string& value) {
    std::string result = "\"";

    for (char ch : value) {
        if (ch == '"') result += '\\';
        result += ch;
    }

    result += "\"";
    return result;
}

// Check whether the uploaded file has a PDF header.
inline bool isPDF(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);

    if (!file) return false;

    char buffer[1024] = {};
    file.read(buffer, sizeof(buffer));

    std::string content(buffer, file.gcount());

    return content.find("%PDF-") != std::string::npos;
}

// Get file size.
inline uint64_t getFileSize(const fs::path& path) {
    std::error_code ec;

    auto size = fs::file_size(path, ec);

    if (ec) return 0;

    return static_cast<uint64_t>(size);
}

// Execute qpdf.
inline int execute(const std::string& command) {
    return std::system(command.c_str());
}

// Validate a PDF using qpdf.
inline bool validatePDF(const fs::path& path) {
    std::string command =
        "qpdf --check " + quoteArgument(path.string());

    int result = execute(command);

    // qpdf: 0 = success, 3 = warnings, 2 = errors.
    return result == 0 || result == 3;
}

// Copy file safely.
inline bool copyFile(
    const fs::path& source,
    const fs::path& destination
) {
    std::error_code ec;

    fs::copy_file(
        source,
        destination,
        fs::copy_options::overwrite_existing,
        ec
    );

    return !ec;
}

// Main PDF optimization function.
inline Result optimize(
    const fs::path& input,
    const fs::path& output,
    const fs::path& tempDirectory
) {
    Result result;

    if (!fs::exists(input)) {
        result.error = "Input PDF not found.";
        return result;
    }

    // Check qpdf installation.
    if (execute("qpdf --version") != 0) {
        result.error =
            "qpdf not installed or not available in PATH.";
        return result;
    }

    result.originalSize = getFileSize(input);

    if (result.originalSize == 0) {
        result.error = "Input file is empty.";
        return result;
    }

    if (!isPDF(input)) {
        result.error = "Invalid PDF file.";
        return result;
    }

    if (!validatePDF(input)) {
        result.error = "PDF validation failed.";
        return result;
    }

    // Two candidate optimization outputs.
    const std::string candidatePrefix = input.filename().string();
    fs::path candidate1 =
        tempDirectory / (candidatePrefix + "_candidate_fast.pdf");
    fs::path candidate2 =
        tempDirectory / (candidatePrefix + "_candidate_max.pdf");
    std::error_code ec;

    std::vector<fs::path> candidatePaths = {candidate1, candidate2};
    fs::remove(candidate1, ec);
    fs::remove(candidate2, ec);

    // Strategy 1:
    // Generate object streams and compress uncompressed streams.
    std::string command1 =
        "qpdf --object-streams=generate "
        "--stream-data=compress " +
        quoteArgument(input.string()) + " " +
        quoteArgument(candidate1.string());

    // Strategy 2:
    // Recompress existing Flate streams at level 9.
    std::string command2 =
        "qpdf --object-streams=generate "
        "--stream-data=compress "
        "--recompress-flate "
        "--compression-level=9 " +
        quoteArgument(input.string()) + " " +
        quoteArgument(candidate2.string());

    execute(command1);
    execute(command2);

    // Compare several image qualities and keep the smallest valid candidate.
    const std::array<unsigned int, 4> jpegQualities = {75, 50, 30, 15};
    for (unsigned int quality : jpegQualities) {
        const fs::path candidate = tempDirectory /
            (candidatePrefix + "_candidate_images_q" +
             std::to_string(quality) + ".pdf");
        candidatePaths.push_back(candidate);
        fs::remove(candidate, ec);

        const std::string command =
            "qpdf --object-streams=generate "
            "--stream-data=compress "
            "--recompress-flate "
            "--compression-level=9 "
            "--optimize-images "
            "--jpeg-quality=" + std::to_string(quality) + " " +
            quoteArgument(input.string()) + " " +
            quoteArgument(candidate.string());
        execute(command);
    }

    std::vector<Candidate> validCandidates;
    const auto considerCandidate = [&](const fs::path& path) {
        if (!fs::exists(path) || !validatePDF(path)) return;
        const uint64_t size = getFileSize(path);
        if (size > 0) validCandidates.push_back({path, size});
    };
    considerCandidate(candidate1);
    considerCandidate(candidate2);
    for (size_t i = 2; i < candidatePaths.size(); ++i) {
        considerCandidate(candidatePaths[i]);
    }
    const auto removeCandidates = [&]() {
        for (const fs::path& path : candidatePaths) fs::remove(path, ec);
    };

    const Candidate best = selectSmallestCandidate(validCandidates);
    const uint64_t bestSize = best.size;
    const fs::path bestCandidate = best.path;

    // If optimization increases size, return original unchanged.
    if (bestCandidate.empty() ||
        bestSize >= result.originalSize) {

        if (!copyFile(input, output)) {
            result.error = "Could not copy original PDF.";
            removeCandidates();
            return result;
        }

        result.outputSize = result.originalSize;
        result.reduced = false;
    }
    else {
        if (!copyFile(bestCandidate, output)) {
            result.error = "Could not save optimized PDF.";
            removeCandidates();
            return result;
        }

        result.outputSize = getFileSize(output);
        result.reduced = true;
    }

    removeCandidates();

    // Validate the final output.
    if (!validatePDF(output)) {
        fs::remove(output, ec);
        result.error = "Final PDF validation failed.";
        return result;
    }

    result.success = true;

    return result;
}

} // namespace PdfOptimizer

#endif

// What this code does:
// - Checks whether the uploaded file is a PDF.
// - Checks whether qpdf is installed.
// - Tries lossless optimization and optional image recompression.
// - Compares the resulting file sizes.
// - Selects the smallest valid candidate.
// - Returns the original if neither candidate is smaller.