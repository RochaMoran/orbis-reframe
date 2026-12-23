#pragma once

// Where the faces in a picture are (YuNet, resources/models/yunet, on the
// processor): what Create video turns its shots of people to. OpenCV is
// behind a pimpl; this header pulls in none of it.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace track {

// In the picture's pixels.
struct FaceBox {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    float score = 0.0f; // 0..1
};

class FaceDetector {
public:
    // `modelDir` empty: where the app's models are (core::paths::modelDir).
    explicit FaceDetector(const std::string &modelDir = {});
    ~FaceDetector();
    FaceDetector(const FaceDetector &) = delete;
    FaceDetector &operator=(const FaceDetector &) = delete;

    // The model is there and loaded. Without it find() finds nothing.
    bool ready() const;
    // The side of the square pictures the model takes.
    static constexpr int kSide = 640;
    // `rgba`: kSide x kSide, 8 bits a channel, tightly packed.
    std::vector<FaceBox> find(const uint8_t *rgba);

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace track
