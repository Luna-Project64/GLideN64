#pragma once
#include <vector>
#include <Graphics/OpenGLContext/windows/windows_DisplayWindow.h>
#include "vulkan_Readback.h"

// Window, which shows the picture with a swap chain of Vulkan.
class DisplayWindowVulkan final : public DisplayWindowWindows
{
public:
	void enterContext() override;
	void leaveContext() override {}

	static bool isAvailable();

private:
	bool _start() override;
	bool _startFallback() override;
	void _stop() override;
	void _swapBuffers() override;
	bool _resizeWindow() override;
	void _saveScreenshot() override;
	void _saveBufferContent(graphics::ObjectHandle _fbo, CachedTexture* _pTexture) override;
	void _readScreen(void** _pDest, long* _pWidth, long* _pHeight) override;

	void _setPictureSize();
	std::vector<u8> _readPicture(u32 _width, u32 _height, bool _bgr);
};
