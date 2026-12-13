#include "VaapiDecode.h"

#include "GpuChoice.h"
#include "Log.h"

extern "C" {
#include <libavutil/buffer.h>
#include <libavutil/hwcontext.h>
#ifndef _WIN32
#include <libavutil/hwcontext_vaapi.h>
#endif
}

#ifndef _WIN32
#include <va/va.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace core {

#ifdef _WIN32

AVBufferRef *sharedVaapiDevice()
{
    static std::once_flag said;
    std::call_once(said, [] { log::Info("[vaapi] no VA-API decode: VA-API is Linux-only\n"); });
    return nullptr;
}

const VaapiDecodeSupport &vaapiDecodeSupport()
{
    static const VaapiDecodeSupport s = [] {
        VaapiDecodeSupport out;
        out.why = "VA-API is Linux-only";
        return out;
    }();
    return s;
}

#else

namespace {

std::mutex g_mx;
bool g_tried = false;            // guarded by g_mx
AVBufferRef *g_device = nullptr; // guarded by g_mx
std::string g_why;               // guarded by g_mx: why there's no device

bool hasVld(VADisplay dpy, VAProfile profile)
{
    std::vector<VAEntrypoint> eps(static_cast<size_t>(std::max(vaMaxNumEntrypoints(dpy), 0)));
    int n = 0;
    if (eps.empty() || vaQueryConfigEntrypoints(dpy, profile, eps.data(), &n) != VA_STATUS_SUCCESS)
        return false;
    for (int i = 0; i < n; ++i)
        if (eps[static_cast<size_t>(i)] == VAEntrypointVLD)
            return true;
    return false;
}

} // namespace

AVBufferRef *sharedVaapiDevice()
{
    std::lock_guard<std::mutex> lk(g_mx);
    if (!g_tried) {
        g_tried = true;
        const GpuInfo *gpu = gpuChoice().best();
        if (!gpu) {
            g_why = "no GPU";
        } else if (!gpu->hasRenderNode) {
            g_why = "the Vulkan driver doesn't say which render node " + gpu->name + " is";
        } else {
            const std::string node = "/dev/dri/renderD" + std::to_string(gpu->renderMinor);
            if (av_hwdevice_ctx_create(&g_device, AV_HWDEVICE_TYPE_VAAPI, node.c_str(), nullptr,
                                       0) < 0) {
                g_device = nullptr;
                g_why = "no VA-API driver for " + gpu->name + " (" + node + ")";
            }
        }
        if (!g_device)
            log::Info("[vaapi] no VA-API decode: %s\n", g_why.c_str());
    }
    return g_device ? av_buffer_ref(g_device) : nullptr;
}

const VaapiDecodeSupport &vaapiDecodeSupport()
{
    static const VaapiDecodeSupport s = [] {
        VaapiDecodeSupport out;
        AVBufferRef *dev = sharedVaapiDevice();
        if (!dev) {
            std::lock_guard<std::mutex> lk(g_mx);
            out.why = g_why;
            return out;
        }
        out.device = true;
        const auto *dctx = reinterpret_cast<const AVHWDeviceContext *>(dev->data);
        VADisplay dpy = static_cast<const AVVAAPIDeviceContext *>(dctx->hwctx)->display;
        if (const char *vendor = vaQueryVendorString(dpy))
            out.driver = vendor;
        std::vector<VAProfile> profiles(static_cast<size_t>(std::max(vaMaxNumProfiles(dpy), 0)));
        int n = 0;
        if (!profiles.empty() &&
            vaQueryConfigProfiles(dpy, profiles.data(), &n) == VA_STATUS_SUCCESS) {
            for (int i = 0; i < n; ++i) {
                const VAProfile p = profiles[static_cast<size_t>(i)];
                if (p == VAProfileH264High && hasVld(dpy, p))
                    out.h264 = true;
                else if (p == VAProfileHEVCMain && hasVld(dpy, p))
                    out.h265 = true;
                else if (p == VAProfileHEVCMain10 && hasVld(dpy, p))
                    out.h265Main10 = true;
            }
        }
        av_buffer_unref(&dev);
        log::Info("[vaapi] %s: decodes H.264 %s, H.265 %s, H.265 Main 10 %s\n", out.driver.c_str(),
                  out.h264 ? "yes" : "no", out.h265 ? "yes" : "no", out.h265Main10 ? "yes" : "no");
        return out;
    }();
    return s;
}

#endif // _WIN32

std::string describeVaapiDecode()
{
    const VaapiDecodeSupport &s = vaapiDecodeSupport();
    if (!s.device)
        return "VA-API decode: none (" + s.why + ")";
    const auto yesNo = [](bool b) { return b ? "yes" : "no"; };
    return std::string("VA-API decode: H.264 ") + yesNo(s.h264) + ", H.265 " + yesNo(s.h265) +
           ", H.265 Main 10 " + yesNo(s.h265Main10) + " (" + s.driver + ")";
}

DecoderChoice decoderChoice()
{
    const char *env = std::getenv("ORBIS_DECODER");
    if (!env || !*env)
        return DecoderChoice::Any;
    if (!std::strcmp(env, "vulkan"))
        return DecoderChoice::Vulkan;
    if (!std::strcmp(env, "vaapi"))
        return DecoderChoice::Vaapi;
    if (!std::strcmp(env, "cpu"))
        return DecoderChoice::Cpu;
    static std::once_flag reported;
    std::call_once(reported, [env] {
        std::fprintf(stderr, "ORBIS_DECODER=%s isn't vulkan, vaapi or cpu; trying all\n", env);
    });
    return DecoderChoice::Any;
}

} // namespace core
