#pragma once
#include <vector>
#include <Graphics/OpenGLContext/windows/windows_DisplayWindow.h>

// Window, which shows the picture with a DXGI swap chain.
class DisplayWindowD3D11 final : public DisplayWindowWindows
{
public:
	void enterContext() override {}
	void leaveContext() override {}

private:
	bool _start() override;
	void _stop() override;
	void _swapBuffers() override;
	bool _resizeWindow() override;
	void _saveScreenshot() override;
	void _saveBufferContent(graphics::ObjectHandle _fbo, CachedTexture* _pTexture) override;
	void _readScreen(void** _pDest, long* _pWidth, long* _pHeight) override;

	bool _createDevice();
	void _getBackBufferSize(u32 & _width, u32 & _height) const;

	bool m_deviceLost = false;
	u64 m_createTime = 0;	// when creation of the device was tried last, in milliseconds
};
