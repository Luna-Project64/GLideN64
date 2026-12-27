#include <algorithm>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "vulkan_Blit.h"
#include "vulkan_ProgramFactory.h"
#include "vulkan_Resources.h"
#include "vulkan_StateCache.h"

using namespace graphics;

namespace vulkan {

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
	// Dithering does not exist in Vulkan. Depth clamp and clip distance are set by the clamp mode.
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

void StateCache::bindImage(u32 _unit, u32 _handle)
{
	if (_unit < numImageUnits)
		m_images[_unit] = _handle;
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
	std::replace(m_textures.begin(), m_textures.end(), _handle, 0u);
	std::replace(m_images.begin(), m_images.end(), _handle, 0u);
}

void StateCache::framebufferDeleted(u32 _handle)
{
	if (m_drawFbo == _handle)
		m_drawFbo = 0;
	if (m_readFbo == _handle)
		m_readFbo = 0;
}

void StateCache::programDeleted(const Program * _program)
{
	if (m_program == _program)
		m_program = nullptr;
	if (m_setProgram == _program)
		m_setProgram = nullptr;
}

/*---------------Clear-------------*/

static PassTargets clearTargets(u32 _framebuffer, bool _color)
{
	PassTargets targets;
	targets.color = resources().colorOf(_framebuffer);
	targets.depth = resources().depthOf(_framebuffer);
	const bool sameSize = targets.color != nullptr && targets.depth != nullptr &&
		targets.color->width == targets.depth->width && targets.color->height == targets.depth->height &&
		targets.color->samples == targets.depth->samples;
	// The render pass covers only the common area of its targets.
	if (!sameSize) {
		if (_color)
			targets.depth = nullptr;
		else
			targets.color = nullptr;
	}
	return targets;
}

static void beginClearPass(const PassTargets & _targets, const VkClearColorValue * _color, const f32 * _depth)
{
	Commands & cmds = commands();
	Vulkan::CommandBuffer & cmd = cmds.cmd();
	if (_targets.color != nullptr)
		cmds.use(cmd, *_targets.color, Usage::ColorTarget, _color != nullptr);
	if (_targets.depth != nullptr)
		cmds.use(cmd, *_targets.depth, Usage::DepthTarget, _depth != nullptr);
	cmds.beginPass(_targets, _color, _depth);
}

static VkClearRect wholeRect(const Texture & _texture)
{
	return { { { 0, 0 }, { _texture.width, _texture.height } }, 0, 1 };
}

void StateCache::clearColor(const f32 _color[4])
{
	const PassTargets targets = clearTargets(m_drawFbo, true);
	if (targets.color != nullptr) {
		VkClearValue value = {};
		std::copy(_color, _color + 4, value.color.float32);
		if (commands().isInPass(targets))
			commands().passCmd().clear_quad(0, wholeRect(*targets.color), value);
		else
			beginClearPass(targets, &value.color, nullptr);
		++targets.color->writes;
	}
	// The OpenGL backend leaves the same state.
	m_scissorTest = true;
}

void StateCache::clearDepth()
{
	const PassTargets targets = clearTargets(m_drawFbo, false);
	if (targets.depth != nullptr) {
		VkClearValue value = {};
		value.depthStencil.depth = 1.0f;
		if (commands().isInPass(targets))
			commands().passCmd().clear_quad(0, wholeRect(*targets.depth), value, VK_IMAGE_ASPECT_DEPTH_BIT);
		else
			beginClearPass(targets, nullptr, &value.depthStencil.depth);
		++targets.depth->writes;
	}
	m_depthWrite = true;
	m_scissorTest = true;
}

/*---------------Apply-------------*/

bool StateCache::_calcRects(const PassTargets & _targets, VkViewport & _viewport, VkRect2D & _scissor) const
{
	const VkPhysicalDeviceLimits & limits = device().limits();
	const s32 maxWidth = static_cast<s32>(limits.maxViewportDimensions[0]);
	const s32 maxHeight = static_cast<s32>(limits.maxViewportDimensions[1]);
	const s32 width = std::min(m_viewport[2], maxWidth);
	const s32 height = std::min(m_viewport[3], maxHeight);
	if (width <= 0 || height <= 0)
		return false;
	const auto clampCoord = [&limits](s32 _coord, s32 _size) {
		return std::min(std::max(static_cast<f32>(_coord), limits.viewportBoundsRange[0]),
			limits.viewportBoundsRange[1] - static_cast<f32>(_size));
	};
	_viewport.x = clampCoord(m_viewport[0], width);
	_viewport.y = clampCoord(m_viewport[1], height);
	_viewport.width = static_cast<f32>(width);
	_viewport.height = static_cast<f32>(height);
	_viewport.minDepth = 0.0f;
	_viewport.maxDepth = 1.0f;

	s64 left = 0, top = 0;
	s64 right = std::numeric_limits<s32>::max(), bottom = right;
	for (const Texture * target : { _targets.color, _targets.depth }) {
		if (target == nullptr)
			continue;
		right = std::min<s64>(right, target->width);
		bottom = std::min<s64>(bottom, target->height);
	}
	if (m_scissorTest) {
		left = std::max<s64>(m_scissor[0], 0);
		top = std::max<s64>(m_scissor[1], 0);
		right = std::min(right, s64(m_scissor[0]) + m_scissor[2]);
		bottom = std::min(bottom, s64(m_scissor[1]) + m_scissor[3]);
	}
	if (left >= right || top >= bottom)
		return false;
	_scissor.offset = { static_cast<s32>(left), static_cast<s32>(top) };
	_scissor.extent = { static_cast<u32>(right - left), static_cast<u32>(bottom - top) };
	return true;
}

static bool isSuitable(const Texture & _texture, DummyKind _kind)
{
	switch (_kind) {
	case DummyKind::Integer: return _texture.format == VK_FORMAT_R32_UINT;
	case DummyKind::Multisample: return _texture.samples > 1;
	default: return _texture.samples == 1 && _texture.format != VK_FORMAT_R32_UINT;
	}
}

void StateCache::_collectTextures(PassTargets & _targets)
{
	Resources & res = resources();
	const bool depthIsWritten = m_depthTest && m_depthWrite;

	m_sampled.clear();
	for (const Program::Sampler & sampler : m_program->samplers()) {
		Texture * texture = sampler.unit < numTextureUnits ? res.texture(m_textures[sampler.unit]) : nullptr;
		if (texture == nullptr || !texture->image || !isSuitable(*texture, sampler.kind))
			texture = &res.dummy(sampler.kind);
		// A texture can't be read while it is written. The exception is a depth buffer with disabled writes.
		if (texture == _targets.color || (texture == _targets.depth && depthIsWritten)) {
			texture = blitter().snapshot(*texture);
			if (texture == nullptr)
				texture = &res.dummy(sampler.kind);
		} else if (texture == _targets.depth) {
			_targets.depthReadOnly = true;
		}
		m_sampled.push_back({ texture, sampler.binding });
	}

	m_storage.clear();
	for (const Program::Image & image : m_program->images()) {
		Texture * texture = image.unit < numImageUnits ? res.texture(m_images[image.unit]) : nullptr;
		if (texture == nullptr || !texture->image || texture == _targets.color ||
			(texture->image->get_create_info().usage & VK_IMAGE_USAGE_STORAGE_BIT) == 0)
			texture = &res.dummy(DummyKind::Storage);
		m_storage.push_back({ texture, image.binding });
	}
}

void StateCache::_prepareTextures(const PassTargets & _targets)
{
	Commands & cmds = commands();
	bool ready = cmds.isInPass(_targets);
	for (const BoundTexture & bound : m_sampled)
		ready = ready && (bound.texture->usage == Usage::Sampled || bound.texture == _targets.depth);
	// Fragment interlock orders accesses only inside of one render pass.
	for (const BoundTexture & bound : m_storage)
		ready = ready && bound.texture->usage == Usage::Storage && bound.texture->storagePass == cmds.passNumber();

	if (!ready) {
		Vulkan::CommandBuffer & cmd = cmds.cmd();
		for (const BoundTexture & bound : m_sampled) {
			if (bound.texture != _targets.depth)
				cmds.use(cmd, *bound.texture, Usage::Sampled);
		}
		for (const BoundTexture & bound : m_storage)
			cmds.use(cmd, *bound.texture, Usage::Storage);
		if (_targets.color != nullptr)
			cmds.use(cmd, *_targets.color, Usage::ColorTarget);
		if (_targets.depth != nullptr)
			cmds.use(cmd, *_targets.depth, _targets.depthReadOnly ? Usage::DepthReadOnly : Usage::DepthTarget);
		cmds.beginPass(_targets);
	}

	for (const BoundTexture & bound : m_sampled)
		cmds.touch(*bound.texture);
	for (const BoundTexture & bound : m_storage) {
		cmds.touch(*bound.texture);
		bound.texture->storagePass = cmds.passNumber();
	}
}

void StateCache::_bindTextures(Vulkan::CommandBuffer & _cmd, const PassTargets & _targets)
{
	for (const BoundTexture & bound : m_sampled) {
		const Vulkan::ImageView & view = bound.texture->image->get_view();
		const Usage usage = bound.texture == _targets.depth ? Usage::DepthReadOnly : Usage::Sampled;
		_cmd.set_sampler(bindings::textureSet, bound.binding, resources().sampler(*bound.texture));
		_cmd.set_texture(bindings::textureSet, bound.binding, view.get_float_view(), view.get_integer_view(),
			usageLayout(usage), view.get_cookie());
	}
	for (const BoundTexture & bound : m_storage) {
		const Vulkan::ImageView & view = bound.texture->image->get_view();
		_cmd.set_storage_texture(bindings::textureSet, bound.binding, view);
	}
}

static VkBlendFactor blendFactor(u32 _factor)
{
	switch (_factor) {
	case GL_ZERO: return VK_BLEND_FACTOR_ZERO;
	case GL_SRC_ALPHA: return VK_BLEND_FACTOR_SRC_ALPHA;
	case GL_DST_ALPHA: return VK_BLEND_FACTOR_DST_ALPHA;
	case GL_ONE_MINUS_SRC_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	case GL_CONSTANT_ALPHA: return VK_BLEND_FACTOR_CONSTANT_ALPHA;
	case GL_ONE_MINUS_CONSTANT_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
	}
	return VK_BLEND_FACTOR_ONE;
}

void StateCache::_applyState(Vulkan::CommandBuffer & _cmd, VkPrimitiveTopology _topology) const
{
	const bool triangles = _topology != VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
	_cmd.set_primitive_topology(_topology);

	VkCullModeFlags cull = VK_CULL_MODE_NONE;
	if (m_cull && triangles)
		cull = m_cullMode == GL_FRONT ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT;
	_cmd.set_cull_mode(cull);
	// Images have the row order of OpenGL, but the area of a triangle has the opposite sign in Vulkan.
	_cmd.set_front_face(VK_FRONT_FACE_CLOCKWISE);

	_cmd.set_depth_clamp(m_clampMode != ClampMode::ClippingEnabled && device().supportsDepthClamp());
	_cmd.set_depth_bias(m_polygonOffset);
	if (m_polygonOffset)
		_cmd.set_depth_bias(m_offsetUnits, m_offsetFactor);

	_cmd.set_depth_test(m_depthTest, m_depthTest && m_depthWrite);
	switch (m_depthTest ? m_depthFunc : GL_ALWAYS) {
	case GL_LEQUAL: _cmd.set_depth_compare(VK_COMPARE_OP_LESS_OR_EQUAL); break;
	case GL_ALWAYS: _cmd.set_depth_compare(VK_COMPARE_OP_ALWAYS); break;
	default: _cmd.set_depth_compare(VK_COMPARE_OP_LESS); break;
	}

	_cmd.set_blend_enable(m_blend);
	if (m_blend) {
		_cmd.set_blend_op(VK_BLEND_OP_ADD);
		_cmd.set_blend_factors(blendFactor(m_blendSrc), blendFactor(m_blendDst));
		_cmd.set_blend_constants(m_blendColor.data());
	}
}

Vulkan::CommandBuffer * StateCache::apply(VkPrimitiveTopology _topology)
{
	if (m_program == nullptr)
		return nullptr;
	if (m_cull && m_cullMode == GL_FRONT_AND_BACK && _topology != VK_PRIMITIVE_TOPOLOGY_LINE_LIST)
		return nullptr;

	PassTargets targets;
	targets.color = resources().colorOf(m_drawFbo);
	targets.depth = resources().depthOf(m_drawFbo);
	if (targets.color != nullptr && targets.depth != nullptr && targets.color->samples != targets.depth->samples)
		targets.depth = nullptr;
	if (targets.color == nullptr && targets.depth == nullptr)
		return nullptr;

	VkViewport viewport;
	VkRect2D scissor;
	if (!_calcRects(targets, viewport, scissor))
		return nullptr;

	_collectTextures(targets);
	_prepareTextures(targets);

	Commands & cmds = commands();
	Vulkan::CommandBuffer & cmd = cmds.passCmd();
	const bool newPass = m_setPass != cmds.passNumber();
	const bool newProgram = newPass || m_setProgram != m_program;
	if (newPass)
		cmd.set_opaque_state();
	if (newProgram)
		cmd.set_program(m_program->handle());
	m_setPass = cmds.passNumber();
	m_setProgram = m_program;

	_bindTextures(cmd, targets);
	_applyState(cmd, _topology);
	cmd.set_viewport(viewport);
	cmd.set_scissor(scissor);
	m_program->uploadUniforms(cmd, newProgram, m_clampMode == ClampMode::NoNearPlaneClipping);

	if (targets.color != nullptr)
		++targets.color->writes;
	if (targets.depth != nullptr && m_depthTest && m_depthWrite)
		++targets.depth->writes;
	return &cmd;
}

}
