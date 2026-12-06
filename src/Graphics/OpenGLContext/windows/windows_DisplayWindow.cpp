#include <stdio.h>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include <GL/wglext.h>
#include <windows/GLideN64_windows.h>
#include <GLideN64.h>
#include <Config.h>
#include <N64.h>
#include <RSP.h>
#include <FrameBuffer.h>
#include <GLideNUI/GLideNUI.h>
#include <Graphics/Context.h>
#include <Graphics/Parameters.h>
#include <DisplayWindow.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>

bool DisplayWindow::m_bToggleFullscreen = false;

static HWND hRenderWindow = NULL;
struct LunaRenderApi
{
	HWND(*CreateRenderWindow)(HWND);
	void (*DestroyRenderWindow)(HWND, HWND);
};
static LunaRenderApi s_RenderApi = {};

void registerRenderApi(void* api)
{
	s_RenderApi = *(const LunaRenderApi*)api;
}

extern "C"
{
	EGLAPI EGLDisplay EGLAPIENTRY eglGetPlatformDisplayEXT(EGLenum platform, void* native_display, const EGLint* attrib_list);
}

extern void SaveScreenshot(const char* _folder, const char* _name, int _width, int _height, const unsigned char* _data);
extern void WaitForScreenshot();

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
};

#ifndef DOWS
class DisplayWindowEGL final : public DisplayWindowWindows
{
public:
	DisplayWindowEGL() : eglDisplay(NULL), eglSurface(NULL) {}

private:
	bool _start() override;
	void _stop() override;
	void _swapBuffers() override;
	void enterContext() override;
	void leaveContext() override;

	EGLDisplay eglDisplay;
	EGLSurface eglSurface;
	EGLContext eglContext;
};
#endif

class DisplayWindowWGL final : public DisplayWindowWindows
{
public:
	DisplayWindowWGL() : hRC(NULL), hDC(NULL) {}

private:
	bool _start() override;
	void _stop() override;
	void _swapBuffers() override;
	void enterContext() override;
	void leaveContext() override;

	HGLRC	hRC;
	HDC		hDC;
};

static std::unique_ptr<DisplayWindow> TheWindow;

DisplayWindow & DisplayWindow::get()
{
	return *TheWindow;
}

void DisplayWindow::reset()
{
	bool justRefreshSize = false;
	DisplayWindow* cur = TheWindow.get();
	if (cur)
	{
		if (config.angle.renderer == config.arOpenGL)
		{
			if (dynamic_cast<DisplayWindowWGL*>(cur))
				justRefreshSize = true;
		}
		else
		{
#ifndef DOWS
			if (dynamic_cast<DisplayWindowEGL*>(cur))
				justRefreshSize = true;
#endif
		}
	}

	if (justRefreshSize)
	{
		return;
	}

#ifndef DOWS
	TheWindow.reset();
	if (config.angle.renderer == config.arOpenGL)
	{
		TheWindow = std::make_unique<DisplayWindowWGL>();
	}
	else
	{
		TheWindow = std::make_unique<DisplayWindowEGL>();
	}
#else
	TheWindow = std::make_unique<DisplayWindowWGL>();
#endif
}

bool DisplayWindowWindows::_start()
{
	if (hWnd == NULL)
		hWnd = GetActiveWindow();

	hWndThread = GetWindowThreadProcessId(hWnd, nullptr);
	// Render into the host provided child window whenever one is available, including for
	// DirectX11. hWnd is the frame window and owns the status bar as a child control; a DXGI
	// swap chain presents to the whole client area and honours no child clipping, so anything
	// presented onto hWnd covers the status bar with the undrawn bottom strip of the surface.
	if (s_RenderApi.CreateRenderWindow)
	{
		hRenderWindow = s_RenderApi.CreateRenderWindow(hWnd);
	}

	if (hRenderWindow == NULL)
	{
		hRenderWindow = hWnd;
	}

	return true;
}

void DisplayWindowWindows::_stop()
{
	WaitForScreenshot();
	if (hRenderWindow != NULL && hRenderWindow != hWnd && s_RenderApi.DestroyRenderWindow)
	{
		s_RenderApi.DestroyRenderWindow(hWnd, hRenderWindow);
	}
	hRenderWindow = NULL;
}

bool DisplayWindowWGL::_start()
{
	DisplayWindowWindows::_start();
	if (!_resizeWindow())
        return false;

	if ((hDC = GetDC(hRenderWindow)) == NULL) {
		MessageBox(hRenderWindow, L"Error while getting a device context!", pluginNameW, MB_ICONERROR | MB_OK);
		return false;
	}

	m_bHasFlushControl = false;

	int pixelFormat;

	PIXELFORMATDESCRIPTOR pfd = {
		sizeof(PIXELFORMATDESCRIPTOR),    // size of this pfd
		1,                                // version number
		PFD_DRAW_TO_WINDOW |              // support window
		PFD_SUPPORT_OPENGL |              // support OpenGL
		PFD_DOUBLEBUFFER,                 // double buffered
		PFD_TYPE_RGBA,                    // RGBA type
		32,								  // color depth
		0, 0, 0, 0, 0, 0,                 // color bits ignored
		0,                                // no alpha buffer
		0,                                // shift bit ignored
		0,                                // no accumulation buffer
		0, 0, 0, 0,                       // accum bits ignored
		32,								  // z-buffer
		0,                                // no stencil buffer
		0,                                // no auxiliary buffer
		PFD_MAIN_PLANE,                   // main layer
		0,                                // reserved
		0, 0, 0                           // layer masks ignored
	};

	if ((pixelFormat = ChoosePixelFormat(hDC, &pfd)) == 0) {
		MessageBox(hWnd, L"Unable to find a suitable pixel format!", pluginNameW, MB_ICONERROR | MB_OK);
		_stop();
		return false;
	}

	if ((SetPixelFormat(hDC, pixelFormat, &pfd)) == FALSE) {
		MessageBox(hWnd, L"Error while setting pixel format!", pluginNameW, MB_ICONERROR | MB_OK);
		_stop();
		return false;
	}

	if ((hRC = wglCreateContext(hDC)) == NULL) {
		MessageBox(hWnd, L"Error while creating OpenGL context!", pluginNameW, MB_ICONERROR | MB_OK);
		_stop();
		return false;
	}

	if ((wglMakeCurrent(hDC, hRC)) == FALSE) {
		MessageBox(hWnd, L"Error while making OpenGL context current!", pluginNameW, MB_ICONERROR | MB_OK);
		_stop();
		return false;
	}

	initGLFunctions();

	PFNWGLGETEXTENSIONSSTRINGARBPROC wglGetExtensionsStringARB =
		(PFNWGLGETEXTENSIONSSTRINGARBPROC)wglGetProcAddress("wglGetExtensionsStringARB");

	if (wglGetExtensionsStringARB != NULL) {
		const char* wglextensions = wglGetExtensionsStringARB(hDC);

		if (strstr(wglextensions, "WGL_ARB_create_context_profile") != nullptr) {
			PFNWGLCREATECONTEXTATTRIBSARBPROC wglCreateContextAttribsARB =
				(PFNWGLCREATECONTEXTATTRIBSARBPROC)wglGetProcAddress("wglCreateContextAttribsARB");

			const int attribList[] =
			{
				WGL_CONTEXT_MAJOR_VERSION_ARB, 3,
				WGL_CONTEXT_MINOR_VERSION_ARB, 3,
				WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
				WGL_CONTEXT_FLAGS_ARB, WGL_CONTEXT_FORWARD_COMPATIBLE_BIT_ARB,
				0        //End
			};

			HGLRC coreHrc = wglCreateContextAttribsARB(hDC, 0, attribList);
			if (coreHrc != NULL) {
				wglDeleteContext(hRC);
				wglMakeCurrent(hDC, coreHrc);
				hRC = coreHrc;
			}
		}

		if (strstr(wglextensions, "WGL_EXT_swap_control") != nullptr) {
			PFNWGLSWAPINTERVALEXTPROC wglSwapIntervalEXT = (PFNWGLSWAPINTERVALEXTPROC)wglGetProcAddress("wglSwapIntervalEXT");
			wglSwapIntervalEXT(config.video.verticalSync);
		}
	}

	return true;
}

void DisplayWindowWGL::_stop()
{
	wglMakeCurrent(NULL, NULL);

	if (hRC != NULL) {
		wglDeleteContext(hRC);
		hRC = NULL;
	}

	if (hDC != NULL) {
		ReleaseDC(hRenderWindow, hDC);
		hDC = NULL;
	}

	DisplayWindowWindows::_stop();
}

void DisplayWindowWGL::_swapBuffers()
{
	if (hDC == NULL)
		SwapBuffers(wglGetCurrentDC());
	else
		SwapBuffers(hDC);
}

void DisplayWindowWGL::enterContext()
{
	wglMakeCurrent(hDC, hRC);
}

void DisplayWindowWGL::leaveContext()
{
	wglMakeCurrent(NULL, NULL);
}

#ifndef DOWS
#define EGL_PLATFORM_ANGLE_ANGLE          0x3202
#define EGL_PLATFORM_ANGLE_TYPE_ANGLE     0x3203

#define EGL_PLATFORM_ANGLE_TYPE_D3D9_ANGLE 0x3207
#define EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE 0x3208
#define EGL_PLATFORM_ANGLE_D3D11ON12_ANGLE 0x3488
#define EGL_PLATFORM_ANGLE_TYPE_OPENGL_ANGLE 0x320D
#define EGL_PLATFORM_ANGLE_TYPE_VULKAN_ANGLE 0x3450

#define EGL_DIRECT_COMPOSITION_ANGLE 0x33A5

#define EGL_PLATFORM_ANGLE_DEVICE_ID_HIGH_ANGLE 0x34D6
#define EGL_PLATFORM_ANGLE_DEVICE_ID_LOW_ANGLE 0x34D7

#define EGL_PLATFORM_ANGLE_DEBUG_LAYERS_ENABLED_ANGLE 0x3451

#define EGL_EXPERIMENTAL_PRESENT_PATH_ANGLE 0x33A4
#define EGL_EXPERIMENTAL_PRESENT_PATH_FAST_ANGLE 0x33A9
#define EGL_EXPERIMENTAL_PRESENT_PATH_COPY_ANGLE 0x33AA

extern "C" void loader_initialize(void);
extern "C" void loader_release(void);

namespace egl
{
	extern bool InitializeProcess();
	extern void TerminateProcess();
}

namespace angle
{
	unsigned long long GetDedicatedDualGPU();
	unsigned long long GetDedicatedDualGPUVulkan();
}

extern int gNumericVersionOverride;

bool DisplayWindowEGL::_start()
{
	DisplayWindowWindows::_start();
	if (!_resizeWindow())
        return false;

	m_bHasFlushControl = true;
	egl::InitializeProcess();

	EGLint renderer = EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE;
	uint64_t gpuOverride = 0;
	switch (config.angle.renderer)
	{
	case Config::arDirectX11:
		renderer = EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE;
		gpuOverride = angle::GetDedicatedDualGPU();
		break;
	case Config::arVulkan:
		loader_initialize();
		renderer = EGL_PLATFORM_ANGLE_TYPE_VULKAN_ANGLE;
		gpuOverride = angle::GetDedicatedDualGPUVulkan();
		break;
	case Config::arOpenGL:
		renderer = EGL_PLATFORM_ANGLE_TYPE_OPENGL_ANGLE;
		break;
	}

	std::vector<EGLint> dispOptions;
	dispOptions.reserve(10);
	dispOptions.push_back(EGL_CONTEXT_OPENGL_NO_ERROR_KHR);
	dispOptions.push_back(EGL_TRUE);
	dispOptions.push_back(EGL_PLATFORM_ANGLE_TYPE_ANGLE);
	dispOptions.push_back(renderer);

#if 0
	if (renderer == EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE && config.angle.dx11to12)
	{
		dispOptions.push_back(EGL_PLATFORM_ANGLE_D3D11ON12_ANGLE);
		dispOptions.push_back(EGL_TRUE);
	}
#endif

	if (gpuOverride)
	{
		EGLAttrib high = ((gpuOverride >> 32) & 0xFFFFFFFF);
		EGLAttrib low = (gpuOverride & 0xFFFFFFFF);
		dispOptions.push_back(EGL_PLATFORM_ANGLE_DEVICE_ID_HIGH_ANGLE);
		dispOptions.push_back(high);
		dispOptions.push_back(EGL_PLATFORM_ANGLE_DEVICE_ID_LOW_ANGLE);
		dispOptions.push_back(low);
	}

	if (Config::arDirectX11 == config.angle.renderer)
	{
		dispOptions.push_back(EGL_EXPERIMENTAL_PRESENT_PATH_ANGLE);
		dispOptions.push_back(EGL_EXPERIMENTAL_PRESENT_PATH_FAST_ANGLE);
	}

	dispOptions.push_back(EGL_NONE);
	dispOptions.push_back(EGL_NONE);

	eglDisplay = eglGetPlatformDisplayEXT(EGL_PLATFORM_ANGLE_ANGLE, NULL, dispOptions.data());
	EGLint eglVersionMajor, eglVersionMinor;

	if (!eglInitialize(eglDisplay, &eglVersionMajor, &eglVersionMinor))
	{
		int err = eglGetError();
		MessageBox(hWnd, (L"eglInitialize failed: " + std::to_wstring(err)).c_str(), pluginNameW, MB_ICONERROR | MB_OK);
		_stop();
		return false;
	}

	if (!eglBindAPI(EGL_OPENGL_ES_API))
	{
		int err = eglGetError();
		MessageBox(hWnd, (L"eglBindAPI failed: " + std::to_wstring(err)).c_str(), pluginNameW, MB_ICONERROR | MB_OK);
		_stop();
		return false;
	}

	EGLint configAttributes[] =
	{
		EGL_BUFFER_SIZE, 0,
		EGL_RED_SIZE, 8,
		EGL_GREEN_SIZE, 8,
		EGL_BLUE_SIZE, 8,
		EGL_ALPHA_SIZE, 8,
		EGL_DEPTH_SIZE, 24,
		EGL_LEVEL, 0,
		EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
		EGL_SAMPLE_BUFFERS, 0,
		EGL_SAMPLES, 0,
		EGL_STENCIL_SIZE, 0,
		EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
		EGL_TRANSPARENT_TYPE, EGL_NONE,
		EGL_NONE
	};

	EGLint numConfigs;
	EGLConfig windowConfig = EGL_NO_CONTEXT;
	if (!eglChooseConfig(eglDisplay, configAttributes, &windowConfig, 1, &numConfigs))
	{
		int err = eglGetError();
		MessageBox(hWnd, (L"eglChooseConfig failed: " + std::to_wstring(err)).c_str(), pluginNameW, MB_ICONERROR | MB_OK);
		_stop();
		return false;
	}

	EGLint surfaceAttributes[] = { EGL_NONE, EGL_NONE, EGL_NONE, EGL_NONE };
	bool directComposition = renderer == EGL_PLATFORM_ANGLE_TYPE_D3D11_ANGLE && config.angle.directComposition;
	if (directComposition)
	{
		surfaceAttributes[0] = EGL_DIRECT_COMPOSITION_ANGLE;
		surfaceAttributes[1] = EGL_TRUE;
	}

	eglSurface = eglCreateWindowSurface(eglDisplay, windowConfig, hRenderWindow, surfaceAttributes);
	if (!eglSurface)
	{
		int err = eglGetError();
		MessageBox(hWnd, (L"eglCreateWindowSurface failed: " + std::to_wstring(err)).c_str(), pluginNameW, MB_ICONERROR | MB_OK);
		_stop();
		return false;
	}

	eglContext = NULL;
	// 3.2 - do not try to request on DirectX11 as weird stuff happens if you do
	if (Config::arVulkan == config.angle.renderer)
	{
		gNumericVersionOverride = 32;
		EGLint contextAttributes[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 2, EGL_NONE };
		eglContext = eglCreateContext(eglDisplay, windowConfig, NULL, contextAttributes);
	}
	// 3.1
	if (!eglContext)
	{
		gNumericVersionOverride = 31;
		EGLint contextAttributes[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE };
		eglContext = eglCreateContext(eglDisplay, windowConfig, NULL, contextAttributes);
	}
	// 3.0
	if (!eglContext)
	{
		gNumericVersionOverride = 30;
		EGLint contextAttributes[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 0, EGL_NONE };
		eglContext = eglCreateContext(eglDisplay, windowConfig, NULL, contextAttributes);
	}
	// 2.0
	if (!eglContext)
	{
		gNumericVersionOverride = 20;
		EGLint contextAttributes[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
		eglContext = eglCreateContext(eglDisplay, windowConfig, NULL, contextAttributes);
	}

	if (!eglContext)
	{
		int err = eglGetError();
		MessageBox(hWnd, (L"eglCreateContext failed: " + std::to_wstring(err)).c_str(), pluginNameW, MB_ICONERROR | MB_OK);
		_stop();
		return false;
	}

	eglMakeCurrent(eglDisplay, eglSurface, eglSurface, eglContext);

	eglSwapInterval(eglDisplay, config.video.verticalSync);

	return true;
}

void DisplayWindowEGL::_stop()
{
	eglMakeCurrent(eglDisplay, NULL, NULL, NULL);

	if (eglSurface != NULL) {
		eglDestroySurface(eglDisplay, eglSurface);
		eglSurface = NULL;
	}

	if (eglContext != NULL) {
		eglDestroyContext(eglDisplay, eglContext);
		eglContext = NULL;
	}

	if (eglDisplay != NULL) {
		eglTerminate(eglDisplay);
		eglDisplay = NULL;
	}

	DisplayWindowWindows::_stop();

	if (config.angle.renderer == config.arVulkan)
	{
		loader_release();
	}
	egl::TerminateProcess();
}

void DisplayWindowEGL::_swapBuffers()
{
	eglSwapBuffers(eglDisplay, eglSurface);
}

void DisplayWindowEGL::enterContext()
{
	eglMakeCurrent(eglDisplay, eglSurface, eglSurface, eglContext);
}

void DisplayWindowEGL::leaveContext()
{
	eglMakeCurrent(eglDisplay, NULL, NULL, NULL);
}
#endif

void DisplayWindowWindows::_saveScreenshot()
{
	unsigned char * rgbaPixelData = NULL;
	GLint oldMode;
	glGetIntegerv(GL_READ_BUFFER, &oldMode);
	gfxContext.bindFramebuffer(graphics::bufferTarget::READ_FRAMEBUFFER, graphics::ObjectHandle::defaultFramebuffer);
	glReadBuffer(GL_FRONT);
	rgbaPixelData = (unsigned char*)malloc(m_screenWidth * m_screenHeight * 4);
	glReadPixels(0, m_heightOffset, m_screenWidth, m_screenHeight, GL_RGBA, GL_UNSIGNED_BYTE, rgbaPixelData);
	unsigned char* pixelData = (unsigned char*)malloc(m_screenWidth * m_screenHeight * 3);
	for (int i = 0; i < m_screenWidth * m_screenHeight; i++)
	{
		for (int j = 0; j < 3; j++)
			pixelData[3 * i + j] = rgbaPixelData[4 * i + j];
	}
	if (graphics::BufferAttachmentParam(oldMode) == graphics::bufferAttachment::COLOR_ATTACHMENT0) {
		FrameBuffer * pBuffer = frameBufferList().getCurrent();
		if (pBuffer != nullptr)
			gfxContext.bindFramebuffer(graphics::bufferTarget::READ_FRAMEBUFFER, pBuffer->m_FBO);
	}
	glReadBuffer(oldMode);
	SaveScreenshot(m_strScreenDirectory, RSP.romname, m_screenWidth, m_screenHeight, pixelData);
	free( pixelData );
	free(rgbaPixelData);
}

void DisplayWindowWindows::_saveBufferContent(graphics::ObjectHandle _fbo, CachedTexture *_pTexture)
{
	unsigned char * pixelData = NULL;
	GLint oldMode;
	glGetIntegerv(GL_READ_BUFFER, &oldMode);
	gfxContext.bindFramebuffer(graphics::bufferTarget::READ_FRAMEBUFFER, _fbo);
	pixelData = (unsigned char*)malloc(_pTexture->realWidth * _pTexture->realHeight * 3);
	glReadPixels(0, 0, _pTexture->realWidth, _pTexture->realHeight, GL_RGB, GL_UNSIGNED_BYTE, pixelData);
	if (graphics::BufferAttachmentParam(oldMode) == graphics::bufferAttachment::COLOR_ATTACHMENT0) {
		FrameBuffer * pCurrentBuffer = frameBufferList().getCurrent();
		if (pCurrentBuffer != nullptr)
			gfxContext.bindFramebuffer(graphics::bufferTarget::READ_FRAMEBUFFER, pCurrentBuffer->m_FBO);
	}
	glReadBuffer(oldMode);
	SaveScreenshot(m_strScreenDirectory, RSP.romname, _pTexture->realWidth, _pTexture->realHeight, pixelData);
	free(pixelData);
}

void DisplayWindowWindows::_changeWindow()
{
	static LONG		windowedStyle;
	static LONG		windowedExStyle;
	static RECT		windowedRect;
	static HMENU	windowedMenu;

	if (!m_bFullscreen) {
		if (!config.video.borderless)
		{
			DEVMODE fullscreenMode;
			memset(&fullscreenMode, 0, sizeof(DEVMODE));
			fullscreenMode.dmSize = sizeof(DEVMODE);
			fullscreenMode.dmPelsWidth = config.video.fullscreenWidth;
			fullscreenMode.dmPelsHeight = config.video.fullscreenHeight;
			fullscreenMode.dmBitsPerPel = 32;
			fullscreenMode.dmDisplayFrequency = config.video.fullscreenRefresh;
			fullscreenMode.dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY;

			if (ChangeDisplaySettings(&fullscreenMode, CDS_FULLSCREEN) != DISP_CHANGE_SUCCESSFUL) {
				MessageBox(NULL, L"Failed to change display mode", pluginNameW, MB_ICONERROR | MB_OK);
				return;
			}
		}

		ShowCursor( FALSE );

		windowedMenu = GetMenu( hWnd );

		if (windowedMenu)
			SetMenu( hWnd, NULL );

		if (hStatusBar)
			ShowWindow( hStatusBar, SW_HIDE );

		windowedExStyle = GetWindowLong( hWnd, GWL_EXSTYLE );
		windowedStyle = GetWindowLong( hWnd, GWL_STYLE );

		SetWindowLong( hWnd, GWL_EXSTYLE, WS_EX_APPWINDOW | WS_EX_TOPMOST );
		SetWindowLong( hWnd, GWL_STYLE, WS_POPUP );

		GetWindowRect( hWnd, &windowedRect );

		m_bFullscreen = true;
		_resizeWindow();
	} else {
		ChangeDisplaySettings( NULL, 0 );

		ShowCursor( TRUE );

		if (windowedMenu)
			SetMenu( hWnd, windowedMenu );

		if (hStatusBar)
			ShowWindow( hStatusBar, SW_SHOW );

		SetWindowLong( hWnd, GWL_STYLE, windowedStyle );
		SetWindowLong( hWnd, GWL_EXSTYLE, windowedExStyle );
		SetWindowPos( hWnd, NULL, windowedRect.left, windowedRect.top, 0, 0, SWP_NOZORDER | SWP_NOSIZE );

		m_bFullscreen = false;
		_resizeWindow();
	}
}

bool DisplayWindowWindows::_borderlessDevice()
{
	DEVMODE deviceMode;
	if (EnumDisplaySettings(NULL, ENUM_CURRENT_SETTINGS, &deviceMode) != 0) {
		m_screenWidth = static_cast<u32>(deviceMode.dmPelsWidth);
		m_screenHeight = static_cast<u32>(deviceMode.dmPelsHeight);
		m_heightOffset = 0;
		_setBufferSize();
        // While deviceMode.position on Windows is always 0,0, Linux emulation is broken so respect it.
		SetWindowPos(hWnd, NULL, deviceMode.dmPosition.x, deviceMode.dmPosition.y, m_screenWidth + 1, m_screenHeight, SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
		if (hWnd != hRenderWindow)
			SetWindowPos(hRenderWindow, NULL, 0, 0, m_screenWidth + 1, m_screenHeight, SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
		return true;
	}

	return false;
}

bool DisplayWindowWindows::_resizeWindow()
{
	RECT windowRect, statusRect, toolRect;

	if (m_bFullscreen) {
		if (config.video.borderless && _borderlessDevice())
			return true;

		m_screenWidth = config.video.fullscreenWidth;
		m_screenHeight = config.video.fullscreenHeight;
		m_heightOffset = 0;
		_setBufferSize();

		SetWindowPos(hWnd, NULL, 0, 0, m_screenWidth, m_screenHeight, SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
		if (hWnd != hRenderWindow)
			SetWindowPos(hRenderWindow, NULL, 0, 0, m_screenWidth, m_screenHeight, SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);

		return true;
	} else {
		m_screenWidth = m_width = config.video.windowedWidth;
		m_screenHeight = config.video.windowedHeight;
		_setBufferSize();

		GetClientRect( hWnd, &windowRect );
		GetWindowRect( hStatusBar, &statusRect );

		if (hToolBar)
			GetWindowRect( hToolBar, &toolRect );
		else
			toolRect.bottom = toolRect.top = 0;

		m_heightOffset = (statusRect.bottom - statusRect.top);
		windowRect.right = windowRect.left + config.video.windowedWidth - 1;
		windowRect.bottom = windowRect.top + config.video.windowedHeight - 1 + m_heightOffset;

		AdjustWindowRect( &windowRect, GetWindowLong( hWnd, GWL_STYLE ), GetMenu( hWnd ) != NULL );

		// windowRect.right and bottom are inclusive, so both sizes need the + 1. Without it on
		// the height the client area is a row short, and the bottom row of the render window
		// lies on top of the status bar.
		SetWindowPos( hWnd, NULL, 0, 0, windowRect.right - windowRect.left + 1,
			windowRect.bottom - windowRect.top + 1 + toolRect.bottom - toolRect.top, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOMOVE );
		if (hWnd != hRenderWindow)
		{
			m_heightOffset = 0;
			// windowRect has been through AdjustWindowRect, so its width includes the frame
			// borders. The render window has to match the client area instead.
			SetWindowPos(hRenderWindow, NULL
				,0, 0
				, config.video.windowedWidth, config.video.windowedHeight
				, SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOMOVE);
		}
		return true;
	}
}

void DisplayWindowWindows::_readScreen(void **_pDest, long *_pWidth, long *_pHeight)
{
	*_pWidth = m_width;
	*_pHeight = m_height;

	*_pDest = malloc(m_height * m_width * 3);
	if (*_pDest == nullptr)
		return;

#ifndef GLESX
	GLint oldMode;
	glGetIntegerv(GL_READ_BUFFER, &oldMode);
	gfxContext.bindFramebuffer(graphics::bufferTarget::READ_FRAMEBUFFER, graphics::ObjectHandle::defaultFramebuffer);
	glReadBuffer(GL_FRONT);
	glReadPixels(0, m_heightOffset, m_width, m_height, GL_BGR_EXT, GL_UNSIGNED_BYTE, *_pDest);
	if (graphics::BufferAttachmentParam(oldMode) == graphics::bufferAttachment::COLOR_ATTACHMENT0) {
		FrameBuffer * pBuffer = frameBufferList().getCurrent();
		if (pBuffer != nullptr)
			gfxContext.bindFramebuffer(graphics::bufferTarget::READ_FRAMEBUFFER, pBuffer->m_FBO);
	}
	glReadBuffer(oldMode);
#else
	glReadPixels(0, m_heightOffset, m_width, m_height, GL_RGB, GL_UNSIGNED_BYTE, *_pDest);
#endif
}

graphics::ObjectHandle DisplayWindowWindows::_getDefaultFramebuffer()
{
	return graphics::ObjectHandle::null;
}
