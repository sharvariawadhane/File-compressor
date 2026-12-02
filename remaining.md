## Run the current C2G1 version

Run all commands from the repository root:
`D:\Projects\DAA CP\SmartFileCompression\SmartFileCompression`

If an older backend is already running on port 8080, stop it with `Ctrl+C` in
its terminal before rebuilding.

### Terminal 1: build and run the C++ backend

```powershell
g++ -std=c++17 backend\server.cpp -lws2_32 -lz -o backend\server.exe
.\backend\server.exe
```

The backend health endpoint must report `"codec":"C2G1"`. The frontend checks
this marker and shows an explicit error if it connects to an old backend.
Optimized restore downloads only strictly smaller output; if safe optimization
cannot shrink a file, it reports an error and leaves exact restore available.

### Terminal 2: serve the frontend

```powershell
py -m http.server 3000 --bind 127.0.0.1
```

Open `http://127.0.0.1:3000`. If the page was already open, hard-refresh it
with `Ctrl+F5`.

PDF optimized-copy restore requires `qpdf` on `PATH`. JPEG optimized-copy
restore also requires `djpeg` and `cjpeg` on `PATH`. Exact `.c2g`
compression/restoration and PNG/SVG optimization do not require these tools.
JPEG and some PNG optimized copies may reduce resolution or quality to ensure
a smaller result; exact restore always remains available from the archive.
