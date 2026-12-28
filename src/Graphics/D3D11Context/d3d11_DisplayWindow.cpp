#include <cstdlib>
#include <Config.h>
#include <GLideN64.h>
#include <Log.h>
#include <RSP.h>
#include <Textures.h>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "d3d11_Device.h"
#include "d3d11_DisplayWindow.h"
#include "d3d11_Readback.h"
#include "d3d11_Resources.h"
#include "d3d11_StateCache.h"

extern void SaveScreenshot(const char* _folder, const char* _name, int _width, int _height, const unsigned char* _data);

static const u64 deviceRetryInterval = 2000;	// milliseconds

void DisplayWindowD3D11::_getBackBufferSize(u32 & _width, u32 & _height) const
{
	_width = m_screenWidth;
	_height = m_screenHeight + m_heightOffset;
	if (!d3d11::device().isPictureSized()) {
		// The back buffer covers the client area, as in ANGLE.
		RECT rect;
		if (GetClientRect(_getRenderWindow(), &rect) && rect.right > 0 && rect.bottom > 0) {
			_width = static_cast<u32>(rect.right);
			_height = static_cast<u32>(rect.bottom);
		}
	}
}

bool DisplayWindowD3D11::_createDevice()
{
	u32 width, height;
	_getBackBufferSize(width, height);
	m_deviceLost = false;
	m_createTime = GetTickCount64();
	d3d11::SwapChainOptions options;
	options.vsync = config.video.verticalSync != 0;
	options.dedicatedWindow = _getRenderWindow() != hWnd;
	options.flipModel = config.angle.flipModel != 0;
	options.directComposition = config.angle.directComposition != 0;
	options.allowTearing = config.angle.allowTearing != 0;
	if (!d3d11::device().create(_getRenderWindow(), width, height, options))
		return false;
	// The size depends on the kind of the swap chain, which is known only now.
	_getBackBufferSize(width, height);
	return d3d11::device().resize(width, height);
}

bool DisplayWindowD3D11::_start()
{
	DisplayWindowWindows::_start();
	if (!_resizeWindow())
		return false;

	m_bHasFlushControl = true;
	if (!_createDevice()) {
		MessageBox(hWnd, L"Failed to initialize Direct3D 11! See gliden64.log for details.", pluginNameW, MB_ICONERROR | MB_OK);
		_stop();
		return false;
	}
	return true;
}

void DisplayWindowD3D11::_stop()
{
	d3d11::device().destroy();
	m_deviceLost = false;
	DisplayWindowWindows::_stop();
}

void DisplayWindowD3D11::_swapBuffers()
{
	if (d3d11::device().isCreated() && !d3d11::device().present())
		m_deviceLost = true;
	if (m_deviceLost) {
		// The device is created again by _resizeWindow(), when no graphics objects are left.
		// It may fail while the driver restarts, so try again, but not each frame.
		if (GetTickCount64() - m_createTime >= deviceRetryInterval)
			restart();
		return;
	}
	if (!d3d11::device().isCreated())
		return;
	// Presentation unbinds the back buffer.
	d3d11::state().targetsUnbound();

	// Follow the size of the window, as ANGLE does after each swap.
	if (IsIconic(_getRenderWindow()))
		return;
	u32 width, height;
	_getBackBufferSize(width, height);
	if (width != d3d11::device().width() || height != d3d11::device().height()) {
		d3d11::state().invalidate();
		d3d11::device().resize(width, height);
	}
}

bool DisplayWindowD3D11::_resizeWindow()
{
	if (!DisplayWindowWindows::_resizeWindow())
		return false;

	if (m_deviceLost) {
		LOG(LOG_WARNING, "D3D11: the device is lost, create it again\n");
		gfxContext.destroy();
		if (!_createDevice()) {
			LOG(LOG_ERROR, "D3D11: can't create the device again, try later\n");
			m_deviceLost = true;
		}
		gfxContext.init();
		return true;
	}
	if (!d3d11::device().isCreated())
		return true;

	u32 width, height;
	_getBackBufferSize(width, height);
	d3d11::state().invalidate();
	d3d11::device().resize(width, height);
	return true;
}

void DisplayWindowD3D11::_saveScreenshot()
{
	const size_t numPixels = size_t(m_screenWidth) * m_screenHeight;
	std::vector<u8> rgba(numPixels * 4);
	if (!d3d11::device().readPresented(0, m_heightOffset, m_screenWidth, m_screenHeight, rgba.data()))
		return;
	std::vector<u8> rgb(numPixels * 3);
	for (size_t i = 0; i < numPixels; ++i) {
		for (u32 j = 0; j < 3; ++j)
			rgb[3 * i + j] = rgba[4 * i + j];
	}
	SaveScreenshot(m_strScreenDirectory, RSP.romname, m_screenWidth, m_screenHeight, rgb.data());
}

void DisplayWindowD3D11::_saveBufferContent(graphics::ObjectHandle _fbo, CachedTexture * _pTexture)
{
	const u32 previous = d3d11::state().readFramebuffer();
	d3d11::state().bindFramebuffer(GL_READ_FRAMEBUFFER, u32(_fbo));
	d3d11::Texture * texture = d3d11::readTexture(false);
	d3d11::state().bindFramebuffer(GL_READ_FRAMEBUFFER, previous);

	d3d11::StagingTexture staging;
	if (texture == nullptr || !staging.copyFrom(*texture, 0, 0, texture->width, texture->height))
		return;
	u32 pitch = 0;
	const u8 * data = staging.map(pitch);
	if (data == nullptr)
		return;

	const u32 width = _pTexture->realWidth;
	const u32 height = _pTexture->realHeight;
	const u32 texel = staging.format() == DXGI_FORMAT_R8_UNORM ? 1 : 4;
	std::vector<u8> rgb(size_t(width) * height * 3);
	for (u32 y = 0; y < height && y < staging.height(); ++y) {
		for (u32 x = 0; x < width && x < staging.width(); ++x) {
			const u8 * src = data + size_t(y) * pitch + size_t(x) * texel;
			for (u32 j = 0; j < 3; ++j)
				rgb[(size_t(y) * width + x) * 3 + j] = j < texel ? src[j] : 0;
		}
	}
	staging.unmap();
	SaveScreenshot(m_strScreenDirectory, RSP.romname, width, height, rgb.data());
}

void DisplayWindowD3D11::_readScreen(void ** _pDest, long * _pWidth, long * _pHeight)
{
	*_pWidth = m_width;
	*_pHeight = m_height;
	const size_t numPixels = size_t(m_width) * m_height;
	// The caller frees this memory.
	u8 * dst = static_cast<u8 *>(malloc(numPixels * 3));
	*_pDest = dst;
	if (dst == nullptr)
		return;

	std::vector<u8> rgba(numPixels * 4);
	d3d11::device().readPresented(0, m_heightOffset, m_width, m_height, rgba.data());
	for (size_t i = 0; i < numPixels; ++i) {
		dst[3 * i + 0] = rgba[4 * i + 2];
		dst[3 * i + 1] = rgba[4 * i + 1];
		dst[3 * i + 2] = rgba[4 * i + 0];
	}
}
