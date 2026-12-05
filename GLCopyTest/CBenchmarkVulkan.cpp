#include "CBenchmarkVulkan.h"
#include "CMainAppWin32.h"
#include "CBenchmarkWindowWin32.h"
#include <vulkan/vulkan.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace
{
struct VulkanApi
{
	HMODULE loader = nullptr;
	PFN_vkGetInstanceProcAddr getInstanceProcAddr = nullptr;
	PFN_vkEnumeratePhysicalDevices enumeratePhysicalDevices = nullptr;
	PFN_vkGetPhysicalDeviceQueueFamilyProperties getQueueFamilyProperties = nullptr;
	PFN_vkGetPhysicalDeviceMemoryProperties getMemoryProperties = nullptr;
	PFN_vkGetPhysicalDeviceFormatProperties getFormatProperties = nullptr;
	PFN_vkGetPhysicalDeviceProperties getPhysicalDeviceProperties = nullptr;
	PFN_vkCreateDevice createDevice = nullptr;
	PFN_vkGetDeviceProcAddr getDeviceProcAddr = nullptr;
	PFN_vkDestroyInstance destroyInstance = nullptr;
	PFN_vkDestroyDevice destroyDevice = nullptr;
	PFN_vkGetDeviceQueue getDeviceQueue = nullptr;
	PFN_vkCreateBuffer createBuffer = nullptr;
	PFN_vkDestroyBuffer destroyBuffer = nullptr;
	PFN_vkGetBufferMemoryRequirements getBufferMemoryRequirements = nullptr;
	PFN_vkBindBufferMemory bindBufferMemory = nullptr;
	PFN_vkCreateImage createImage = nullptr;
	PFN_vkDestroyImage destroyImage = nullptr;
	PFN_vkGetImageMemoryRequirements getImageMemoryRequirements = nullptr;
	PFN_vkBindImageMemory bindImageMemory = nullptr;
	PFN_vkAllocateMemory allocateMemory = nullptr;
	PFN_vkFreeMemory freeMemory = nullptr;
	PFN_vkMapMemory mapMemory = nullptr;
	PFN_vkUnmapMemory unmapMemory = nullptr;
	PFN_vkFlushMappedMemoryRanges flushMappedMemoryRanges = nullptr;
	PFN_vkCreateCommandPool createCommandPool = nullptr;
	PFN_vkDestroyCommandPool destroyCommandPool = nullptr;
	PFN_vkAllocateCommandBuffers allocateCommandBuffers = nullptr;
	PFN_vkBeginCommandBuffer beginCommandBuffer = nullptr;
	PFN_vkEndCommandBuffer endCommandBuffer = nullptr;
	PFN_vkCmdPipelineBarrier cmdPipelineBarrier = nullptr;
	PFN_vkCmdCopyBufferToImage cmdCopyBufferToImage = nullptr;
	PFN_vkCreateFence createFence = nullptr;
	PFN_vkDestroyFence destroyFence = nullptr;
	PFN_vkResetFences resetFences = nullptr;
	PFN_vkWaitForFences waitForFences = nullptr;
	PFN_vkQueueSubmit queueSubmit = nullptr;
	PFN_vkQueueWaitIdle queueWaitIdle = nullptr;
	PFN_vkCreateQueryPool createQueryPool = nullptr;
	PFN_vkDestroyQueryPool destroyQueryPool = nullptr;
	PFN_vkCmdResetQueryPool cmdResetQueryPool = nullptr;
	PFN_vkCmdWriteTimestamp cmdWriteTimestamp = nullptr;
	PFN_vkGetQueryPoolResults getQueryPoolResults = nullptr;
	PFN_vkDeviceWaitIdle deviceWaitIdle = nullptr;
} api;

VkInstance instance = VK_NULL_HANDLE;
VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
VkDevice device = VK_NULL_HANDLE;
VkQueue queue = VK_NULL_HANDLE;
uint32_t queueFamilyIndex = 0;
uint32_t timestampValidBits = 0;
float timestampPeriod = 0.0f;
VkDeviceSize stagingBufferSize = 0;
VkDeviceSize uploadedBytesPerBatch = 0;
VkBuffer stagingBuffer = VK_NULL_HANDLE;
VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
void* mappedStagingMemory = nullptr;
bool stagingMemoryCoherent = false;
VkCommandPool commandPool = VK_NULL_HANDLE;
VkCommandBuffer transitionCommandBuffer = VK_NULL_HANDLE;
VkCommandBuffer uploadCommandBuffer = VK_NULL_HANDLE;
VkFence uploadFence = VK_NULL_HANDLE;
VkQueryPool timestampQueryPool = VK_NULL_HANDLE;
std::vector<VkImage> images;
std::vector<VkDeviceMemory> imageMemory;

bool Fail(const std::string& message)
{
	theApp->m_status = message;
	return false;
}

bool CheckResult(VkResult result, const char* operation)
{
	if (result == VK_SUCCESS)
		return true;
	theApp->m_status = std::string(operation) + " failed (Vulkan error " + std::to_string(static_cast<int>(result)) + ")";
	return false;
}

uint32_t FindMemoryType(uint32_t typeBits, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred)
{
	VkPhysicalDeviceMemoryProperties memoryProperties = {};
	api.getMemoryProperties(physicalDevice, &memoryProperties);
	uint32_t fallback = UINT32_MAX;
	for (uint32_t i = 0; i < memoryProperties.memoryTypeCount; ++i)
	{
		if ((typeBits & (1u << i)) == 0)
			continue;
		const VkMemoryPropertyFlags flags = memoryProperties.memoryTypes[i].propertyFlags;
		if ((flags & required) != required)
			continue;
		if ((flags & preferred) == preferred)
			return i;
		if (fallback == UINT32_MAX)
			fallback = i;
	}
	return fallback;
}

bool LoadDeviceFunctions()
{
#define LOAD_DEVICE_FUNCTION(member, name) api.member = reinterpret_cast<PFN_vk##name>(api.getDeviceProcAddr(device, "vk" #name)); if (!api.member) return Fail("Vulkan device function vk" #name " is unavailable")
	LOAD_DEVICE_FUNCTION(destroyDevice, DestroyDevice);
	LOAD_DEVICE_FUNCTION(getDeviceQueue, GetDeviceQueue);
	LOAD_DEVICE_FUNCTION(createBuffer, CreateBuffer);
	LOAD_DEVICE_FUNCTION(destroyBuffer, DestroyBuffer);
	LOAD_DEVICE_FUNCTION(getBufferMemoryRequirements, GetBufferMemoryRequirements);
	LOAD_DEVICE_FUNCTION(bindBufferMemory, BindBufferMemory);
	LOAD_DEVICE_FUNCTION(createImage, CreateImage);
	LOAD_DEVICE_FUNCTION(destroyImage, DestroyImage);
	LOAD_DEVICE_FUNCTION(getImageMemoryRequirements, GetImageMemoryRequirements);
	LOAD_DEVICE_FUNCTION(bindImageMemory, BindImageMemory);
	LOAD_DEVICE_FUNCTION(allocateMemory, AllocateMemory);
	LOAD_DEVICE_FUNCTION(freeMemory, FreeMemory);
	LOAD_DEVICE_FUNCTION(mapMemory, MapMemory);
	LOAD_DEVICE_FUNCTION(unmapMemory, UnmapMemory);
	LOAD_DEVICE_FUNCTION(flushMappedMemoryRanges, FlushMappedMemoryRanges);
	LOAD_DEVICE_FUNCTION(createCommandPool, CreateCommandPool);
	LOAD_DEVICE_FUNCTION(destroyCommandPool, DestroyCommandPool);
	LOAD_DEVICE_FUNCTION(allocateCommandBuffers, AllocateCommandBuffers);
	LOAD_DEVICE_FUNCTION(beginCommandBuffer, BeginCommandBuffer);
	LOAD_DEVICE_FUNCTION(endCommandBuffer, EndCommandBuffer);
	LOAD_DEVICE_FUNCTION(cmdPipelineBarrier, CmdPipelineBarrier);
	LOAD_DEVICE_FUNCTION(cmdCopyBufferToImage, CmdCopyBufferToImage);
	LOAD_DEVICE_FUNCTION(createFence, CreateFence);
	LOAD_DEVICE_FUNCTION(destroyFence, DestroyFence);
	LOAD_DEVICE_FUNCTION(resetFences, ResetFences);
	LOAD_DEVICE_FUNCTION(waitForFences, WaitForFences);
	LOAD_DEVICE_FUNCTION(queueSubmit, QueueSubmit);
	LOAD_DEVICE_FUNCTION(queueWaitIdle, QueueWaitIdle);
	LOAD_DEVICE_FUNCTION(createQueryPool, CreateQueryPool);
	LOAD_DEVICE_FUNCTION(destroyQueryPool, DestroyQueryPool);
	LOAD_DEVICE_FUNCTION(cmdResetQueryPool, CmdResetQueryPool);
	LOAD_DEVICE_FUNCTION(cmdWriteTimestamp, CmdWriteTimestamp);
	LOAD_DEVICE_FUNCTION(getQueryPoolResults, GetQueryPoolResults);
	LOAD_DEVICE_FUNCTION(deviceWaitIdle, DeviceWaitIdle);
#undef LOAD_DEVICE_FUNCTION
	return true;
}

bool CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags requiredFlags,
	VkMemoryPropertyFlags preferredFlags, VkBuffer& buffer, VkDeviceMemory& memory, uint32_t& memoryType)
{
	VkBufferCreateInfo bufferInfo = {};
	bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	bufferInfo.size = size;
	bufferInfo.usage = usage;
	bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	if (!CheckResult(api.createBuffer(device, &bufferInfo, nullptr, &buffer), "vkCreateBuffer"))
		return false;

	VkMemoryRequirements requirements = {};
	api.getBufferMemoryRequirements(device, buffer, &requirements);
	memoryType = FindMemoryType(requirements.memoryTypeBits, requiredFlags, preferredFlags);
	if (memoryType == UINT32_MAX)
		return Fail("No compatible Vulkan memory type is available for the upload buffer");

	VkMemoryAllocateInfo allocationInfo = {};
	allocationInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	allocationInfo.allocationSize = requirements.size;
	allocationInfo.memoryTypeIndex = memoryType;
	if (!CheckResult(api.allocateMemory(device, &allocationInfo, nullptr, &memory), "vkAllocateMemory for upload buffer"))
		return false;
	return CheckResult(api.bindBufferMemory(device, buffer, memory, 0), "vkBindBufferMemory");
}

bool CreateImage(VkImage& image, VkDeviceMemory& memory)
{
	VkImageCreateInfo imageInfo = {};
	imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
	imageInfo.imageType = VK_IMAGE_TYPE_2D;
	imageInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
	imageInfo.extent.width = static_cast<uint32_t>(theApp->m_imgWidth);
	imageInfo.extent.height = static_cast<uint32_t>(theApp->m_imgHeight);
	imageInfo.extent.depth = 1;
	imageInfo.mipLevels = 1;
	imageInfo.arrayLayers = 1;
	imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
	imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
	imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	if (!CheckResult(api.createImage(device, &imageInfo, nullptr, &image), "vkCreateImage"))
		return false;

	VkMemoryRequirements requirements = {};
	api.getImageMemoryRequirements(device, image, &requirements);
	const uint32_t memoryType = FindMemoryType(requirements.memoryTypeBits, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
	if (memoryType == UINT32_MAX)
		return Fail("No compatible Vulkan memory type is available for a destination image");
	VkMemoryAllocateInfo allocationInfo = {};
	allocationInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
	allocationInfo.allocationSize = requirements.size;
	allocationInfo.memoryTypeIndex = memoryType;
	if (!CheckResult(api.allocateMemory(device, &allocationInfo, nullptr, &memory), "vkAllocateMemory for destination image"))
		return false;
	return CheckResult(api.bindImageMemory(device, image, memory, 0), "vkBindImageMemory");
}

bool AllocateCommandBuffer(VkCommandBuffer& commandBuffer)
{
	VkCommandBufferAllocateInfo allocationInfo = {};
	allocationInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	allocationInfo.commandPool = commandPool;
	allocationInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	allocationInfo.commandBufferCount = 1;
	return CheckResult(api.allocateCommandBuffers(device, &allocationInfo, &commandBuffer), "vkAllocateCommandBuffers");
}

bool BeginCommandBuffer(VkCommandBuffer commandBuffer)
{
	VkCommandBufferBeginInfo beginInfo = {};
	beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	return CheckResult(api.beginCommandBuffer(commandBuffer, &beginInfo), "vkBeginCommandBuffer");
}

bool SubmitAndWait(VkCommandBuffer commandBuffer)
{
	VkSubmitInfo submitInfo = {};
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &commandBuffer;
	if (!CheckResult(api.queueSubmit(queue, 1, &submitInfo, VK_NULL_HANDLE), "vkQueueSubmit"))
		return false;
	return CheckResult(api.queueWaitIdle(queue), "vkQueueWaitIdle");
}
}

CBenchmarkVulkan::CBenchmarkVulkan()
{
}

CBenchmarkVulkan::~CBenchmarkVulkan()
{
	Shutdown();
}

void CBenchmarkVulkan::Run()
{
	CBenchmarkWindow* window = CBenchmarkWindow::GetActiveWindow();
	if (!window)
	{
		theApp->m_status = "The benchmark window is unavailable";
		return;
	}
	if (!window->Initialise(Initialize))
	{
		Shutdown();
		return;
	}
	theApp->m_status = "Running Vulkan texture upload benchmark";
	window->Run(SubmitUploads);
}

bool CBenchmarkVulkan::Initialize()
{
	api.loader = LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (!api.loader)
		return Fail("Vulkan loader is unavailable (Windows error " + std::to_string(GetLastError()) + ")");
	api.getInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(api.loader, "vkGetInstanceProcAddr"));
	if (!api.getInstanceProcAddr)
		return Fail("The Vulkan loader does not export vkGetInstanceProcAddr");

	const auto createInstance = reinterpret_cast<PFN_vkCreateInstance>(api.getInstanceProcAddr(VK_NULL_HANDLE, "vkCreateInstance"));
	if (!createInstance)
		return Fail("The Vulkan loader does not provide vkCreateInstance");
	VkApplicationInfo applicationInfo = {};
	applicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	applicationInfo.pApplicationName = "GPU Transfer Benchmark";
	applicationInfo.applicationVersion = 1;
	applicationInfo.pEngineName = "GLCopyTest";
	applicationInfo.engineVersion = 1;
	applicationInfo.apiVersion = VK_API_VERSION_1_0;
	VkInstanceCreateInfo instanceInfo = {};
	instanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	instanceInfo.pApplicationInfo = &applicationInfo;
	if (!CheckResult(createInstance(&instanceInfo, nullptr, &instance), "vkCreateInstance"))
		return false;

#define LOAD_INSTANCE_FUNCTION(member, name) api.member = reinterpret_cast<PFN_vk##name>(api.getInstanceProcAddr(instance, "vk" #name)); if (!api.member) return Fail("Vulkan instance function vk" #name " is unavailable")
	LOAD_INSTANCE_FUNCTION(destroyInstance, DestroyInstance);
	LOAD_INSTANCE_FUNCTION(enumeratePhysicalDevices, EnumeratePhysicalDevices);
	LOAD_INSTANCE_FUNCTION(getQueueFamilyProperties, GetPhysicalDeviceQueueFamilyProperties);
	LOAD_INSTANCE_FUNCTION(getMemoryProperties, GetPhysicalDeviceMemoryProperties);
	LOAD_INSTANCE_FUNCTION(getFormatProperties, GetPhysicalDeviceFormatProperties);
	LOAD_INSTANCE_FUNCTION(getPhysicalDeviceProperties, GetPhysicalDeviceProperties);
	LOAD_INSTANCE_FUNCTION(createDevice, CreateDevice);
	LOAD_INSTANCE_FUNCTION(getDeviceProcAddr, GetDeviceProcAddr);
#undef LOAD_INSTANCE_FUNCTION

	uint32_t physicalDeviceCount = 0;
	if (!CheckResult(api.enumeratePhysicalDevices(instance, &physicalDeviceCount, nullptr), "vkEnumeratePhysicalDevices"))
		return false;
	if (physicalDeviceCount == 0)
		return Fail("Vulkan found no physical devices");
	std::vector<VkPhysicalDevice> physicalDevices(physicalDeviceCount);
	if (!CheckResult(api.enumeratePhysicalDevices(instance, &physicalDeviceCount, physicalDevices.data()), "vkEnumeratePhysicalDevices"))
		return false;

	VkPhysicalDeviceProperties selectedProperties = {};
	for (VkPhysicalDevice candidate : physicalDevices)
	{
		uint32_t familyCount = 0;
		api.getQueueFamilyProperties(candidate, &familyCount, nullptr);
		std::vector<VkQueueFamilyProperties> families(familyCount);
		api.getQueueFamilyProperties(candidate, &familyCount, families.data());
		for (uint32_t i = 0; i < familyCount; ++i)
		{
			if (families[i].queueCount == 0 || families[i].timestampValidBits == 0
				|| (families[i].queueFlags & (VK_QUEUE_TRANSFER_BIT | VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == 0)
				continue;
			VkFormatProperties formatProperties = {};
			api.getFormatProperties(candidate, VK_FORMAT_R8G8B8A8_UNORM, &formatProperties);
			if ((formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_TRANSFER_DST_BIT) == 0)
				continue;
			VkPhysicalDeviceProperties candidateProperties = {};
			api.getPhysicalDeviceProperties(candidate, &candidateProperties);
			if (physicalDevice == VK_NULL_HANDLE
				|| candidateProperties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
			{
				physicalDevice = candidate;
				queueFamilyIndex = i;
				timestampValidBits = families[i].timestampValidBits;
				selectedProperties = candidateProperties;
			}
			if (candidateProperties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
				break;
		}
		if (physicalDevice != VK_NULL_HANDLE && selectedProperties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
			break;
	}
	if (physicalDevice == VK_NULL_HANDLE)
		return Fail("No Vulkan device supports timed buffer-to-image uploads");
	if (theApp->m_imgWidth <= 0 || theApp->m_imgHeight <= 0 || theApp->m_bufferCount <= 0)
		return Fail("Vulkan texture upload dimensions must be positive");
	if (static_cast<uint32_t>(theApp->m_imgWidth) > selectedProperties.limits.maxImageDimension2D
		|| static_cast<uint32_t>(theApp->m_imgHeight) > selectedProperties.limits.maxImageDimension2D)
		return Fail("Selected dimensions exceed the Vulkan device's maximum 2D image size");
	timestampPeriod = selectedProperties.limits.timestampPeriod;
	if (timestampPeriod <= 0.0f)
		return Fail("The selected Vulkan device does not report a valid timestamp period");

	const float queuePriority = 1.0f;
	VkDeviceQueueCreateInfo queueInfo = {};
	queueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
	queueInfo.queueFamilyIndex = queueFamilyIndex;
	queueInfo.queueCount = 1;
	queueInfo.pQueuePriorities = &queuePriority;
	VkDeviceCreateInfo deviceInfo = {};
	deviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	deviceInfo.queueCreateInfoCount = 1;
	deviceInfo.pQueueCreateInfos = &queueInfo;
	if (!CheckResult(api.createDevice(physicalDevice, &deviceInfo, nullptr, &device), "vkCreateDevice"))
		return false;
	if (!LoadDeviceFunctions())
		return false;
	api.getDeviceQueue(device, queueFamilyIndex, 0, &queue);
	if (queue == VK_NULL_HANDLE)
		return Fail("Vulkan did not provide a transfer queue");

	const uint64_t pixelCount = static_cast<uint64_t>(theApp->m_imgWidth)
		* static_cast<uint64_t>(theApp->m_imgHeight);
	if (pixelCount > std::numeric_limits<uint64_t>::max() / 4)
		return Fail("Vulkan texture upload dimensions exceed the supported range");
	const uint64_t pixelBytes = pixelCount * 4;
	const uint64_t bufferCount = static_cast<uint64_t>(theApp->m_bufferCount);
	const uint64_t maxDeviceSize = static_cast<uint64_t>(std::numeric_limits<VkDeviceSize>::max());
	if (pixelBytes > std::numeric_limits<size_t>::max() || pixelBytes > maxDeviceSize / bufferCount)
		return Fail("Vulkan texture upload dimensions exceed the supported range");
	const VkDeviceSize batchBytes = static_cast<VkDeviceSize>(pixelBytes * bufferCount);
	stagingBufferSize = static_cast<VkDeviceSize>(pixelBytes);
	uploadedBytesPerBatch = batchBytes;

	std::vector<unsigned char> sourceData;
	int sourceChannels = 0;
	if (theApp->m_loadImageFromFile)
	{
		std::unique_ptr<CImage> image(theApp->LoadSourceImage(theApp->m_imagePath));
		if (!image)
			return Fail("Vulkan could not load the selected source image");
		std::unique_ptr<unsigned char[]> imageData(image->data);
		if (!imageData || image->sizeX != theApp->m_imgWidth || image->sizeY != theApp->m_imgHeight
			|| (image->channels != 3 && image->channels != 4)
			|| image->channels != theApp->m_bytesWide)
			return Fail("Selected image dimensions or format do not match the Vulkan workload");
		sourceChannels = image->channels;
		const size_t sourceSize = static_cast<size_t>(image->sizeX) * image->sizeY * image->channels;
		sourceData.assign(imageData.get(), imageData.get() + sourceSize);
	}
	else
	{
		sourceChannels = theApp->m_bytesWide;
		if (sourceChannels != 3 && sourceChannels != 4)
			return Fail("Vulkan texture uploads support RGB or RGBA source data");
		const size_t sourceSize = static_cast<size_t>(theApp->m_imgWidth) * theApp->m_imgHeight * sourceChannels;
		sourceData.resize(sourceSize);
		if (theApp->m_randomizeTexture)
		{
			for (unsigned char& value : sourceData)
				value = static_cast<unsigned char>(std::rand());
		}
		else
		{
			for (size_t pixel = 0; pixel < sourceSize / sourceChannels; ++pixel)
			{
				const unsigned char value = static_cast<unsigned char>(pixel % 256);
				for (int channel = 0; channel < sourceChannels; ++channel)
					sourceData[pixel * sourceChannels + channel] = value;
			}
		}
	}

	std::vector<unsigned char> rgbaData(static_cast<size_t>(stagingBufferSize));
	const bool sourceIsBgr = !theApp->m_loadImageFromFile
		&& (theApp->m_pixelFormat == GL_BGR || theApp->m_pixelFormat == GL_BGRA);
	for (size_t pixel = 0; pixel < static_cast<size_t>(theApp->m_imgWidth) * theApp->m_imgHeight; ++pixel)
	{
		const size_t sourceOffset = pixel * sourceChannels;
		const size_t destinationOffset = pixel * 4;
		rgbaData[destinationOffset] = sourceData[sourceOffset + (sourceIsBgr ? 2 : 0)];
		rgbaData[destinationOffset + 1] = sourceData[sourceOffset + 1];
		rgbaData[destinationOffset + 2] = sourceData[sourceOffset + (sourceIsBgr ? 0 : 2)];
		rgbaData[destinationOffset + 3] = sourceChannels == 4 ? sourceData[sourceOffset + 3] : 255;
	}

	uint32_t stagingMemoryType = UINT32_MAX;
	if (!CreateBuffer(stagingBufferSize, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,
		VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, stagingBuffer, stagingMemory, stagingMemoryType))
		return false;
	VkPhysicalDeviceMemoryProperties memoryProperties = {};
	api.getMemoryProperties(physicalDevice, &memoryProperties);
	stagingMemoryCoherent = (memoryProperties.memoryTypes[stagingMemoryType].propertyFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
	if (!CheckResult(api.mapMemory(device, stagingMemory, 0, VK_WHOLE_SIZE, 0, &mappedStagingMemory), "vkMapMemory for upload buffer"))
		return false;
	std::memcpy(mappedStagingMemory, rgbaData.data(), rgbaData.size());
	if (!stagingMemoryCoherent)
	{
		VkMappedMemoryRange mappedRange = {};
		mappedRange.sType = VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE;
		mappedRange.memory = stagingMemory;
		mappedRange.offset = 0;
		mappedRange.size = VK_WHOLE_SIZE;
		if (!CheckResult(api.flushMappedMemoryRanges(device, 1, &mappedRange), "vkFlushMappedMemoryRanges"))
			return false;
	}
	api.unmapMemory(device, stagingMemory);
	mappedStagingMemory = nullptr;

	images.resize(theApp->m_bufferCount, VK_NULL_HANDLE);
	imageMemory.resize(theApp->m_bufferCount, VK_NULL_HANDLE);
	for (int i = 0; i < theApp->m_bufferCount; ++i)
	{
		if (!CreateImage(images[i], imageMemory[i]))
			return false;
	}

	VkCommandPoolCreateInfo poolInfo = {};
	poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	poolInfo.queueFamilyIndex = queueFamilyIndex;
	if (!CheckResult(api.createCommandPool(device, &poolInfo, nullptr, &commandPool), "vkCreateCommandPool"))
		return false;
	if (!AllocateCommandBuffer(transitionCommandBuffer) || !AllocateCommandBuffer(uploadCommandBuffer))
		return false;
	if (!BeginCommandBuffer(transitionCommandBuffer))
		return false;
	std::vector<VkImageMemoryBarrier> imageBarriers(images.size());
	for (size_t i = 0; i < images.size(); ++i)
	{
		VkImageMemoryBarrier& barrier = imageBarriers[i];
		barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
		barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		barrier.image = images[i];
		barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		barrier.subresourceRange.levelCount = 1;
		barrier.subresourceRange.layerCount = 1;
	}
	api.cmdPipelineBarrier(transitionCommandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
		0, 0, nullptr, 0, nullptr, static_cast<uint32_t>(imageBarriers.size()), imageBarriers.data());
	if (!CheckResult(api.endCommandBuffer(transitionCommandBuffer), "vkEndCommandBuffer for image transitions")
		|| !SubmitAndWait(transitionCommandBuffer))
		return false;

	VkQueryPoolCreateInfo queryInfo = {};
	queryInfo.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
	queryInfo.queryType = VK_QUERY_TYPE_TIMESTAMP;
	queryInfo.queryCount = 2;
	if (!CheckResult(api.createQueryPool(device, &queryInfo, nullptr, &timestampQueryPool), "vkCreateQueryPool"))
		return false;
	VkFenceCreateInfo fenceInfo = {};
	fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
	if (!CheckResult(api.createFence(device, &fenceInfo, nullptr, &uploadFence), "vkCreateFence"))
		return false;
	if (!RecordUploads())
		return false;
	theApp->m_status = "Vulkan upload resources initialized";
	return true;
}

bool CBenchmarkVulkan::RecordUploads()
{
	if (!BeginCommandBuffer(uploadCommandBuffer))
		return false;
	api.cmdResetQueryPool(uploadCommandBuffer, timestampQueryPool, 0, 2);
	api.cmdWriteTimestamp(uploadCommandBuffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, timestampQueryPool, 0);
	VkBufferImageCopy copyRegion = {};
	copyRegion.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	copyRegion.imageSubresource.layerCount = 1;
	copyRegion.imageExtent.width = static_cast<uint32_t>(theApp->m_imgWidth);
	copyRegion.imageExtent.height = static_cast<uint32_t>(theApp->m_imgHeight);
	copyRegion.imageExtent.depth = 1;
	for (VkImage image : images)
		api.cmdCopyBufferToImage(uploadCommandBuffer, stagingBuffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copyRegion);
	api.cmdWriteTimestamp(uploadCommandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestampQueryPool, 1);
	return CheckResult(api.endCommandBuffer(uploadCommandBuffer), "vkEndCommandBuffer for image uploads");
}

bool CBenchmarkVulkan::SubmitUploads()
{
	if (!api.queueSubmit || !uploadFence || !timestampQueryPool)
		return false;
	if (!CheckResult(api.resetFences(device, 1, &uploadFence), "vkResetFences"))
		return false;
	VkSubmitInfo submitInfo = {};
	submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &uploadCommandBuffer;
	if (!CheckResult(api.queueSubmit(queue, 1, &submitInfo, uploadFence), "vkQueueSubmit for image uploads"))
		return false;
	if (!CheckResult(api.waitForFences(device, 1, &uploadFence, VK_TRUE, UINT64_MAX), "vkWaitForFences"))
		return false;

	uint64_t timestamps[2] = {};
	if (!CheckResult(api.getQueryPoolResults(device, timestampQueryPool, 0, 2, sizeof(timestamps), timestamps,
		sizeof(uint64_t), VK_QUERY_RESULT_64_BIT), "vkGetQueryPoolResults"))
		return false;
	uint64_t elapsedTicks = timestamps[1] - timestamps[0];
	if (timestampValidBits < 64)
		elapsedTicks &= (uint64_t(1) << timestampValidBits) - 1;
	const double elapsedNanoseconds = static_cast<double>(elapsedTicks) * timestampPeriod;
	if (elapsedNanoseconds > 0.0)
		CBenchmarkWindow::CalculateGpuUploadBps(elapsedNanoseconds, static_cast<double>(uploadedBytesPerBatch));
	return true;
}

void CBenchmarkVulkan::Shutdown()
{
	if (device && api.deviceWaitIdle)
		api.deviceWaitIdle(device);
	if (mappedStagingMemory && device && stagingMemory && api.unmapMemory)
		api.unmapMemory(device, stagingMemory);
	mappedStagingMemory = nullptr;
	if (device && api.destroyFence && uploadFence)
		api.destroyFence(device, uploadFence, nullptr);
	uploadFence = VK_NULL_HANDLE;
	if (device && api.destroyQueryPool && timestampQueryPool)
		api.destroyQueryPool(device, timestampQueryPool, nullptr);
	timestampQueryPool = VK_NULL_HANDLE;
	if (device && api.destroyCommandPool && commandPool)
		api.destroyCommandPool(device, commandPool, nullptr);
	commandPool = VK_NULL_HANDLE;
	transitionCommandBuffer = VK_NULL_HANDLE;
	uploadCommandBuffer = VK_NULL_HANDLE;
	if (device && api.destroyImage)
	{
		for (VkImage image : images)
			if (image)
				api.destroyImage(device, image, nullptr);
	}
	if (device && api.freeMemory)
	{
		for (VkDeviceMemory memory : imageMemory)
			if (memory)
				api.freeMemory(device, memory, nullptr);
	}
	images.clear();
	imageMemory.clear();
	if (device && api.destroyBuffer && stagingBuffer)
		api.destroyBuffer(device, stagingBuffer, nullptr);
	stagingBuffer = VK_NULL_HANDLE;
	if (device && api.freeMemory && stagingMemory)
		api.freeMemory(device, stagingMemory, nullptr);
	stagingMemory = VK_NULL_HANDLE;
	if (device && api.destroyDevice)
		api.destroyDevice(device, nullptr);
	device = VK_NULL_HANDLE;
	queue = VK_NULL_HANDLE;
	if (instance && api.destroyInstance)
		api.destroyInstance(instance, nullptr);
	instance = VK_NULL_HANDLE;
	physicalDevice = VK_NULL_HANDLE;
	if (api.loader)
		FreeLibrary(api.loader);
	api = {};
	stagingBufferSize = 0;
	uploadedBytesPerBatch = 0;
}
