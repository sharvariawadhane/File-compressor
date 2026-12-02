# Compress2Go: Custom DAA Compression Design

## 1. Product behavior

The primary compression workflow creates a custom `.c2g` archive for any input file, including PDFs and images. **Exact restore** reconstructs the original bytes and filename. A separate **optimized native copy** path is available for PDFs and supported images; it returns a file only when it is strictly smaller than the exact restore.

The custom archive codec is implemented in [`backend/c2g_codec.h`](backend/c2g_codec.h) and used by [`backend/server.cpp`](backend/server.cpp). Its LZ matching, DP parsing, rANS entropy coding, and archive format are implemented in project code. The optional native-copy path is in [`backend/native_optimizer.h`](backend/native_optimizer.h). PNG recompression uses custom filter selection followed by zlib Deflate, with pixel downsampling as a lossy fallback; JPEG re-encoding invokes `djpeg`/`cjpeg`; PDF optimization uses qpdf candidates in [`backend/pdf_optimizer.h`](backend/pdf_optimizer.h).

## 2. Archive structure

An archive contains a `C2G1` signature, the original byte count, the source filename, and a sequence of independently encoded blocks. Each block contains its uncompressed size, encoding mode, token/model sizes, and a CRC-32 checksum.

- A raw block stores its source bytes directly.
- A compressed block stores a sparse rANS frequency model, the rANS token stream, and match length/distance varints.

Blocks are at most 64 KiB. Match history is reset at every block boundary, limiting memory and making corruption local to a block.

## 3. Compression algorithms

### 3.1 Bounded LZ match search

For each block, a three-byte hash maps to a chain of prior positions. At most 64 recent matching candidates are checked at each position, within a 65,535-byte distance. The longest match is retained, up to 258 bytes. This is a bounded hash-chain search: candidate traversal is greedy, while tokenization is decided separately by dynamic programming.

### 3.2 Dynamic-programming token parser

The parser works backward from the end of the block. At each position, it compares emitting one literal with emitting a match of each available length:

`cost[i] = min(8 + cost[i+1], 8*(1 + varintBytes(length) + varintBytes(distance)) + cost[i+length])`

Backpointers record the selected literal or match length, then a forward pass emits the token sequence. These are estimated bit costs; they are not the exact rANS output size. The complete compressed representation is compared with the raw block, and raw bytes are stored whenever coding would increase its size.

### 3.3 rANS entropy coding

The codec counts the 256 possible literal symbols plus one match marker, normalizes active frequencies to a total of 4096, and encodes the token stream with a 12-bit rANS model. The model is stored per block so the decoder can rebuild the same state table without external dictionaries.

### 3.4 Correctness and error handling

Decompression validates the archive signature, filename, block sizes, rANS model, token stream, match distances, output length, and each block checksum. Match copying supports overlapping references, as required by LZ-style back-references. Invalid or truncated archives return an error rather than partial output.

## 4. Complexity

Let `B` be the uncompressed block size (`B <= 65,536`), `K` the candidate-chain limit (`64`), `L` the maximum match length (`258`), and `T` the token count.

- Match search: worst case `O(B*K*L)`, because each candidate may compare up to `L` bytes. The fixed candidate and match caps bound work per input position.
- Dynamic-programming parse: `O(B*L)`, considering up to `L` match lengths at each position.
- Frequency normalization: `O(T + A log A)`, where `A <= 257` is the number of active symbols.
- rANS encode/decode and token emission: `O(T)` expected/linear passes over the token stream.
- Total per block: `O(B*K*L + T + A log A)`. Since `K`, `L`, and `A` are fixed implementation limits, this is linear in block size asymptotically, with a potentially large worst-case constant. The encoder processes blocks sequentially.
- Working space per block: `O(B + A)` for match links, DP costs/backpointers, tokens, and the frequency model.
- Application memory: `O(N + M)` for buffered request/archive data and output, where `N` is input/archive size and `M` is restored size. The web server currently buffers uploads and responses rather than streaming them end-to-end.

The raw-block fallback prevents individual blocks from expanding due to their token representation, but archive headers and filename metadata can still make small files or already-compressed content larger overall.

## 5. Optional optimized native copy

Exact restore remains the default. The separate optimized-copy mode performs format-specific work on the restored bytes:

- **PDF:** The qpdf optimizer validates the source, then tries candidates that compress streams, recompress Flate streams at level 9, and optimize embedded images at progressively lower JPEG qualities (75, 50, 30, and 15). It validates each candidate and selects the smallest. Embedded JPEGs may be recompressed lossily. If qpdf is unavailable, the PDF is invalid, or no candidate is strictly smaller, optimized restore reports an error instead of returning a same-size copy.
- **PNG:** The native image optimizer first evaluates the greedy and dynamic-programming row-filter strategies and uses zlib Deflate. If lossless recompression is not smaller, supported 8-bit grayscale, grayscale-alpha, RGB, or RGBA non-interlaced PNGs are repeatedly downsampled until a smaller PNG is produced. This fallback is lossy and can substantially reduce resolution. Other PNG variants that cannot be losslessly reduced report an error.
- **JPEG:** `djpeg`/`cjpeg` try progressively lower qualities and decoded resolutions, validate each candidate, and use the smallest one. This can substantially reduce image quality and resolution; metadata markers are preserved. The utilities must be installed and available in `PATH`. If no candidate is smaller, optimized restore reports an error.
- **SVG:** The project’s scanner removes safe formatting whitespace while preserving text-sensitive content. If minification does not shrink the file, optimized restore reports that no smaller copy was produced.

The smaller-copy operation is not exact restoration: it creates a separate native-format derivative. The server and frontend both enforce that its output is smaller than the exact restore. Aggressive loss is used only as a fallback; the archive remains unchanged, so exact restore is still available. No optimizer can guarantee a smaller valid file for every possible input (for example, tiny or already-minimal files); in those cases the request fails rather than returning a same-size result.

## 6. Design choices and limits

- **Modern entropy coder:** rANS replaces the previous library-backed Zstandard path and does not use Huffman coding in this custom format.
- **DAA concepts:** bounded greedy hash-chain candidate search, dynamic programming over match/literal decisions, and per-block frequency normalization for entropy coding.
- **Native derivative dependencies:** the custom archive path uses no compression library. Optional PDF optimization requires qpdf; PNG optimization uses zlib; standalone JPEG optimization uses `djpeg`/`cjpeg`.
- **Native file formats:** PDFs and images are compressed as opaque byte streams. They retain exact content inside the archive, but the `.c2g` result is not directly viewable as a PDF or image.
- **Not Zstandard-compatible:** `.c2g` is a project-specific format and cannot be opened by a Zstandard decoder.
- **Compression ratio:** the bounded match search and DP cost model favor predictable runtime and simple analysis, not a guarantee of matching Zstandard's compression ratio or speed.
- **Integrity:** CRC-32 detects accidental block corruption; it is not a cryptographic authenticity mechanism.
