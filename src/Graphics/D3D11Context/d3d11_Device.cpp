#include <algorithm>
#include <cstdlib>
#include <vector>
#include <d3dcompiler.h>
#include <Log.h>
#include "d3d11_Device.h"

namespace d3d11 {

Device & device()
{
	// Never destroyed: the order in which DLLs are unloaded at exit is unknown.
	static Device * instance = new Device;
	return *instance;
}

void logFailure(const char * _what, HRESULT _hr)
{
	LOG(LOG_ERROR, "D3D11: %s failed, error 0x%08X\n", _what, static_cast<unsigned>(_hr));
}

static bool isDebugLayerRequested()
{
	const char * value = getenv("GLIDEN64_D3D11_DEBUG");
	return value != nullptr && value[0] == '1';
}

static ComPtr<IDXGIAdapter1> getFastestAdapter(IDXGIFactory2 * _factory)
{
	ComPtr<IDXGIAdapter1> adapter;
	ComPtr<IDXGIFactory6> factory6;
	if (SUCCEEDED(_factory->QueryInterface(IID_PPV_ARGS(&factory6))))
		factory6->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter));
	return adapter;
}

bool Device::_createDevice(IDXGIFactory2 * _factory)
{
	const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0 };
	ComPtr<IDXGIAdapter1> adapter = getFastestAdapter(_factory);
	const D3D_DRIVER_TYPE driverType = adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;

	auto tryCreate = [&](UINT _flags) {
		HRESULT hr = D3D11CreateDevice(adapter.Get(), driverType, nullptr, _flags, levels, 2,
			D3D11_SDK_VERSION, &m_device, nullptr, &m_context);
		if (hr == E_INVALIDARG) {
			// The runtime does not know feature level 11.1.
			hr = D3D11CreateDevice(adapter.Get(), driverType, nullptr, _flags, levels + 1, 1,
				D3D11_SDK_VERSION, &m_device, nullptr, &m_context);
		}
		return hr;
	};

	HRESULT hr = E_FAIL;
	if (isDebugLayerRequested())
		hr = tryCreate(D3D11_CREATE_DEVICE_DEBUG);
	if (FAILED(hr))
		hr = tryCreate(0);
	if (FAILED(hr)) {
		logFailure("D3D11CreateDevice", hr);
		return false;
	}

	m_device.As(&m_infoQueue);
	if (m_infoQueue) {
		D3D11_MESSAGE_SEVERITY hidden[] = { D3D11_MESSAGE_SEVERITY_INFO };
		D3D11_INFO_QUEUE_FILTER filter = {};
		filter.DenyList.NumSeverities = 1;
		filter.DenyList.pSeverityList = hidden;
		m_infoQueue->PushStorageFilter(&filter);
	}

	D3D11_FEATURE_DATA_D3D11_OPTIONS2 options2 = {};
	m_rov = SUCCEEDED(m_device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS2, &options2, sizeof(options2))) &&
		options2.ROVsSupported;
	return true;
}

bool Device::_createSwapChain(IDXGIFactory2 * _factory, HWND _hWnd)
{
	BOOL tearing = FALSE;
	ComPtr<IDXGIFactory5> factory5;
	if (SUCCEEDED(_factory->QueryInterface(IID_PPV_ARGS(&factory5))))
		factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing));

	DXGI_SWAP_CHAIN_DESC1 desc = {};
	desc.Width = m_width;
	desc.Height = m_height;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	desc.BufferCount = 2;
	desc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;

	HRESULT hr = E_FAIL;
	m_tearing = false;
	if (m_dedicatedWindow) {
		desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
		// A borderless window is one pixel wider than the picture, so do not stretch.
		desc.Scaling = DXGI_SCALING_NONE;
		desc.Flags = tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
		hr = _factory->CreateSwapChainForHwnd(m_device.Get(), _hWnd, &desc, nullptr, nullptr, &m_swapChain);
		m_tearing = SUCCEEDED(hr) && tearing;
	}
	if (FAILED(hr)) {
		// Sequential keeps the presented picture readable, which screenshots need.
		desc.SwapEffect = DXGI_SWAP_EFFECT_SEQUENTIAL;
		desc.Scaling = DXGI_SCALING_STRETCH;
		desc.Flags = 0;
		hr = _factory->CreateSwapChainForHwnd(m_device.Get(), _hWnd, &desc, nullptr, nullptr, &m_swapChain);
	}
	if (FAILED(hr)) {
		logFailure("CreateSwapChainForHwnd", hr);
		return false;
	}
	m_swapChainFlags = desc.Flags;

	// The plugin changes the display mode itself.
	_factory->MakeWindowAssociation(_hWnd, DXGI_MWA_NO_WINDOW_CHANGES | DXGI_MWA_NO_ALT_ENTER);

	// With one frame in the queue Present() waits for the GPU and burns CPU time.
	// This is worth it only for lower input lag with vertical sync.
	ComPtr<IDXGIDevice1> dxgiDevice;
	if (m_vsync && SUCCEEDED(m_device.As(&dxgiDevice)))
		dxgiDevice->SetMaximumFrameLatency(1);
	return true;
}

bool Device::_createBackBufferView()
{
	ComPtr<ID3D11Texture2D> buffer;
	HRESULT hr = m_swapChain->GetBuffer(0, IID_PPV_ARGS(&buffer));
	if (SUCCEEDED(hr))
		hr = m_device->CreateRenderTargetView(buffer.Get(), nullptr, &m_backBufferView);
	if (FAILED(hr)) {
		logFailure("Creation of the back buffer view", hr);
		return false;
	}
	return true;
}

bool Device::_loadCompiler()
{
	if (m_compileFunc != nullptr)
		return true;
	HMODULE module = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (module == nullptr)
		module = LoadLibraryW(L"d3dcompiler_47.dll");
	if (module == nullptr) {
		LOG(LOG_ERROR, "D3D11: d3dcompiler_47.dll is not found\n");
		return false;
	}
	m_compileFunc = reinterpret_cast<void *>(GetProcAddress(module, "D3DCompile"));

	// The time stamp of the module tells one compiler build from another.
	const auto * dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(module);
	const auto * nt = reinterpret_cast<const IMAGE_NT_HEADERS *>(reinterpret_cast<const u8 *>(module) + dos->e_lfanew);
	m_compilerVersion = nt->FileHeader.TimeDateStamp;
	return m_compileFunc != nullptr;
}

bool Device::create(HWND _hWnd, u32 _width, u32 _height, bool _vsync, bool _dedicatedWindow)
{
	destroy();
	m_hWnd = _hWnd;
	m_width = std::max(_width, 1u);
	m_height = std::max(_height, 1u);
	m_vsync = _vsync;
	m_dedicatedWindow = _dedicatedWindow;
	m_lost = false;

	ComPtr<IDXGIFactory2> factory;
	const HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
	if (FAILED(hr)) {
		logFailure("CreateDXGIFactory1", hr);
		return false;
	}

	if (_loadCompiler() && _createDevice(factory.Get()) && _createSwapChain(factory.Get(), _hWnd) && _createBackBufferView())
		return true;

	destroy();
	return false;
}

void Device::destroy()
{
	if (m_context) {
		m_context->ClearState();
		m_context->Flush();
	}
	m_backBufferView.Reset();
	m_swapChain.Reset();
	if (m_context)
		m_context->Flush();
	logDebugMessages();
	m_infoQueue.Reset();
	m_context.Reset();
	m_device.Reset();
}

bool Device::resize(u32 _width, u32 _height)
{
	_width = std::max(_width, 1u);
	_height = std::max(_height, 1u);
	if (!m_swapChain)
		return false;
	if (_width == m_width && _height == m_height)
		return true;

	m_context->OMSetRenderTargets(0, nullptr, nullptr);
	m_backBufferView.Reset();
	m_context->Flush();
	const HRESULT hr = m_swapChain->ResizeBuffers(0, _width, _height, DXGI_FORMAT_UNKNOWN, m_swapChainFlags);
	if (FAILED(hr)) {
		logFailure("ResizeBuffers", hr);
		return false;
	}
	m_width = _width;
	m_height = _height;
	return _createBackBufferView();
}

bool Device::present()
{
	if (!m_swapChain || m_lost)
		return false;
	const UINT flags = (!m_vsync && m_tearing) ? DXGI_PRESENT_ALLOW_TEARING : 0;
	const HRESULT hr = m_swapChain->Present(m_vsync ? 1 : 0, flags);
	logDebugMessages();
	if (m_infoQueue && m_blits > m_maxBlits) {
		m_maxBlits = m_blits;
		LOG(LOG_WARNING, "D3D11 debug: %u blits per frame\n", m_blits);
	}
	m_blits = 0;
	if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
		logFailure("Present", m_device->GetDeviceRemovedReason());
		m_lost = true;
		return false;
	}
	return true;
}

bool Device::readPresented(u32 _x, u32 _y, u32 _width, u32 _height, u8 * _dst)
{
	if (!m_swapChain)
		return false;
	ComPtr<ID3D11Texture2D> buffer;
	HRESULT hr = m_swapChain->GetBuffer(1, IID_PPV_ARGS(&buffer));
	if (FAILED(hr)) {
		logFailure("GetBuffer", hr);
		return false;
	}

	D3D11_TEXTURE2D_DESC desc;
	buffer->GetDesc(&desc);
	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = 0;
	desc.MiscFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	hr = m_device->CreateTexture2D(&desc, nullptr, &staging);
	if (FAILED(hr)) {
		logFailure("Creation of the screenshot texture", hr);
		return false;
	}
	m_context->CopyResource(staging.Get(), buffer.Get());

	D3D11_MAPPED_SUBRESOURCE mapped;
	hr = m_context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
	if (FAILED(hr)) {
		logFailure("Map of the screenshot texture", hr);
		return false;
	}
	for (u32 row = 0; row < _height; ++row) {
		u8 * dst = _dst + size_t(row) * _width * 4;
		memset(dst, 0, size_t(_width) * 4);
		const u32 fromBottom = _y + row;
		if (fromBottom >= m_height || _x >= m_width)
			continue;
		const u8 * src = static_cast<const u8 *>(mapped.pData) + size_t(m_height - 1 - fromBottom) * mapped.RowPitch;
		memcpy(dst, src + size_t(_x) * 4, size_t(std::min(_width, m_width - _x)) * 4);
	}
	m_context->Unmap(staging.Get(), 0);
	return true;
}

void Device::logDebugMessages()
{
	if (!m_infoQueue)
		return;
	static u32 logged = 0;
	const UINT64 count = m_infoQueue->GetNumStoredMessages();
	for (UINT64 i = 0; i < count && logged < 1000; ++i, ++logged) {
		SIZE_T size = 0;
		m_infoQueue->GetMessage(i, nullptr, &size);
		std::vector<char> data(size);
		D3D11_MESSAGE * message = reinterpret_cast<D3D11_MESSAGE *>(data.data());
		if (SUCCEEDED(m_infoQueue->GetMessage(i, message, &size)))
			LOG(LOG_WARNING, "D3D11 debug: %s\n", message->pDescription);
	}
	m_infoQueue->ClearStoredMessages();
}

ComPtr<ID3DBlob> Device::compile(const std::string & _source, const char * _target) const
{
	ComPtr<ID3DBlob> code, errors;
	if (m_compileFunc == nullptr)
		return code;
	const pD3DCompile func = reinterpret_cast<pD3DCompile>(m_compileFunc);
	const HRESULT hr = func(_source.data(), _source.size(), nullptr, nullptr, nullptr, "main", _target,
		D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
	if (FAILED(hr)) {
		LOG(LOG_ERROR, "D3D11: shader compilation error:\n%s\n",
			errors ? static_cast<const char *>(errors->GetBufferPointer()) : "unknown");
		// LOG has a limited line length, so write the source line by line.
		size_t begin = 0;
		for (int line = 1; begin < _source.size(); ++line) {
			size_t end = _source.find('\n', begin);
			if (end == std::string::npos)
				end = _source.size();
			LOG(LOG_ERROR, "%4d %s\n", line, _source.substr(begin, end - begin).c_str());
			begin = end + 1;
		}
		code.Reset();
	}
	return code;
}

}
