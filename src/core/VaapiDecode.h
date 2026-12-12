#pragma once

// VA-API decoding, for GPUs whose Vulkan driver has no video decode for a
// clip's codec but whose VA-API driver has (older AMD cards, Intel's
// integrated GPUs before Mesa gave them Vulkan video): the process's one
// VA-API device for the lens decoders, what it decodes, and the developer
// switch that picks the decoder.

#include <string>

struct AVBufferRef;

namespace core {

// A new reference to the process's VA-API device for decoding (caller
// unrefs), created on first use on the render node of the GPU that stitches
// (core::gpuChoice) and kept for the process lifetime; nullptr when it
// can't be (no VA-API driver for that GPU), said once in the log. Not
// libva's default node when that GPU has none: on a laptop with two GPUs
// that would decode on the other one. Thread-safe.
AVBufferRef *sharedVaapiDevice();

// What the shared device decodes, from its driver (VAEntrypointVLD for the
// profile); creates the device. `device` false when there is none (`why`
// says so). Asked once, then kept. Thread-safe.
struct VaapiDecodeSupport {
    bool device = false;
    bool h264 = false; // High profile, what cameras record
    bool h265 = false; // Main
    bool h265Main10 = false;
    std::string driver; // the driver's own name for itself
    std::string why;    // when !device
};
const VaapiDecodeSupport &vaapiDecodeSupport();
// vaapiDecodeSupport() as a diagnostics line: "VA-API decode: H.264 yes,
// H.265 yes, H.265 Main 10 no (<driver>)", or why there's none.
std::string describeVaapiDecode();

// The decoders a clip may open on, from ORBIS_DECODER ("vulkan", "vaapi" or
// "cpu": only that one); unset, the order Vulkan video, VA-API, processor.
// Any other value is reported once and ignored. Read at each call, so a tool
// can change it between clips.
enum class DecoderChoice {
    Any,
    Vulkan,
    Vaapi,
    Cpu
};
DecoderChoice decoderChoice();

} // namespace core
