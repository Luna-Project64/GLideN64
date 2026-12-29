#pragma once
#include <string>
#include <windows.h>
#include <d3d11_3.h>
#include <dxgi1_6.h>
#include <dcomp.h>
#include <wrl/client.h>
#include <Types.h>

// windows.h may be included earlier without NOMINMAX. Its macros conflict with std::min and std::max.
#undef min
#undef max

namespace d3d11 {

	using Microsoft::WRL::ComPtr;

	struct SwapChainOptions
	{
		bool vsync = false;
		// The window holds nothing but the game picture.
		// Only then can a flip model swap chain be bound to the window itself.
		bool dedicatedWindow = false;
		// Use flip model, if the window allows it.
		// Otherwise use blt model with the same setup as ANGLE has by default.
		bool flipModel = false;
		// Present through DirectComposition. This is always flip model and works with any window.
		bool directComposition = false;
		// Allow tearing, when flip model is used without vertical sync.
		bool allowTearing = false;
	};

	// Owns the D3D11 device, its immediate context and the swap chain.
	// Shared by the window class, which presents, and by ContextImpl, which draws.
	class Device
	{
	public:
		bool create(HWND _hWnd, u32 _width, u32 _height, const SwapChainOptions & _options);
		void destroy();
		bool isCreated() const { return m_context != nullptr; }

		bool resize(u32 _width, u32 _height);

		// Returns false when the device is lost.
		bool present();

		ID3D11Device * dev() const { return m_device.Get(); }
		ID3D11DeviceContext * ctx() const { return m_context.Get(); }
		ID3D11RenderTargetView * backBufferView() const { return m_backBufferView.Get(); }

		// The back buffer has the size of the picture, not of the client area of the window.
		bool isPictureSized() const { return m_pictureSized; }

		u32 width() const { return m_width; }
		u32 height() const { return m_height; }

		// Copies the picture, which was presented last, as RGBA with the bottom row first.
		// _x and _y are measured from the bottom left corner of the window.
		bool readPresented(u32 _x, u32 _y, u32 _width, u32 _height, u8 * _dst);

		bool supportsRasterizerOrderedViews() const { return m_rov; }

		// Writes messages of the debug layer to the log. Does nothing without the debug layer.
		void logDebugMessages();

		// With the debug layer the log shows the largest number of blits per frame.
		void countBlit() { ++m_blits; }

		D3D_FEATURE_LEVEL featureLevel() const { return m_featureLevel; }

		// Compiles HLSL source. _stage is "vs" or "ps", the shader model depends on the device.
		// Errors go to the log.
		ComPtr<ID3DBlob> compile(const std::string & _source, const char * _stage) const;

		// Identifies the version of the shader compiler, for the shader cache.
		u32 compilerVersion() const { return m_compilerVersion; }

	private:
		bool _createDevice(IDXGIFactory2 * _factory);
		bool _createSwapChain(IDXGIFactory2 * _factory, HWND _hWnd);
		HRESULT _createCompositionSwapChain(IDXGIFactory2 * _factory, HWND _hWnd, DXGI_SWAP_CHAIN_DESC1 _desc);
		void _releaseComposition();
		bool _createBackBufferView();
		bool _loadCompiler();

		ComPtr<ID3D11Device> m_device;
		ComPtr<ID3D11DeviceContext> m_context;
		ComPtr<IDXGISwapChain1> m_swapChain;
		ComPtr<IDCompositionDevice> m_compositionDevice;
		ComPtr<IDCompositionTarget> m_compositionTarget;
		ComPtr<IDCompositionVisual> m_compositionVisual;
		ComPtr<ID3D11RenderTargetView> m_backBufferView;
		ComPtr<ID3D11InfoQueue> m_infoQueue;

		D3D_FEATURE_LEVEL m_featureLevel = D3D_FEATURE_LEVEL_11_0;
		HWND m_hWnd = nullptr;
		u32 m_width = 0;
		u32 m_height = 0;
		UINT m_swapChainFlags = 0;
		SwapChainOptions m_options;
		bool m_blt = false;
		bool m_pictureSized = false;
		bool m_firstPresent = true;
		bool m_tearing = false;
		bool m_rov = false;
		bool m_lost = false;

		u32 m_blits = 0;
		u32 m_maxBlits = 0;

		void * m_compileFunc = nullptr;
		u32 m_compilerVersion = 0;
	};

	Device & device();

	// Returns false when no GPU can run this backend.
	// It needs feature level 10.1, or 11.0 with frame buffer emulation.
	bool isSupported(bool _frameBufferEmulation);

	void logFailure(const char * _what, HRESULT _hr);
}
