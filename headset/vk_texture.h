// A Vulkan texture for an overlay (passed with SetOverlayTexture).
// SetOverlayRaw isn't used: every swap leaves 15 to 40ms without a texture (flicker),
// and as it goes through shared memory it is a suspect for the compositor's SIGBUS at exit.
#pragma once

#include <vulkan/vulkan.h>

#include <cstdint>
#include <string>

/**
 * A Vulkan device made with the GPU and extensions OpenVR names.
 * Made after OpenVR starts, destroyed after VR_Shutdown.
 */
class VulkanContext {
public:
    VulkanContext() = default;
    ~VulkanContext();
    VulkanContext(const VulkanContext&) = delete;
    VulkanContext& operator=(const VulkanContext&) = delete;

    /**
     * Makes the instance, device, queue and command pool (OpenVR must be running).
     * @param error the reason for a failure
     * @return true on success
     */
    bool init(std::string& error);

    /** Destroys all that was made. Does nothing if nothing was. */
    void destroy();

    /**
     * Finds a fitting memory type.
     * @param typeBits the usable types, as bits (VkMemoryRequirements::memoryTypeBits)
     * @param properties the needed properties
     * @return the type's index, UINT32_MAX if none fits
     */
    uint32_t findMemoryType(uint32_t typeBits, VkMemoryPropertyFlags properties) const;

    /** @return true once set up */
    bool ready() const { return device_ != VK_NULL_HANDLE; }

    /** @return the Vulkan instance */
    VkInstance instance() const { return instance_; }
    /** @return the GPU the HMD is connected to */
    VkPhysicalDevice physicalDevice() const { return physicalDevice_; }
    /** @return the logical device */
    VkDevice device() const { return device_; }
    /** @return the queue for transfers */
    VkQueue queue() const { return queue_; }
    /** @return the queue family's index */
    uint32_t queueFamily() const { return queueFamily_; }
    /** @return the command pool */
    VkCommandPool commandPool() const { return commandPool_; }

private:
    VkInstance instance_ = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t queueFamily_ = 0;
    VkCommandPool commandPool_ = VK_NULL_HANDLE;
};

/**
 * The texture for one overlay. Has two images and writes them in turn
 * (so it never writes to an image the compositor is still reading).
 */
class OverlayTexture {
public:
    OverlayTexture() = default;
    ~OverlayTexture();
    OverlayTexture(const OverlayTexture&) = delete;
    OverlayTexture& operator=(const OverlayTexture&) = delete;

    /**
     * Makes the images, transfer buffer and command buffer.
     * @param context a Vulkan context that is set up
     * @param width the width (px)
     * @param height the height (px)
     * @param error the reason for a failure
     * @param bgra B8G8R8A8 (cairo's ARGB32 bytes as they are) instead of R8G8B8A8
     * @return true on success
     */
    bool create(VulkanContext& context, int width, int height, std::string& error, bool bgra = false);

    /** Destroys what was made (after waiting for the GPU). */
    void destroy();

    /**
     * Copies RGBA pixels to a GPU image and passes it to the overlay with SetOverlayTexture.
     * It waits for the transfer first, so the image is complete when it is handed over.
     * @param overlayHandle vr::VROverlayHandle_t
     * @param rgba non-premultiplied RGBA, 8 bit (width * height * 4 bytes)
     * @param error the reason for a failure
     * @return true on success
     */
    bool update(uint64_t overlayHandle, const uint8_t* rgba, std::string& error);

    /** @return true if it was made */
    bool ready() const { return fence_ != VK_NULL_HANDLE; }

private:
    VulkanContext* context_ = nullptr;
    int width_ = 0;
    int height_ = 0;
    VkFormat format_ = VK_FORMAT_R8G8B8A8_UNORM;
    VkImage images_[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    VkDeviceMemory imageMemory_[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    bool imageUsed_[2] = {false, false};  ///< whether it was ever written (sets the layout it changes from)
    int next_ = 0;                        ///< the image to write next
    VkBuffer staging_ = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory_ = VK_NULL_HANDLE;
    void* stagingMapped_ = nullptr;
    VkCommandBuffer commandBuffer_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    bool pending_ = false;  ///< the last transfer had not finished when we stopped waiting for it
};
