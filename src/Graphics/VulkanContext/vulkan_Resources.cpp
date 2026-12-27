#include <algorithm>
#include <Log.h>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "vulkan_Resources.h"
#include "vulkan_StateCache.h"

using namespace graphics;

namespace vulkan {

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
	const VkFormatFeatureFlags2 features = VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT |
		VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_FILTER_LINEAR_BIT | VK_FORMAT_FEATURE_2_TRANSFER_DST_BIT;
	m_has5551 = device().isFormatSupported(VK_FORMAT_R5G5B5A1_UNORM_PACK16, features);
	m_has4444 = device().isFormatSupported(VK_FORMAT_R4G4B4A4_UNORM_PACK16, features);
	m_has565 = device().isFormatSupported(VK_FORMAT_R5G6B5_UNORM_PACK16, features);
	m_unpackAlignment = 4;
}

void Resources::destroy()
{
	commands().endPass();
	m_textures.clear();
	m_freeTextures.clear();
	m_framebuffers.clear();
	m_freeFramebuffers.clear();
	m_samplers.clear();
	for (auto & dummy : m_dummies)
		dummy.reset();
	m_window.reset();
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
	const Texture * pTexture = texture(handle);
	if (pTexture == nullptr)
		return;
	commands().textureReleased(*pTexture);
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
			return { VK_FORMAT_R5G5B5A1_UNORM_PACK16, Texels::Copy2 };
		return { VK_FORMAT_R8G8B8A8_UNORM, Texels::Rgba5551ToRgba8888 };
	case GL_UNSIGNED_SHORT_4_4_4_4:
		if (m_has4444)
			return { VK_FORMAT_R4G4B4A4_UNORM_PACK16, Texels::Copy2 };
		return { VK_FORMAT_R8G8B8A8_UNORM, Texels::Rgba4444ToRgba8888 };
	case GL_UNSIGNED_SHORT_5_6_5:
		if (m_has565)
			return { VK_FORMAT_R5G6B5_UNORM_PACK16, Texels::Copy2 };
		return { VK_FORMAT_R8G8B8A8_UNORM, Texels::Rgb565ToRgba8888 };
	case GL_UNSIGNED_INT:
		return { VK_FORMAT_R32_UINT, Texels::Copy4 };
	case GL_FLOAT:
		switch (_format) {
		case GL_RGBA:
			return { VK_FORMAT_R32G32B32A32_SFLOAT, Texels::Copy16 };
		case GL_RG:
			return { VK_FORMAT_R32G32_SFLOAT, Texels::Copy8 };
		default:
			return { VK_FORMAT_R32_SFLOAT, Texels::Copy4 };
		}
	case GL_UNSIGNED_BYTE:
		switch (_format) {
		case GL_RGBA:
			return { VK_FORMAT_R8G8B8A8_UNORM, Texels::Copy4 };
		case GL_RGB:
			return { VK_FORMAT_R8G8B8A8_UNORM, Texels::Rgb888ToRgba8888 };
		case GL_RG:
			return { VK_FORMAT_R8G8_UNORM, Texels::Copy2 };
		default:
			return { VK_FORMAT_R8_UNORM, Texels::Copy1 };
		}
	}
	LOG(LOG_ERROR, "Vulkan: unknown texture format 0x%04X, internal format 0x%04X, data type 0x%04X\n",
		_format, _internalFormat, _dataType);
	return { VK_FORMAT_UNDEFINED, Texels::Copy4 };
}

Resources::UploadFormat Resources::_uploadFormatFor(const Texture & _texture, u32 _format, u32 _dataType) const
{
	using convert::Texels;
	UploadFormat res = _uploadFormat(_format, 0, _dataType);
	if (res.format == _texture.format)
		return res;
	if (_texture.format == VK_FORMAT_R8G8B8A8_UNORM) {
		// Data has to be converted to the format, with which the texture was created.
		res.format = _texture.format;
		switch (_dataType) {
		case GL_UNSIGNED_SHORT_5_5_5_1: res.texels = Texels::Rgba5551ToRgba8888; return res;
		case GL_UNSIGNED_SHORT_4_4_4_4: res.texels = Texels::Rgba4444ToRgba8888; return res;
		case GL_UNSIGNED_SHORT_5_6_5: res.texels = Texels::Rgb565ToRgba8888; return res;
		}
	}
	LOG(LOG_ERROR, "Vulkan: can't write data of format 0x%04X, type 0x%04X to texture of format %u\n",
		_format, _dataType, static_cast<unsigned>(_texture.format));
	res.format = VK_FORMAT_UNDEFINED;
	return res;
}

void Resources::_upload(Texture & _texture, u32 _level, u32 _x, u32 _y, u32 _width, u32 _height,
	convert::Texels _texels, const void * _data, bool _discard)
{
	const u32 levelWidth = std::max(_texture.width >> _level, 1u);
	const u32 levelHeight = std::max(_texture.height >> _level, 1u);
	if (_x >= levelWidth || _y >= levelHeight || _width == 0 || _height == 0)
		return;
	const u32 columns = std::min(_width, levelWidth - _x);
	const u32 rows = std::min(_height, levelHeight - _y);

	Commands & cmds = commands();
	Vulkan::CommandBuffer & cmd = cmds.updateCmd(_texture);
	cmds.use(cmd, _texture, Usage::TransferDst, _discard);
	const VkImageSubresourceLayers layers = { VK_IMAGE_ASPECT_COLOR_BIT, _level, 0, 1 };
	u8 * dst = static_cast<u8 *>(cmd.update_image(*_texture.image,
		{ static_cast<s32>(_x), static_cast<s32>(_y), 0 }, { columns, rows, 1 }, columns, rows, layers));

	const size_t alignment = static_cast<size_t>(m_unpackAlignment);
	const size_t srcPitch = (size_t(_width) * convert::sourceBytes(_texels) + alignment - 1) / alignment * alignment;
	const size_t dstPitch = size_t(columns) * convert::resultBytes(_texels);
	const u8 * src = static_cast<const u8 *>(_data);
	for (u32 row = 0; row < rows; ++row)
		convert::convertRow(_texels, src + row * srcPitch, dst + row * dstPitch, columns);
	cmds.use(cmd, _texture, Usage::Sampled);
}

u32 Resources::supportedSamples(u32 _requested) const
{
	const VkPhysicalDeviceLimits & limits = device().limits();
	const VkSampleCountFlags counts = limits.framebufferColorSampleCounts & limits.framebufferDepthSampleCounts &
		limits.sampledImageColorSampleCounts & limits.sampledImageDepthSampleCounts;
	for (u32 samples = 64; samples > 1; samples /= 2) {
		if (samples <= _requested && (counts & samples) != 0)
			return samples;
	}
	return 1;
}

bool Resources::createImage(Texture & _texture, bool _target)
{
	commands().textureReleased(_texture);
	_texture.image.reset();
	_texture.usage = Usage::None;
	_texture.submissionNumber = 0;
	_texture.storagePass = 0;

	const u32 maxSize = device().limits().maxImageDimension2D;
	if (_texture.width > maxSize || _texture.height > maxSize) {
		LOG(LOG_ERROR, "Vulkan: texture %ux%u is too large\n", _texture.width, _texture.height);
		return false;
	}

	Vulkan::ImageCreateInfo info;
	info.width = _texture.width;
	info.height = _texture.height;
	info.levels = _texture.levels;
	info.format = _texture.format;
	info.samples = static_cast<VkSampleCountFlagBits>(_texture.samples);
	info.initial_layout = VK_IMAGE_LAYOUT_UNDEFINED;
	info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	if (_texture.kind == TextureKind::Depth)
		info.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
	else if (_target)
		info.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	if (_target && _texture.format == VK_FORMAT_R32_SFLOAT && _texture.samples == 1 && device().supportsInterlock())
		info.usage |= VK_IMAGE_USAGE_STORAGE_BIT;

	_texture.image = device().dev().create_image(info);
	if (!_texture.image) {
		LOG(LOG_ERROR, "Vulkan: can't create texture %ux%u, format %u\n",
			_texture.width, _texture.height, static_cast<unsigned>(_texture.format));
		return false;
	}
	return true;
}

void Resources::init2DTexture(const Context::InitTextureParams & _params)
{
	Texture * pTexture = texture(u32(_params.handle));
	if (pTexture == nullptr)
		return;

	if (_params.mipMapLevel != 0) {
		if (_params.data == nullptr || _params.mipMapLevel >= pTexture->levels || !pTexture->image)
			return;
		const UploadFormat upload = _uploadFormatFor(*pTexture, u32(_params.format), u32(_params.dataType));
		if (upload.format != VK_FORMAT_UNDEFINED)
			_upload(*pTexture, _params.mipMapLevel, 0, 0, _params.width, _params.height, upload.texels, _params.data, false);
		return;
	}

	const u32 format = u32(_params.format);
	UploadFormat upload = { device().depthFormat(), convert::Texels::Copy4 };
	pTexture->kind = format == GL_DEPTH_COMPONENT ? TextureKind::Depth : TextureKind::Color;
	if (pTexture->kind == TextureKind::Color)
		upload = _uploadFormat(format, u32(_params.internalFormat), u32(_params.dataType));
	if (upload.format == VK_FORMAT_UNDEFINED)
		return;

	pTexture->format = upload.format;
	pTexture->width = std::max(_params.width, 1u);
	pTexture->height = std::max(_params.height, 1u);
	pTexture->samples = _params.msaaLevel > 0 ? supportedSamples(_params.msaaLevel) : 1;

	// The core may ask for more levels than the size allows.
	u32 maxLevels = 1;
	while (maxLevels < 32 && ((pTexture->width | pTexture->height) >> maxLevels) != 0)
		++maxLevels;
	pTexture->levels = pTexture->samples > 1 ? 1 : std::min(std::max(_params.mipMapLevels, 1u), maxLevels);

	const bool hasData = _params.data != nullptr && pTexture->kind == TextureKind::Color && pTexture->samples == 1;
	// Textures without data are the ones, which the core draws to.
	const bool target = _params.data == nullptr && upload.format != VK_FORMAT_R32_UINT;
	if (createImage(*pTexture, target) && hasData)
		_upload(*pTexture, 0, 0, 0, _params.width, _params.height, upload.texels, _params.data, true);
}

void Resources::update2DTexture(const Context::UpdateTextureDataParams & _params)
{
	Texture * pTexture = texture(u32(_params.handle));
	if (pTexture == nullptr || !pTexture->image || _params.data == nullptr || _params.mipMapLevel >= pTexture->levels)
		return;
	const UploadFormat upload = _uploadFormatFor(*pTexture, u32(_params.format), u32(_params.dataType));
	if (upload.format == VK_FORMAT_UNDEFINED)
		return;
	const bool discard = pTexture->levels == 1 && _params.x == 0 && _params.y == 0 &&
		_params.width >= pTexture->width && _params.height >= pTexture->height;
	_upload(*pTexture, _params.mipMapLevel, _params.x, _params.y, _params.width, _params.height,
		upload.texels, _params.data, discard);
}

void Resources::initRenderbuffer(const Context::InitRenderbufferParams & _params)
{
	Texture * pTexture = texture(u32(_params.handle));
	if (pTexture == nullptr)
		return;
	pTexture->kind = TextureKind::Depth;
	pTexture->format = device().depthFormat();
	pTexture->width = std::max(_params.width, 1u);
	pTexture->height = std::max(_params.height, 1u);
	pTexture->samples = 1;
	pTexture->levels = 1;
	createImage(*pTexture, true);
}

void Resources::setWindowSize(u32 _width, u32 _height)
{
	if (m_window && m_window->width == _width && m_window->height == _height)
		return;
	if (!m_window)
		m_window.reset(new Texture);
	m_window->format = VK_FORMAT_R8G8B8A8_UNORM;
	m_window->width = std::max(_width, 1u);
	m_window->height = std::max(_height, 1u);
	createImage(*m_window, true);
}

Texture & Resources::dummy(DummyKind _kind)
{
	std::unique_ptr<Texture> & res = m_dummies[static_cast<u32>(_kind)];
	if (!res) {
		res.reset(new Texture);
		res->width = res->height = 1;
		switch (_kind) {
		case DummyKind::Integer: res->format = VK_FORMAT_R32_UINT; break;
		case DummyKind::Storage: res->format = VK_FORMAT_R32_SFLOAT; break;
		default: res->format = VK_FORMAT_R8G8B8A8_UNORM; break;
		}
		if (_kind == DummyKind::Multisample)
			res->samples = std::max(supportedSamples(4), 2u);
		createImage(*res, _kind != DummyKind::Integer);
	}
	return *res;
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

static VkSamplerAddressMode addressMode(u32 _wrap)
{
	switch (_wrap) {
	case GL_CLAMP_TO_EDGE:
		return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	case GL_MIRRORED_REPEAT:
		return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
	}
	return VK_SAMPLER_ADDRESS_MODE_REPEAT;
}

const Vulkan::Sampler & Resources::_sampler(const Vulkan::SamplerCreateInfo & _info)
{
	const u64 key = u64(_info.mag_filter) | (u64(_info.min_filter) << 1) | (u64(_info.mipmap_mode) << 2) |
		(u64(_info.address_mode_u) << 4) | (u64(_info.address_mode_v) << 8) |
		(u64(_info.max_anisotropy) << 12) | (u64(_info.max_lod * 4.0f) << 20);
	Vulkan::SamplerHandle & cached = m_samplers[key];
	if (!cached)
		cached = device().dev().create_sampler(_info);
	return *cached;
}

const Vulkan::Sampler & Resources::sampler(Texture & _texture)
{
	if (_texture.sampler != nullptr)
		return *_texture.sampler;

	const bool useMips = _texture.minFilter != GL_NEAREST && _texture.minFilter != GL_LINEAR;
	const bool minLinear = _texture.minFilter == GL_LINEAR ||
		_texture.minFilter == GL_LINEAR_MIPMAP_NEAREST || _texture.minFilter == GL_LINEAR_MIPMAP_LINEAR;
	const bool mipLinear = _texture.minFilter == GL_NEAREST_MIPMAP_LINEAR || _texture.minFilter == GL_LINEAR_MIPMAP_LINEAR;
	const bool magLinear = _texture.magFilter == GL_LINEAR;
	const f32 maxAnisotropy = std::min(_texture.maxAnisotropy, device().limits().maxSamplerAnisotropy);
	const bool anisotropic = device().dev().get_device_features().enabled_features.samplerAnisotropy == VK_TRUE &&
		maxAnisotropy > 1.0f && minLinear && magLinear;

	Vulkan::SamplerCreateInfo info = {};
	info.mag_filter = magLinear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
	info.min_filter = minLinear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
	info.mipmap_mode = mipLinear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
	info.address_mode_u = addressMode(_texture.wrapS);
	info.address_mode_v = addressMode(_texture.wrapT);
	info.address_mode_w = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	info.anisotropy_enable = anisotropic;
	info.max_anisotropy = anisotropic ? maxAnisotropy : 1.0f;
	// With zero the minification filter would never be used.
	info.max_lod = useMips ? static_cast<f32>(std::min(_texture.maxLevel, _texture.levels - 1)) : 0.0f;
	if (info.max_lod == 0.0f) {
		info.max_lod = 0.25f;
		info.mipmap_mode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
	}
	_texture.sampler = &_sampler(info);
	return *_texture.sampler;
}

const Vulkan::Sampler & Resources::blitSampler(bool _linear)
{
	Vulkan::SamplerCreateInfo info = {};
	info.mag_filter = info.min_filter = _linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
	info.mipmap_mode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
	info.address_mode_u = info.address_mode_v = info.address_mode_w = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	info.max_anisotropy = 1.0f;
	info.max_lod = 0.25f;
	return _sampler(info);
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

Texture * Resources::colorOf(u32 _framebuffer) const
{
	if (_framebuffer == 0)
		return m_window && m_window->image ? m_window.get() : nullptr;
	const Framebuffer * fbo = framebuffer(_framebuffer);
	Texture * res = fbo != nullptr ? texture(fbo->color) : nullptr;
	return res != nullptr && res->image && res->kind == TextureKind::Color ? res : nullptr;
}

Texture * Resources::depthOf(u32 _framebuffer) const
{
	const Framebuffer * fbo = framebuffer(_framebuffer);
	Texture * res = fbo != nullptr ? texture(fbo->depth) : nullptr;
	return res != nullptr && res->image && res->kind == TextureKind::Depth ? res : nullptr;
}

}
