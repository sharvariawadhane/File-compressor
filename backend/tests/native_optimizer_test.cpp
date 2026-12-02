#include "../native_optimizer.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include <zlib.h>

namespace {

bool check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        return false;
    }
    return true;
}

std::string makeCompressiblePdf() {
    std::string stream;
    for (size_t i = 0; i < 4096; ++i) {
        stream +=
            "BT /F1 12 Tf 72 720 Td (Compress2Go repeated PDF text) Tj ET\n";
    }

    std::string pdf = "%PDF-1.4\n";
    std::vector<size_t> offsets(6, 0);
    const auto appendObject = [&](size_t number, const std::string& body) {
        offsets[number] = pdf.size();
        pdf += std::to_string(number) + " 0 obj\n" + body + "\nendobj\n";
    };

    appendObject(1, "<< /Type /Catalog /Pages 2 0 R >>");
    appendObject(2, "<< /Type /Pages /Kids [3 0 R] /Count 1 >>");
    appendObject(
        3,
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
        "/Resources << /Font << /F1 5 0 R >> >> /Contents 4 0 R >>"
    );
    appendObject(
        4,
        "<< /Length " + std::to_string(stream.size()) +
            " >>\nstream\n" + stream + "endstream"
    );
    appendObject(
        5,
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>"
    );

    const size_t xrefPosition = pdf.size();
    pdf += "xref\n0 6\n0000000000 65535 f \n";
    for (size_t i = 1; i < offsets.size(); ++i) {
        std::ostringstream entry;
        entry << std::setw(10) << std::setfill('0') << offsets[i]
              << " 00000 n \n";
        pdf += entry.str();
    }
    pdf += "trailer\n<< /Size 6 /Root 1 0 R >>\nstartxref\n";
    pdf += std::to_string(xrefPosition) + "\n%%EOF\n";
    return pdf;
}

struct TestPng {
    std::string source;
    std::string decoded;
    std::vector<ImageOptimizer::PngChunk> chunks;
};

TestPng makeHighEntropyPng(uint32_t width, uint32_t height) {
    TestPng png;
    png.decoded.reserve(
        static_cast<size_t>(width) * height * 3 + height
    );
    uint32_t state = 0x9e3779b9U;
    for (uint32_t y = 0; y < height; ++y) {
        png.decoded.push_back(0);
        for (uint32_t x = 0; x < width * 3; ++x) {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            png.decoded.push_back(static_cast<char>(state >> 24));
        }
    }

    std::string header;
    ImageOptimizer::appendPngUInt32(header, width);
    ImageOptimizer::appendPngUInt32(header, height);
    header.append("\x08\x02\x00\x00\x00", 5);
    png.chunks.push_back({"IHDR", header});
    png.chunks.push_back({"IEND", ""});

    uLongf compressedSize = compressBound(
        static_cast<uLong>(png.decoded.size())
    );
    std::string compressed(static_cast<size_t>(compressedSize), '\0');
    compress2(
        reinterpret_cast<Bytef*>(compressed.data()),
        &compressedSize,
        reinterpret_cast<const Bytef*>(png.decoded.data()),
        static_cast<uLong>(png.decoded.size()),
        Z_BEST_COMPRESSION
    );
    compressed.resize(static_cast<size_t>(compressedSize));

    png.source.assign("\x89PNG\r\n\x1a\n", 8);
    ImageOptimizer::appendPngChunk(png.source, "IHDR", header);
    ImageOptimizer::appendPngChunk(png.source, "IDAT", compressed);
    ImageOptimizer::appendPngChunk(png.source, "IEND", "");
    return png;
}

}

int main() {
    const std::filesystem::path tempDirectory =
        std::filesystem::temp_directory_path() /
        ("compress2go_native_test_" + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()
        ));
    std::error_code ec;
    std::filesystem::create_directory(tempDirectory, ec);
    if (ec) {
        std::cerr << "Could not prepare native optimizer test directory.\n";
        return 1;
    }

    const std::string sourcePdf = makeCompressiblePdf();
    if (PdfOptimizer::execute("qpdf --version > NUL 2>&1") == 0) {
        const NativeOptimizer::Result optimizedPdf =
            NativeOptimizer::optimize(
                sourcePdf, "sample.pdf", tempDirectory
            );
        if (!check(
                optimizedPdf.success &&
                optimizedPdf.supported &&
                optimizedPdf.reduced &&
                optimizedPdf.output.size() < sourcePdf.size(),
                "PDF optimization did not produce a smaller native file."
            )) {
            std::filesystem::remove_all(tempDirectory, ec);
            return 1;
        }
    } else {
        std::cout << "Skipped PDF reduction test because qpdf is unavailable.\n";
    }

    const NativeOptimizer::Result invalidPdf =
        NativeOptimizer::optimize(
            "%PDF-1.7\nincomplete", "invalid.pdf", tempDirectory
        );
    if (!check(
            !invalidPdf.success &&
            !invalidPdf.reduced &&
            invalidPdf.output.empty() &&
            !invalidPdf.error.empty(),
            "Unsupported PDF was returned as an optimized copy."
        )) {
        std::filesystem::remove_all(tempDirectory, ec);
        return 1;
    }

    const TestPng highEntropyPng = makeHighEntropyPng(128, 128);
    std::string smallerPng;
    if (!check(
            ImageOptimizer::buildDownsampledPng(
                highEntropyPng.source,
                highEntropyPng.chunks,
                1,
                highEntropyPng.decoded,
                128,
                128,
                2,
                8,
                0,
                smallerPng
            ) &&
            smallerPng.size() < highEntropyPng.source.size() &&
            ImageOptimizer::readPngUInt32(smallerPng, 16) < 128,
            "Lossy PNG downsampling did not produce a smaller image."
        )) {
        std::filesystem::remove_all(tempDirectory, ec);
        return 1;
    }
    const NativeOptimizer::Result optimizedPng =
        NativeOptimizer::optimize(
            highEntropyPng.source, "random.png", tempDirectory
        );
    if (!check(
            optimizedPng.success &&
            optimizedPng.reduced &&
            optimizedPng.output.size() < highEntropyPng.source.size(),
            "Aggressive PNG optimization did not reduce file size."
        )) {
        std::filesystem::remove_all(tempDirectory, ec);
        return 1;
    }

    if (std::system("djpeg -version > NUL 2>&1") == 0 &&
        std::system("cjpeg -version > NUL 2>&1") == 0) {
        const uint32_t jpegWidth = 128;
        const uint32_t jpegHeight = 128;
        std::string ppm =
            "P6\n" + std::to_string(jpegWidth) + " " +
            std::to_string(jpegHeight) + "\n255\n";
        uint32_t randomState = 0x12345678U;
        for (size_t i = 0;
             i < static_cast<size_t>(jpegWidth) * jpegHeight * 3;
             ++i) {
            randomState = randomState * 1664525U + 1013904223U;
            ppm.push_back(static_cast<char>(randomState >> 24));
        }

        const std::filesystem::path ppmPath = tempDirectory / "source.ppm";
        const std::filesystem::path jpegPath = tempDirectory / "source.jpg";
        if (!check(
                NativeOptimizer::writeFile(ppmPath, ppm),
                "Could not write JPEG optimization fixture."
            )) {
            std::filesystem::remove_all(tempDirectory, ec);
            return 1;
        }
        const std::string makeJpegCommand =
            "cjpeg -quality 100 -outfile " +
            PdfOptimizer::quoteArgument(jpegPath.string()) + " " +
            PdfOptimizer::quoteArgument(ppmPath.string()) + " > NUL 2>&1";
        if (!check(
                std::system(makeJpegCommand.c_str()) == 0,
                "Could not encode JPEG optimization fixture."
            )) {
            std::filesystem::remove_all(tempDirectory, ec);
            return 1;
        }

        std::string sourceJpeg;
        if (!check(
                NativeOptimizer::readFile(jpegPath, sourceJpeg),
                "Could not read JPEG optimization fixture."
            )) {
            std::filesystem::remove_all(tempDirectory, ec);
            return 1;
        }
        const NativeOptimizer::Result optimizedJpeg =
            NativeOptimizer::optimize(
                sourceJpeg, "source.jpg", tempDirectory
            );
        if (!check(
                optimizedJpeg.success &&
                optimizedJpeg.reduced &&
                optimizedJpeg.output.size() < sourceJpeg.size(),
                "Aggressive JPEG optimization did not reduce file size."
            )) {
            std::filesystem::remove_all(tempDirectory, ec);
            return 1;
        }
    } else {
        std::cout << "Skipped JPEG reduction test because djpeg/cjpeg are unavailable.\n";
    }

    const std::string alreadyMinifiedSvg =
        "<svg xmlns=\"http://www.w3.org/2000/svg\"/>";
    const NativeOptimizer::Result unoptimizedSvg =
        NativeOptimizer::optimize(
            alreadyMinifiedSvg, "already.svg", tempDirectory
        );
    if (!check(
            !unoptimizedSvg.success &&
            !unoptimizedSvg.reduced &&
            unoptimizedSvg.output.empty() &&
            !unoptimizedSvg.error.empty(),
            "SVG without a size reduction was returned as optimized."
        )) {
        std::filesystem::remove_all(tempDirectory, ec);
        return 1;
    }

    const std::string svg =
        "<svg xmlns=\"http://www.w3.org/2000/svg\">\n"
        "  <rect width=\"4\" height=\"4\" />\n"
        "</svg>\n";
    const NativeOptimizer::Result optimizedSvg =
        NativeOptimizer::optimize(svg, "sample.svg", tempDirectory);
    const bool svgPassed =
        optimizedSvg.success &&
        optimizedSvg.supported &&
        optimizedSvg.reduced &&
        optimizedSvg.output.find('\n') == std::string::npos;
    std::filesystem::remove_all(tempDirectory, ec);
    if (!check(svgPassed, "SVG optimized-copy workflow failed.")) {
        return 1;
    }
    return 0;
}
