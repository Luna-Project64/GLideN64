#include <algorithm>
#include <cstring>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "metal_Device.h"
#include "metal_Resources.h"
#include "metal_StateCache.h"

using namespace graphics;

namespace metal {

StateCache & state()
{
	static StateCache * instance = new StateCache;
	return *instance;
}

void StateCache::init()
{
	destroy();
	m_cullMode = GL_BACK;
	m_depthFunc = GL_LESS;
	m_blendSrc = GL_ONE;
	m_blendDst = GL_ZERO;
}

void StateCache::destroy()
{
	*this = StateCache();
}

void StateCache::enable(u32 _parameter, bool _enable)
{
	switch (_parameter) {
	case GL_BLEND: m_blend = _enable; break;
	case GL_CULL_FACE: m_cull = _enable; break;
	case GL_DEPTH_TEST: m_depthTest = _enable; break;
	case GL_POLYGON_OFFSET_FILL: m_polygonOffset = _enable; break;
	case GL_SCISSOR_TEST: m_scissorTest = _enable; break;
	// Metal has no dithering. Depth clamp and clip distance are set by the clamp mode.
	}
}

bool StateCache::isEnabled(u32 _parameter) const
{
	switch (_parameter) {
	case GL_BLEND: return m_blend;
	case GL_CULL_FACE: return m_cull;
	case GL_DEPTH_TEST: return m_depthTest;
	case GL_POLYGON_OFFSET_FILL: return m_polygonOffset;
	case GL_SCISSOR_TEST: return m_scissorTest;
	}
	return false;
}

void StateCache::bindTexture(u32 _unit, u32 _handle)
{
	if (_unit < numTextureUnits)
		m_textures[_unit] = _handle;
}

void StateCache::bindFramebuffer(u32 _target, u32 _handle)
{
	if (_target != GL_READ_FRAMEBUFFER)
		m_drawFbo = _handle;
	if (_target != GL_DRAW_FRAMEBUFFER)
		m_readFbo = _handle;
}

void StateCache::textureDeleted(u32 _handle)
{
	for (u32 & texture : m_textures) {
		if (texture == _handle)
			texture = 0;
	}
}

void StateCache::framebufferDeleted(u32 _handle)
{
	if (m_drawFbo == _handle)
		m_drawFbo = 0;
	if (m_readFbo == _handle)
		m_readFbo = 0;
}

/*---------------Clear-------------*/

void StateCache::clearColor(const f32 _color[4])
{
	if (Texture * texture = resources().colorOf(m_drawFbo)) {
		if (texture->renderTarget) {
			commands().clear(*texture, _color);
			++texture->writes;
		}
	}
	m_scissorTest = true;
}

void StateCache::clearDepth()
{
	if (Texture * texture = resources().depthOf(m_drawFbo)) {
		const f32 depth[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
		commands().clear(*texture, depth);
		++texture->writes;
	}
	m_depthWrite = true;
	m_scissorTest = true;
}

/*---------------Apply-------------*/

PassTargets StateCache::_targets() const
{
	Resources & res = resources();
	PassTargets targets;
	targets.color[0] = res.colorOf(m_drawFbo);
	Texture * color = targets.color[0];
	if (color == nullptr || !color->renderTarget || color->kind != TextureKind::Color)
		return PassTargets();
	Texture * depth = res.depthOf(m_drawFbo);
	if (depth != nullptr && depth->kind == TextureKind::Depth && depth->samples == color->samples)
		targets.depth = depth;
	if (const Framebuffer * fbo = res.framebuffer(m_drawFbo)) {
		Texture * images[2];
		bool valid = color->samples == 1;
		for (u32 i = 0; i < 2; ++i) {
			images[i] = res.texture(fbo->images[i]);
			valid = valid && images[i] != nullptr && images[i]->tex && images[i] != color &&
				images[i]->format == MTL::PixelFormatR32Float;
		}
		if (valid) {
			targets.color[1] = images[0];
			targets.color[2] = images[1];
		}
	}
	return targets;
}

// Metal requires that the scissor is inside of the targets.
bool StateCache::_clipScissor(const PassTargets & _targets, Rect & _rect) const
{
	s32 left = 0, top = 0;
	s32 right = static_cast<s32>(_targets.width());
	s32 bottom = static_cast<s32>(_targets.height());
	if (m_scissorTest) {
		left = std::max(m_scissor[0], 0);
		top = std::max(m_scissor[1], 0);
		right = std::min(m_scissor[0] + std::max(m_scissor[2], 0), right);
		bottom = std::min(m_scissor[1] + std::max(m_scissor[3], 0), bottom);
	}
	_rect = { left, top, right - left, bottom - top };
	return left < right && top < bottom;
}

MTL::DepthStencilState * StateCache::_depthState(bool _test, bool _write)
{
	const u32 key = _test ? (1 | (_write ? 2 : 0) | (m_depthFunc << 2)) : 0;
	Ptr<MTL::DepthStencilState> & depth = m_depths[key];
	if (!depth) {
		const auto desc = own(MTL::DepthStencilDescriptor::alloc()->init());
		MTL::CompareFunction func = MTL::CompareFunctionLess;
		if (!_test || m_depthFunc == GL_ALWAYS)
			func = MTL::CompareFunctionAlways;
		else if (m_depthFunc == GL_LEQUAL)
			func = MTL::CompareFunctionLessEqual;
		desc->setDepthCompareFunction(func);
		desc->setDepthWriteEnabled(_write);
		depth = own(device().dev()->newDepthStencilState(desc.get()));
	}
	return depth.get();
}

static MTL::BlendFactor blendFactor(u32 _factor)
{
	switch (_factor) {
	case GL_ZERO: return MTL::BlendFactorZero;
	case GL_SRC_ALPHA: return MTL::BlendFactorSourceAlpha;
	case GL_DST_ALPHA: return MTL::BlendFactorDestinationAlpha;
	case GL_ONE_MINUS_SRC_ALPHA: return MTL::BlendFactorOneMinusSourceAlpha;
	case GL_CONSTANT_ALPHA: return MTL::BlendFactorBlendAlpha;
	case GL_ONE_MINUS_CONSTANT_ALPHA: return MTL::BlendFactorOneMinusBlendAlpha;
	}
	return MTL::BlendFactorOne;
}

MTL::RenderCommandEncoder * StateCache::apply(bool _triangles)
{
	if (m_program == nullptr || !m_program->isValid())
		return nullptr;
	if (_triangles && m_cull && m_cullMode == GL_FRONT_AND_BACK)
		return nullptr;
	const PassTargets targets = _targets();
	if (targets.color[0] == nullptr)
		return nullptr;
	Rect scissor;
	if (!_clipScissor(targets, scissor) || m_viewport[2] <= 0 || m_viewport[3] <= 0)
		return nullptr;

	PipelineOptions options;
	options.colorFormat = targets.color[0]->format;
	options.images = targets.color[1] != nullptr;
	options.depth = targets.depth != nullptr;
	options.samples = targets.color[0]->samples;
	if (m_blend) {
		options.blend = true;
		options.blendSrc = blendFactor(m_blendSrc);
		options.blendDst = blendFactor(m_blendDst);
	}
	const Pipeline & pipeline = m_program->pipeline(options);
	if (!pipeline.state)
		return nullptr;

	// Collect textures before the pass starts, because they may need passes of their own.
	Commands & cmds = commands();
	Resources & res = resources();
	const bool depthTest = m_depthTest && targets.depth != nullptr;
	const bool depthWrite = depthTest && m_depthWrite;
	std::array<MTL::Texture *, numTextureUnits> textures{};
	std::array<MTL::SamplerState *, numSamplers> samplers{};
	for (u32 i = 0; i < numTextureUnits; ++i) {
		Texture * texture = res.texture(m_textures[i]);
		if (i < numSamplers)
			samplers[i] = res.sampler(texture != nullptr ? *texture : res.defaultTexture());
		const Pipeline::TextureArgument & argument = pipeline.textures[i];
		if (!argument.used)
			continue;

		bool usable = texture != nullptr && texture->tex && texture->tex->textureType() == argument.type &&
			(texture->format == MTL::PixelFormatR32Uint) == (argument.dataType == MTL::DataTypeUInt);
		// A texture can't be read while it is written. Depth may be read, if it does not change.
		if (usable && targets.contains(*texture) && (texture != targets.depth || depthWrite))
			usable = false;
		if (!usable) {
			textures[i] = res.emptyTexture(argument.type, argument.dataType);
			continue;
		}
		cmds.flushClear(*texture);
		// Results of the current pass are not in memory yet.
		if (cmds.isInPass(*texture) && (texture != targets.depth || cmds.isDepthWritten()))
			cmds.endPass();
		cmds.used(*texture);
		textures[i] = texture->tex.get();
	}

	MTL::RenderCommandEncoder * encoder = cmds.beginPass(targets);
	const bool newPass = m_passNumber != cmds.passNumber();
	if (newPass) {
		m_passNumber = cmds.passNumber();
		m_set = PassState();
	}
	++targets.color[0]->writes;
	if (depthWrite) {
		cmds.depthWritten();
		++targets.depth->writes;
	}

	if (pipeline.state.get() != m_set.pipeline) {
		m_set.pipeline = pipeline.state.get();
		encoder->setRenderPipelineState(m_set.pipeline);
	}
	for (u32 i = 0; i < numTextureUnits; ++i) {
		if (textures[i] != nullptr && textures[i] != m_set.textures[i]) {
			m_set.textures[i] = textures[i];
			encoder->setFragmentTexture(textures[i], i);
		}
	}
	for (u32 i = 0; i < numSamplers; ++i) {
		if (samplers[i] != m_set.samplers[i]) {
			m_set.samplers[i] = samplers[i];
			encoder->setFragmentSamplerState(samplers[i], i);
		}
	}

	MTL::DepthStencilState * depth = _depthState(depthTest, depthWrite);
	if (depth != m_set.depth) {
		m_set.depth = depth;
		encoder->setDepthStencilState(depth);
	}
	const MTL::CullMode cull = !m_cull || !_triangles ? MTL::CullModeNone :
		m_cullMode == GL_FRONT ? MTL::CullModeFront : MTL::CullModeBack;
	if (cull != m_set.cull) {
		m_set.cull = cull;
		encoder->setCullMode(cull);
	}
	const MTL::DepthClipMode clip = m_clampMode == ClampMode::ClippingEnabled ? MTL::DepthClipModeClip : MTL::DepthClipModeClamp;
	if (clip != m_set.clip) {
		m_set.clip = clip;
		encoder->setDepthClipMode(clip);
	}
	const f32 factor = m_polygonOffset ? m_offsetFactor : 0.0f;
	const f32 units = m_polygonOffset ? m_offsetUnits : 0.0f;
	if (factor != m_set.offsetFactor || units != m_set.offsetUnits) {
		m_set.offsetFactor = factor;
		m_set.offsetUnits = units;
		encoder->setDepthBias(units, factor, 0.0f);
	}
	if (m_blendAlpha != m_set.blendAlpha) {
		m_set.blendAlpha = m_blendAlpha;
		encoder->setBlendColor(m_blendAlpha, m_blendAlpha, m_blendAlpha, m_blendAlpha);
	}
	if (newPass || m_viewport != m_set.viewport) {
		m_set.viewport = m_viewport;
		const MTL::Viewport viewport = { f64(m_viewport[0]), f64(m_viewport[1]), f64(m_viewport[2]), f64(m_viewport[3]), 0.0, 1.0 };
		encoder->setViewport(viewport);
	}
	if (newPass || scissor != m_set.scissor) {
		m_set.scissor = scissor;
		const MTL::ScissorRect rect = { NS::UInteger(scissor[0]), NS::UInteger(scissor[1]), NS::UInteger(scissor[2]), NS::UInteger(scissor[3]) };
		encoder->setScissorRect(rect);
	}
	_applyConstants(encoder);
	return encoder;
}

void StateCache::_applyConstants(MTL::RenderCommandEncoder * _encoder)
{
	const native::Constants & values = native::constants();
	// Vertex shaders don't use other blocks, but validation wants all that are declared.
	const auto apply = [&](const auto & _value, auto & _set, u32 _index) {
		if (m_set.constantsValid && memcmp(&_value, &_set, sizeof(_value)) == 0)
			return;
		memcpy(&_set, &_value, sizeof(_value));
		_encoder->setFragmentBytes(&_value, sizeof(_value), _index);
		if (!m_set.constantsValid || _index == 0 || _index == 5)
			_encoder->setVertexBytes(&_value, sizeof(_value), _index);
	};
	apply(values.texture, m_set.constants.texture, 0);
	apply(values.colors, m_set.constants.colors, 1);
	apply(values.mode, m_set.constants.mode, 2);
	apply(values.target, m_set.constants.target, 3);
	apply(values.lights, m_set.constants.lights, 4);
	apply(values.rect, m_set.constants.rect, 5);
	apply(values.special, m_set.constants.special, 6);
	m_set.constantsValid = true;
}

}
