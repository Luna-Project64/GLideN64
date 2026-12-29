#include <assert.h>
#include <Log.h>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "d3d11_Blit.h"
#include "d3d11_Resources.h"
#include "d3d11_StateCache.h"

using namespace graphics;

namespace d3d11 {

Resources & resources()
{
	static Resources * instance = new Resources;
	return *instance;
}

Texture::Texture()
	: minFilter(GL_NEAREST_MIPMAP_LINEAR)
	, magFilter(GL_LINEAR)
	, wrapS(GL_REPEAT)
	, wrapT(GL_REPEAT)
{
}

void Resources::init()
{
	const auto isSupported = [](DXGI_FORMAT _format) {
		UINT support = 0;
		return SUCCEEDED(device().dev()->CheckFormatSupport(_format, &support)) &&
			(support & D3D11_FORMAT_SUPPORT_SHADER_SAMPLE) != 0;
	};
	m_unpackAlignment = 4;
	if (!device().isCreated())
		return;
	m_has5551 = isSupported(DXGI_FORMAT_B5G5R5A1_UNORM);
	m_has4444 = isSupported(DXGI_FORMAT_B4G4R4A4_UNORM);
	m_has565 = isSupported(DXGI_FORMAT_B5G6R5_UNORM);
}

void Resources::destroy()
{
	m_textures.clear();
	m_freeTextures.clear();
	m_framebuffers.clear();
	m_freeFramebuffers.clear();
	m_samplers.clear();
	m_convertBuffer = std::vector<u8>();
}

/*---------------Textures-------------*/

ObjectHandle Resources::createTexture()
{
	u32 index;
	if (m_freeTextures.empty()) {
		index = static_cast<u32>(m_textures.size());
		m_textures.emplace_back();
	} else {
		index = m_freeTextures.back();
		m_freeTextures.pop_back();
	}
	m_textures[index].reset(new Texture);
	return ObjectHandle(index + 1);
}

void Resources::deleteTexture(ObjectHandle _name)
{
	const u32 handle = u32(_name);
	Texture * pTexture = texture(handle);
	if (pTexture == nullptr)
		return;
	_releaseDepth(*pTexture);
	state().textureDeleted(handle);
	for (auto & fbo : m_framebuffers) {
		if (!fbo)
			continue;
		if (fbo->color == handle)
			fbo->color = 0;
		if (fbo->depth == handle)
			fbo->depth = 0;
	}
	m_textures[handle - 1].reset();
	m_freeTextures.push_back(handle - 1);
}

Resources::UploadFormat Resources::_uploadFormat(u32 _format, u32 _internalFormat, u32 _dataType) const
{
	using convert::Texels;
	switch (_dataType) {
	case GL_UNSIGNED_SHORT_5_5_5_1:
		if (m_has5551)
			return { DXGI_FORMAT_B5G5R5A1_UNORM, Texels::Rgba5551ToBgra5551 };
		return { DXGI_FORMAT_R8G8B8A8_UNORM, Texels::Rgba5551ToRgba8888 };
	case GL_UNSIGNED_SHORT_4_4_4_4:
		if (m_has4444)
			return { DXGI_FORMAT_B4G4R4A4_UNORM, Texels::Rgba4444ToBgra4444 };
		return { DXGI_FORMAT_R8G8B8A8_UNORM, Texels::Rgba4444ToRgba8888 };
	case GL_UNSIGNED_SHORT_5_6_5:
		if (m_has565)
			return { DXGI_FORMAT_B5G6R5_UNORM, Texels::Copy2 };
		return { DXGI_FORMAT_R8G8B8A8_UNORM, Texels::Rgb565ToRgba8888 };
	case GL_UNSIGNED_INT:
		return { DXGI_FORMAT_R32_UINT, Texels::Copy4 };
	case GL_FLOAT:
		switch (_format) {
		case GL_RGBA:
			return { DXGI_FORMAT_R32G32B32A32_FLOAT, Texels::Copy16 };
		case GL_RG:
			return { DXGI_FORMAT_R32G32_FLOAT, Texels::Copy8 };
		default:
			return { DXGI_FORMAT_R32_FLOAT, Texels::Copy4 };
		}
	case GL_UNSIGNED_BYTE:
		switch (_format) {
		case GL_RGBA:
			return { DXGI_FORMAT_R8G8B8A8_UNORM, Texels::Copy4 };
		case GL_RGB:
			return { DXGI_FORMAT_R8G8B8A8_UNORM, Texels::Rgb888ToRgba8888 };
		case GL_RG:
			return { DXGI_FORMAT_R8G8_UNORM, Texels::Copy2 };
		default:
			return { DXGI_FORMAT_R8_UNORM, Texels::Copy1 };
		}
	}
	LOG(LOG_ERROR, "D3D11: unknown texture format 0x%04X, internal format 0x%04X, data type 0x%04X\n",
		_format, _internalFormat, _dataType);
	return { DXGI_FORMAT_UNKNOWN, Texels::Copy4 };
}

Resources::UploadFormat Resources::_uploadFormatFor(const Texture & _texture, u32 _format, u32 _dataType) const
{
	using convert::Texels;
	UploadFormat res = _uploadFormat(_format, 0, _dataType);
	if (res.format == _texture.format)
		return res;
	if (_texture.format == DXGI_FORMAT_R8G8B8A8_UNORM) {
		// Data has to be converted to the format, with which the texture was created.
		res.format = _texture.format;
		switch (_dataType) {
		case GL_UNSIGNED_SHORT_5_5_5_1: res.texels = Texels::Rgba5551ToRgba8888; return res;
		case GL_UNSIGNED_SHORT_4_4_4_4: res.texels = Texels::Rgba4444ToRgba8888; return res;
		case GL_UNSIGNED_SHORT_5_6_5: res.texels = Texels::Rgb565ToRgba8888; return res;
		}
	}
	LOG(LOG_ERROR, "D3D11: can't write data of format 0x%04X, type 0x%04X to texture of DXGI format %u\n",
		_format, _dataType, static_cast<unsigned>(_texture.format));
	res.format = DXGI_FORMAT_UNKNOWN;
	return res;
}

const u8 * Resources::_convert(convert::Texels _texels, const void * _data, u32 _width, u32 _height, u32 & _pitch)
{
	const u32 alignment = static_cast<u32>(m_unpackAlignment);
	const u32 srcPitch = (_width * convert::sourceBytes(_texels) + alignment - 1) / alignment * alignment;
	const u8 * src = static_cast<const u8 *>(_data);
	if (convert::isPlainCopy(_texels)) {
		_pitch = srcPitch;
		return src;
	}

	_pitch = _width * convert::resultBytes(_texels);
	const size_t size = size_t(_pitch) * _height;
	if (m_convertBuffer.size() < size)
		m_convertBuffer.resize(size);
	for (u32 row = 0; row < _height; ++row)
		convert::convertRow(_texels, src + size_t(row) * srcPitch, m_convertBuffer.data() + size_t(row) * _pitch, _width);
	return m_convertBuffer.data();
}

u32 Resources::supportedSamples(u32 _requested) const
{
	for (u32 samples = std::min(_requested, 32u); samples > 1; --samples) {
		UINT color = 0, depth = 0;
		device().dev()->CheckMultisampleQualityLevels(DXGI_FORMAT_R8G8B8A8_UNORM, samples, &color);
		device().dev()->CheckMultisampleQualityLevels(DXGI_FORMAT_D24_UNORM_S8_UINT, samples, &depth);
		if (color != 0 && depth != 0)
			return samples;
	}
	return 1;
}

bool Resources::createTextureObject(Texture & _texture, bool _renderTarget, const D3D11_SUBRESOURCE_DATA * _data)
{
	ID3D11Device * dev = device().dev();

	_texture.tex.Reset();
	_texture.srv.Reset();
	_texture.rtv.Reset();
	_texture.dsv.Reset();
	_texture.dsvReadOnly.Reset();
	_texture.uav.Reset();
	if (dev == nullptr)
		return false;

	const bool depth = _texture.kind == TextureKind::Depth;
	const bool multisample = _texture.samples > 1;
	const bool needUav = _renderTarget && _texture.format == DXGI_FORMAT_R32_FLOAT &&
		device().supportsRasterizerOrderedViews();

	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = std::max(_texture.width, 1u);
	desc.Height = std::max(_texture.height, 1u);
	desc.MipLevels = _texture.levels;
	desc.ArraySize = 1;
	desc.Format = _texture.format;
	desc.SampleDesc.Count = _texture.samples;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	if (depth)
		desc.BindFlags |= D3D11_BIND_DEPTH_STENCIL;
	else if (_renderTarget)
		desc.BindFlags |= D3D11_BIND_RENDER_TARGET;
	if (needUav)
		desc.BindFlags |= D3D11_BIND_UNORDERED_ACCESS;

	HRESULT hr = dev->CreateTexture2D(&desc, _data, &_texture.tex);
	if (FAILED(hr)) {
		LOG(LOG_ERROR, "D3D11: can't create texture %ux%u, format %u, error 0x%08X\n",
			desc.Width, desc.Height, static_cast<unsigned>(desc.Format), static_cast<unsigned>(hr));
		return false;
	}

	D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc = {};
	srvDesc.Format = depth ? DXGI_FORMAT_R24_UNORM_X8_TYPELESS : _texture.format;
	if (multisample) {
		srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
	} else {
		srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		srvDesc.Texture2D.MipLevels = _texture.levels;
	}
	hr = dev->CreateShaderResourceView(_texture.tex.Get(), &srvDesc, &_texture.srv);
	if (FAILED(hr))
		logFailure("CreateShaderResourceView", hr);

	if (depth) {
		D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc = {};
		dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		dsvDesc.ViewDimension = multisample ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
		hr = dev->CreateDepthStencilView(_texture.tex.Get(), &dsvDesc, &_texture.dsv);
		if (FAILED(hr))
			logFailure("CreateDepthStencilView", hr);
		if (device().featureLevel() >= D3D_FEATURE_LEVEL_11_0) {
			dsvDesc.Flags = D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL;
			dev->CreateDepthStencilView(_texture.tex.Get(), &dsvDesc, &_texture.dsvReadOnly);
		}
		if (_texture.dsv)
			device().ctx()->ClearDepthStencilView(_texture.dsv.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
	} else if (_renderTarget) {
		hr = dev->CreateRenderTargetView(_texture.tex.Get(), nullptr, &_texture.rtv);
		if (FAILED(hr))
			logFailure("CreateRenderTargetView", hr);
		else {
			const f32 zero[4] = {};
			device().ctx()->ClearRenderTargetView(_texture.rtv.Get(), zero);
		}
	}

	if (needUav) {
		hr = dev->CreateUnorderedAccessView(_texture.tex.Get(), nullptr, &_texture.uav);
		if (FAILED(hr))
			logFailure("CreateUnorderedAccessView", hr);
	}
	return true;
}

Texture * Resources::depthFor(const Framebuffer & _framebuffer)
{
	Texture * depth = texture(_framebuffer.depth);
	Texture * color = texture(_framebuffer.color);
	if (depth == nullptr || color == nullptr || !color->tex)
		return depth;
	if (depth->width == color->width && depth->height == color->height && depth->samples == color->samples)
		return depth;

	// It always fits the color texture: init2DTexture() releases the old one.
	std::unique_ptr<Texture> & own = color->ownDepth;
	if (!own) {
		own.reset(new Texture);
		own->kind = TextureKind::Depth;
		own->format = depth->format;
		own->bytesPerTexel = depth->bytesPerTexel;
		own->width = color->width;
		own->height = color->height;
		own->samples = color->samples;
		if (!createTextureObject(*own, true, nullptr))
			own.reset();
	}
	return own.get();
}

Texture * Resources::syncDepth(const Framebuffer & _framebuffer, bool _overwrite)
{
	Texture * depth = depthFor(_framebuffer);
	Texture * shared = texture(_framebuffer.depth);
	if (depth == nullptr || !depth->dsv || !shared->dsv)
		return depth;

	if (depth == shared) {
		if (_overwrite)
			shared->newestDepth = nullptr;
		else
			flushDepth(*shared);
		return depth;
	}

	if (depth->sharedDepth != shared) {
		if (depth->sharedDepth != nullptr && depth->sharedDepth->newestDepth == depth)
			flushDepth(*depth->sharedDepth);
		depth->sharedDepth = shared;
		// The shared buffer may be smaller, then the rest must not hide anything.
		device().ctx()->ClearDepthStencilView(depth->dsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
	} else if (depth->sharedWrites == shared->writes) {
		return depth;
	}

	// The clear covers only a part of the shared buffer, so keep what others drew there.
	flushDepth(*shared);
	if (!_overwrite)
		blitter().copyDepth(*shared, *depth);
	depth->sharedWrites = shared->writes;
	return depth;
}

void Resources::flushDepth(Texture & _shared)
{
	Texture * newest = _shared.newestDepth;
	if (newest == nullptr)
		return;
	_shared.newestDepth = nullptr;
	blitter().copyDepth(*newest, _shared);
}

void Resources::depthWritten(Texture & _depth)
{
	++_depth.writes;
	if (Texture * shared = _depth.sharedDepth) {
		++shared->writes;
		_depth.sharedWrites = shared->writes;
		shared->newestDepth = &_depth;
	}
}

void Resources::_releaseDepth(Texture & _texture)
{
	if (_texture.ownDepth) {
		Texture * shared = _texture.ownDepth->sharedDepth;
		if (shared != nullptr && shared->newestDepth == _texture.ownDepth.get())
			flushDepth(*shared);
		_texture.ownDepth.reset();
	}
	if (_texture.kind == TextureKind::Depth) {
		for (auto & other : m_textures) {
			if (other && other->ownDepth && other->ownDepth->sharedDepth == &_texture)
				other->ownDepth->sharedDepth = nullptr;
		}
		_texture.newestDepth = nullptr;
	}
}

void Resources::init2DTexture(const Context::InitTextureParams & _params)
{
	Texture * pTexture = texture(u32(_params.handle));
	if (pTexture == nullptr || !device().isCreated())
		return;

	if (_params.mipMapLevel != 0) {
		if (_params.data == nullptr || _params.mipMapLevel >= pTexture->levels || !pTexture->tex)
			return;
		const UploadFormat upload = _uploadFormatFor(*pTexture, u32(_params.format), u32(_params.dataType));
		if (upload.format == DXGI_FORMAT_UNKNOWN)
			return;
		u32 pitch = 0;
		const u8 * data = _convert(upload.texels, _params.data, _params.width, _params.height, pitch);
		D3D11_BOX box = {};
		box.right = std::min(_params.width, std::max(pTexture->width >> _params.mipMapLevel, 1u));
		box.bottom = std::min(_params.height, std::max(pTexture->height >> _params.mipMapLevel, 1u));
		box.back = 1;
		device().ctx()->UpdateSubresource(pTexture->tex.Get(), _params.mipMapLevel, &box, data, pitch, 0);
		return;
	}

	_releaseDepth(*pTexture);
	const u32 format = u32(_params.format);
	UploadFormat upload = { DXGI_FORMAT_R24G8_TYPELESS, convert::Texels::Copy4 };
	pTexture->kind = format == GL_DEPTH_COMPONENT ? TextureKind::Depth : TextureKind::Color;
	if (pTexture->kind == TextureKind::Color)
		upload = _uploadFormat(format, u32(_params.internalFormat), u32(_params.dataType));
	if (upload.format == DXGI_FORMAT_UNKNOWN)
		return;

	pTexture->format = upload.format;
	pTexture->bytesPerTexel = convert::resultBytes(upload.texels);
	pTexture->width = std::max(_params.width, 1u);
	pTexture->height = std::max(_params.height, 1u);
	pTexture->samples = _params.msaaLevel > 0 ? supportedSamples(_params.msaaLevel) : 1;

	// The core may ask for more levels than the size allows.
	u32 maxLevels = 1;
	while (maxLevels < 32 && ((pTexture->width | pTexture->height) >> maxLevels) != 0)
		++maxLevels;
	pTexture->levels = pTexture->samples > 1 ? 1 : std::min(std::max(_params.mipMapLevels, 1u), maxLevels);

	state().textureChanged(u32(_params.handle));

	const bool hasData = _params.data != nullptr && pTexture->kind == TextureKind::Color && pTexture->samples == 1;
	// Textures without data are the ones, which the core draws to.
	const bool renderTarget = _params.data == nullptr && upload.format != DXGI_FORMAT_R32_UINT;
	u32 pitch = 0;
	const u8 * data = hasData ? _convert(upload.texels, _params.data, _params.width, _params.height, pitch) : nullptr;
	if (hasData && pTexture->levels == 1) {
		D3D11_SUBRESOURCE_DATA init = {};
		init.pSysMem = data;
		init.SysMemPitch = pitch;
		createTextureObject(*pTexture, renderTarget, &init);
		return;
	}
	if (createTextureObject(*pTexture, renderTarget, nullptr) && hasData)
		device().ctx()->UpdateSubresource(pTexture->tex.Get(), 0, nullptr, data, pitch, 0);
}

void Resources::update2DTexture(const Context::UpdateTextureDataParams & _params)
{
	Texture * pTexture = texture(u32(_params.handle));
	if (pTexture == nullptr || !pTexture->tex || _params.data == nullptr || _params.mipMapLevel >= pTexture->levels)
		return;
	const u32 levelWidth = std::max(pTexture->width >> _params.mipMapLevel, 1u);
	const u32 levelHeight = std::max(pTexture->height >> _params.mipMapLevel, 1u);
	if (_params.width == 0 || _params.height == 0 || _params.x >= levelWidth || _params.y >= levelHeight)
		return;
	const UploadFormat upload = _uploadFormatFor(*pTexture, u32(_params.format), u32(_params.dataType));
	if (upload.format == DXGI_FORMAT_UNKNOWN)
		return;

	u32 pitch = 0;
	const u8 * data = _convert(upload.texels, _params.data, _params.width, _params.height, pitch);
	D3D11_BOX box;
	box.left = _params.x;
	box.top = _params.y;
	box.front = 0;
	box.right = std::min(_params.x + _params.width, levelWidth);
	box.bottom = std::min(_params.y + _params.height, levelHeight);
	box.back = 1;
	device().ctx()->UpdateSubresource(pTexture->tex.Get(), _params.mipMapLevel, &box, data, pitch, 0);
}

void Resources::initRenderbuffer(const Context::InitRenderbufferParams & _params)
{
	Texture * pTexture = texture(u32(_params.handle));
	if (pTexture == nullptr)
		return;
	_releaseDepth(*pTexture);
	pTexture->kind = TextureKind::Depth;
	pTexture->format = DXGI_FORMAT_R24G8_TYPELESS;
	pTexture->bytesPerTexel = 4;
	pTexture->width = std::max(_params.width, 1u);
	pTexture->height = std::max(_params.height, 1u);
	pTexture->samples = 1;
	pTexture->levels = 1;
	state().textureChanged(u32(_params.handle));
	createTextureObject(*pTexture, true, nullptr);
}

/*---------------Samplers-------------*/

void Resources::setTextureParameters(const Context::TexParameters & _params)
{
	Texture * pTexture = texture(u32(_params.handle));
	if (pTexture == nullptr)
		return;

	Texture & t = *pTexture;
	bool changed = false;
	const auto set = [&changed](u32 & _dst, const Parameter & _src) {
		if (_src.isValid() && _dst != u32(_src)) {
			_dst = u32(_src);
			changed = true;
		}
	};
	set(t.magFilter, _params.magFilter);
	set(t.minFilter, _params.minFilter);
	set(t.wrapS, _params.wrapS);
	set(t.wrapT, _params.wrapT);
	set(t.maxLevel, _params.maxMipmapLevel);
	if (_params.maxAnisotropy.isValid() && t.maxAnisotropy != f32(_params.maxAnisotropy)) {
		t.maxAnisotropy = f32(_params.maxAnisotropy);
		changed = true;
	}
	if (changed) {
		t.sampler = nullptr;
		state().samplerChanged(u32(_params.handle));
	}
}

static D3D11_TEXTURE_ADDRESS_MODE addressMode(u32 _wrap)
{
	switch (_wrap) {
	case GL_CLAMP_TO_EDGE:
		return D3D11_TEXTURE_ADDRESS_CLAMP;
	case GL_MIRRORED_REPEAT:
		return D3D11_TEXTURE_ADDRESS_MIRROR;
	}
	return D3D11_TEXTURE_ADDRESS_WRAP;
}

ID3D11SamplerState * Resources::sampler(Texture & _texture)
{
	if (_texture.sampler != nullptr)
		return _texture.sampler;

	const bool useMips = _texture.minFilter != GL_NEAREST && _texture.minFilter != GL_LINEAR;
	const bool minLinear = _texture.minFilter == GL_LINEAR ||
		_texture.minFilter == GL_LINEAR_MIPMAP_NEAREST || _texture.minFilter == GL_LINEAR_MIPMAP_LINEAR;
	const bool mipLinear = _texture.minFilter == GL_NEAREST_MIPMAP_LINEAR || _texture.minFilter == GL_LINEAR_MIPMAP_LINEAR;
	const bool magLinear = _texture.magFilter == GL_LINEAR;
	const u32 maxLevel = useMips ? std::min(_texture.maxLevel, _texture.levels - 1) : 0;
	const u32 anisotropy = std::min(static_cast<u32>(std::max(_texture.maxAnisotropy, 1.0f)), 16u);
	const bool anisotropic = anisotropy > 1 && minLinear && magLinear && maxLevel == 0;

	D3D11_SAMPLER_DESC desc = {};
	if (anisotropic)
		desc.Filter = D3D11_FILTER_ANISOTROPIC;
	else
		desc.Filter = D3D11_ENCODE_BASIC_FILTER(
			minLinear ? D3D11_FILTER_TYPE_LINEAR : D3D11_FILTER_TYPE_POINT,
			magLinear ? D3D11_FILTER_TYPE_LINEAR : D3D11_FILTER_TYPE_POINT,
			mipLinear ? D3D11_FILTER_TYPE_LINEAR : D3D11_FILTER_TYPE_POINT,
			D3D11_FILTER_REDUCTION_TYPE_STANDARD);
	desc.AddressU = addressMode(_texture.wrapS);
	desc.AddressV = addressMode(_texture.wrapT);
	desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	desc.MaxAnisotropy = anisotropic ? anisotropy : 1;
	desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
	desc.MaxLOD = static_cast<f32>(maxLevel);

	const u64 key = u64(desc.Filter) | (u64(desc.AddressU) << 16) | (u64(desc.AddressV) << 20) |
		(u64(desc.MaxAnisotropy) << 24) | (u64(maxLevel) << 32);
	ComPtr<ID3D11SamplerState> & cached = m_samplers[key];
	if (!cached) {
		const HRESULT hr = device().dev()->CreateSamplerState(&desc, &cached);
		if (FAILED(hr))
			logFailure("CreateSamplerState", hr);
	}
	_texture.sampler = cached.Get();
	return _texture.sampler;
}

/*---------------Framebuffers-------------*/

ObjectHandle Resources::createFramebuffer()
{
	u32 index;
	if (m_freeFramebuffers.empty()) {
		index = static_cast<u32>(m_framebuffers.size());
		m_framebuffers.emplace_back();
	} else {
		index = m_freeFramebuffers.back();
		m_freeFramebuffers.pop_back();
	}
	m_framebuffers[index].reset(new Framebuffer);
	return ObjectHandle(index | framebufferHandleBit);
}

void Resources::deleteFramebuffer(ObjectHandle _name)
{
	const u32 handle = u32(_name);
	if (framebuffer(handle) == nullptr)
		return;
	state().framebufferDeleted(handle);
	const u32 index = handle & ~framebufferHandleBit;
	m_framebuffers[index].reset();
	m_freeFramebuffers.push_back(index);
}

}
