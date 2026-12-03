#pragma once

#include <libplacebo/vulkan.h>

extern "C" {
#include <libavutil/hwcontext_vulkan.h>
#include <libavutil/version.h>
}

#include <cstdint>
#include <vector>

#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(59, 39, 100)
inline void deskportAddVulkanQueueFamily(AVVulkanDeviceContext* vkCtx,
                                         int idx,
                                         int num,
                                         VkQueueFlags flags,
                                         VkVideoCodecOperationFlagsKHR videoCaps = 0)
{
    if (!vkCtx || idx < 0 || num <= 0 || flags == 0) {
        return;
    }

    for (int i = 0; i < vkCtx->nb_qf; i++) {
        if (vkCtx->qf[i].idx == idx) {
            if (num > vkCtx->qf[i].num) {
                vkCtx->qf[i].num = num;
            }
            vkCtx->qf[i].flags = static_cast<VkQueueFlagBits>(vkCtx->qf[i].flags | flags);
            vkCtx->qf[i].video_caps = static_cast<VkVideoCodecOperationFlagBitsKHR>(
                vkCtx->qf[i].video_caps | videoCaps);
            return;
        }
    }

    constexpr int kMaxQueueFamilies = static_cast<int>(sizeof(vkCtx->qf) / sizeof(vkCtx->qf[0]));
    if (vkCtx->nb_qf >= kMaxQueueFamilies) {
        return;
    }

    AVVulkanDeviceQueueFamily& entry = vkCtx->qf[vkCtx->nb_qf++];
    entry.idx = idx;
    entry.num = num;
    entry.flags = static_cast<VkQueueFlagBits>(flags);
    entry.video_caps = static_cast<VkVideoCodecOperationFlagBitsKHR>(videoCaps);
}
#endif

template <typename GetQueueFn>
inline bool deskportPopulatePlVkDeviceQueues(
    AVVulkanDeviceContext* vkCtx,
    pl_vulkan vulkan,
    PFN_vkGetPhysicalDeviceQueueFamilyProperties getQueueFamilyProps,
    void (*lockQueue)(AVHWDeviceContext*, uint32_t, uint32_t),
    void (*unlockQueue)(AVHWDeviceContext*, uint32_t, uint32_t),
    GetQueueFn&& getDecodeQueue)
{
    if (!vkCtx || !vulkan) {
        return false;
    }

#if LIBAVUTIL_VERSION_INT > AV_VERSION_INT(58, 9, 100) && \
    (!defined(FF_API_VULKAN_SYNC_QUEUES) || FF_API_VULKAN_SYNC_QUEUES)
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
    vkCtx->lock_queue = lockQueue;
    vkCtx->unlock_queue = unlockQueue;
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
#else
    (void)lockQueue;
    (void)unlockQueue;
#endif

#if LIBAVUTIL_VERSION_INT >= AV_VERSION_INT(59, 39, 100)
    (void)getDecodeQueue;
    vkCtx->nb_qf = 0;
    deskportAddVulkanQueueFamily(vkCtx, vulkan->queue_graphics.index, vulkan->queue_graphics.count,
                                 VK_QUEUE_GRAPHICS_BIT);
    deskportAddVulkanQueueFamily(vkCtx, vulkan->queue_transfer.index, vulkan->queue_transfer.count,
                                 VK_QUEUE_TRANSFER_BIT);
    deskportAddVulkanQueueFamily(vkCtx, vulkan->queue_compute.index, vulkan->queue_compute.count,
                                 VK_QUEUE_COMPUTE_BIT);

    bool hasDecodeQueue = false;
#ifdef VK_KHR_video_queue
    auto getQueueFamilyProps2 = vkCtx->get_proc_addr
        ? reinterpret_cast<PFN_vkGetPhysicalDeviceQueueFamilyProperties2>(
              vkCtx->get_proc_addr(vkCtx->inst, "vkGetPhysicalDeviceQueueFamilyProperties2"))
        : nullptr;
    if (getQueueFamilyProps2) {
        uint32_t queueFamilyCount = 0;
        getQueueFamilyProps2(vulkan->phys_device, &queueFamilyCount, nullptr);
        if (queueFamilyCount > 0) {
            std::vector<VkQueueFamilyProperties2> props2(queueFamilyCount);
            std::vector<VkQueueFamilyVideoPropertiesKHR> videoProps(queueFamilyCount);
            for (uint32_t i = 0; i < queueFamilyCount; i++) {
                videoProps[i] = {};
                videoProps[i].sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_VIDEO_PROPERTIES_KHR;
                props2[i] = {};
                props2[i].sType = VK_STRUCTURE_TYPE_QUEUE_FAMILY_PROPERTIES_2;
                props2[i].pNext = &videoProps[i];
            }
            getQueueFamilyProps2(vulkan->phys_device, &queueFamilyCount, props2.data());
            for (uint32_t i = 0; i < queueFamilyCount; i++) {
                const VkQueueFamilyProperties& props = props2[i].queueFamilyProperties;
                if ((props.queueFlags & VK_QUEUE_VIDEO_DECODE_BIT_KHR) == VK_QUEUE_VIDEO_DECODE_BIT_KHR &&
                    props.queueCount > 0) {
                    deskportAddVulkanQueueFamily(vkCtx, static_cast<int>(i), static_cast<int>(props.queueCount),
                                                 VK_QUEUE_VIDEO_DECODE_BIT_KHR, videoProps[i].videoCodecOperations);
                    hasDecodeQueue = true;
                }
            }
        }
    } else
#endif
    if (getQueueFamilyProps) {
        uint32_t queueFamilyCount = 0;
        getQueueFamilyProps(vulkan->phys_device, &queueFamilyCount, nullptr);
        std::vector<VkQueueFamilyProperties> props(queueFamilyCount);
        if (queueFamilyCount > 0) {
            getQueueFamilyProps(vulkan->phys_device, &queueFamilyCount, props.data());
        }
        for (uint32_t i = 0; i < queueFamilyCount; i++) {
            if ((props[i].queueFlags & VK_QUEUE_VIDEO_DECODE_BIT_KHR) == VK_QUEUE_VIDEO_DECODE_BIT_KHR &&
                props[i].queueCount > 0) {
                deskportAddVulkanQueueFamily(vkCtx, static_cast<int>(i), static_cast<int>(props[i].queueCount),
                                             VK_QUEUE_VIDEO_DECODE_BIT_KHR);
                hasDecodeQueue = true;
            }
        }
    }
    return hasDecodeQueue;
#else
    (void)getQueueFamilyProps;
    vkCtx->queue_family_index = vulkan->queue_graphics.index;
    vkCtx->nb_graphics_queues = vulkan->queue_graphics.count;
    vkCtx->queue_family_tx_index = vulkan->queue_transfer.index;
    vkCtx->nb_tx_queues = vulkan->queue_transfer.count;
    vkCtx->queue_family_comp_index = vulkan->queue_compute.index;
    vkCtx->nb_comp_queues = vulkan->queue_compute.count;

    static_assert(sizeof(vkCtx->queue_family_decode_index) == sizeof(uint32_t), "sizeof(int) != sizeof(uint32_t)");
    static_assert(sizeof(vkCtx->nb_decode_queues) == sizeof(uint32_t), "sizeof(int) != sizeof(uint32_t)");
    return getDecodeQueue(VK_QUEUE_VIDEO_DECODE_BIT_KHR,
                          reinterpret_cast<uint32_t*>(&vkCtx->queue_family_decode_index),
                          reinterpret_cast<uint32_t*>(&vkCtx->nb_decode_queues));
#endif
}
