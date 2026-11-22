#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace moneymate {

// One text box detected by PaddleOCR, in pixel coordinates of the (downscaled) image.
struct OcrBox {
    std::string text;
    double score = 0;
    double x0 = 0;
    double x1 = 0;
    double y0 = 0;
    double y1 = 0;
};

// Keeps one persistent `python ocr_server.py` process (paddle_ocr/) warm and sends it
// one JSON line per image. Loading the models takes 20-30+ s, so the process is spawned
// once and reused; if it dies, the next request spawns a new one.
//
// Never blocks the caller: results arrive through the callback, usually on the worker's
// stdout reader thread (or on Drogon's main loop for a timeout).
class OcrWorker {
  public:
    // Exactly one of `boxes` / `error` is meaningful: boxes on success, error otherwise.
    using ExtractCallback =
        std::function<void(std::optional<std::vector<OcrBox>> boxes, std::string error)>;
    // Empty string on success.
    using ReadyCallback = std::function<void(std::string error)>;

    static constexpr double kRequestTimeoutSeconds = 180.0;

    // Directory holding ocr_server.py and .venv_paddleocr/. Call before the first request.
    static void configure(const std::filesystem::path& paddle_ocr_dir);

    // Spawns the worker (if needed) and reports once its models are loaded.
    static void warmUp(ReadyCallback on_done = nullptr);

    // `image_path` must be absolute: the worker runs with cwd = paddle_ocr_dir.
    static void extract(const std::string& image_path, ExtractCallback callback);
};

}  // namespace moneymate
