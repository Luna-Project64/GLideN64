#pragma once
#include <memory>
#include <string>
#include <Types.h>
#include <windows/GLideN64_windows.h>
#include <context.hpp>
#include <device.hpp>
#include <wsi.hpp>

namespace vulkan {

	class WindowPlatform;
	class Logger;

	// Vulkan device and the swap chain of the window. There is only one of them.
	class Device
	{
	public:
		Device();
		~Device();

		// Checks that Vulkan can be used, without creation of a device.
		static bool isAvailable();

		bool create(HWND _window, bool _vsync);
		void destroy();
		bool isCreated() const { return m_wsi != nullptr; }

		Vulkan::Device & dev() { return m_wsi->get_device(); }
		const VkPhysicalDeviceLimits & limits() { return dev().get_gpu_properties().limits; }

		bool supportsInterlock() const { return m_interlock; }
		bool supportsClipDistance() const { return m_clipDistance; }
		bool supportsDepthClamp() const { return m_depthClamp; }
		VkFormat depthFormat() const { return m_depthFormat; }
		bool isFormatSupported(VkFormat _format, VkFormatFeatureFlags2 _features);

		void setVSync(bool _enable);
		void windowResized();

		// Shows the image, which has the bottom row first. Everything recorded must be submitted before.
		// Starts a new frame, so transient memory of the previous frames is reused.
		void present(const Vulkan::Image & _image);

		// Messages of Granite are reported per thread.
		void setThreadLogger();

		std::string description();

	private:
		void _findFormats();
		void _loadPipelineCache();
		void _savePipelineCache();

		std::unique_ptr<Logger> m_logger;
		std::unique_ptr<WindowPlatform> m_platform;
		std::unique_ptr<Vulkan::WSI> m_wsi;
		VkFormat m_depthFormat = VK_FORMAT_UNDEFINED;
		bool m_interlock = false;
		bool m_clipDistance = false;
		bool m_depthClamp = false;
		size_t m_savedCacheSize = 0;
	};

	Device & device();
}
