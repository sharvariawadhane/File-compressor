
// =====================================================
// COMPRESS2GO
// File and image size reduction
// =====================================================

const API_BASE = "http://localhost:8080";

// -----------------------------------------------------
// DOM ELEMENTS
// -----------------------------------------------------

const fileInput = document.getElementById("fileInput");
const dropArea = document.getElementById("dropArea");
const fileDetails = document.getElementById("fileDetails");
const fileNameEl = document.getElementById("fileName");
const fileSizeEl = document.getElementById("fileSize");
const removeFileBtn = document.getElementById("removeFile");
const compressBtn = document.getElementById("compressBtn");
const message = document.getElementById("message");

const imageInput = document.getElementById("imageInput");
const imageDropArea = document.getElementById("imageDropArea");
const imageDetails = document.getElementById("imageDetails");
const imageFileNameEl = document.getElementById("imageFileName");
const imageFileSizeEl = document.getElementById("imageFileSize");
const removeImageBtn = document.getElementById("removeImage");
const imageCompressBtn = document.getElementById("imageCompressBtn");
const imageMessage = document.getElementById("imageMessage");

const modeEl = document.getElementById("mode");

const historyList = document.getElementById("historyList");

const filesCountEl = document.getElementById("filesCount");
const originalSizeEl = document.getElementById("originalSize");
const spaceSavedEl = document.getElementById("spaceSaved");
const savedPercentEl = document.getElementById("savedPercent");

// -----------------------------------------------------
// STATE
// -----------------------------------------------------

let selectedFile = null;

let totals = {
    count: 0,
    orig: 0,
    saved: 0
};

let isCompressing = false;
let selectedImage = null;
let isCompressingImage = false;
let operationMode = "compress";

// Keep download URLs alive for history downloads.
const downloadUrls = new Set();

// -----------------------------------------------------
// VALIDATE REQUIRED HTML ELEMENTS
// -----------------------------------------------------

const requiredElements = {
    fileInput,
    dropArea,
    fileDetails,
    fileNameEl,
    fileSizeEl,
    compressBtn,
    message,
    imageInput,
    imageDropArea,
    imageDetails,
    imageFileNameEl,
    imageFileSizeEl,
    imageCompressBtn,
    imageMessage
};

for (const [name, element] of Object.entries(requiredElements)) {
    if (!element) {
        console.error(`Missing HTML element: ${name}`);
    }
}

// -----------------------------------------------------
// UTILITY FUNCTIONS
// -----------------------------------------------------

function formatBytes(bytes) {
    if (bytes < 1024) {
        return `${bytes} B`;
    }

    if (bytes < 1024 * 1024) {
        return `${(bytes / 1024).toFixed(2)} KB`;
    }

    return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

function getMode(file = selectedFile) {
    const selector =
        modeEl && modeEl.tagName === "SELECT"
            ? modeEl
            : document.getElementById("operationMode");

    const selected = selector?.value?.toLowerCase();

    if (selected === "decompress") {
        return "decompress";
    }

    if (selected === "pdf") {
        return "pdf";
    }

    if (file && file.name.toLowerCase().endsWith(".pdf")) {
        return "pdf";
    }

    return "compress";
}

function getDownloadName(file, mode) {
    if (mode === "pdf") {
        return file.name.replace(/\.pdf$/i, "") + "_optimized.pdf";
    }

    if (mode === "image") {
        const extensionStart = file.name.lastIndexOf(".");
        return (
            file.name.slice(0, extensionStart) +
            "_compressed" +
            file.name.slice(extensionStart)
        );
    }

    if (mode === "compress") {
        return file.name + ".huf";
    }

    return file.name.replace(/\.huf$/i, "") || "restored_file";
}

function downloadBlob(blob, filename) {
    const url = URL.createObjectURL(blob);

    downloadUrls.add(url);

    const link = document.createElement("a");

    link.href = url;
    link.download = filename;

    document.body.appendChild(link);
    link.click();
    link.remove();

    return url;
}

function showError(error) {
    message.textContent = `Error: ${error.message}`;
    console.error(error);
}

// -----------------------------------------------------
// FILE SELECTION
// -----------------------------------------------------

function selectFile(file) {
    if (!file || isCompressing) return;

    const mode = getMode(file);
    const name = file.name.toLowerCase();

    if (file.size === 0) {
        message.textContent = "The selected file is empty.";
        return;
    }

    if (mode === "decompress" && !name.endsWith(".huf")) {
        message.textContent =
            "Please select a compressed .huf file to decompress.";
        return;
    }

    if (mode === "pdf" && !name.endsWith(".pdf")) {
        message.textContent =
            "Please select a PDF file.";
        return;
    }

    if (mode === "compress" && name.endsWith(".huf")) {
        message.textContent =
            "Select a normal file for Huffman compression.";
        return;
    }

    selectedFile = file;
    setMode(mode);

    fileNameEl.textContent = file.name;

    fileSizeEl.textContent =
        `File size: ${formatBytes(file.size)}`;

    fileDetails.hidden = false;

    compressBtn.disabled = false;

    if (mode === "decompress") {
        message.textContent = "Ready to restore your original file.";
    }
    else if (mode === "pdf") {
        message.textContent =
            "Ready to reduce this PDF; embedded image quality may change.";
    }
    else {
        message.textContent =
            "Ready to create a lossless .huf archive for this file.";
    }
}

// -----------------------------------------------------
// MODE SELECTION
// -----------------------------------------------------

let modeSelector =
    modeEl && modeEl.tagName === "SELECT"
        ? modeEl
        : document.getElementById("operationMode");

// Create selector if HTML does not already contain one.
if (!modeSelector) {
    modeSelector = document.createElement("select");
    modeSelector.id = "operationMode";

    modeSelector.innerHTML = `
        <option value="compress">Compress file (PDF stays .pdf; other files use .huf)</option>
        <option value="decompress">Restore .huf archive</option>
    `;

    const container = document.createElement("div");

    container.style.marginBottom = "16px";

    const label = document.createElement("label");

    label.textContent = "Operation";
    label.htmlFor = "operationMode";

    container.append(label, modeSelector);

    if (dropArea?.parentElement) {
        dropArea.parentElement.insertBefore(container, dropArea);
    }
}

function setMode(mode) {
    operationMode =
        mode === "decompress" ? "decompress" :
        mode === "pdf" ||
            (selectedFile &&
             selectedFile.name.toLowerCase().endsWith(".pdf"))
            ? "pdf"
            : "compress";

    const validFile = selectedFile
        ? (
            operationMode === "pdf"
                ? selectedFile.name.toLowerCase().endsWith(".pdf")
                : operationMode === "decompress"
                    ? selectedFile.name.toLowerCase().endsWith(".huf")
                    : !selectedFile.name.toLowerCase().endsWith(".huf")
        )
        : false;

    if (selectedFile && !validFile) {
        selectedFile = null;

        fileInput.value = "";

        fileDetails.hidden = true;
    }

    fileInput.accept =
        operationMode === "pdf" ? ".pdf" :
        operationMode === "decompress" ? ".huf" :
        "*/*";

    compressBtn.textContent =
        operationMode === "pdf" ? "Optimize PDF" :
        operationMode === "decompress" ? "Decompress File" :
        "Compress File";

    compressBtn.disabled = !selectedFile || isCompressing;

    message.textContent =
        operationMode === "pdf"
            ? "Select a PDF to reduce its size; embedded image quality may change."
            : operationMode === "decompress"
                ? "Select a .huf file to restore."
                : "Select a file to create a lossless .huf archive.";
}

modeSelector.addEventListener("change", () => {
    setMode(modeSelector.value);
});

// -----------------------------------------------------
// FILE INPUT EVENTS
// -----------------------------------------------------

fileInput.addEventListener("change", () => {
    selectFile(fileInput.files[0]);
});

// Remove selected file.
removeFileBtn?.addEventListener("click", () => {
    if (isCompressing) return;

    selectedFile = null;

    fileInput.value = "";

    fileDetails.hidden = true;

    setMode(modeSelector.value);

    compressBtn.disabled = true;

    message.textContent = "Select a file to get started.";
});

// -----------------------------------------------------
// DRAG AND DROP
// -----------------------------------------------------

dropArea.addEventListener("dragover", event => {
    event.preventDefault();

    dropArea.classList.add("dragging");
});

dropArea.addEventListener("dragleave", () => {
    dropArea.classList.remove("dragging");
});

dropArea.addEventListener("drop", event => {
    event.preventDefault();

    dropArea.classList.remove("dragging");

    if (isCompressing) return;

    const file = event.dataTransfer.files[0];

    if (file) {
        selectFile(file);
    }
});

// -----------------------------------------------------
// IMAGE SELECTION AND COMPRESSION
// -----------------------------------------------------

function selectImage(file) {
    if (!file || isCompressingImage) return;

    if (file.size === 0) {
        selectedImage = null;
        imageDetails.hidden = true;
        imageCompressBtn.disabled = true;
        imageMessage.textContent = "The selected image is empty.";
        return;
    }

    if (!/\.(jpg|jpeg|png|svg)$/i.test(file.name)) {
        selectedImage = null;
        imageDetails.hidden = true;
        imageCompressBtn.disabled = true;
        imageMessage.textContent =
            "Choose a JPG, JPEG, PNG, or SVG image.";
        return;
    }

    selectedImage = file;
    imageFileNameEl.textContent = file.name;
    imageFileSizeEl.textContent = `File size: ${formatBytes(file.size)}`;
    imageDetails.hidden = false;
    imageCompressBtn.disabled = false;
    imageMessage.textContent =
        /\.svg$/i.test(file.name)
            ? "Ready to minify this SVG without changing its text content."
            : /\.png$/i.test(file.name)
                ? "Ready to recompress this PNG losslessly."
                : "Ready to recompress this JPEG; image quality may change.";
}

imageInput.addEventListener("change", () => {
    selectImage(imageInput.files[0]);
});

removeImageBtn.addEventListener("click", () => {
    if (isCompressingImage) return;
    selectedImage = null;
    imageInput.value = "";
    imageDetails.hidden = true;
    imageCompressBtn.disabled = true;
    imageMessage.textContent = "Choose a JPG, JPEG, PNG, or SVG image.";
});

imageDropArea.addEventListener("dragover", event => {
    event.preventDefault();
    imageDropArea.classList.add("dragging");
});

imageDropArea.addEventListener("dragleave", () => {
    imageDropArea.classList.remove("dragging");
});

imageDropArea.addEventListener("drop", event => {
    event.preventDefault();
    imageDropArea.classList.remove("dragging");

    if (!isCompressingImage && event.dataTransfer.files[0]) {
        selectImage(event.dataTransfer.files[0]);
    }
});

imageCompressBtn.addEventListener("click", async () => {
    if (!selectedImage || isCompressingImage) return;

    const file = selectedImage;
    isCompressingImage = true;
    imageCompressBtn.disabled = true;
    imageInput.disabled = true;
    removeImageBtn.disabled = true;
    imageMessage.textContent =
        /\.svg$/i.test(file.name)
            ? "Minifying SVG..."
            : /\.png$/i.test(file.name)
                ? "Recompressing PNG losslessly..."
                : "Recompressing JPEG image...";

    const form = new FormData();
    form.append("file", file, file.name);
    const started = performance.now();

    try {
        await checkBackend();
        const response = await fetch(`${API_BASE}/compress-image`, {
            method: "POST",
            body: form
        });

        if (!response.ok) {
            throw new Error(await getServerError(response));
        }

        const blob = await response.blob();
        if (blob.size === 0) {
            throw new Error("The server returned an empty image.");
        }

        if (/\.jpe?g$/i.test(file.name)) {
            const signature = new Uint8Array(
                await blob.slice(0, 2).arrayBuffer()
            );
            if (signature[0] !== 0xff || signature[1] !== 0xd8) {
                throw new Error("The server returned an invalid JPEG.");
            }
        }

        const originalSize = Number(
            response.headers.get("X-Original-Size") ?? file.size
        );
        const outputSize = blob.size;
        const savedPercent = originalSize
            ? ((originalSize - outputSize) / originalSize) * 100
            : 0;
        const timeMs = performance.now() - started;
        const downloadName = getDownloadName(file, "image");
        const url = downloadBlob(blob, downloadName);

        addHistory({
            operation: "IMAGE",
            fileName: file.name,
            inputSize: originalSize,
            outputSize,
            savedPercent,
            timeMs,
            downloadName
        }, url);
        updateStats(originalSize, outputSize);

        if (response.headers.get("X-Compression-Reduced") === "true") {
            imageMessage.textContent =
                `Image size reduced by ${savedPercent.toFixed(2)}% ` +
                `(${formatBytes(originalSize - outputSize)} saved) in ` +
                `${timeMs.toFixed(0)} ms. Download: ${downloadName}.`;
        } else {
            imageMessage.textContent =
                `No size reduction was possible; the original image was returned as ${downloadName}.`;
        }
    } catch (error) {
        imageMessage.textContent = `Error: ${error.message}`;
        console.error(error);
    } finally {
        isCompressingImage = false;
        imageInput.disabled = false;
        removeImageBtn.disabled = false;
        imageCompressBtn.disabled = !selectedImage;
    }
});

// -----------------------------------------------------
// HISTORY
// -----------------------------------------------------

function addHistory(entry, downloadUrl) {
    if (!historyList) return;

    if (historyList.classList.contains("empty-state")) {
        historyList.classList.remove("empty-state");
        historyList.replaceChildren();
    }

    const item = document.createElement("div");

    item.className = "history-entry";

    const details = document.createElement("div");

    const name = document.createElement("strong");

    name.textContent = entry.fileName;

    const metadata = document.createElement("small");

    metadata.textContent =
        `${entry.operation} · ` +
        `${formatBytes(entry.inputSize)} → ` +
        `${formatBytes(entry.outputSize)} · ` +
        `${entry.timeMs.toFixed(0)} ms`;

    details.append(name, metadata);

    const actions = document.createElement("div");

    const tag = document.createElement("span");

    tag.className = "tag";

    if (entry.operation === "HUFFMAN" ||
        entry.operation === "PDF OPTIMIZATION" ||
        entry.operation === "IMAGE") {

        tag.textContent =
            entry.savedPercent > 0
                ? `${entry.savedPercent.toFixed(1)}% saved`
                : "No size reduction";

    } else {
        tag.textContent = "Restored";
    }

    const download = document.createElement("a");

    download.className = "secondary-button";

    download.style.marginLeft = "8px";

    download.href = downloadUrl;

    download.download = entry.downloadName;

    download.textContent = "Download";

    actions.append(tag, download);

    item.append(details, actions);

    historyList.prepend(item);
}

// -----------------------------------------------------
// DASHBOARD STATISTICS
// -----------------------------------------------------

function updateStats(originalSize, outputSize) {
    totals.count++;

    totals.orig += originalSize;

    totals.saved += Math.max(0, originalSize - outputSize);

    if (filesCountEl) {
        filesCountEl.textContent = totals.count;
    }

    if (originalSizeEl) {
        originalSizeEl.textContent = formatBytes(totals.orig);
    }

    if (spaceSavedEl) {
        spaceSavedEl.textContent = formatBytes(totals.saved);
    }

    const reduction = totals.orig
        ? (totals.saved / totals.orig) * 100
        : 0;

    if (savedPercentEl) {
        savedPercentEl.textContent =
            `${reduction.toFixed(1)}% size reduction`;
    }
}

// -----------------------------------------------------
// BACKEND CONNECTION
// -----------------------------------------------------

async function checkBackend() {
    const health = await fetch(`${API_BASE}/health`);

    if (!health.ok) {
        throw new Error("The C++ backend is not responding.");
    }
}

// -----------------------------------------------------
// SERVER ERROR HANDLING
// -----------------------------------------------------

async function getServerError(response) {
    let detail = await response.text();

    try {
        const parsed = JSON.parse(detail);

        detail = parsed.message || detail;
    }
    catch (_) {
        // Keep original server error.
    }

    return detail || `Server error ${response.status}`;
}

// -----------------------------------------------------
// HUFFMAN COMPRESSION
// -----------------------------------------------------

async function handleHuffman(response, blob, file, started) {
    if (blob.size < 12) {
        throw new Error("Invalid Huffman compression output.");
    }

    const signature = new Uint8Array(
        await blob.slice(0, 4).arrayBuffer()
    );

    const signatureText =
        String.fromCharCode(...signature);

    if (
        signatureText !== "HUF2" &&
        signatureText !== "HUR0"
    ) {
        throw new Error("Invalid Huffman file signature.");
    }

    const originalSize = Number(
        response.headers.get("X-Original-Size") ?? file.size
    );

    const compressedSize = blob.size;

    const timeMs = performance.now() - started;

    const savedPercent = originalSize
        ? ((originalSize - compressedSize) / originalSize) * 100
        : 0;

    const downloadName = getDownloadName(file, "compress");

    const url = downloadBlob(blob, downloadName);

    const entry = {
        operation: "HUFFMAN",
        fileName: file.name,
        inputSize: originalSize,
        outputSize: compressedSize,
        savedPercent,
        timeMs,
        downloadName
    };

    addHistory(entry, url);

    updateStats(originalSize, compressedSize);

    if (compressedSize >= originalSize) {
        message.textContent =
            `Compression completed, but output is larger ` +
            `(${formatBytes(compressedSize)} vs ` +
            `${formatBytes(originalSize)}).`;
    }
    else {
        message.textContent =
            `Huffman compression completed! Saved ` +
            `${savedPercent.toFixed(2)}% in ` +
            `${timeMs.toFixed(0)} ms.`;
    }
}

// -----------------------------------------------------
// PDF OPTIMIZATION
// -----------------------------------------------------

async function handlePDF(response, blob, file, started) {

    // Check PDF signature.
    const header = new Uint8Array(
        await blob.slice(0, 5).arrayBuffer()
    );

    const signature = String.fromCharCode(...header);

    if (signature !== "%PDF-" || blob.size === 0) {
        throw new Error("The server returned an invalid PDF.");
    }

    const originalSize = Number(
        response.headers.get("X-Original-Size") ?? file.size
    );

    const optimizedSize = blob.size;

    const timeMs = performance.now() - started;

    const savedPercent = originalSize
        ? ((originalSize - optimizedSize) / originalSize) * 100
        : 0;

    const reduced =
        response.headers.get("X-Compression-Reduced") === "true";

    const downloadName = getDownloadName(file, "pdf");

    const url = downloadBlob(blob, downloadName);

    const entry = {
        operation: "PDF OPTIMIZATION",
        fileName: file.name,
        inputSize: originalSize,
        outputSize: optimizedSize,
        savedPercent,
        timeMs,
        downloadName
    };

    addHistory(entry, url);

    updateStats(originalSize, optimizedSize);

    if (reduced) {
        message.textContent =
            `PDF optimization completed! Saved ` +
            `${savedPercent.toFixed(2)}% ` +
            `(${formatBytes(originalSize - optimizedSize)}) ` +
            `in ${timeMs.toFixed(0)} ms.`;
    }
    else {
        message.textContent =
            "Your PDF was already optimized. " +
            "The original PDF was returned unchanged.";
    }
}

// -----------------------------------------------------
// HUFFMAN DECOMPRESSION
// -----------------------------------------------------

async function handleDecompression(blob, file, started) {

    if (blob.size === 0) {
        throw new Error("The restored file is empty.");
    }

    const timeMs = performance.now() - started;

    const downloadName = getDownloadName(file, "decompress");

    const url = downloadBlob(blob, downloadName);

    const entry = {
        operation: "DECOMPRESS",
        fileName: file.name,
        inputSize: file.size,
        outputSize: blob.size,
        savedPercent: 0,
        timeMs,
        downloadName
    };

    addHistory(entry, url);

    message.textContent =
        `Decompression completed! Restored file: ` +
        `${entry.downloadName} ` +
        `(${formatBytes(blob.size)}) in ` +
        `${timeMs.toFixed(0)} ms.`;
}

// -----------------------------------------------------
// MAIN BUTTON EVENT
// -----------------------------------------------------

compressBtn.addEventListener("click", async () => {

    if (!selectedFile || isCompressing) return;

    const mode = getMode();

    const file = selectedFile;

    const fileName = file.name.toLowerCase();

    // Final validation.
    if (mode === "pdf" && !fileName.endsWith(".pdf")) {
        message.textContent = "Please select a PDF file.";
        return;
    }

    if (mode === "decompress" && !fileName.endsWith(".huf")) {
        message.textContent = "Please select a valid .huf file.";
        return;
    }

    if (mode === "compress" && fileName.endsWith(".huf")) {
        message.textContent =
            "Please select a normal file for compression.";
        return;
    }

    isCompressing = true;

    compressBtn.disabled = true;

    fileInput.disabled = true;

    if (removeFileBtn) {
        removeFileBtn.disabled = true;
    }

    message.textContent =
        mode === "pdf"
            ? "Optimizing PDF; embedded image quality may change..."
            : mode === "decompress"
                ? "Restoring your original file..."
                : "Uploading file and compressing with Huffman...";

    const form = new FormData();

    form.append("file", file, file.name);

    const started = performance.now();

    try {

        // Check C++ server.
        await checkBackend();

        // Select correct endpoint.
        const endpoint =
            mode === "pdf" ? "/optimize-pdf" :
            mode === "decompress" ? "/decompress" :
            "/compress";

        // Send request.
        const response = await fetch(
            `${API_BASE}${endpoint}`,
            {
                method: "POST",
                body: form
            }
        );

        // Handle server errors.
        if (!response.ok) {
            throw new Error(await getServerError(response));
        }

        const blob = await response.blob();

        if (blob.size === 0) {
            throw new Error("The server returned an empty file.");
        }

        // Handle the selected operation.
        if (mode === "pdf") {

            await handlePDF(response, blob, file, started);

        }
        else if (mode === "compress") {

            await handleHuffman(response, blob, file, started);

        }
        else {

            if (blob.type === "application/json") {
                throw new Error(
                    "The server returned an error instead of a restored file."
                );
            }

            await handleDecompression(blob, file, started);
        }

    }
    catch (error) {

        showError(error);

    }
    finally {

        isCompressing = false;

        fileInput.disabled = false;

        if (removeFileBtn) {
            removeFileBtn.disabled = false;
        }

        compressBtn.disabled = !selectedFile;

    }
});

// -----------------------------------------------------
// INITIALIZE APPLICATION
// -----------------------------------------------------

setMode(getMode());

console.log("Compress2Go initialized.");
console.log("Backend:", API_BASE);
console.log("Available modes: file compression, PDF optimization, image compression");
