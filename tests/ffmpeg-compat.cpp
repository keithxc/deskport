#include "app/streaming/video/ffmpeg_compat.h"
#include "app/streaming/video/ffmpeg-renderers/plvk_vulkan_compat.h"

#include <cassert>
#include <cstring>
#include <vector>

namespace {

struct FakePhysicalDevice {
    std::vector<VkQueueFamilyProperties> baseProps;
    std::vector<VkVideoCodecOperationFlagsKHR> videoCaps;
};

VKAPI_ATTR void VKAPI_CALL fakeGetQueueFamilyProps(
    VkPhysicalDevice physicalDevice,
    uint32_t* pQueueFamilyPropertyCount,
    VkQueueFamilyProperties* pQueueFamilyProperties)
{
    const auto* dev = reinterpret_cast<const FakePhysicalDevice*>(physicalDevice);
    if (!pQueueFamilyProperties) {
        *pQueueFamilyPropertyCount = static_cast<uint32_t>(dev->baseProps.size());
        return;
    }
    const uint32_t count = std::min<uint32_t>(*pQueueFamilyPropertyCount,
                                              static_cast<uint32_t>(dev->baseProps.size()));
    for (uint32_t i = 0; i < count; i++) {
        pQueueFamilyProperties[i] = dev->baseProps[i];
    }
    *pQueueFamilyPropertyCount = count;
}

#ifdef VK_KHR_video_queue
VKAPI_ATTR void VKAPI_CALL fakeGetQueueFamilyProps2(
    VkPhysicalDevice physicalDevice,
    uint32_t* pQueueFamilyPropertyCount,
    VkQueueFamilyProperties2* pQueueFamilyProperties)
{
    const auto* dev = reinterpret_cast<const FakePhysicalDevice*>(physicalDevice);
    if (!pQueueFamilyProperties) {
        *pQueueFamilyPropertyCount = static_cast<uint32_t>(dev->baseProps.size());
        return;
    }
    const uint32_t count = std::min<uint32_t>(*pQueueFamilyPropertyCount,
                                              static_cast<uint32_t>(dev->baseProps.size()));
    for (uint32_t i = 0; i < count; i++) {
        pQueueFamilyProperties[i].queueFamilyProperties = dev->baseProps[i];
        auto* next = static_cast<VkBaseOutStructure*>(pQueueFamilyProperties[i].pNext);
        while (next) {
            if (next->sType == VK_STRUCTURE_TYPE_QUEUE_FAMILY_VIDEO_PROPERTIES_KHR) {
                auto* vp = reinterpret_cast<VkQueueFamilyVideoPropertiesKHR*>(next);
                vp->videoCodecOperations = (i < dev->videoCaps.size()) ? dev->videoCaps[i] : 0;
            }
            next = next->pNext;
        }
    }
    *pQueueFamilyPropertyCount = count;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL fakeGetProcAddrWithProps2(VkInstance, const char* name)
{
    if (std::strcmp(name, "vkGetPhysicalDeviceQueueFamilyProperties2") == 0) {
        return reinterpret_cast<PFN_vkVoidFunction>(fakeGetQueueFamilyProps2);
    }
    return nullptr;
}
#endif

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL fakeGetProcAddrNull(VkInstance, const char*)
{
    return nullptr;
}

void fakeLockQueue(AVHWDeviceContext*, uint32_t, uint32_t) {}
void fakeUnlockQueue(AVHWDeviceContext*, uint32_t, uint32_t) {}

void testCodecPixelFormats()
{
    assert(deskportCodecPixelFormats(nullptr) == nullptr);
    const AVCodec* h264 = avcodec_find_decoder(AV_CODEC_ID_H264);
    assert(h264 != nullptr);
    const AVPixelFormat* fmts = deskportCodecPixelFormats(h264);
    if (fmts != nullptr) {
        bool sawFormat = false;
        for (int i = 0; fmts[i] != AV_PIX_FMT_NONE; i++) {
            sawFormat = true;
            assert(i < 512);
        }
        assert(sawFormat);
    }
}

void testVulkanQueuePopulation()
{
    FakePhysicalDevice dev;
    dev.baseProps = {
        { VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT | VK_QUEUE_TRANSFER_BIT, 2, 64, {1, 1, 1} },
        { VK_QUEUE_TRANSFER_BIT, 1, 64, {1, 1, 1} },
        { VK_QUEUE_VIDEO_DECODE_BIT_KHR, 1, 64, {1, 1, 1} },
        { VK_QUEUE_VIDEO_DECODE_BIT_KHR, 2, 64, {1, 1, 1} },
    };
#ifdef VK_KHR_video_queue
    dev.videoCaps = {
        0,
        0,
        VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR | VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR,
        VK_VIDEO_CODEC_OPERATION_DECODE_AV1_BIT_KHR,
    };
#endif

    pl_vulkan_t vk = {};
    vk.phys_device = reinterpret_cast<VkPhysicalDevice>(&dev);
    vk.queue_graphics.index = 0;
    vk.queue_graphics.count = 1;
    vk.queue_compute.index = 0;
    vk.queue_compute.count = 2;
    vk.queue_transfer.index = 1;
    vk.queue_transfer.count = 1;

    auto legacyGetDecodeQueue = [&](VkQueueFlags flags, uint32_t* idx, uint32_t* count) -> bool {
        for (uint32_t i = 0; i < dev.baseProps.size(); i++) {
            if ((dev.baseProps[i].queueFlags & flags) == flags) {
                *idx = i;
                *count = dev.baseProps[i].queueCount;
                return true;
            }
        }
        return false;
    };

    AVVulkanDeviceContext ctx = {};
#ifdef VK_KHR_video_queue
    ctx.get_proc_addr = fakeGetProcAddrWithProps2;
#else
    ctx.get_proc_addr = fakeGetProcAddrNull;
#endif
    assert(deskportPopulatePlVkDeviceQueues(&ctx, &vk, fakeGetQueueFamilyProps,
                                            fakeLockQueue, fakeUnlockQueue, legacyGetDecodeQueue));

#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(59, 39, 100)
    // Graphics + compute merged on family 0, transfer on family 1, two decode queues on families 2 and 3.
    assert(ctx.nb_qf == 4);
    assert(ctx.qf[0].idx == 0 && ctx.qf[0].num == 2);
    assert(ctx.qf[0].flags == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT));
    assert(ctx.qf[1].idx == 1 && ctx.qf[1].num == 1 && ctx.qf[1].flags == VK_QUEUE_TRANSFER_BIT);
    assert(ctx.qf[2].idx == 2 && ctx.qf[2].num == 1 && ctx.qf[2].flags == VK_QUEUE_VIDEO_DECODE_BIT_KHR);
    assert(ctx.qf[3].idx == 3 && ctx.qf[3].num == 2 && ctx.qf[3].flags == VK_QUEUE_VIDEO_DECODE_BIT_KHR);
#ifdef VK_KHR_video_queue
    assert(ctx.qf[2].video_caps ==
           (VK_VIDEO_CODEC_OPERATION_DECODE_H264_BIT_KHR | VK_VIDEO_CODEC_OPERATION_DECODE_H265_BIT_KHR));
    assert(ctx.qf[3].video_caps == VK_VIDEO_CODEC_OPERATION_DECODE_AV1_BIT_KHR);
#endif

    // Fallback path when vkGetPhysicalDeviceQueueFamilyProperties2 is unavailable.
    AVVulkanDeviceContext fallbackCtx = {};
    fallbackCtx.get_proc_addr = fakeGetProcAddrNull;
    assert(deskportPopulatePlVkDeviceQueues(&fallbackCtx, &vk, fakeGetQueueFamilyProps,
                                            fakeLockQueue, fakeUnlockQueue, legacyGetDecodeQueue));
    assert(fallbackCtx.nb_qf == 4);
    assert(fallbackCtx.qf[2].idx == 2 && fallbackCtx.qf[2].video_caps == 0);
#else
    assert(ctx.queue_family_index == 0 && ctx.nb_graphics_queues == 1);
    assert(ctx.queue_family_tx_index == 1 && ctx.nb_tx_queues == 1);
    assert(ctx.queue_family_comp_index == 0 && ctx.nb_comp_queues == 2);
    assert(ctx.queue_family_decode_index == 2 && ctx.nb_decode_queues == 1);
#endif

    // Device without any video decode queue must fail cleanly.
    FakePhysicalDevice noDecodeDev;
    noDecodeDev.baseProps = { { VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_TRANSFER_BIT | VK_QUEUE_COMPUTE_BIT, 1, 64, {1, 1, 1} } };
    vk.phys_device = reinterpret_cast<VkPhysicalDevice>(&noDecodeDev);
    auto noDecodeLookup = [&](VkQueueFlags, uint32_t*, uint32_t*) { return false; };
    AVVulkanDeviceContext noDecodeCtx = {};
#ifdef VK_KHR_video_queue
    noDecodeCtx.get_proc_addr = fakeGetProcAddrWithProps2;
#else
    noDecodeCtx.get_proc_addr = fakeGetProcAddrNull;
#endif
    assert(!deskportPopulatePlVkDeviceQueues(&noDecodeCtx, &vk, fakeGetQueueFamilyProps,
                                             fakeLockQueue, fakeUnlockQueue, noDecodeLookup));
}

} // namespace

int main()
{
    testCodecPixelFormats();
    testVulkanQueuePopulation();
    return 0;
}
