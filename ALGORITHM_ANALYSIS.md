# Compress2Go: Design and Analysis of Algorithms

## 1. Problem and design

Compress2Go reduces file size using a strategy suited to the input format:

- General files use lossless Huffman coding in a `.huf` archive.
- PDFs are optimized by generating and validating alternative PDF encodings.
- PNG images are recompressed losslessly by selecting scanline filters and applying zlib Deflate.
- JPEG images use quality-based recompression, which can be lossy.
- SVG files are reduced by removing safe formatting whitespace.

The file format is preserved for PDF and supported image workflows. Generic files use an archive because Huffman output is not itself a valid PDF, DOCX, or other native document.

## 2. Huffman coding

### Algorithm design

The compressor counts the frequency of each possible byte, inserts each non-zero frequency into a min-priority queue, and repeatedly removes and merges the two least-frequent nodes. This is the greedy choice: those symbols receive the deepest sibling leaves in an optimal binary prefix-code tree. Traversing left/right edges assigns `0`/`1` code bits. The tree and original byte count are stored with the bitstream.

The input is read once to count frequencies and a second time to encode, avoiding storage of the whole source file in the core compressor. If the encoded tree, header, and payload would not beat the source size, the implementation writes a raw lossless payload instead.

### Correctness

Every symbol is a leaf in the binary tree. No leaf can be an ancestor of another leaf, so the generated codes are prefix-free and can be decoded uniquely. The priority-queue greedy merge rule is the standard optimal construction for a binary prefix code with the observed symbol frequencies. Both the Huffman representation and raw fallback preserve every input byte.

### Complexity

Let `N` be the number of input bytes and `K` the number of distinct byte values (`K <= 256`).

- Frequency counting and encoding: `O(N)` across two passes.
- Priority-queue construction: `O(K log K)`.
- Code-table construction/storage: `O(K^2)` in the worst case because code strings can have length `O(K)`.
- Total core time: `O(N + K log K + K^2)`. Since `K <= 256`, the alphabet-dependent terms are bounded for this byte-oriented implementation.
- Auxiliary space: `O(K^2)` worst case for the tree traversal and stored code strings, plus fixed-size tables and I/O buffers. The alphabet is bounded to 256 byte values.

## 3. PNG filter optimization

### Algorithm design

The optimizer parses and validates PNG chunks, concatenates image-data chunks, and inflates the scanlines. For each scanline it reconstructs the original bytes using the existing filter, evaluates the five PNG predictors (None, Sub, Up, Average, Paeth), and chooses the filter with the lowest sum of absolute signed residuals. It then Deflates the selected scanlines, creates a new IDAT chunk with a recalculated CRC, and retains the other chunks.

### Correctness and trade-offs

PNG predictors are reversible transforms. Reconstructing the pixels before evaluating new filters means the selected representation decodes to the same pixel bytes. Ancillary chunks are retained. The residual score is a heuristic: it estimates a filter's usefulness to Deflate, but does not guarantee a globally minimum-size PNG. The original image is retained if recompression is not smaller.

Let `D` be the decompressed scanline byte count and `F` the compressed PNG file size:

- Filter evaluation: `O(5D) = O(D)` because there are exactly five filters per row.
- Inflate/Deflate work: performed by zlib and typically scales with data size.
- Auxiliary space: `O(F + D)` for the source/chunk representation, decoded bytes, and filtered output.

## 4. PDF optimization

The optimizer asks qpdf to produce three candidates: stream compression, stronger Flate recompression, and image optimization. Each candidate is validated; the smallest valid candidate is selected only if it is smaller than the source. Otherwise the source PDF is copied unchanged.

Selecting the minimum of three candidate sizes takes `O(1)` comparisons because the candidate count is fixed. The dominant runtime and working space depend on qpdf and the PDF's contents, so no implementation-independent bound is claimed. Stream recompression is intended to be lossless; image optimization may reduce image quality.

## 5. SVG and JPEG

- **SVG:** The minifier scans markup and removes safe inter-element whitespace while preserving text-sensitive content. For `S` source bytes, scanning and output construction take `O(S)` time and `O(S)` space. It does not simplify vector geometry.
- **JPEG:** The workflow decodes and re-encodes through external JPEG utilities at a target quality, retaining metadata. The quality setting trades image fidelity for size; codec runtime depends on the external implementation and image dimensions.

## 6. Design choices and limits

- **Greedy algorithm:** Huffman uses a min-heap to make each minimum-frequency merge efficient.
- **Reversibility:** Huffman and PNG filtering are lossless; JPEG image recompression can be lossy.
- **Candidate evaluation:** PDF optimization compares a fixed set of validated alternatives instead of assuming one option always wins.
- **No-growth policy:** Huffman, PNG, PDF, and SVG workflows avoid claiming a size reduction when the output is not smaller.
- **Complexity scope:** Bounds above describe core algorithm work. HTTP request buffering and external tools (qpdf, JPEG encoders, and zlib) add implementation-specific costs.

## 7. Source map

- Huffman implementation: [`backend/huffman.h`](backend/huffman.h)
- Image algorithms: [`backend/image_optimizer.h`](backend/image_optimizer.h)
- PDF candidate selection: [`backend/pdf_optimizer.h`](backend/pdf_optimizer.h)
- Application UI: [`index.html`](index.html)
