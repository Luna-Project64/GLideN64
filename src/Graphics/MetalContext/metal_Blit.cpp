#include <algorithm>
#include <cmath>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "metal_Blit.h"
#include "metal_Commands.h"
#include "metal_Device.h"
#include "metal_StateCache.h"

using namespace graphics;

namespace metal {

Blitter & blitter()
{
	static Blitter * instance = new Blitter;
	return *instance;
}

// The viewport is set to the destination rectangle, so the quad always covers it all.
// Row 0 of the viewport is the top of the clip space.
static const char * blitShaders =
	"#include <metal_stdlib>\n"
	"using namespace metal;\n"
	// Source rectangle, in texture coordinates for color and in texels for depth.
	"struct Constants { float2 origin; float2 size; };\n"
	"struct VertexOutput { float4 position [[position]]; float2 texCoord; };\n"
	"struct DepthOutput { float depth [[depth(any)]]; };\n"
	"vertex VertexOutput blitVertex(uint id [[vertex_id]], constant Constants & c [[buffer(0)]]) {\n"
	"  float2 corner = float2(id & 1, id >> 1);\n"
	"  VertexOutput o;\n"
	"  o.position = float4(corner.x*2.0 - 1.0, 1.0 - corner.y*2.0, 0.0, 1.0);\n"
	"  o.texCoord = c.origin + corner*c.size;\n"
	"  return o;\n"
	"}\n"
	"fragment float4 blitColor(VertexOutput i [[stage_in]], texture2d<float> tex [[texture(0)]], sampler smp [[sampler(0)]]) {\n"
	"  return tex.sample(smp, i.texCoord, level(0.0));\n"
	"}\n"
	"fragment DepthOutput blitDepth(VertexOutput i [[stage_in]], depth2d<float> tex [[texture(0)]]) {\n"
	"  return { tex.read(uint2(i.texCoord)) };\n"
	"}\n"
	"fragment DepthOutput blitDepthMS(VertexOutput i [[stage_in]], depth2d_ms<float> tex [[texture(0)]]) {\n"
	"  return { tex.read(uint2(i.texCoord), 0) };\n"
	"}\n";

bool Blitter::init()
{
	AutoreleaseScope scope;
	m_library = device().compile(blitShaders);
	const auto depth = own(MTL::DepthStencilDescriptor::alloc()->init());
	depth->setDepthCompareFunction(MTL::CompareFunctionAlways);
	depth->setDepthWriteEnabled(true);
	m_depthWrite = own(device().dev()->newDepthStencilState(depth.get()));
	for (int linear = 0; linear < 2; ++linear) {
		const auto sampler = own(MTL::SamplerDescriptor::alloc()->init());
		const MTL::SamplerMinMagFilter filter = linear != 0 ? MTL::SamplerMinMagFilterLinear : MTL::SamplerMinMagFilterNearest;
		sampler->setMinFilter(filter);
		sampler->setMagFilter(filter);
		m_samplers[linear] = own(device().dev()->newSamplerState(sampler.get()));
	}
	return m_library && m_depthWrite && m_samplers[0] && m_samplers[1];
}

void Blitter::destroy()
{
	m_library.reset();
	m_pipelines.clear();
	m_depthWrite.reset();
	for (auto & sampler : m_samplers)
		sampler.reset();
	m_resolved.reset();
}

MTL::RenderPipelineState * Blitter::_pipeline(const Texture & _src, const Texture & _dst)
{
	const bool depth = _dst.kind == TextureKind::Depth;
	const bool ms = depth && _src.samples > 1;
	const u32 key = u32(_dst.format) | (_dst.samples << 16) | (ms ? 1u << 24 : 0);
	const auto inserted = m_pipelines.try_emplace(key);
	Ptr<MTL::RenderPipelineState> & pipeline = inserted.first->second;
	if (inserted.second) {
		const Ptr<MTL::Function> vertex = Device::function(m_library, "blitVertex");
		const Ptr<MTL::Function> fragment = Device::function(m_library, depth ? (ms ? "blitDepthMS" : "blitDepth") : "blitColor");
		const auto desc = own(MTL::RenderPipelineDescriptor::alloc()->init());
		desc->setVertexFunction(vertex.get());
		desc->setFragmentFunction(fragment.get());
		desc->setRasterSampleCount(_dst.samples);
		if (depth)
			desc->setDepthAttachmentPixelFormat(_dst.format);
		else
			desc->colorAttachments()->object(0)->setPixelFormat(_dst.format);
		pipeline = device().createPipeline(desc.get());
	}
	return pipeline.get();
}

void Blitter::_resolve(Texture & _src, Texture & _dst)
{
	Commands & cmds = commands();
	cmds.flushClear(_src);
	cmds.endPass();
	_dst.clearPending = false;
	const auto desc = own(MTL::RenderPassDescriptor::alloc()->init());
	MTL::RenderPassColorAttachmentDescriptor * color = desc->colorAttachments()->object(0);
	color->setTexture(_src.tex.get());
	color->setResolveTexture(_dst.tex.get());
	color->setLoadAction(MTL::LoadActionLoad);
	color->setStoreAction(MTL::StoreActionStoreAndMultisampleResolve);
	cmds.cmd()->renderCommandEncoder(desc.get())->endEncoding();
	cmds.used(_src);
	cmds.used(_dst);
}

Texture * Blitter::resolved(Texture & _texture)
{
	if (_texture.samples == 1)
		return &_texture;
	if (_texture.kind == TextureKind::Depth)
		return nullptr;
	if (!m_resolved || m_resolved->format != _texture.format ||
		m_resolved->width != _texture.width || m_resolved->height != _texture.height) {
		if (m_resolved && commands().isInPass(*m_resolved))
			commands().endPass();
		m_resolved.reset(new Texture);
		m_resolved->format = _texture.format;
		m_resolved->bytesPerTexel = _texture.bytesPerTexel;
		m_resolved->width = _texture.width;
		m_resolved->height = _texture.height;
		if (!resources().createTextureObject(*m_resolved, true)) {
			m_resolved.reset();
			return nullptr;
		}
	}
	AutoreleaseScope scope;
	_resolve(_texture, *m_resolved);
	return m_resolved.get();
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
	const u32 copyWidth = static_cast<u32>(right - left);
	const u32 copyHeight = static_cast<u32>(bottom - top);

	Commands & cmds = commands();
	cmds.flushClear(_src);
	if (copyWidth == _dst.width && copyHeight == _dst.height)
		_dst.clearPending = false;
	else
		cmds.flushClear(_dst);
	cmds.blit()->copyFromTexture(_src.tex.get(), 0, 0,
		MTL::Origin(_params.srcX0 + left, _params.srcY0 + top, 0), MTL::Size(copyWidth, copyHeight, 1),
		_dst.tex.get(), 0, 0, MTL::Origin(_params.dstX0 + left, _params.dstY0 + top, 0));
	cmds.used(_src);
	cmds.used(_dst);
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
	if (!_dst.renderTarget || depth != (_dst.kind == TextureKind::Depth))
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
	clipToSource(left, right, x0, x1, u0, u1, _src.width);
	clipToSource(top, bottom, y0, y1, v0, v1, _src.height);
	if (left >= right || top >= bottom)
		return;

	Texture * src = depth ? &_src : resolved(_src);
	MTL::RenderPipelineState * pipeline = _pipeline(_src, _dst);
	if (src == nullptr || pipeline == nullptr)
		return;

	const bool linear = u32(_params.filter) == GL_LINEAR;
	if (!linear) {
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

	Commands & cmds = commands();
	cmds.flushClear(*src);
	// The source may be written by the current pass. Besides, the pass may have other state set.
	cmds.endPass();
	PassTargets targets;
	(depth ? targets.depth : targets.color[0]) = &_dst;
	MTL::RenderCommandEncoder * encoder = cmds.beginPass(targets);
	encoder->setRenderPipelineState(pipeline);
	if (depth) {
		encoder->setDepthStencilState(m_depthWrite.get());
		cmds.depthWritten();
	}
	encoder->setViewport(MTL::Viewport{ f64(x0), f64(y0), f64(x1 - x0), f64(y1 - y0), 0.0, 1.0 });
	encoder->setScissorRect(MTL::ScissorRect{ NS::UInteger(left), NS::UInteger(top),
		NS::UInteger(right - left), NS::UInteger(bottom - top) });
	encoder->setVertexBytes(constants, sizeof(constants), 0);
	encoder->setFragmentTexture(src->tex.get(), 0);
	if (!depth)
		encoder->setFragmentSamplerState(m_samplers[linear ? 1 : 0].get(), 0);
	encoder->drawPrimitives(MTL::PrimitiveTypeTriangleStrip, NS::UInteger(0), NS::UInteger(4));
	cmds.used(*src);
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
	else if (sameFormat && wholeTexture && _dst.samples == 1 && _src.kind == TextureKind::Color && _dst.renderTarget)
		_resolve(_src, _dst);
	else
		_draw(_src, _dst, _params);
}

bool Blitter::blit(const Context::BlitFramebuffersParams & _params)
{
	AutoreleaseScope scope;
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
