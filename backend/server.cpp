#include "httplib.h"
#include "c2g_codec.h"
#include "native_optimizer.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

namespace {

std::string jsonString(const std::string& value) {
    std::ostringstream result;
    for (unsigned char ch : value) {
        if (ch == '"' || ch == '\\') {
            result << '\\' << static_cast<char>(ch);
        } else if (ch < 32) {
            result << "\\u"
                   << std::hex << std::setw(4) << std::setfill('0')
                   << static_cast<unsigned int>(ch)
                   << std::dec;
        } else {
            result << static_cast<char>(ch);
        }
    }
    return result.str();
}

void setError(httplib::Response& response, int status,
              const std::string& message) {
    response.status = status;
    response.set_content(
        "{\"status\":\"error\",\"message\":\"" +
            jsonString(message) + "\"}",
        "application/json"
    );
}

std::string safeSourceName(const std::string& suppliedName) {
    const size_t separator = suppliedName.find_last_of("/\\");
    std::string name = separator == std::string::npos
        ? suppliedName
        : suppliedName.substr(separator + 1);
    if (name.empty() || name.size() > 1024) return "uploaded_file";

    for (char& ch : name) {
        const unsigned char value = static_cast<unsigned char>(ch);
        if (value < 32 || value == 127 || ch == '"') ch = '_';
    }
    return name.empty() ? "uploaded_file" : name;
}

std::string encodeHeaderValue(const std::string& value) {
    std::ostringstream encoded;
    encoded << std::uppercase << std::hex;
    for (unsigned char ch : value) {
        const bool safe =
            (ch >= 'a' && ch <= 'z') ||
            (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') ||
            ch == '.' || ch == '_' || ch == '-';
        if (safe) {
            encoded << static_cast<char>(ch);
        } else {
            encoded << '%' << std::setw(2) << std::setfill('0')
                    << static_cast<unsigned int>(ch);
        }
    }
    return encoded.str();
}

std::string nativeContentType(const std::string& filename) {
    std::string extension = std::filesystem::path(filename).extension().string();
    std::transform(
        extension.begin(),
        extension.end(),
        extension.begin(),
        [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        }
    );
    if (extension == ".pdf") return "application/pdf";
    if (extension == ".png") return "image/png";
    if (extension == ".svg") return "image/svg+xml";
    if (extension == ".jpg" || extension == ".jpeg") return "image/jpeg";
    return "application/octet-stream";
}

}

int main() {
    httplib::Server server;
    server.set_default_headers({
        {"Access-Control-Allow-Origin", "http://127.0.0.1:3000"},
        {"Access-Control-Allow-Methods", "GET, POST, OPTIONS"},
        {"Access-Control-Allow-Headers", "Content-Type"}
    });

    server.Options("/compress", [](const httplib::Request&,
                                   httplib::Response& response) {
        response.status = 204;
    });
    server.Options("/decompress", [](const httplib::Request&,
                                     httplib::Response& response) {
        response.status = 204;
    });

    server.Get("/health", [](const httplib::Request&,
                             httplib::Response& response) {
        response.set_content(
            R"({"status":"success","codec":"C2G1","message":"Compress2Go custom DAA codec is running"})",
            "application/json"
        );
    });

    server.Post("/compress", [](const httplib::Request& request,
                                httplib::Response& response) {
        if (!request.form.has_file("file")) {
            setError(response, 400, "Upload a file using field name 'file'.");
            return;
        }

        const auto& uploaded = request.form.get_file("file");
        std::string lowerFilename = uploaded.filename;
        std::transform(
            lowerFilename.begin(),
            lowerFilename.end(),
            lowerFilename.begin(),
            [](unsigned char ch) {
                return static_cast<char>(std::tolower(ch));
            }
        );
        if (lowerFilename.size() >= 4 &&
            lowerFilename.substr(lowerFilename.size() - 4) == ".c2g") {
            setError(
                response, 400,
                "Choose a source file, not an existing .c2g archive."
            );
            return;
        }

        std::string archive;
        std::string error;
        const std::string sourceName = safeSourceName(uploaded.filename);
        if (!C2GCodec::compress(
                uploaded.content, sourceName, archive, error
            )) {
            setError(response, 422, error);
            return;
        }

        const uint64_t originalSize = uploaded.content.size();
        const uint64_t archiveSize = archive.size();
        const double savedPercent = originalSize > 0
            ? 100.0 *
                (static_cast<double>(originalSize) -
                 static_cast<double>(archiveSize)) /
                static_cast<double>(originalSize)
            : 0.0;

        response.set_content(archive, "application/octet-stream");
        response.set_header(
            "Content-Disposition",
            "attachment; filename=\"compressed.c2g\""
        );
        response.set_header("X-Original-Size", std::to_string(originalSize));
        response.set_header("X-Compressed-Size", std::to_string(archiveSize));
        response.set_header(
            "X-Space-Saved-Percent", std::to_string(savedPercent)
        );
        response.set_header(
            "Access-Control-Expose-Headers",
            "Content-Disposition, X-Original-Size, X-Compressed-Size, "
            "X-Space-Saved-Percent"
        );

        std::cout << "Custom archive created: " << sourceName
                  << " | " << originalSize << " -> "
                  << archiveSize << " bytes\n";
    });

    server.Post("/decompress", [](const httplib::Request& request,
                                  httplib::Response& response) {
        if (!request.form.has_file("file")) {
            setError(
                response, 400,
                "Upload a .c2g archive using field name 'file'."
            );
            return;
        }

        const auto& uploaded = request.form.get_file("file");
        std::string restored;
        std::string originalName;
        std::string error;
        if (!C2GCodec::decompress(
                uploaded.content, restored, originalName, error
            )) {
            setError(response, 400, error);
            return;
        }

        const bool optimizedCopy =
            request.form.has_field("optimizedCopy") &&
            request.form.get_field("optimizedCopy") == "true";
        std::string outputData = restored;
        std::string contentType = "application/octet-stream";
        std::string optimizationMessage;
        bool optimizationReduced = false;
        if (optimizedCopy) {
            const std::filesystem::path tempDirectory =
                std::filesystem::current_path() / "backend" / "temp";
            const NativeOptimizer::Result optimized =
                NativeOptimizer::optimize(
                    restored, originalName, tempDirectory
                );
            if (!optimized.success || !optimized.reduced ||
                optimized.output.size() >= restored.size()) {
                const std::string optimizationError =
                    optimized.error.empty()
                        ? "No smaller native-format copy was produced. Exact restore is still available."
                        : optimized.error;
                setError(response, 422, optimizationError);
                return;
            }
            outputData = optimized.output;
            contentType = nativeContentType(originalName);
            optimizationMessage = optimized.message;
            optimizationReduced = optimized.reduced;
        }

        response.set_content(outputData, contentType);
        response.set_header(
            "Content-Disposition",
            "attachment; filename=\"restored_file\""
        );
        response.set_header(
            "X-Restored-Filename", encodeHeaderValue(originalName)
        );
        if (optimizedCopy) {
            response.set_header(
                "X-Original-Size", std::to_string(restored.size())
            );
            response.set_header(
                "X-Optimized-Size", std::to_string(outputData.size())
            );
            response.set_header(
                "X-Optimization-Reduced",
                optimizationReduced ? "true" : "false"
            );
            response.set_header(
                "X-Optimization-Message",
                encodeHeaderValue(optimizationMessage)
            );
        }
        response.set_header(
            "Access-Control-Expose-Headers",
            optimizedCopy
                ? "Content-Disposition, X-Restored-Filename, "
                  "X-Original-Size, X-Optimized-Size, "
                  "X-Optimization-Reduced, X-Optimization-Message"
                : "Content-Disposition, X-Restored-Filename"
        );
        std::cout << (optimizedCopy
                ? "Optimized archive restored: "
                : "Exact archive restored: ")
                  << originalName << " | " << restored.size()
                  << " -> " << outputData.size() << " bytes\n";
    });

    std::cout << "Compress2Go custom DAA backend starting...\n";
    std::cout << "Health check: http://localhost:8080/health\n";
    std::cout << "Compress endpoint: POST http://localhost:8080/compress\n";
    std::cout << "Restore endpoint: POST http://localhost:8080/decompress\n";
    if (!server.listen("127.0.0.1", 8080)) {
        std::cerr << "Could not start server on port 8080.\n";
        return 1;
    }
    return 0;
}
