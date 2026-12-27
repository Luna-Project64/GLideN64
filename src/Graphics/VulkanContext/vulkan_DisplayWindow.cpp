#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <Config.h>
#include <GLideN64.h>
#include <Log.h>
#include <RSP.h>
#include <Textures.h>
#include "vulkan_Commands.h"
#include "vulkan_Device.h"
#include "vulkan_DisplayWindow.h"
#include "vulkan_Resources.h"

extern void SaveScreenshot(const char* _folder, const char* _name, int _width, int _height, const unsigned char* _data);

static bool s_startFailed = false;

bool DisplayWindowVulkan::isAvailable()
{
	static const bool available = vulkan::Device::isAvailable();
	return available && !s_startFailed;
}

void DisplayWindowVulkan::enterContext()
{
	vulkan::device().setThreadLogger();
}

void DisplayWindowVulkan::_setPictureSize()
{
	u32 width = m_screenWidth;
	u32 height = m_screenHeight + m_heightOffset;
	if (_getRenderWindow() == hWnd) {
		// The picture is stretched to the client area, so both must have the same size.
		RECT rect;
		if (GetClientRect(hWnd, &rect) && rect.right > 0 && rect.bottom > 0) {
			width = static_cast<u32>(rect.right);
			height = static_cast<u32>(rect.bottom);
		}
	}
	vulkan::resources().setWindowSize(width, height);
}

bool DisplayWindowVulkan::_start()
{
	DisplayWindowWindows::_start();
	if (!DisplayWindowWindows::_resizeWindow())
		return false;

	m_bHasFlushControl = true;
	if (!vulkan::device().create(_getRenderWindow(), config.video.verticalSync != 0)) {
		s_startFailed = true;
		_stop();
		return false;
	}
	_setPictureSize();
	return true;
}

bool DisplayWindowVulkan::_startFallback()
{
	if (!s_startFailed)
		return false;
	LOG(LOG_WARNING, "Vulkan can't be started, OpenGL is used instead\n");
	config.angle.renderer = Config::arOpenGL;
	// Destroys this object.
	DisplayWindow::reset();
	DisplayWindow::get().start();
	return true;
}

void DisplayWindowVulkan::_stop()
{
	vulkan::device().destroy();
	DisplayWindowWindows::_stop();
}

void DisplayWindowVulkan::_swapBuffers()
{
	if (!vulkan::device().isCreated())
		return;
	vulkan::Texture * window = vulkan::resources().window();
	if (window == nullptr || !window->image)
		return;
	vulkan::Commands & commands = vulkan::commands();
	commands.use(commands.cmd(), *window, vulkan::Usage::TransferSrc);
	commands.submit();
	vulkan::device().setVSync(config.video.verticalSync != 0);
	vulkan::device().present(*window->image);
}

bool DisplayWindowVulkan::_resizeWindow()
{
	if (!DisplayWindowWindows::_resizeWindow())
		return false;
	if (vulkan::device().isCreated()) {
		vulkan::device().windowResized();
		_setPictureSize();
	}
	return true;
}

std::vector<u8> DisplayWindowVulkan::_readPicture(u32 _width, u32 _height, bool _bgr)
{
	std::vector<u8> rgb(size_t(_width) * _height * 3);
	vulkan::Texture * window = vulkan::resources().window();
	vulkan::HostCopy copy;
	if (window == nullptr || !window->image || !copy.copyFrom(*window, 0, m_heightOffset, _width, _height))
		return rgb;
	const u8 * src = copy.read();
	if (src == nullptr)
		return rgb;
	for (u32 y = 0; y < copy.height(); ++y) {
		for (u32 x = 0; x < copy.width(); ++x) {
			const u8 * texel = src + (size_t(y) * copy.width() + x) * 4;
			u8 * dst = rgb.data() + (size_t(y) * _width + x) * 3;
			for (u32 i = 0; i < 3; ++i)
				dst[i] = texel[_bgr ? 2 - i : i];
		}
	}
	return rgb;
}

void DisplayWindowVulkan::_saveScreenshot()
{
	SaveScreenshot(m_strScreenDirectory, RSP.romname, m_screenWidth, m_screenHeight,
		_readPicture(m_screenWidth, m_screenHeight, false).data());
}

void DisplayWindowVulkan::_saveBufferContent(graphics::ObjectHandle _fbo, CachedTexture * _pTexture)
{
	vulkan::Texture * texture = vulkan::resources().colorOf(u32(_fbo));
	vulkan::HostCopy copy;
	if (texture == nullptr || !copy.copyFrom(*texture, 0, 0, texture->width, texture->height))
		return;
	const u8 * src = copy.read();
	if (src == nullptr)
		return;

	const u32 width = _pTexture->realWidth;
	const u32 height = _pTexture->realHeight;
	const u32 texel = copy.bytesPerTexel();
	std::vector<u8> rgb(size_t(width) * height * 3);
	for (u32 y = 0; y < std::min(height, copy.height()); ++y) {
		for (u32 x = 0; x < std::min(width, copy.width()); ++x)
			memcpy(&rgb[(size_t(y) * width + x) * 3], src + (size_t(y) * copy.width() + x) * texel, std::min(texel, 3u));
	}
	SaveScreenshot(m_strScreenDirectory, RSP.romname, width, height, rgb.data());
}

void DisplayWindowVulkan::_readScreen(void ** _pDest, long * _pWidth, long * _pHeight)
{
	*_pWidth = m_width;
	*_pHeight = m_height;
	const std::vector<u8> pixels = _readPicture(m_width, m_height, true);
	// The caller frees this memory.
	*_pDest = malloc(pixels.size());
	if (*_pDest != nullptr)
		memcpy(*_pDest, pixels.data(), pixels.size());
}
