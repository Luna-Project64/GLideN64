#include <algorithm>
#include <cstring>
#include <Log.h>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "metal_Commands.h"
#include "metal_Device.h"
#include "metal_Resources.h"
#include "metal_StateCache.h"

using namespace graphics;

namespace metal {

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

u32 texelSize(MTL::PixelFormat _format)
{
	switch (_format) {
	case MTL::PixelFormatR8Unorm: return 1;
	case MTL::PixelFormatRG8Unorm:
	case MTL::PixelFormatA1BGR5Unorm:
	case MTL::PixelFormatABGR4Unorm:
	case MTL::PixelFormatB5G6R5Unorm: return 2;
	case MTL::PixelFormatRG32Float: return 8;
	case MTL::PixelFormatRGBA32Float: return 16;
	default: return 4;
	}
}

void Resources::init()
{
	m_unpackAlignment = 4;
}

void Resources::destroy()
{
	commands().endPass();
	// Its sampler is in the cache.
	m_default = Texture();
	m_textures.clear();
	m_freeTextures.clear();
	m_framebuffers.clear();
	m_freeFramebuffers.clear();
	m_samplers.clear();
	m_emptyTextures.clear();
	m_convertBuffer = std::vector<u8>();
	// The window texture belongs to the window, which makes it before the context is created.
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
	// The pass keeps addresses of its textures.
	if (commands().isInPass(*pTexture))
		commands().endPass();
	state().textureDeleted(handle);
	for (auto & fbo : m_framebuffers) {
		if (!fbo)
			continue;
		if (fbo->color == handle)
			fbo->color = 0;
		if (fbo->depth == handle)
			fbo->depth = 0;
		for (u32 & image : fbo->images) {
			if (image == handle)
				image = 0;
		}
	}
	m_textures[handle - 1].reset();
	m_freeTextures.push_back(handle - 1);
}

MTL::PixelFormat Resources::_uploadFormat(u32 _format, u32 _dataType) const
{
	// Packed formats have the same layout as in OpenGL.
	switch (_dataType) {
	case GL_UNSIGNED_SHORT_5_5_5_1: return MTL::PixelFormatA1BGR5Unorm;
	case GL_UNSIGNED_SHORT_4_4_4_4: return MTL::PixelFormatABGR4Unorm;
	case GL_UNSIGNED_SHORT_5_6_5: return MTL::PixelFormatB5G6R5Unorm;
	case GL_UNSIGNED_INT: return MTL::PixelFormatR32Uint;
	case GL_FLOAT:
		switch (_format) {
		case GL_RGBA: return MTL::PixelFormatRGBA32Float;
		case GL_RG: return MTL::PixelFormatRG32Float;
		default: return MTL::PixelFormatR32Float;
		}
	case GL_UNSIGNED_BYTE:
		switch (_format) {
		case GL_RGBA:
		case GL_RGB: return MTL::PixelFormatRGBA8Unorm;
		case GL_RG: return MTL::PixelFormatRG8Unorm;
		default: return MTL::PixelFormatR8Unorm;
		}
	}
	LOG(LOG_ERROR, "Metal: unknown texture format 0x%04X, data type 0x%04X\n", _format, _dataType);
	return MTL::PixelFormatInvalid;
}

bool Resources::createTextureObject(Texture & _texture, bool _renderTarget)
{
	if (commands().isInPass(_texture))
		commands().endPass();
	_texture.tex.reset();
	_texture.lastUse = 0;
	_texture.clearPending = false;
	_texture.renderTarget = _renderTarget;
	if (!device().isCreated())
		return false;

	AutoreleaseScope scope;
	const bool depth = _texture.kind == TextureKind::Depth;
	const auto desc = own(MTL::TextureDescriptor::alloc()->init());
	desc->setTextureType(_texture.samples > 1 ? MTL::TextureType2DMultisample : MTL::TextureType2D);
	desc->setPixelFormat(_texture.format);
	desc->setWidth(std::max(_texture.width, 1u));
	desc->setHeight(std::max(_texture.height, 1u));
	desc->setMipmapLevelCount(_texture.levels);
	desc->setSampleCount(_texture.samples);
	desc->setStorageMode(_renderTarget ? MTL::StorageModePrivate : MTL::StorageModeShared);
	desc->setUsage(_renderTarget ? MTL::TextureUsageShaderRead | MTL::TextureUsageRenderTarget : MTL::TextureUsageShaderRead);
	_texture.tex = own(device().dev()->newTexture(desc.get()));
	if (!_texture.tex) {
		LOG(LOG_ERROR, "Metal: can't create texture %ux%u, format %u\n",
			_texture.width, _texture.height, static_cast<unsigned>(_texture.format));
		return false;
	}
	// A new texture has garbage in it.
	if (_renderTarget) {
		const f32 value = depth ? 1.0f : 0.0f;
		const f32 color[4] = { value, value, value, value };
		commands().clear(_texture, color);
	}
	return true;
}

void Resources::_upload(Texture & _texture, u32 _level, u32 _x, u32 _y, u32 _width, u32 _height,
	u32 _format, u32 _dataType, const void * _data)
{
	if (_texture.samples > 1 || _texture.kind == TextureKind::Depth)
		return;
	if (_uploadFormat(_format, _dataType) != _texture.format) {
		LOG(LOG_ERROR, "Metal: can't write data of format 0x%04X, type 0x%04X to texture of format %u\n",
			_format, _dataType, static_cast<unsigned>(_texture.format));
		return;
	}
	const u32 levelWidth = std::max(_texture.width >> _level, 1u);
	const u32 levelHeight = std::max(_texture.height >> _level, 1u);
	if (_width == 0 || _height == 0 || _x >= levelWidth || _y >= levelHeight)
		return;
	const u32 width = std::min(_width, levelWidth - _x);
	const u32 height = std::min(_height, levelHeight - _y);

	const bool rgb888 = _format == GL_RGB && _dataType == GL_UNSIGNED_BYTE;
	const u32 alignment = static_cast<u32>(m_unpackAlignment);
	u32 pitch = (_width * (rgb888 ? 3 : _texture.bytesPerTexel) + alignment - 1) / alignment * alignment;
	const u8 * data = static_cast<const u8 *>(_data);
	if (rgb888) {
		m_convertBuffer.resize(size_t(width) * height * 4);
		u8 * dst = m_convertBuffer.data();
		for (u32 row = 0; row < height; ++row) {
			const u8 * src = data + size_t(row) * pitch;
			for (u32 i = 0; i < width; ++i, src += 3, dst += 4) {
				memcpy(dst, src, 3);
				dst[3] = 0xFF;
			}
		}
		data = m_convertBuffer.data();
		pitch = width * 4;
	}

	Commands & cmds = commands();
	const bool whole = width == levelWidth && height == levelHeight;
	if (!_texture.renderTarget) {
		// Recorded commands must see the old content, so they keep the old texture.
		if (whole && _texture.levels == 1 && cmds.isInUse(_texture) && !createTextureObject(_texture, false))
			return;
		if (!cmds.isInUse(_texture)) {
			_texture.tex->replaceRegion(MTL::Region(_x, _y, width, height), _level, data, pitch);
			return;
		}
	}

	const u32 rowSize = width * _texture.bytesPerTexel;
	const Commands::Allocation staging = cmds.allocate(rowSize * height, 16);
	if (staging.data == nullptr)
		return;
	for (u32 row = 0; row < height; ++row)
		memcpy(staging.data + size_t(row) * rowSize, data + size_t(row) * pitch, rowSize);
	if (whole && _texture.levels == 1)
		_texture.clearPending = false;
	else
		cmds.flushClear(_texture);
	cmds.blit()->copyFromBuffer(staging.buffer, staging.offset, rowSize, 0, MTL::Size(width, height, 1),
		_texture.tex.get(), 0, _level, MTL::Origin(_x, _y, 0));
	cmds.used(_texture);
}

void Resources::init2DTexture(const Context::InitTextureParams & _params)
{
	Texture * pTexture = texture(u32(_params.handle));
	if (pTexture == nullptr || !device().isCreated())
		return;
	AutoreleaseScope scope;

	if (_params.mipMapLevel != 0) {
		if (_params.data != nullptr && _params.mipMapLevel < pTexture->levels && pTexture->tex)
			_upload(*pTexture, _params.mipMapLevel, 0, 0, _params.width, _params.height,
				u32(_params.format), u32(_params.dataType), _params.data);
		return;
	}

	const u32 format = u32(_params.format);
	const bool depth = format == GL_DEPTH_COMPONENT;
	const MTL::PixelFormat pixelFormat = depth ? MTL::PixelFormatDepth32Float : _uploadFormat(format, u32(_params.dataType));
	if (pixelFormat == MTL::PixelFormatInvalid)
		return;

	pTexture->kind = depth ? TextureKind::Depth : TextureKind::Color;
	pTexture->format = pixelFormat;
	pTexture->bytesPerTexel = texelSize(pixelFormat);
	pTexture->width = std::max(_params.width, 1u);
	pTexture->height = std::max(_params.height, 1u);
	pTexture->samples = _params.msaaLevel > 0 ? device().supportedSamples(_params.msaaLevel) : 1;

	// The core may ask for more levels than the size allows.
	u32 maxLevels = 1;
	while (maxLevels < 32 && ((pTexture->width | pTexture->height) >> maxLevels) != 0)
		++maxLevels;
	pTexture->levels = pTexture->samples > 1 ? 1 : std::min(std::max(_params.mipMapLevels, 1u), maxLevels);
	pTexture->sampler = nullptr;

	// Textures without data are the ones, which the core draws to.
	const bool renderTarget = depth || pTexture->samples > 1 ||
		(_params.data == nullptr && pixelFormat != MTL::PixelFormatR32Uint);
	if (createTextureObject(*pTexture, renderTarget) && _params.data != nullptr)
		_upload(*pTexture, 0, 0, 0, _params.width, _params.height, format, u32(_params.dataType), _params.data);
}

void Resources::update2DTexture(const Context::UpdateTextureDataParams & _params)
{
	Texture * pTexture = texture(u32(_params.handle));
	if (pTexture == nullptr || !pTexture->tex || _params.data == nullptr || _params.mipMapLevel >= pTexture->levels)
		return;
	AutoreleaseScope scope;
	_upload(*pTexture, _params.mipMapLevel, _params.x, _params.y, _params.width, _params.height,
		u32(_params.format), u32(_params.dataType), _params.data);
}

void Resources::initRenderbuffer(const Context::InitRenderbufferParams & _params)
{
	Texture * pTexture = texture(u32(_params.handle));
	if (pTexture == nullptr)
		return;
	pTexture->kind = TextureKind::Depth;
	pTexture->format = MTL::PixelFormatDepth32Float;
	pTexture->bytesPerTexel = texelSize(pTexture->format);
	pTexture->width = std::max(_params.width, 1u);
	pTexture->height = std::max(_params.height, 1u);
	pTexture->samples = 1;
	pTexture->levels = 1;
	createTextureObject(*pTexture, true);
}

void Resources::setWindowSize(u32 _width, u32 _height)
{
	if (m_window.tex && m_window.width == _width && m_window.height == _height)
		return;
	m_window.format = MTL::PixelFormatRGBA8Unorm;
	m_window.bytesPerTexel = texelSize(m_window.format);
	m_window.width = std::max(_width, 1u);
	m_window.height = std::max(_height, 1u);
	createTextureObject(m_window, true);
}

Texture * Resources::colorOf(u32 _framebuffer)
{
	Texture * res = &m_window;
	if (_framebuffer != 0) {
		const Framebuffer * fbo = framebuffer(_framebuffer);
		res = fbo != nullptr ? texture(fbo->color) : nullptr;
	}
	return res != nullptr && res->tex ? res : nullptr;
}

Texture * Resources::depthOf(u32 _framebuffer) const
{
	const Framebuffer * fbo = framebuffer(_framebuffer);
	Texture * res = fbo != nullptr ? texture(fbo->depth) : nullptr;
	return res != nullptr && res->tex ? res : nullptr;
}

MTL::Texture * Resources::emptyTexture(MTL::TextureType _type, MTL::DataType _dataType)
{
	const bool isUint = _dataType == MTL::DataTypeUInt;
	Ptr<MTL::Texture> & cached = m_emptyTextures[u32(_type) * 2 + (isUint ? 1 : 0)];
	if (!cached) {
		Texture texture;
		texture.format = isUint ? MTL::PixelFormatR32Uint : MTL::PixelFormatRGBA8Unorm;
		texture.width = texture.height = 1;
		texture.samples = _type == MTL::TextureType2DMultisample ? 2 : 1;
		if (createTextureObject(texture, !isUint)) {
			if (isUint) {
				const u32 zero = 0;
				texture.tex->replaceRegion(MTL::Region(0, 0, 1, 1), 0, &zero, 4);
			} else
				commands().flushClear(texture);
		}
		cached = texture.tex;
	}
	return cached.get();
}

/*---------------Samplers-------------*/

void Resources::setTextureParameters(const Context::TexParameters & _params)
{
	Texture * pTexture = texture(u32(_params.handle));
	if (pTexture == nullptr)
		return;

	Texture & t = *pTexture;
	const auto set = [&t](u32 & _dst, const Parameter & _src) {
		if (_src.isValid() && _dst != u32(_src)) {
			_dst = u32(_src);
			t.sampler = nullptr;
		}
	};
	set(t.magFilter, _params.magFilter);
	set(t.minFilter, _params.minFilter);
	set(t.wrapS, _params.wrapS);
	set(t.wrapT, _params.wrapT);
	set(t.maxLevel, _params.maxMipmapLevel);
	if (_params.maxAnisotropy.isValid() && t.maxAnisotropy != f32(_params.maxAnisotropy)) {
		t.maxAnisotropy = f32(_params.maxAnisotropy);
		t.sampler = nullptr;
	}
}

static MTL::SamplerAddressMode addressMode(u32 _wrap)
{
	switch (_wrap) {
	case GL_CLAMP_TO_EDGE:
		return MTL::SamplerAddressModeClampToEdge;
	case GL_MIRRORED_REPEAT:
		return MTL::SamplerAddressModeMirrorRepeat;
	}
	return MTL::SamplerAddressModeRepeat;
}

MTL::SamplerState * Resources::sampler(Texture & _texture)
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
	const MTL::SamplerAddressMode wrapS = addressMode(_texture.wrapS);
	const MTL::SamplerAddressMode wrapT = addressMode(_texture.wrapT);

	const u64 key = u64(minLinear) | (u64(magLinear) << 1) | (u64(mipLinear) << 2) |
		(u64(wrapS) << 8) | (u64(wrapT) << 16) | (u64(anisotropy) << 24) | (u64(maxLevel) << 32);
	Ptr<MTL::SamplerState> & cached = m_samplers[key];
	if (!cached) {
		const auto desc = own(MTL::SamplerDescriptor::alloc()->init());
		desc->setMinFilter(minLinear ? MTL::SamplerMinMagFilterLinear : MTL::SamplerMinMagFilterNearest);
		desc->setMagFilter(magLinear ? MTL::SamplerMinMagFilterLinear : MTL::SamplerMinMagFilterNearest);
		desc->setMipFilter(maxLevel == 0 ? MTL::SamplerMipFilterNotMipmapped :
			mipLinear ? MTL::SamplerMipFilterLinear : MTL::SamplerMipFilterNearest);
		desc->setSAddressMode(wrapS);
		desc->setTAddressMode(wrapT);
		desc->setMaxAnisotropy(anisotropy);
		desc->setLodMaxClamp(static_cast<f32>(maxLevel));
		cached = own(device().dev()->newSamplerState(desc.get()));
	}
	_texture.sampler = cached.get();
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
