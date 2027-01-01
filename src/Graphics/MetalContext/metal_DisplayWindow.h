#pragma once
#include <vector>
#include <Graphics/OpenGLContext/windows/windows_DisplayWindow.h>

namespace metal {
	class AutoreleaseScope;
}

// Window, which shows the picture with a Metal layer.
class DisplayWindowMetal final : public DisplayWindowWindows
{
public:
	DisplayWindowMetal();
	~DisplayWindowMetal();

	// False after Metal failed to start. OpenGL is used then.
	static bool isAvailable();

	// There is no context to switch. Temporary objects of Metal live between these calls.
	void enterContext() override;
	void leaveContext() override;

private:
	bool _start() override;
	bool _startFallback() override;
	void _stop() override;
	void _swapBuffers() override;
	bool _resizeWindow() override;
	void _saveScreenshot() override;
	void _saveBufferContent(graphics::ObjectHandle _fbo, CachedTexture* _pTexture) override;
	void _readScreen(void** _pDest, long* _pWidth, long* _pHeight) override;

	void _getPictureSize(u32 & _width, u32 & _height) const;
	void _updatePictureSize();

	std::unique_ptr<metal::AutoreleaseScope> m_scope;
};
