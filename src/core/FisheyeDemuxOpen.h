#pragma once

// A clip's lens decoders for work that reads the pictures in memory (the
// lens calibration's chart detection): on the GPU when it can decode the
// clip, as playback does, its frames copied to memory.

#include "VaapiDecode.h" // core::DecoderChoice

#include <string>
#include <vector>

namespace orbiscore {
class FisheyeDemux;
struct ClipPart;
} // namespace orbiscore

namespace core {

// Opens `demux` on `parts` with the first decoder that takes the clip, in
// playback's order: Vulkan video, VA-API, the processor (VA-API before
// Vulkan video once the graphics card was reset under it,
// core::vulkanDecodeOrder); with
// ORBIS_DECODER set, that one and then the processor. A GPU decoder that
// can't (no decode for the codec, a full graphics memory) is passed over,
// said in the log. The GPU's pictures are the processor's, byte for byte
// (FisheyeDemux). `used` gets the decoder that took it: Vulkan, Vaapi or
// Cpu. False with `err` set when the processor's can't open it either.
bool openFisheyeDemux(orbiscore::FisheyeDemux &demux, const std::vector<orbiscore::ClipPart> &parts,
                      DecoderChoice &used, std::string &err);

// A decoder's name for the log: "Vulkan video", "VA-API", "processor".
const char *decoderName(DecoderChoice d);

} // namespace core
