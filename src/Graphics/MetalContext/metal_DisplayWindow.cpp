#include <algorithm>
#include <cstdlib>
#include <Config.h>
#include <GLideN64.h>
#include <Log.h>
#include <RSP.h>
#include <Textures.h>
#include "metal_Device.h"
#include "metal_DisplayWindow.h"
#include "metal_Readback.h"
#include "metal_Resources.h"

extern void SaveScreenshot(const char* _folder, const char* _name, int _width, int _height, const unsigned char* _data);

static bool s_startFailed = false;

DisplayWindowMetal::DisplayWindowMetal()
{
}

DisplayWindowMetal::~DisplayWindowMetal()
{
}

bool DisplayWindowMetal::isAvailable()
{
	return !s_startFailed;
}

void DisplayWindowMetal::enterContext()
{
	if (!m_scope)
		m_scope = std::make_unique<metal::AutoreleaseScope>();
}

void DisplayWindowMetal::leaveContext()
{
	m_scope.reset();
}

void DisplayWindowMetal::_getPictureSize(u32 & _width, u32 & _height) const
{
	_width = m_screenWidth;
	_height = m_screenHeight + m_heightOffset;
	// The picture covers the client area, as with OpenGL.
	RECT rect;
	if (GetClientRect(_getRenderWindow(), &rect) && rect.right > 0 && rect.bottom > 0) {
		_width = static_cast<u32>(rect.right);
		_height = static_cast<u32>(rect.bottom);
	}
}

void DisplayWindowMetal::_updatePictureSize()
{
	if (!metal::device().isCreated())
		return;
	u32 width, height;
	_getPictureSize(width, height);
	metal::device().resize(width, height);
	metal::resources().setWindowSize(width, height);
}

bool DisplayWindowMetal::_start()
{
	metal::AutoreleaseScope scope;
	DisplayWindowWindows::_start();
	if (!_resizeWindow())
		return false;

	m_bHasFlushControl = true;
	u32 width, height;
	_getPictureSize(width, height);
	if (!metal::device().create(_getRenderWindow(), width, height, config.video.verticalSync != 0)) {
		_stop();
		return false;
	}
	metal::resources().setWindowSize(width, height);
	return true;
}

bool DisplayWindowMetal::_startFallback()
{
	LOG(LOG_ERROR, "Metal is not available, OpenGL is used instead\n");
	s_startFailed = true;
	config.angle.renderer = Config::arOpenGL;
	// This deletes the current window.
	DisplayWindow::reset();
	DisplayWindow::get().start();
	return true;
}

void DisplayWindowMetal::_stop()
{
	metal::device().destroy();
	metal::resources().destroyWindow();
	DisplayWindowWindows::_stop();
	leaveContext();
}

void DisplayWindowMetal::_swapBuffers()
{
	if (!metal::device().isCreated())
		return;
	metal::device().present(metal::resources().window());
	// Follow the size of the window.
	if (!IsIconic(GetAncestor(_getRenderWindow(), GA_ROOT)))
		_updatePictureSize();
}

bool DisplayWindowMetal::_resizeWindow()
{
	if (!DisplayWindowWindows::_resizeWindow())
		return false;
	_updatePictureSize();
	return true;
}

// Reads a part of the texture as 3 bytes per texel. Row 0 is the bottom one.
// What is outside of the texture is black.
static void readColors(metal::Texture & _texture, u32 _y, u32 _width, u32 _height, bool _bgr, u8 * _dst)
{
	std::fill_n(_dst, size_t(_width) * _height * 3, u8(0));
	metal::HostCopy copy;
	if (!_texture.tex || !copy.copyFrom(_texture, 0, static_cast<s32>(_y), _width, _height))
		return;
	const u8 * src = copy.read();
	const u32 texel = copy.bytesPerTexel();
	if (src == nullptr || (texel != 1 && texel != 4))
		return;
	for (u32 y = 0; y < copy.height(); ++y) {
		for (u32 x = 0; x < copy.width(); ++x) {
			const u8 * from = src + (size_t(y) * copy.width() + x) * texel;
			u8 * to = _dst + (size_t(y) * _width + x) * 3;
			for (u32 i = 0; i < std::min(texel, 3u); ++i)
				to[_bgr ? 2 - i : i] = from[i];
		}
	}
}

void DisplayWindowMetal::_saveScreenshot()
{
	std::vector<u8> rgb(size_t(m_screenWidth) * m_screenHeight * 3);
	readColors(metal::resources().window(), m_heightOffset, m_screenWidth, m_screenHeight, false, rgb.data());
	SaveScreenshot(m_strScreenDirectory, RSP.romname, m_screenWidth, m_screenHeight, rgb.data());
}

void DisplayWindowMetal::_saveBufferContent(graphics::ObjectHandle _fbo, CachedTexture * _pTexture)
{
	metal::Texture * texture = metal::resources().colorOf(u32(_fbo));
	if (texture == nullptr)
		return;
	const u32 width = _pTexture->realWidth;
	const u32 height = _pTexture->realHeight;
	std::vector<u8> rgb(size_t(width) * height * 3);
	readColors(*texture, 0, width, height, false, rgb.data());
	SaveScreenshot(m_strScreenDirectory, RSP.romname, width, height, rgb.data());
}

void DisplayWindowMetal::_readScreen(void ** _pDest, long * _pWidth, long * _pHeight)
{
	*_pWidth = m_width;
	*_pHeight = m_height;
	// The caller frees this memory.
	u8 * dst = static_cast<u8 *>(malloc(size_t(m_width) * m_height * 3));
	*_pDest = dst;
	if (dst != nullptr)
		readColors(metal::resources().window(), m_heightOffset, m_width, m_height, true, dst);
}
