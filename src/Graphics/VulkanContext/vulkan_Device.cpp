#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
#include <logging.hpp>
#include <Log.h>
#include <PluginAPI.h>
#include <thread_id.hpp>
#include "vulkan_Device.h"

namespace vulkan {

Device & device()
{
	static Device * instance = new Device;
	return *instance;
}

class Logger : public Util::LoggingInterface
{
public:
	bool log(const char * _tag, const char * _format, va_list _args) override
	{
		const bool error = strstr(_tag, "ERROR") != nullptr;
		if (!error && strstr(_tag, "WARN") == nullptr)
			return true;
		char text[1024];
		vsnprintf(text, sizeof(text), _format, _args);
		LOG(error ? LOG_ERROR : LOG_WARNING, "Vulkan: %s", text);
		return true;
	}
};

class WindowPlatform : public Vulkan::WSIPlatform
{
public:
	explicit WindowPlatform(HWND _window) : m_window(_window) {}

	VkSurfaceKHR create_surface(VkInstance _instance, VkPhysicalDevice) override
	{
		VkWin32SurfaceCreateInfoKHR info = { VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR };
		info.hinstance = GetModuleHandle(nullptr);
		info.hwnd = m_window;
		VkSurfaceKHR surface = VK_NULL_HANDLE;
		const VkResult result = vkCreateWin32SurfaceKHR(_instance, &info, nullptr, &surface);
		if (result != VK_SUCCESS) {
			LOG(LOG_ERROR, "Vulkan: can't create a surface, error %d\n", static_cast<int>(result));
			return VK_NULL_HANDLE;
		}
		return surface;
	}

	std::vector<const char *> get_instance_extensions() override
	{
		return { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME };
	}

	uint32_t get_surface_width() override { return static_cast<uint32_t>(_size().cx); }
	uint32_t get_surface_height() override { return static_cast<uint32_t>(_size().cy); }

	float get_aspect_ratio() override
	{
		const SIZE size = _size();
		return static_cast<float>(size.cx) / static_cast<float>(size.cy);
	}

	bool alive(Vulkan::WSI &) override
	{
		RECT rect;
		return GetClientRect(m_window, &rect) && rect.right > 0 && rect.bottom > 0;
	}

	void poll_input() override {}
	void poll_input_async(Granite::InputTrackerHandler *) override {}

	const VkApplicationInfo * get_application_info() override
	{
		static const VkApplicationInfo info = {
			VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "GLideN64", 0, "Granite", 0, VK_API_VERSION_1_1
		};
		return &info;
	}

	void checkSize()
	{
		if (get_surface_width() != current_swapchain_width || get_surface_height() != current_swapchain_height)
			resize = true;
	}

	void requestResize() { resize = true; }

private:
	SIZE _size() const
	{
		RECT rect = {};
		GetClientRect(m_window, &rect);
		SIZE size;
		size.cx = std::max<LONG>(rect.right, 1);
		size.cy = std::max<LONG>(rect.bottom, 1);
		return size;
	}

	const HWND m_window;
};

Device::Device() = default;
Device::~Device() = default;

bool Device::isAvailable()
{
	if (!Vulkan::Context::init_loader(nullptr)) {
		LOG(LOG_WARNING, "Vulkan: the loader library is not found\n");
		return false;
	}

	// Functions are not loaded with volk, because the instance is temporary.
	const PFN_vkGetInstanceProcAddr getProc = Vulkan::Context::get_instance_proc_addr();
	const auto createInstance = reinterpret_cast<PFN_vkCreateInstance>(getProc(VK_NULL_HANDLE, "vkCreateInstance"));
	const auto enumerateVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(getProc(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
	uint32_t version = 0;
	if (createInstance == nullptr || enumerateVersion == nullptr ||
		enumerateVersion(&version) != VK_SUCCESS || version < VK_API_VERSION_1_1) {
		LOG(LOG_WARNING, "Vulkan: version 1.1 is not supported\n");
		return false;
	}

	VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
	app.apiVersion = VK_API_VERSION_1_1;
	VkInstanceCreateInfo info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
	info.pApplicationInfo = &app;
	VkInstance instance = VK_NULL_HANDLE;
	const VkResult result = createInstance(&info, nullptr, &instance);
	if (result != VK_SUCCESS) {
		LOG(LOG_WARNING, "Vulkan: can't create an instance, error %d\n", static_cast<int>(result));
		return false;
	}

	const auto enumerateDevices = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(getProc(instance, "vkEnumeratePhysicalDevices"));
	const auto getProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(getProc(instance, "vkGetPhysicalDeviceProperties"));
	const auto destroyInstance = reinterpret_cast<PFN_vkDestroyInstance>(getProc(instance, "vkDestroyInstance"));
	uint32_t count = 0;
	enumerateDevices(instance, &count, nullptr);
	std::vector<VkPhysicalDevice> gpus(count);
	if (count != 0)
		enumerateDevices(instance, &count, gpus.data());
	bool found = false;
	for (uint32_t i = 0; i < count && !found; ++i) {
		VkPhysicalDeviceProperties properties;
		getProperties(gpus[i], &properties);
		found = properties.apiVersion >= VK_API_VERSION_1_1;
	}
	destroyInstance(instance, nullptr);
	if (!found)
		LOG(LOG_WARNING, "Vulkan: no GPU with Vulkan 1.1\n");
	return found;
}

void Device::setThreadLogger()
{
	Util::set_thread_logging_interface(m_logger.get());
	// All calls come from one thread at a time.
	Util::register_thread_index(0);
}

bool Device::create(HWND _window, bool _vsync)
{
	destroy();
	if (!m_logger)
		m_logger.reset(new Logger);
	setThreadLogger();

	if (!Vulkan::Context::init_loader(nullptr)) {
		LOG(LOG_ERROR, "Vulkan: the loader library is not found\n");
		return false;
	}

	m_platform.reset(new WindowPlatform(_window));
	m_wsi.reset(new Vulkan::WSI);
	m_wsi->set_platform(m_platform.get());
	m_wsi->set_backbuffer_format(Vulkan::BackbufferFormat::UNORM);
	m_wsi->set_extra_usage_flags(VK_IMAGE_USAGE_TRANSFER_DST_BIT);
	m_wsi->set_present_mode(_vsync ? Vulkan::PresentMode::SyncToVBlank : Vulkan::PresentMode::UnlockedMaybeTear);
	if (!m_wsi->init_simple(1, {})) {
		destroy();
		return false;
	}

	_findFormats();
	if (m_depthFormat == VK_FORMAT_UNDEFINED) {
		LOG(LOG_ERROR, "Vulkan: no suitable depth format\n");
		destroy();
		return false;
	}

	const Vulkan::DeviceFeatures & features = dev().get_device_features();
	m_clipDistance = features.enabled_features.shaderClipDistance == VK_TRUE;
	m_depthClamp = features.enabled_features.depthClamp == VK_TRUE;
	m_interlock = features.fragment_shader_interlock_features.fragmentShaderPixelInterlock == VK_TRUE &&
		features.enabled_features.fragmentStoresAndAtomics == VK_TRUE &&
		isFormatSupported(VK_FORMAT_R32_SFLOAT, VK_FORMAT_FEATURE_2_STORAGE_IMAGE_BIT);

	_loadPipelineCache();
	LOG(LOG_MINIMAL, "Vulkan: %s\n", description().c_str());
	return true;
}

void Device::destroy()
{
	if (!m_wsi)
		return;
	setThreadLogger();
	if (m_savedCacheSize != 0)
		_savePipelineCache();
	m_savedCacheSize = 0;
	m_wsi.reset();
	m_platform.reset();
	m_depthFormat = VK_FORMAT_UNDEFINED;
	m_interlock = m_clipDistance = m_depthClamp = false;
}

bool Device::isFormatSupported(VkFormat _format, VkFormatFeatureFlags2 _features)
{
	VkFormatProperties3 properties = { VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3 };
	dev().get_format_properties(_format, &properties);
	return (properties.optimalTilingFeatures & _features) == _features;
}

void Device::_findFormats()
{
	const VkFormatFeatureFlags2 features = VK_FORMAT_FEATURE_2_DEPTH_STENCIL_ATTACHMENT_BIT |
		VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_2_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_2_TRANSFER_DST_BIT;
	m_depthFormat = VK_FORMAT_UNDEFINED;
	for (VkFormat format : { VK_FORMAT_X8_D24_UNORM_PACK32, VK_FORMAT_D32_SFLOAT }) {
		if (isFormatSupported(format, features)) {
			m_depthFormat = format;
			return;
		}
	}
}

void Device::setVSync(bool _enable)
{
	const Vulkan::PresentMode mode = _enable ? Vulkan::PresentMode::SyncToVBlank : Vulkan::PresentMode::UnlockedMaybeTear;
	if (m_wsi->get_present_mode() != mode)
		m_wsi->set_present_mode(mode);
}

void Device::windowResized()
{
	m_platform->requestResize();
}

void Device::present(const Vulkan::Image & _image)
{
	if (!m_platform->alive(*m_wsi)) {
		dev().next_frame_context();
		return;
	}
	m_platform->checkSize();
	if (!m_wsi->begin_frame())
		return;

	const Vulkan::Image & target = dev().get_swapchain_view().get_image();
	const s32 width = static_cast<s32>(_image.get_width());
	const s32 height = static_cast<s32>(_image.get_height());
	const s32 targetWidth = static_cast<s32>(target.get_width());
	const s32 targetHeight = static_cast<s32>(target.get_height());
	const VkFilter filter = width == targetWidth && height == targetHeight ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;

	Vulkan::CommandBufferHandle cmd = dev().request_command_buffer();
	cmd->swapchain_touch_in_stages(VK_PIPELINE_STAGE_2_BLIT_BIT);
	cmd->image_barrier(target, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		VK_PIPELINE_STAGE_2_BLIT_BIT, 0,
		VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
	cmd->blit_image(target, _image, { 0, targetHeight, 0 }, { targetWidth, -targetHeight, 1 },
		{ 0, 0, 0 }, { width, height, 1 }, 0, 0, 0, 0, 1, filter);
	cmd->image_barrier(target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
		VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
		VK_PIPELINE_STAGE_2_BLIT_BIT, 0);
	dev().submit(cmd);
	m_wsi->end_frame();
}

std::string Device::description()
{
	const VkPhysicalDeviceProperties & properties = dev().get_gpu_properties();
	char version[64];
	snprintf(version, sizeof(version), ", driver 0x%08X", properties.driverVersion);
	return std::string(properties.deviceName) + version;
}

/*---------------Pipeline cache-------------*/

static std::string pipelineCachePath()
{
	char path[PLUGIN_PATH_SIZE];
	api().GetUserCachePath(path);
	return std::string(path) + "/GLideN64.Vulkan.pipelines";
}

void Device::_loadPipelineCache()
{
	std::vector<u8> data;
	if (FILE * file = fopen(pipelineCachePath().c_str(), "rb")) {
		fseek(file, 0, SEEK_END);
		const long size = ftell(file);
		fseek(file, 0, SEEK_SET);
		if (size > 0) {
			data.resize(static_cast<size_t>(size));
			if (fread(data.data(), 1, data.size(), file) != data.size())
				data.clear();
		}
		fclose(file);
	}
	// Granite checks the device and the hash of the data.
	if (!dev().init_pipeline_cache(data.empty() ? nullptr : data.data(), data.size()))
		dev().init_pipeline_cache(nullptr, 0);
	m_savedCacheSize = std::max<size_t>(data.size(), 1);
}

void Device::_savePipelineCache()
{
	const size_t size = dev().get_pipeline_cache_size();
	if (size == 0 || size == m_savedCacheSize)
		return;
	std::vector<u8> data(size);
	if (!dev().get_pipeline_cache_data(data.data(), data.size()))
		return;
	// The file is replaced at once, so a crash can't leave a part of it.
	const std::string path = pipelineCachePath();
	const std::string temporary = path + ".tmp";
	FILE * file = fopen(temporary.c_str(), "wb");
	if (file == nullptr)
		return;
	const bool written = fwrite(data.data(), 1, data.size(), file) == data.size();
	if (fclose(file) != 0 || !written) {
		remove(temporary.c_str());
		return;
	}
	remove(path.c_str());
	rename(temporary.c_str(), path.c_str());
}

}
