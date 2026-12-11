#!/usr/bin/env python3
"""Preserve external DMA-BUF contents (including AMD DCC metadata) on Vulkan acquire."""
from pathlib import Path
import sys

root = Path(sys.argv[1])
source = root / 'src/platform/linux/vulkan_encode.cpp'
s = source.read_text()

marker = '      if (!src.acquired) {'
field_marker = '      bool acquired = false;'

if marker in s and field_marker in s:
    raise SystemExit(0)
if (marker in s) != (field_marker in s):
    raise SystemExit('Partial Vulkan DMA-BUF layout overlay')

struct_anchor = '''    struct src_image_t {
      VkImage image = VK_NULL_HANDLE;
      VkDeviceMemory mem = VK_NULL_HANDLE;
      VkImageView view = VK_NULL_HANDLE;
    };'''

struct_replacement = '''    struct src_image_t {
      VkImage image = VK_NULL_HANDLE;
      VkDeviceMemory mem = VK_NULL_HANDLE;
      VkImageView view = VK_NULL_HANDLE;
      bool acquired = false;
    };'''

barrier_anchor = '''      // Transition source image to SHADER_READ_ONLY
      VkImageMemoryBarrier src_barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
      src_barrier.srcAccessMask = 0;
      src_barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
      src_barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
      src_barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      src_barrier.image = src.image;
      src_barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
      src_barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
      src_barrier.dstQueueFamilyIndex = vk_dev.compute_qf;

      vkCmdPipelineBarrier(cmd_buf, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &src_barrier);'''

barrier_replacement = '''      // Acquire imported DMA-BUF once using GENERAL so drivers (notably RADV
      // on AMD GFX11+ with DCC modifiers) preserve pixel and metadata planes
      // instead of fast-clearing the image to black on UNDEFINED.
      if (!src.acquired) {
        VkImageMemoryBarrier src_barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        src_barrier.srcAccessMask = 0;
        src_barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        src_barrier.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        src_barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        src_barrier.image = src.image;
        src_barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        src_barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
        src_barrier.dstQueueFamilyIndex = vk_dev.compute_qf;

        vkCmdPipelineBarrier(cmd_buf, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &src_barrier);
        src.acquired = true;
      }'''

if s.count(struct_anchor) != 1:
    raise SystemExit('Vulkan DMA-BUF src_image_t anchor mismatch')
if s.count(barrier_anchor) != 1:
    raise SystemExit('Vulkan DMA-BUF src_barrier anchor mismatch')

s = s.replace(struct_anchor, struct_replacement, 1)
s = s.replace(barrier_anchor, barrier_replacement, 1)
source.write_text(s)
