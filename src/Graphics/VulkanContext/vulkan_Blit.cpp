#include <algorithm>
#include <cmath>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "vulkan_Blit.h"
#include "vulkan_ShaderCompiler.h"
#include "vulkan_StateCache.h"

using namespace graphics;

namespace vulkan {

Blitter & blitter()
{
	static Blitter * instance = new Blitter;
	return *instance;
}

// Source rectangle, in texture coordinates for color and in texels for depth.
#define BLIT_CONSTANTS "layout(push_constant) uniform Constants { vec2 origin; vec2 size; };\n"

// The viewport is set to the destination rectangle, so the quad always covers it all.
static const char * blitVertexShader =
	"#version 450\n"
	BLIT_CONSTANTS
	"out vec2 vTexCoord0;\n"
	"void main() {\n"
	"  vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);\n"
	"  gl_Position = vec4(corner*2.0 - 1.0, 0.0, 1.0);\n"
	"  vTexCoord0 = origin + corner*size;\n"
	"}\n";

static const char * blitColorShader =
	"#version 450\n"
	"uniform sampler2D uTex0;\n"
	"in vec2 vTexCoord0;\n"
	"out vec4 fragColor;\n"
	"void main() { fragColor = textureLod(uTex0, vTexCoord0, 0.0); }\n";

static const char * blitDepthShader =
	"#version 450\n"
	"uniform sampler2D uTex0;\n"
	"in vec2 vTexCoord0;\n"
	"void main() { gl_FragDepth = texelFetch(uTex0, ivec2(floor(vTexCoord0)), 0).r; }\n";

static const char * blitDepthShaderMS =
	"#version 450\n"
	"uniform sampler2DMS uTex0;\n"
	"in vec2 vTexCoord0;\n"
	"void main() { gl_FragDepth = texelFetch(uTex0, ivec2(floor(vTexCoord0)), 0).r; }\n";

bool Blitter::init()
{
	const Spirv vertex = compileShader(ShaderStage::Vertex, blitVertexShader);
	const auto create = [&vertex](const char * _source) -> Vulkan::Program * {
		const Spirv fragment = compileShader(ShaderStage::Fragment, _source);
		if (vertex.empty() || fragment.empty())
			return nullptr;
		return device().dev().request_program(vertex.data(), vertex.size() * sizeof(u32),
			fragment.data(), fragment.size() * sizeof(u32));
	};
	m_color = create(blitColorShader);
	m_depth = create(blitDepthShader);
	m_depthMS = create(blitDepthShaderMS);
	return m_color != nullptr && m_depth != nullptr && m_depthMS != nullptr;
}

void Blitter::destroy()
{
	m_color = m_depth = m_depthMS = nullptr;
	m_resolved.reset();
	for (auto & snapshot : m_snapshots)
		snapshot.reset();
}

Texture * Blitter::_createCopy(std::unique_ptr<Texture> & _copy, const Texture & _texture, u32 _samples)
{
	if (_copy && _copy->format == _texture.format && _copy->samples == _samples &&
		_copy->width == _texture.width && _copy->height == _texture.height)
		return _copy.get();
	_copy.reset(new Texture);
	_copy->kind = _texture.kind;
	_copy->format = _texture.format;
	_copy->width = _texture.width;
	_copy->height = _texture.height;
	_copy->samples = _samples;
	// Images with several samples must be render targets.
	if (!resources().createImage(*_copy, _samples > 1))
		_copy.reset();
	return _copy.get();
}

static VkImageSubresourceLayers layersOf(const Texture & _texture)
{
	return { _texture.kind == TextureKind::Depth ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT) :
		VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT), 0, 0, 1 };
}

void Blitter::_resolve(Texture & _src, Texture & _dst)
{
	Commands & cmds = commands();
	Vulkan::CommandBuffer & cmd = cmds.cmd();
	cmds.use(cmd, _src, Usage::TransferSrc);
	cmds.use(cmd, _dst, Usage::TransferDst, true);
	VkImageResolve region = {};
	region.srcSubresource = region.dstSubresource = layersOf(_src);
	region.extent = { _src.width, _src.height, 1 };
	device().dev().get_device_table().vkCmdResolveImage(cmd.get_command_buffer(),
		_src.image->get_image(), usageLayout(Usage::TransferSrc),
		_dst.image->get_image(), usageLayout(Usage::TransferDst), 1, &region);
}

Texture * Blitter::resolved(Texture & _texture)
{
	if (_texture.samples == 1)
		return &_texture;
	if (_texture.kind == TextureKind::Depth)
		return nullptr;
	Texture * copy = _createCopy(m_resolved, _texture, 1);
	if (copy != nullptr)
		_resolve(_texture, *copy);
	return copy;
}

Texture * Blitter::snapshot(Texture & _texture)
{
	Texture * copy = _createCopy(m_snapshots[_texture.kind == TextureKind::Depth ? 1 : 0], _texture, _texture.samples);
	if (copy == nullptr)
		return nullptr;
	Commands & cmds = commands();
	Vulkan::CommandBuffer & cmd = cmds.cmd();
	cmds.use(cmd, _texture, Usage::TransferSrc);
	cmds.use(cmd, *copy, Usage::TransferDst, true);
	cmd.copy_image(*copy->image, *_texture.image, { 0, 0, 0 }, { 0, 0, 0 },
		{ _texture.width, _texture.height, 1 }, layersOf(*copy), layersOf(_texture));

	copy->minFilter = _texture.minFilter;
	copy->magFilter = _texture.magFilter;
	copy->wrapS = _texture.wrapS;
	copy->wrapT = _texture.wrapT;
	copy->sampler = nullptr;
	return copy;
}

void Blitter::_copy(Texture & _src, Texture & _dst, const Context::BlitFramebuffersParams & _params)
{
	// Clip the rectangle to both textures.
	const s32 width = _params.srcX1 - _params.srcX0;
	const s32 height = _params.srcY1 - _params.srcY0;
	const s32 left = std::max({ 0, -_params.srcX0, -_params.dstX0 });
	const s32 top = std::max({ 0, -_params.srcY0, -_params.dstY0 });
	const s32 right = std::min({ width, static_cast<s32>(_src.width) - _params.srcX0, static_cast<s32>(_dst.width) - _params.dstX0 });
	const s32 bottom = std::min({ height, static_cast<s32>(_src.height) - _params.srcY0, static_cast<s32>(_dst.height) - _params.dstY0 });
	if (left >= right || top >= bottom)
		return;
	const VkExtent3D extent = { static_cast<u32>(right - left), static_cast<u32>(bottom - top), 1 };
	const bool discard = extent.width == _dst.width && extent.height == _dst.height;

	Commands & cmds = commands();
	Vulkan::CommandBuffer & cmd = cmds.cmd();
	cmds.use(cmd, _src, Usage::TransferSrc);
	cmds.use(cmd, _dst, Usage::TransferDst, discard);
	cmd.copy_image(*_dst.image, *_src.image, { _params.dstX0 + left, _params.dstY0 + top, 0 },
		{ _params.srcX0 + left, _params.srcY0 + top, 0 }, extent, layersOf(_dst), layersOf(_src));
}

// Pixels, whose source is outside of the texture, must stay untouched.
static void clipToSource(s32 & _begin, s32 & _end, s32 _dst0, s32 _dst1, f32 _src0, f32 _src1, u32 _srcSize)
{
	const f64 scale = f64(_dst1 - _dst0) / (f64(_src1) - _src0);
	f64 first = _dst0 + (0.0 - _src0) * scale;
	f64 last = _dst0 + (f64(_srcSize) - _src0) * scale;
	if (first > last)
		std::swap(first, last);
	_begin = std::max(_begin, static_cast<s32>(std::ceil(first - 0.5)));
	_end = std::min(_end, static_cast<s32>(std::ceil(last - 0.5)));
}

void Blitter::_draw(Texture & _src, Texture & _dst, const Context::BlitFramebuffersParams & _params)
{
	const bool depth = _src.kind == TextureKind::Depth;
	Texture * src = depth ? &_src : resolved(_src);
	if (src == nullptr)
		return;

	// Source coordinates for the first and for the last row and column of the destination.
	f32 u0 = static_cast<f32>(_params.srcX0), u1 = static_cast<f32>(_params.srcX1);
	f32 v0 = static_cast<f32>(_params.srcY0), v1 = static_cast<f32>(_params.srcY1);
	s32 x0 = _params.dstX0, x1 = _params.dstX1;
	s32 y0 = _params.dstY0, y1 = _params.dstY1;
	if (x0 > x1) {
		std::swap(x0, x1);
		std::swap(u0, u1);
	}
	if (y0 > y1) {
		std::swap(y0, y1);
		std::swap(v0, v1);
	}
	s32 left = std::max(x0, 0), right = std::min(x1, static_cast<s32>(_dst.width));
	s32 top = std::max(y0, 0), bottom = std::min(y1, static_cast<s32>(_dst.height));
	if (left >= right || top >= bottom || u0 == u1 || v0 == v1)
		return;
	clipToSource(left, right, x0, x1, u0, u1, src->width);
	clipToSource(top, bottom, y0, y1, v0, v1, src->height);
	if (left >= right || top >= bottom)
		return;

	if (u32(_params.filter) != GL_LINEAR) {
		// Scaling down by an even factor samples exactly between two texels. Interpolation
		// errors must not decide which one is taken: OpenGL takes the one with the higher index.
		constexpr f32 tieBreaker = 1.0f / 64.0f;
		u0 += tieBreaker;
		u1 += tieBreaker;
		v0 += tieBreaker;
		v1 += tieBreaker;
	}

	const f32 scaleU = depth ? 1.0f : 1.0f / static_cast<f32>(src->width);
	const f32 scaleV = depth ? 1.0f : 1.0f / static_cast<f32>(src->height);
	const f32 constants[4] = { u0 * scaleU, v0 * scaleV, (u1 - u0) * scaleU, (v1 - v0) * scaleV };

	PassTargets targets;
	(depth ? targets.depth : targets.color) = &_dst;
	Commands & cmds = commands();
	Vulkan::CommandBuffer & cmd = cmds.cmd();
	cmds.use(cmd, *src, Usage::Sampled);
	cmds.use(cmd, _dst, depth ? Usage::DepthTarget : Usage::ColorTarget);
	cmds.beginPass(targets);

	cmd.set_quad_state();
	cmd.set_depth_clamp(false);
	cmd.set_cull_mode(VK_CULL_MODE_NONE);
	cmd.set_depth_test(depth, depth);
	cmd.set_depth_compare(VK_COMPARE_OP_ALWAYS);
	cmd.set_program(depth ? (src->samples > 1 ? m_depthMS : m_depth) : m_color);
	cmd.set_viewport({ static_cast<f32>(x0), static_cast<f32>(y0),
		static_cast<f32>(x1 - x0), static_cast<f32>(y1 - y0), 0.0f, 1.0f });
	cmd.set_scissor({ { left, top }, { static_cast<u32>(right - left), static_cast<u32>(bottom - top) } });
	cmd.set_texture(bindings::textureSet, 0, src->image->get_view(),
		resources().blitSampler(u32(_params.filter) == GL_LINEAR));
	cmd.push_constants(constants, 0, sizeof(constants));
	cmd.draw(4);
	// The next draw call sets all the state again.
	cmds.endPass();
}

void Blitter::_blit(Texture & _src, Texture & _dst, const Context::BlitFramebuffersParams & _params)
{
	if (&_src == &_dst)
		return;
	const s32 width = _params.srcX1 - _params.srcX0;
	const s32 height = _params.srcY1 - _params.srcY0;
	const bool sameSize = width > 0 && height > 0 &&
		width == _params.dstX1 - _params.dstX0 && height == _params.dstY1 - _params.dstY0;
	const bool sameFormat = _dst.format == _src.format;
	const bool wholeTexture = sameSize && _dst.width == _src.width && _dst.height == _src.height &&
		_params.srcX0 == 0 && _params.srcY0 == 0 && _params.dstX0 == 0 && _params.dstY0 == 0 &&
		width >= static_cast<s32>(_src.width) && height >= static_cast<s32>(_src.height);

	if (sameFormat && sameSize && _dst.samples == _src.samples)
		_copy(_src, _dst, _params);
	else if (sameFormat && wholeTexture && _dst.samples == 1 && _src.kind == TextureKind::Color)
		_resolve(_src, _dst);
	else
		_draw(_src, _dst, _params);
}

bool Blitter::blit(const Context::BlitFramebuffersParams & _params)
{
	const u32 srcBuffer = u32(_params.readBuffer);
	const u32 dstBuffer = u32(_params.drawBuffer);
	state().bindFramebuffer(GL_READ_FRAMEBUFFER, srcBuffer);
	state().bindFramebuffer(GL_DRAW_FRAMEBUFFER, dstBuffer);

	Resources & res = resources();
	const u32 mask = u32(_params.mask);
	bool result = true;
	if ((mask & GL_COLOR_BUFFER_BIT) != 0) {
		Texture * src = res.colorOf(srcBuffer);
		Texture * dst = res.colorOf(dstBuffer);
		result = src != nullptr && dst != nullptr;
		if (result) {
			_blit(*src, *dst, _params);
			++dst->writes;
		}
	}
	if ((mask & GL_DEPTH_BUFFER_BIT) != 0) {
		Texture * src = res.depthOf(srcBuffer);
		Texture * dst = res.depthOf(dstBuffer);
		if (src != nullptr && dst != nullptr) {
			_blit(*src, *dst, _params);
			++dst->writes;
		}
	}

	// Blit ignores scissor and leaves it enabled.
	state().enable(GL_SCISSOR_TEST, true);
	return result;
}

}
