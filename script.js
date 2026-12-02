const API_BASE = "http://localhost:8080";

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

const modeSelector = document.getElementById("mode");
const historyList = document.getElementById("historyList");
const filesCountEl = document.getElementById("filesCount");
const originalSizeEl = document.getElementById("originalSize");
const spaceSavedEl = document.getElementById("spaceSaved");
const savedPercentEl = document.getElementById("savedPercent");

let selectedFile = null;
let selectedImage = null;
let isCompressing = false;
let isCompressingImage = false;
let totals = { count: 0, original: 0, saved: 0 };

function formatBytes(bytes) {
    if (bytes < 1024) return `${bytes} B`;
    if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(2)} KB`;
    return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
}

function isC2gFile(name) {
    return /\.c2g$/i.test(name);
}

function getArchiveName(file) {
    return `${file.name}.c2g`;
}

function downloadBlob(blob, filename) {
    const url = URL.createObjectURL(blob);
    const link = document.createElement("a");
    link.href = url;
    link.download = filename;
    document.body.appendChild(link);
    link.click();
    link.remove();
    return url;
}

function getMode() {
    return modeSelector.value === "decompress-exact" ||
        modeSelector.value === "decompress-optimized"
        ? modeSelector.value
        : "compress";
}

function updateMode() {
    const mode = getMode();
    const restoring = mode !== "compress";
    if (selectedFile &&
        ((mode === "compress" && isC2gFile(selectedFile.name)) ||
         (restoring && !isC2gFile(selectedFile.name)))) {
        selectedFile = null;
        fileInput.value = "";
        fileDetails.hidden = true;
    }

    fileInput.accept = restoring ? ".c2g" : "*/*";
    compressBtn.textContent = mode === "decompress-exact"
        ? "Restore exact original"
        : mode === "decompress-optimized"
            ? "Restore optimized copy"
            : "Create .c2g archive";
    compressBtn.disabled = !selectedFile || isCompressing;
    message.textContent =
        mode === "decompress-exact"
            ? "Choose a .c2g archive to recover the exact original bytes."
            : mode === "decompress-optimized"
                ? "Only smaller copies download. Image quality or resolution may be reduced; some files cannot be shrunk safely."
                : "Choose any file to create a custom .c2g archive.";
}

function selectFile(file) {
    if (!file || isCompressing) return;
    if (isC2gFile(file.name)) {
        modeSelector.value = "decompress-exact";
    }
    const mode = getMode();
    if ((mode !== "compress" && !isC2gFile(file.name)) ||
        (mode === "compress" && isC2gFile(file.name))) {
        message.textContent = mode !== "compress"
            ? "Select a .c2g archive to restore."
            : "Select a source file, not a .c2g archive.";
        return;
    }

    selectedFile = file;
    fileNameEl.textContent = file.name;
    fileSizeEl.textContent = `File size: ${formatBytes(file.size)}`;
    fileDetails.hidden = false;
    updateMode();
    message.textContent = mode === "decompress-exact"
        ? "Ready to restore the exact original file."
        : mode === "decompress-optimized"
            ? "Ready to create a strictly smaller native-format copy where safe."
            : "Ready to compress this file with the custom DAA codec.";
}

fileInput.addEventListener("change", () => selectFile(fileInput.files[0]));
modeSelector.addEventListener("change", updateMode);

removeFileBtn.addEventListener("click", () => {
    if (isCompressing) return;
    selectedFile = null;
    fileInput.value = "";
    fileDetails.hidden = true;
    updateMode();
});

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
    if (!isCompressing && event.dataTransfer.files[0]) {
        selectFile(event.dataTransfer.files[0]);
    }
});

function selectImage(file) {
    if (!file || isCompressingImage) return;
    if (!/\.(jpg|jpeg|png|svg)$/i.test(file.name)) {
        selectedImage = null;
        imageDetails.hidden = true;
        imageCompressBtn.disabled = true;
        imageMessage.textContent = "Choose a JPG, JPEG, PNG, or SVG image.";
        return;
    }

    selectedImage = file;
    imageFileNameEl.textContent = file.name;
    imageFileSizeEl.textContent = `File size: ${formatBytes(file.size)}`;
    imageDetails.hidden = false;
    imageCompressBtn.disabled = false;
    imageMessage.textContent =
        "Ready to make a byte-exact .c2g archive of this image.";
}

imageInput.addEventListener("change", () => selectImage(imageInput.files[0]));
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

async function checkBackend() {
    const response = await fetch(`${API_BASE}/health`);
    if (!response.ok) {
        throw new Error("The C++ backend is not responding.");
    }
    const health = await response.json();
    if (!health || health.codec !== "C2G1") {
        throw new Error(
            "The backend is an older or incompatible build. Stop it, rebuild " +
            "backend/server.cpp, and restart backend/server.exe."
        );
    }
}

async function getServerError(response) {
    const body = await response.text();
    try {
        const parsed = JSON.parse(body);
        return parsed.message || body || `Server error ${response.status}`;
    } catch (_) {
        return body || `Server error ${response.status}`;
    }
}

function addHistory(entry, downloadUrl) {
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
        `${entry.operation} · ${formatBytes(entry.inputSize)} → ` +
        `${formatBytes(entry.outputSize)} · ${entry.timeMs.toFixed(0)} ms`;
    details.append(name, metadata);

    const actions = document.createElement("div");
    const tag = document.createElement("span");
    tag.className = "tag";
    tag.textContent = entry.savedPercent > 0
        ? `${entry.savedPercent.toFixed(1)}% saved`
        : entry.operation === "RESTORE EXACT"
            ? "Restored exact"
            : entry.operation === "RESTORE OPTIMIZED"
                ? "No safe reduction"
                : "Archive may be larger";
    const link = document.createElement("a");
    link.className = "secondary-button";
    link.style.marginLeft = "8px";
    link.href = downloadUrl;
    link.download = entry.downloadName;
    link.textContent = "Download";
    actions.append(tag, link);
    item.append(details, actions);
    historyList.prepend(item);
}

function updateStats(originalSize, archiveSize) {
    totals.count += 1;
    totals.original += originalSize;
    totals.saved += Math.max(0, originalSize - archiveSize);
    filesCountEl.textContent = totals.count;
    originalSizeEl.textContent = formatBytes(totals.original);
    spaceSavedEl.textContent = formatBytes(totals.saved);
    const percentage = totals.original
        ? (totals.saved / totals.original) * 100
        : 0;
    savedPercentEl.textContent = `${percentage.toFixed(1)}% size reduction`;
}

function archiveSizeMessage(inputSize, archiveSize, timeMs) {
    if (archiveSize >= inputSize) {
        return `Archive created, but it is ${formatBytes(archiveSize - inputSize)} ` +
            `larger than the source (${timeMs.toFixed(0)} ms).`;
    }
    const saved = ((inputSize - archiveSize) / inputSize) * 100;
    return `Custom archive created. Saved ${saved.toFixed(2)}% ` +
        `(${formatBytes(inputSize - archiveSize)}) in ${timeMs.toFixed(0)} ms.`;
}

async function compressFile(file, targetMessage, operation) {
    const form = new FormData();
    form.append("file", file, file.name);
    const started = performance.now();
    await checkBackend();
    const response = await fetch(`${API_BASE}/compress`, {
        method: "POST",
        body: form
    });
    if (!response.ok) throw new Error(await getServerError(response));

    const blob = await response.blob();
    const magic = new Uint8Array(await blob.slice(0, 4).arrayBuffer());
    if (magic.length !== 4 ||
        magic[0] !== 0x43 || magic[1] !== 0x32 ||
        magic[2] !== 0x47 || magic[3] !== 0x31) {
        throw new Error("The server returned an invalid .c2g archive.");
    }

    const originalSizeHeader = response.headers.get("X-Original-Size");
    const inputSize = Number(originalSizeHeader);
    const archiveSize = blob.size;
    if (originalSizeHeader === null ||
        !Number.isSafeInteger(inputSize) ||
        inputSize < 0) {
        throw new Error("The server returned an invalid original file size.");
    }
    const savedPercent = inputSize
        ? ((inputSize - archiveSize) / inputSize) * 100
        : 0;
    const timeMs = performance.now() - started;
    const downloadName = getArchiveName(file);
    const url = downloadBlob(blob, downloadName);
    addHistory({
        operation,
        fileName: file.name,
        inputSize,
        outputSize: archiveSize,
        savedPercent,
        timeMs,
        downloadName
    }, url);
    updateStats(inputSize, archiveSize);
    targetMessage.textContent =
        `${archiveSizeMessage(inputSize, archiveSize, timeMs)} ` +
        `Download: ${downloadName}.`;
}

function getRestoredFilename(response) {
    const encoded = response.headers.get("X-Restored-Filename");
    if (!encoded) {
        throw new Error("The archive did not include its original filename.");
    }
    try {
        return decodeURIComponent(encoded);
    } catch (_) {
        throw new Error("The archive contains an invalid original filename.");
    }
}

async function restoreFile(file) {
    const form = new FormData();
    form.append("file", file, file.name);
    const optimizedCopy = getMode() === "decompress-optimized";
    if (optimizedCopy) form.append("optimizedCopy", "true");
    const started = performance.now();
    await checkBackend();
    const response = await fetch(`${API_BASE}/decompress`, {
        method: "POST",
        body: form
    });
    if (!response.ok) throw new Error(await getServerError(response));

    const blob = await response.blob();
    const downloadName = getRestoredFilename(response);
    const timeMs = performance.now() - started;
    let savedPercent = 0;
    let restoredSourceSize = file.size;
    let optimizedMessage = "";
    if (optimizedCopy) {
        const originalSizeHeader = response.headers.get("X-Original-Size");
        const originalSize = Number(originalSizeHeader);
        const optimizedSizeHeader =
            response.headers.get("X-Optimized-Size");
        const optimizedSize = Number(optimizedSizeHeader);
        const reducedHeader =
            response.headers.get("X-Optimization-Reduced");
        const messageHeader =
            response.headers.get("X-Optimization-Message");
        if (originalSizeHeader === null ||
            !Number.isSafeInteger(originalSize) ||
            originalSize < 0 ||
            optimizedSizeHeader === null ||
            !Number.isSafeInteger(optimizedSize) ||
            reducedHeader === null ||
            messageHeader === null) {
            throw new Error("The server returned incomplete optimization details.");
        }
        if (reducedHeader !== "true" ||
            optimizedSize !== blob.size ||
            optimizedSize >= originalSize) {
            throw new Error(
                "The server did not produce an optimized file smaller than the exact restore."
            );
        }
        restoredSourceSize = originalSize;
        savedPercent = originalSize
            ? ((originalSize - blob.size) / originalSize) * 100
            : 0;
        try {
            optimizedMessage = decodeURIComponent(messageHeader);
        } catch (_) {
            throw new Error("The server returned an invalid optimization message.");
        }
        updateStats(originalSize, blob.size);
    }
    const url = downloadBlob(blob, downloadName);
    if (optimizedCopy) {
        message.textContent =
            `${optimizedMessage} Reduced size by ${savedPercent.toFixed(2)}% ` +
            `(${formatBytes(originalSize - blob.size)}) ` +
            `in ${timeMs.toFixed(0)} ms.`;
    } else {
        message.textContent =
            `Restored ${downloadName} (${formatBytes(blob.size)}) ` +
            `in ${timeMs.toFixed(0)} ms.`;
    }
    addHistory({
        operation: optimizedCopy ? "RESTORE OPTIMIZED" : "RESTORE EXACT",
        fileName: file.name,
        inputSize: restoredSourceSize,
        outputSize: blob.size,
        savedPercent,
        timeMs,
        downloadName
    }, url);
}

compressBtn.addEventListener("click", async () => {
    if (!selectedFile || isCompressing) return;
    const file = selectedFile;
    const mode = getMode();
    if ((mode !== "compress" && !isC2gFile(file.name)) ||
        (mode === "compress" && isC2gFile(file.name))) {
        message.textContent = mode !== "compress"
            ? "Select a .c2g archive to restore."
            : "Select a source file, not an existing .c2g archive.";
        return;
    }

    isCompressing = true;
    compressBtn.disabled = true;
    fileInput.disabled = true;
    removeFileBtn.disabled = true;
    message.textContent = mode === "decompress-exact"
        ? "Restoring exact original bytes..."
        : mode === "decompress-optimized"
            ? "Creating an optimized native-format copy..."
            : "Compressing with the custom LZ + DP + rANS codec...";
    try {
        if (mode !== "compress") {
            await restoreFile(file);
        } else {
            await compressFile(file, message, "CUSTOM DAA");
        }
    } catch (error) {
        message.textContent = `Error: ${error.message}`;
        console.error(error);
    } finally {
        isCompressing = false;
        fileInput.disabled = false;
        removeFileBtn.disabled = false;
        compressBtn.disabled = !selectedFile;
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
        "Creating a custom lossless archive of the image bytes...";
    try {
        await compressFile(file, imageMessage, "IMAGE ARCHIVE");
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

updateMode();
console.log("Compress2Go custom DAA codec initialized.");
