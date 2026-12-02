#ifndef ZSTD_FRAME_H
#define ZSTD_FRAME_H

#include <zstd.h>

#include <algorithm>
#include <cstddef>
#include <new>
#include <stdexcept>
#include <string>

namespace ZstdFrame {

inline bool compress(
    const std::string& input,
    std::string& output,
    std::string& error
) {
    output.clear();
    error.clear();

    const std::size_t bound = ZSTD_compressBound(input.size());
    if (ZSTD_isError(bound) || bound == 0 || bound > output.max_size()) {
        error = "Input is too large for Zstandard compression.";
        return false;
    }

    try {
        output.resize(bound);
    } catch (const std::bad_alloc&) {
        error = "Insufficient memory while creating the Zstandard frame.";
        return false;
    } catch (const std::length_error&) {
        error = "Input is too large for Zstandard compression.";
        return false;
    }

    const std::size_t compressedSize = ZSTD_compress(
        &output[0],
        output.size(),
        input.data(),
        input.size(),
        ZSTD_CLEVEL_DEFAULT
    );
    if (ZSTD_isError(compressedSize)) {
        output.clear();
        error = ZSTD_getErrorName(compressedSize);
        return false;
    }

    output.resize(compressedSize);
    return true;
}

inline bool decompress(
    const std::string& input,
    std::string& output,
    std::string& error
) {
    output.clear();
    error.clear();

    ZSTD_DStream* stream = ZSTD_createDStream();
    if (!stream) {
        error = "Could not allocate a Zstandard decompression context.";
        return false;
    }

    const std::size_t initResult = ZSTD_initDStream(stream);
    if (ZSTD_isError(initResult)) {
        error = ZSTD_getErrorName(initResult);
        ZSTD_freeDStream(stream);
        return false;
    }

    ZSTD_inBuffer inBuffer = {input.data(), input.size(), 0};
    char chunk[64 * 1024];
    std::size_t remaining = 1;
    bool completedFrame = false;

    try {
        while (inBuffer.pos < inBuffer.size || remaining != 0) {
            ZSTD_outBuffer outBuffer = {chunk, sizeof(chunk), 0};
            const std::size_t previousInputPosition = inBuffer.pos;
            remaining = ZSTD_decompressStream(
                stream,
                &outBuffer,
                &inBuffer
            );

            if (ZSTD_isError(remaining)) {
                error = ZSTD_getErrorName(remaining);
                output.clear();
                ZSTD_freeDStream(stream);
                return false;
            }

            if (outBuffer.pos > output.max_size() - output.size()) {
                error = "Restored data exceeds the supported file size.";
                output.clear();
                ZSTD_freeDStream(stream);
                return false;
            }
            output.append(chunk, outBuffer.pos);

            if (remaining == 0) {
                completedFrame = true;
                if (inBuffer.pos == inBuffer.size) {
                    break;
                }

                const std::size_t resetResult = ZSTD_initDStream(stream);
                if (ZSTD_isError(resetResult)) {
                    error = ZSTD_getErrorName(resetResult);
                    output.clear();
                    ZSTD_freeDStream(stream);
                    return false;
                }
                remaining = 1;
                completedFrame = false;
            } else if (inBuffer.pos == previousInputPosition &&
                       outBuffer.pos == 0) {
                error = "Truncated or invalid Zstandard frame.";
                output.clear();
                ZSTD_freeDStream(stream);
                return false;
            }
        }
    } catch (const std::bad_alloc&) {
        error = "Insufficient memory while restoring the Zstandard frame.";
        output.clear();
        ZSTD_freeDStream(stream);
        return false;
    } catch (const std::length_error&) {
        error = "Restored data exceeds the supported file size.";
        output.clear();
        ZSTD_freeDStream(stream);
        return false;
    }

    ZSTD_freeDStream(stream);
    if (!completedFrame) {
        output.clear();
        error = "No complete Zstandard frame was found.";
        return false;
    }
    return true;
}

} // namespace ZstdFrame

#endif
