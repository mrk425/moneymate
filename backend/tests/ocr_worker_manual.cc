// Manual Checkpoint-2 check for OcrWorker (not run by ctest: needs the PaddleOCR venv
// and downloaded models). Warms the worker up, then scans the same image twice and
// prints the box count and timing of each step. The second scan should take a few
// seconds, not 20+, because the models stay loaded.
//
//   ocr_worker_manual <paddle_ocr_dir> <image>

#include "moneymate/OcrWorker.h"

#include <drogon/drogon.h>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <memory>

using Clock = std::chrono::steady_clock;

namespace
{
    double secondsSince(Clock::time_point start)
    {
        return std::chrono::duration<double>(Clock::now() - start).count();
    }

    int exit_code = 1;

    void scan(const std::string &image, int remaining)
    {
        const auto start = Clock::now();
        moneymate::OcrWorker::extract(image, [image, remaining, start](auto boxes, std::string error) {
            if (!boxes)
            {
                std::cout << "extract failed after " << secondsSince(start) << " s: " << error << std::endl;
                drogon::app().getLoop()->quit();
                return;
            }
            std::cout << "extract: " << boxes->size() << " boxes in " << secondsSince(start) << " s" << std::endl;
            for (std::size_t i = 0; i < boxes->size() && i < 5; ++i)
                std::cout << "  \"" << (*boxes)[i].text << "\" score=" << (*boxes)[i].score << std::endl;
            if (remaining > 1)
            {
                scan(image, remaining - 1);
                return;
            }
            exit_code = 0;
            drogon::app().getLoop()->quit();
        });
    }
} // namespace

int main(int argc, char **argv)
{
    if (argc != 3)
    {
        std::cerr << "usage: ocr_worker_manual <paddle_ocr_dir> <image>\n";
        return 2;
    }
    moneymate::OcrWorker::configure(argv[1]);
    const auto image = std::filesystem::absolute(argv[2]).string();

    auto *loop = drogon::app().getLoop();
    loop->queueInLoop([image] {
        const auto start = Clock::now();
        moneymate::OcrWorker::warmUp([image, start](std::string error) {
            if (!error.empty())
            {
                std::cout << "warmUp failed after " << secondsSince(start) << " s: " << error << std::endl;
                drogon::app().getLoop()->quit();
                return;
            }
            std::cout << "warmUp: ready in " << secondsSince(start) << " s" << std::endl;
            scan(image, 2);
        });
    });
    loop->loop();
    return exit_code;
}
