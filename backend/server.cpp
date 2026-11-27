
#include "httplib.h"
#include "huffman.h"
#include "image_optimizer.h"
#include "pdf_optimizer.h"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <fstream>
#include <iterator>
#include <string>
#include <filesystem>
#include <chrono>
#include <cstdint>

namespace fs = std::filesystem;

int main() {
    httplib::Server server;

    // Allow the local dashboard to communicate with the backend.
    server.set_default_headers({
        {"Access-Control-Allow-Origin", "http://127.0.0.1:3000"},
        {"Access-Control-Allow-Methods", "GET, POST, OPTIONS"},
        {"Access-Control-Allow-Headers", "Content-Type"}
    });

    // Handle browser CORS preflight requests.
    server.Options("/compress", [](const httplib::Request& req,
                                   httplib::Response& res) {
        res.status = 204;
    });

    server.Options("/decompress", [](const httplib::Request& req,
                                     httplib::Response& res) {
        res.status = 204;
    });

    server.Options("/optimize-pdf",
    [](const httplib::Request& req,
       httplib::Response& res) {

        res.status = 204;
    });

    server.Options("/compress-image",
    [](const httplib::Request& req,
       httplib::Response& res) {

        res.status = 204;
    });

    // Health check.
    server.Get("/health", [](const httplib::Request& req,
                             httplib::Response& res) {
        res.set_content(
            R"({"status":"success","message":"Compress2Go backend is running"})",
            "application/json"
        );
    });


    
// ========================================
// PDF OPTIMIZATION API
// ========================================

auto optimizePdfHandler =
    [](const httplib::Request& req,
       httplib::Response& res) {

    // Check uploaded file.
    if (!req.form.has_file("file")) {

        res.status = 400;

        res.set_content(
            R"({"status":"error","message":"No PDF uploaded"})",
            "application/json"
        );

        return;
    }

    const auto& uploaded = req.form.get_file("file");

    // Generate unique temporary filename.
    auto id = std::chrono::steady_clock::now()
                  .time_since_epoch().count();

    fs::path tempDir =
        fs::current_path() / "backend" / "temp";

    try {
        fs::create_directories(tempDir);
    }
    catch (...) {
        res.status = 500;
        res.set_content(
            R"({"status":"error","message":"Cannot create temp directory"})",
            "application/json"
        );
        return;
    }

    std::string token = std::to_string(id);

    fs::path inputPath =
        tempDir / (token + "_input.pdf");

    fs::path outputPath =
        tempDir / (token + "_output.pdf");

    // Save uploaded PDF.
    {
        std::ofstream input(
            inputPath,
            std::ios::binary
        );

        if (!input) {
            res.status = 500;
            res.set_content(
                R"({"status":"error","message":"Cannot save input PDF"})",
                "application/json"
            );
            return;
        }

        input.write(
            uploaded.content.data(),
            static_cast<std::streamsize>(
                uploaded.content.size()
            )
        );

        if (!input) {
            input.close();
            fs::remove(inputPath);

            res.status = 500;
            res.set_content(
                R"({"status":"error","message":"PDF write failed"})",
                "application/json"
            );
            return;
        }
    }

    // Call optimization engine.
    auto result = PdfOptimizer::optimize(
        inputPath,
        outputPath,
        tempDir
    );

    fs::remove(inputPath);

    if (!result.success) {

        fs::remove(outputPath);

        res.status = 422;

        res.set_content(
            std::string(
                "{\"status\":\"error\",\"message\":\""
            ) + result.error + "\"}",
            "application/json"
        );

        return;
    }

    // Read optimized PDF.
    std::ifstream output(
        outputPath,
        std::ios::binary
    );

    std::string pdfData(
        (std::istreambuf_iterator<char>(output)),
        std::istreambuf_iterator<char>()
    );

    output.close();

    fs::remove(outputPath);

    if (pdfData.empty()) {
        res.status = 500;
        res.set_content(
            R"({"status":"error","message":"Output PDF is empty"})",
            "application/json"
        );
        return;
    }

    // Calculate reduction percentage.
    double saved = 0.0;

    if (result.originalSize > 0) {
        saved =
            100.0 *
            (static_cast<double>(result.originalSize) -
             static_cast<double>(result.outputSize)) /
            static_cast<double>(result.originalSize);
    }

    std::string filename =
        "optimized_document.pdf";

    res.set_content(
        pdfData,
        "application/pdf"
    );

    res.set_header(
        "Content-Disposition",
        "attachment; filename=\"" + filename + "\""
    );

    res.set_header(
        "X-Original-Size",
        std::to_string(result.originalSize)
    );

    res.set_header(
        "X-Optimized-Size",
        std::to_string(result.outputSize)
    );

    res.set_header(
        "X-Space-Saved-Percent",
        std::to_string(saved)
    );

    res.set_header(
        "X-Compression-Reduced",
        result.reduced ? "true" : "false"
    );

    res.set_header(
        "Access-Control-Expose-Headers",
        "Content-Disposition, X-Original-Size, "
        "X-Optimized-Size, X-Space-Saved-Percent, "
        "X-Compression-Reduced"
    );

    std::cout
        << "PDF optimization completed. "
        << "Original: " << result.originalSize
        << " bytes, Output: " << result.outputSize
        << " bytes, Saved: " << saved << "%\n";
};

server.Post("/optimize-pdf", optimizePdfHandler);

// Compress supported image formats while keeping their native extensions.
server.Post("/compress-image",
    [](const httplib::Request& req,
       httplib::Response& res) {

    if (!req.form.has_file("file")) {
        res.status = 400;
        res.set_content(
            R"({"status":"error","message":"Upload an image using field name 'file'"})",
            "application/json"
        );
        return;
    }

    const auto& uploaded = req.form.get_file("file");
    std::string extension =
        fs::path(uploaded.filename).extension().string();
    std::transform(
        extension.begin(),
        extension.end(),
        extension.begin(),
        [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        }
    );

    if (extension != ".jpg" && extension != ".jpeg" &&
        extension != ".png" &&
        extension != ".svg") {
        res.status = 415;
        res.set_content(
            R"({"status":"error","message":"Supported image formats are JPG, JPEG, PNG, and SVG"})",
            "application/json"
        );
        return;
    }

    const auto id =
        std::chrono::steady_clock::now()
            .time_since_epoch().count();
    const std::string token = std::to_string(id);
    const fs::path tempDir =
        fs::current_path() / "backend" / "temp";

    try {
        fs::create_directories(tempDir);
    } catch (const fs::filesystem_error&) {
        res.status = 500;
        res.set_content(
            R"({"status":"error","message":"Could not create temporary directory"})",
            "application/json"
        );
        return;
    }

    const fs::path inputPath =
        tempDir / (token + "_image" + extension);
    const fs::path outputPath =
        tempDir / (token + "_optimized" + extension);

    {
        std::ofstream input(inputPath, std::ios::binary);
        if (!input) {
            res.status = 500;
            res.set_content(
                R"({"status":"error","message":"Could not save uploaded image"})",
                "application/json"
            );
            return;
        }

        input.write(
            uploaded.content.data(),
            static_cast<std::streamsize>(uploaded.content.size())
        );
        if (!input) {
            input.close();
            fs::remove(inputPath);
            res.status = 500;
            res.set_content(
                R"({"status":"error","message":"Failed to write uploaded image"})",
                "application/json"
            );
            return;
        }
    }

    const auto result = ImageOptimizer::optimize(
        inputPath,
        outputPath,
        tempDir,
        extension
    );
    fs::remove(inputPath);

    if (!result.success) {
        fs::remove(outputPath);
        res.status = 422;
        res.set_content(
            std::string(
                "{\"status\":\"error\",\"message\":\""
            ) + result.error + "\"}",
            "application/json"
        );
        return;
    }

    std::ifstream output(outputPath, std::ios::binary);
    std::string imageData(
        (std::istreambuf_iterator<char>(output)),
        std::istreambuf_iterator<char>()
    );
    output.close();
    fs::remove(outputPath);

    if (imageData.empty()) {
        res.status = 500;
        res.set_content(
            R"({"status":"error","message":"Optimized image output is empty"})",
            "application/json"
        );
        return;
    }

    const double saved = result.originalSize > 0
        ? 100.0 *
            (static_cast<double>(result.originalSize) -
             static_cast<double>(result.outputSize)) /
            static_cast<double>(result.originalSize)
        : 0.0;
    const std::string contentType = extension == ".svg"
        ? "image/svg+xml"
        : extension == ".png"
            ? "image/png"
            : "image/jpeg";

    res.set_content(imageData, contentType);
    res.set_header(
        "Content-Disposition",
        "attachment; filename=\"compressed_image" + extension + "\""
    );
    res.set_header("X-Original-Size", std::to_string(result.originalSize));
    res.set_header("X-Optimized-Size", std::to_string(result.outputSize));
    res.set_header("X-Space-Saved-Percent", std::to_string(saved));
    res.set_header(
        "X-Compression-Reduced",
        result.reduced ? "true" : "false"
    );
    res.set_header(
        "Access-Control-Expose-Headers",
        "Content-Disposition, X-Original-Size, X-Optimized-Size, "
        "X-Space-Saved-Percent, X-Compression-Reduced"
    );

    std::cout << "Image optimization completed: " << uploaded.filename
              << " | " << result.originalSize << " -> "
              << result.outputSize << " bytes | Saved: "
              << saved << "%\n";
});

    // Compress an uploaded file.
    server.Post("/compress", [&optimizePdfHandler](
                                const httplib::Request& req,
                                httplib::Response& res) {
        if (!req.form.has_file("file")) {
            res.status = 400;
            res.set_content(
                R"({"status":"error","message":"Upload a file using field name 'file'"})",
                "application/json"
            );
            return;
        }

        const auto& uploaded = req.form.get_file("file");
        std::string extension =
            fs::path(uploaded.filename).extension().string();
        std::transform(
            extension.begin(),
            extension.end(),
            extension.begin(),
            [](unsigned char ch) {
                return static_cast<char>(std::tolower(ch));
            }
        );

        if (extension == ".pdf") {
            optimizePdfHandler(req, res);
            return;
        }

        const auto id =
            std::chrono::steady_clock::now()
                .time_since_epoch().count();

        fs::path tempDir =
            fs::current_path() / "backend" / "temp";

        try {
            fs::create_directories(tempDir);
        } catch (...) {
            res.status = 500;
            res.set_content(
                R"({"status":"error","message":"Could not create temporary directory"})",
                "application/json"
            );
            return;
        }

        fs::path inputPath =
            tempDir / (std::to_string(id) + ".input");

        fs::path outputPath =
            tempDir / (std::to_string(id) + ".huf");

        {
            std::ofstream input(inputPath, std::ios::binary);

            if (!input) {
                res.status = 500;
                res.set_content(
                    R"({"status":"error","message":"Could not save uploaded file"})",
                    "application/json"
                );
                return;
            }

            input.write(
                uploaded.content.data(),
                static_cast<std::streamsize>(
                    uploaded.content.size()
                )
            );

            if (!input) {
                input.close();
                fs::remove(inputPath);

                res.status = 500;
                res.set_content(
                    R"({"status":"error","message":"Failed to write uploaded file"})",
                    "application/json"
                );
                return;
            }
        }

        uint64_t originalSize = 0;
        uint64_t compressedSize = 0;

        bool success = Huffman::compressFile(
            inputPath.string(),
            outputPath.string(),
            originalSize,
            compressedSize
        );

        fs::remove(inputPath);

        if (!success) {
            fs::remove(outputPath);

            res.status = 500;
            res.set_content(
                R"({"status":"error","message":"Compression failed"})",
                "application/json"
            );
            return;
        }

        std::ifstream output(outputPath, std::ios::binary);

        std::string compressedData(
            (std::istreambuf_iterator<char>(output)),
            std::istreambuf_iterator<char>()
        );

        output.close();
        fs::remove(outputPath);

        if (compressedData.size() != compressedSize) {
            res.status = 500;
            res.set_content(
                R"({"status":"error","message":"Could not read compressed output"})",
                "application/json"
            );
            return;
        }

        double ratio = originalSize == 0
            ? 0.0
            : 100.0 * static_cast<double>(compressedSize)
                    / static_cast<double>(originalSize);

        double saved = originalSize == 0
            ? 0.0
            : 100.0 - ratio;

        std::cout << "Compressed upload: " << uploaded.filename
                  << " | Original: " << originalSize
                  << " bytes | Compressed: " << compressedSize
                  << " bytes\n";

        res.set_content(
            compressedData,
            "application/octet-stream"
        );

        res.set_header(
            "Content-Disposition",
            "attachment; filename=\"compressed.huf\""
        );

        res.set_header(
            "X-Original-Size",
            std::to_string(originalSize)
        );

        res.set_header(
            "X-Compressed-Size",
            std::to_string(compressedSize)
        );

        res.set_header(
            "X-Space-Saved-Percent",
            std::to_string(saved)
        );

        res.set_header(
            "Access-Control-Expose-Headers",
            "Content-Disposition, X-Original-Size, "
            "X-Compressed-Size, X-Space-Saved-Percent"
        );
    });

    // Decompress an uploaded HUF2 file.
    server.Post("/decompress", [](const httplib::Request& req,
                                  httplib::Response& res) {
        if (!req.form.has_file("file")) {
            res.status = 400;
            res.set_content(
                R"({"status":"error","message":"Upload a compressed file using field name 'file'"})",
                "application/json"
            );
            return;
        }

        const auto& uploaded = req.form.get_file("file");

        const auto id =
            std::chrono::steady_clock::now()
                .time_since_epoch().count();

        fs::path tempDir =
            fs::current_path() / "backend" / "temp";

        try {
            fs::create_directories(tempDir);
        } catch (...) {
            res.status = 500;
            res.set_content(
                R"({"status":"error","message":"Could not create temporary directory"})",
                "application/json"
            );
            return;
        }

        fs::path inputPath =
            tempDir / (std::to_string(id) + ".input.huf");

        fs::path outputPath =
            tempDir / (std::to_string(id) + ".restored");

        {
            std::ofstream input(inputPath, std::ios::binary);

            if (!input) {
                res.status = 500;
                res.set_content(
                    R"({"status":"error","message":"Could not save uploaded file"})",
                    "application/json"
                );
                return;
            }

            input.write(
                uploaded.content.data(),
                static_cast<std::streamsize>(
                    uploaded.content.size()
                )
            );

            if (!input) {
                input.close();
                fs::remove(inputPath);

                res.status = 500;
                res.set_content(
                    R"({"status":"error","message":"Failed to write uploaded file"})",
                    "application/json"
                );
                return;
            }
        }

        bool success = Huffman::decompressFile(
            inputPath.string(),
            outputPath.string()
        );

        fs::remove(inputPath);

        if (!success) {
            fs::remove(outputPath);

            res.status = 400;
            res.set_content(
                R"({"status":"error","message":"Invalid or corrupted HUF2 file"})",
                "application/json"
            );
            return;
        }

        std::ifstream restored(
            outputPath,
            std::ios::binary
        );

        if (!restored) {
            fs::remove(outputPath);

            res.status = 500;
            res.set_content(
                R"({"status":"error","message":"Could not read restored file"})",
                "application/json"
            );
            return;
        }

        std::string restoredData(
            (std::istreambuf_iterator<char>(restored)),
            std::istreambuf_iterator<char>()
        );

        restored.close();
        fs::remove(outputPath);

        std::cout << "Decompressed upload: "
                  << uploaded.filename
                  << " | Restored: "
                  << restoredData.size()
                  << " bytes\n";

        res.set_content(
            restoredData,
            "application/octet-stream"
        );

        res.set_header(
            "Content-Disposition",
            "attachment; filename=\"restored_file\""
        );

        res.set_header(
            "Access-Control-Expose-Headers",
            "Content-Disposition"
        );
    });

    std::cout << "Compress2Go backend starting...\n";
    std::cout << "Health check: http://localhost:8080/health\n";
    std::cout << "Compress endpoint: POST http://localhost:8080/compress\n";
    std::cout << "Image endpoint: POST http://localhost:8080/compress-image\n";
    std::cout << "Decompress endpoint: POST http://localhost:8080/decompress\n";

    if (!server.listen("127.0.0.1", 8080)) {
        std::cerr << "Could not start server on port 8080.\n";
        return 1;
    }

    return 0;
}
