#pragma once
#include <windows/GLideN64_windows.h>
#include <Graphics/Context.h>
#include <DisplayWindow.h>

// Part of the window class, which does not depend on graphics API.
class DisplayWindowWindows : public DisplayWindow
{
protected:
	DisplayWindowWindows() = default;

	bool _start() override;
	void _stop() override;

	void _saveScreenshot() override;
	void _saveBufferContent(graphics::ObjectHandle _fbo, CachedTexture* _pTexture) override;
	bool _resizeWindow() override;
	void _changeWindow() override;
	void _readScreen(void** _pDest, long* _pWidth, long* _pHeight) override;
	void _readScreen2(void* _dest, int* _width, int* _height, int _front) override {}
	graphics::ObjectHandle _getDefaultFramebuffer() override;
	bool _borderlessDevice();

	// The window to draw to. It is the main window when the host provides no other.
	static HWND _getRenderWindow();
};
