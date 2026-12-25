#include "FisheyeDemuxOpen.h"

#include "Log.h"
#include "VulkanHwDevice.h" // core::vulkanDecodeDevice

#include <orbis-core/media/FisheyeDemux.h>

extern "C" {
#include <libavutil/buffer.h>
}

#include <cstdint>
#include <cstdio>

namespace core {

const char *decoderName(DecoderChoice d)
{
    switch (d) {
    case DecoderChoice::Vulkan:
        return "Vulkan video";
    case DecoderChoice::Vaapi:
        return "VA-API";
    case DecoderChoice::Cpu:
        return "processor";
    case DecoderChoice::Any:
        break;
    }
    return "any";
}

bool openFisheyeDemux(orbiscore::FisheyeDemux &demux, const std::vector<orbiscore::ClipPart> &parts,
                      DecoderChoice &used, std::string &err)
{
    const DecoderChoice choice = decoderChoice();
    const auto tryOn = [&](DecoderChoice d, VulkanDecodeOrder turn) {
        if (choice != DecoderChoice::Any && choice != d)
            return false;
        const bool vulkan = d == DecoderChoice::Vulkan;
        if (vulkan && vulkanDecodeOrder() != turn)
            return false;
        uint64_t generation = 0;
        AVBufferRef *device = vulkan ? vulkanDecodeDevice(turn, &generation) : sharedVaapiDevice();
        std::string e;
        if (!device)
            e = vulkan ? "no Vulkan device" : vaapiDecodeSupport().why;
        else if (demux.open(parts, device, e)) {
            av_buffer_unref(&device);
            used = d;
            log::Info("[decode] %s decode, frames copied to memory\n", decoderName(d));
            return true;
        }
        av_buffer_unref(&device);
        if (vulkan && sharedDeviceLost(generation))
            e = "the graphics card was reset: " + e;
        std::fprintf(stderr, "[decode] %s decode unavailable (%s); trying the next decoder\n",
                     decoderName(d), e.c_str());
        return false;
    };
    // Vulkan video after VA-API once a device was lost while it decoded
    // (core::vulkanDecodeOrder).
    if (tryOn(DecoderChoice::Vulkan, VulkanDecodeOrder::First) ||
        tryOn(DecoderChoice::Vaapi, VulkanDecodeOrder::First) ||
        tryOn(DecoderChoice::Vulkan, VulkanDecodeOrder::AfterVaapi))
        return true;
    if (!demux.open(parts, err))
        return false;
    used = DecoderChoice::Cpu;
    log::Info("[decode] processor decode\n");
    return true;
}

} // namespace core
