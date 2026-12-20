#include "FisheyeDemuxOpen.h"

#include "Log.h"
#include "VulkanHwDevice.h" // core::sharedVulkanDevice

#include <orbis-core/media/FisheyeDemux.h>

extern "C" {
#include <libavutil/buffer.h>
}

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
    for (const DecoderChoice d : {DecoderChoice::Vulkan, DecoderChoice::Vaapi}) {
        if (choice != DecoderChoice::Any && choice != d)
            continue;
        AVBufferRef *device =
            d == DecoderChoice::Vulkan ? sharedVulkanDevice() : sharedVaapiDevice();
        std::string e;
        if (!device)
            e = d == DecoderChoice::Vulkan ? "no Vulkan device" : vaapiDecodeSupport().why;
        else if (demux.open(parts, device, e)) {
            av_buffer_unref(&device);
            used = d;
            log::Info("[decode] %s decode, frames copied to memory\n", decoderName(d));
            return true;
        }
        av_buffer_unref(&device);
        std::fprintf(stderr, "[decode] %s decode unavailable (%s); trying the next decoder\n",
                     decoderName(d), e.c_str());
    }
    if (!demux.open(parts, err))
        return false;
    used = DecoderChoice::Cpu;
    log::Info("[decode] processor decode\n");
    return true;
}

} // namespace core
