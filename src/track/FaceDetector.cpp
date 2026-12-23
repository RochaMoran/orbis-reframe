#include "FaceDetector.h"

#include <DataPaths.h>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/objdetect.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace track {
namespace {
// Below this it is as often a bag or a mirror as a face.
constexpr float kLeastScore = 0.75f;
} // namespace

struct FaceDetector::Impl {
    cv::Ptr<cv::FaceDetectorYN> net;
};

FaceDetector::FaceDetector(const std::string &modelDir)
    : d(std::make_unique<Impl>())
{
    const std::string dir = modelDir.empty() ? core::paths::modelDir("yunet") : modelDir;
    // Read here rather than by OpenCV, which can't open every path on Windows.
    std::ifstream in(std::filesystem::path(std::u8string(dir.begin(), dir.end())) / "yunet.onnx",
                     std::ios::binary);
    const std::vector<uchar> model((std::istreambuf_iterator<char>(in)),
                                   std::istreambuf_iterator<char>());
    if (model.empty())
        return;
    try {
        d->net = cv::FaceDetectorYN::create("onnx", model, {}, cv::Size(kSide, kSide), kLeastScore);
    } catch (const cv::Exception &e) {
        std::fprintf(stderr, "[faces] the model can't be loaded: %s\n", e.what());
    }
}

FaceDetector::~FaceDetector() = default;

bool FaceDetector::ready() const { return !d->net.empty(); }

std::vector<FaceBox> FaceDetector::find(const uint8_t *rgba)
{
    std::vector<FaceBox> out;
    if (!ready())
        return out;
    try {
        cv::Mat bgr, found;
        cv::cvtColor(cv::Mat(kSide, kSide, CV_8UC4, const_cast<uint8_t *>(rgba)), bgr,
                     cv::COLOR_RGBA2BGR);
        d->net->detect(bgr, found);
        // A row a face: its box, five points, the score.
        for (int i = 0; i < found.rows; ++i) {
            const float *f = found.ptr<float>(i);
            out.push_back({f[0], f[1], f[2], f[3], f[14]});
        }
    } catch (const cv::Exception &e) {
        std::fprintf(stderr, "[faces] %s\n", e.what());
    }
    return out;
}

} // namespace track
