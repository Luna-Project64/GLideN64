#include <cstring>
#include <Config.h>
#include <Graphics/OpenGLContext/GLFunctions.h>
#include "d3d11_StateCache.h"
#include "d3d11_Resources.h"

using namespace graphics;

namespace d3d11 {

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

void StateCache::invalidate()
{
	m_targetsValid = false;
	m_stateValid = false;
}

void StateCache::enable(u32 _parameter, bool _enable)
{
	switch (_parameter) {
	case GL_BLEND: m_blend = _enable; break;
	case GL_CULL_FACE: m_cull = _enable; break;
	case GL_DEPTH_TEST: m_depthTest = _enable; break;
	case GL_POLYGON_OFFSET_FILL: m_polygonOffset = _enable; break;
	case GL_SCISSOR_TEST: m_scissorTest = _enable; break;
	// Dithering does not exist in D3D11. Depth clamp and clip distance are set by the clamp mode.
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
	if (_unit >= firstImageUnit && _unit < firstImageUnit + numImageUnits)
		m_images[_unit - firstImageUnit] = _handle;
}

void StateCache::bindFramebuffer(u32 _target, u32 _handle)
{
	if (_target != GL_READ_FRAMEBUFFER)
		m_drawFbo = _handle;
	if (_target != GL_DRAW_FRAMEBUFFER)
		m_readFbo = _handle;
}

void StateCache::textureChanged(u32)
{
	// Views are compared by address, and a new view may get the address of the old one.
	invalidate();
}

void StateCache::textureDeleted(u32 _handle)
{
	for (u32 & texture : m_textures) {
		if (texture == _handle)
			texture = 0;
	}
	for (u32 & image : m_images) {
		if (image == _handle)
			image = 0;
	}
	invalidate();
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
	ID3D11RenderTargetView * rtv = nullptr;
	if (isTargetWindow())
		rtv = device().backBufferView();
	else if (const Framebuffer * fbo = resources().framebuffer(m_drawFbo)) {
		if (Texture * texture = resources().texture(fbo->color)) {
			rtv = texture->rtv.Get();
			++texture->writes;
		}
	}
	if (rtv != nullptr)
		device().ctx()->ClearRenderTargetView(rtv, _color);
	m_scissorTest = true;
}

void StateCache::clearDepth()
{
	if (const Framebuffer * fbo = resources().framebuffer(m_drawFbo)) {
		Texture * texture = resources().syncDepth(*fbo, true);
		if (texture != nullptr && texture->dsv) {
			device().ctx()->ClearDepthStencilView(texture->dsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);
			resources().depthWritten(*texture);
		}
	}
	m_depthWrite = true;
	m_scissorTest = true;
}

/*---------------Apply-------------*/

bool StateCache::apply(bool _triangles)
{
	if (m_program == nullptr || m_program->ps == nullptr || m_program->vs == nullptr)
		return false;
	if (_triangles && m_cull && m_cullMode == GL_FRONT_AND_BACK)
		return false;

	_syncDepth();

	if (!m_stateValid) {
		ID3D11DeviceContext * ctx = device().ctx();
		m_setProgram = GpuProgram();
		m_setViews.fill(nullptr);
		m_setSamplers.fill(nullptr);
		ID3D11ShaderResourceView * views[numTextureUnits] = {};
		ID3D11SamplerState * samplers[numTextureUnits] = {};
		ctx->PSSetShaderResources(0, numTextureUnits, views);
		ctx->PSSetSamplers(0, numTextureUnits, samplers);
		m_setRasterizer = nullptr;
		m_setBlend = nullptr;
		m_setDepth = nullptr;
		m_setViewport = D3D11_VIEWPORT();
		m_setScissor = D3D11_RECT();
	}

	ID3D11DeviceContext * ctx = device().ctx();
	if (m_program->vs != m_setProgram.vs)
		ctx->VSSetShader(m_program->vs, nullptr, 0);
	if (m_program->layout != m_setProgram.layout)
		ctx->IASetInputLayout(m_program->layout);
	if (m_program->ps != m_setProgram.ps)
		ctx->PSSetShader(m_program->ps, nullptr, 0);
	m_setProgram = *m_program;

	_applyTargetsAndTextures();
	_applyRasterizer(_triangles);
	_applyBlend();
	_applyDepth();
	_applyViewport();
	m_stateValid = true;
	return true;
}

void StateCache::_syncDepth()
{
	Resources & res = resources();
	const Texture * written = nullptr;
	const Framebuffer * fbo = res.framebuffer(m_drawFbo);
	if (fbo != nullptr && m_depthTest) {
		const Texture * depth = res.syncDepth(*fbo, false);
		if (m_depthWrite)
			written = depth;
	}
	for (const u32 handle : m_textures) {
		Texture * texture = res.texture(handle);
		// Reading of the depth buffer, which is being written, is undefined. Don't copy it for each draw.
		if (texture != nullptr && texture->newestDepth != nullptr && texture->newestDepth != written)
			res.flushDepth(*texture);
	}
}

void StateCache::_applyTargetsAndTextures()
{
	ID3D11DeviceContext * ctx = device().ctx();
	Resources & res = resources();

	u32 colorHandle = 0, depthHandle = 0;
	ID3D11RenderTargetView * rtv = nullptr;
	Texture * depth = nullptr;
	if (isTargetWindow())
		rtv = device().backBufferView();
	else if (const Framebuffer * fbo = res.framebuffer(m_drawFbo)) {
		colorHandle = fbo->color;
		depthHandle = fbo->depth;
		if (Texture * color = res.texture(colorHandle)) {
			rtv = color->rtv.Get();
			++color->writes;
		}
		depth = res.depthFor(*fbo);
		if (depth != res.texture(depthHandle))
			depthHandle = 0;
		if (depth != nullptr && m_depthTest && m_depthWrite)
			res.depthWritten(*depth);
	}

	// A texture can't be read while it is written. The exception is
	// a depth buffer with disabled writes: it has a special view for that.
	const bool depthReadOnly = !(m_depthTest && m_depthWrite);
	bool depthIsRead = false;
	std::array<ID3D11ShaderResourceView *, numTextureUnits> views{};
	std::array<ID3D11SamplerState *, numTextureUnits> samplers{};
	for (u32 i = 0; i < numTextureUnits; ++i) {
		Texture * texture = res.texture(m_textures[i]);
		if (texture == nullptr)
			continue;
		samplers[i] = res.sampler(*texture);
		if (m_textures[i] == colorHandle)
			continue;
		if (m_textures[i] == depthHandle) {
			if (!depthReadOnly || !depth->dsvReadOnly)
				continue;
			depthIsRead = true;
		}
		views[i] = texture->srv.Get();
	}
	ID3D11DepthStencilView * dsv = nullptr;
	if (depth != nullptr)
		dsv = depthIsRead ? depth->dsvReadOnly.Get() : depth->dsv.Get();

	std::array<ID3D11UnorderedAccessView *, numImageUnits> uavs{};
	for (u32 i = 0; i < numImageUnits; ++i) {
		const Texture * image = res.texture(m_images[i]);
		if (image != nullptr && m_images[i] != colorHandle)
			uavs[i] = image->uav.Get();
	}

	const bool targetsChanged = !m_targetsValid || rtv != m_setRtv || dsv != m_setDsv || uavs != m_setUavs;
	if (targetsChanged) {
		// Free textures, which become render targets.
		for (u32 i = 0; i < numTextureUnits; ++i) {
			if (m_setViews[i] != nullptr && m_setViews[i] != views[i]) {
				m_setViews[i] = nullptr;
				ctx->PSSetShaderResources(i, 1, &m_setViews[i]);
			}
		}
		if (uavs[0] != nullptr || uavs[1] != nullptr || m_setUavs[0] != nullptr || m_setUavs[1] != nullptr)
			ctx->OMSetRenderTargetsAndUnorderedAccessViews(1, &rtv, dsv, firstImageUnit, numImageUnits, uavs.data(), nullptr);
		else
			ctx->OMSetRenderTargets(1, &rtv, dsv);
		m_setRtv = rtv;
		m_setDsv = dsv;
		m_setUavs = uavs;
		m_targetsValid = true;
	}

	for (u32 i = 0; i < numTextureUnits; ++i) {
		if (views[i] != m_setViews[i]) {
			ctx->PSSetShaderResources(i, 1, &views[i]);
			m_setViews[i] = views[i];
		}
		if (samplers[i] != m_setSamplers[i]) {
			ctx->PSSetSamplers(i, 1, &samplers[i]);
			m_setSamplers[i] = samplers[i];
		}
	}
}

void StateCache::_applyRasterizer(bool _triangles)
{
	D3D11_CULL_MODE cull = D3D11_CULL_NONE;
	if (m_cull && _triangles) {
		cull = m_cullMode == GL_FRONT ? D3D11_CULL_FRONT : D3D11_CULL_BACK;
		// The window is mirrored, so is the winding order.
		if (isTargetWindow())
			cull = cull == D3D11_CULL_FRONT ? D3D11_CULL_BACK : D3D11_CULL_FRONT;
	}
	const bool depthClip = m_clampMode == ClampMode::ClippingEnabled;
	const f32 factor = m_polygonOffset ? m_offsetFactor : 0.0f;
	const f32 units = m_polygonOffset ? m_offsetUnits : 0.0f;

	std::array<u32, 3> key;
	key[0] = u32(cull) | (depthClip ? 8 : 0) | (m_scissorTest ? 16 : 0);
	memcpy(&key[1], &factor, sizeof(factor));
	memcpy(&key[2], &units, sizeof(units));

	ComPtr<ID3D11RasterizerState> & rasterizer = m_rasterizers[key];
	if (!rasterizer) {
		D3D11_RASTERIZER_DESC desc = {};
		desc.FillMode = D3D11_FILL_SOLID;
		desc.CullMode = cull;
		desc.FrontCounterClockwise = FALSE;
		desc.DepthBias = static_cast<INT>(units);
		desc.SlopeScaledDepthBias = factor;
		desc.DepthClipEnable = depthClip;
		desc.ScissorEnable = m_scissorTest;
		desc.MultisampleEnable = config.video.multisampling > 0;
		const HRESULT hr = device().dev()->CreateRasterizerState(&desc, &rasterizer);
		if (FAILED(hr))
			logFailure("CreateRasterizerState", hr);
	}
	if (rasterizer.Get() != m_setRasterizer) {
		m_setRasterizer = rasterizer.Get();
		device().ctx()->RSSetState(m_setRasterizer);
	}
}

static D3D11_BLEND colorBlend(u32 _factor)
{
	switch (_factor) {
	case GL_ZERO: return D3D11_BLEND_ZERO;
	case GL_SRC_ALPHA: return D3D11_BLEND_SRC_ALPHA;
	case GL_DST_ALPHA: return D3D11_BLEND_DEST_ALPHA;
	case GL_ONE_MINUS_SRC_ALPHA: return D3D11_BLEND_INV_SRC_ALPHA;
	// The blend factor has alpha in all its components.
	case GL_CONSTANT_ALPHA: return D3D11_BLEND_BLEND_FACTOR;
	case GL_ONE_MINUS_CONSTANT_ALPHA: return D3D11_BLEND_INV_BLEND_FACTOR;
	}
	return D3D11_BLEND_ONE;
}

void StateCache::_applyBlend()
{
	const D3D11_BLEND src = colorBlend(m_blendSrc);
	const D3D11_BLEND dst = colorBlend(m_blendDst);
	const u32 key = m_blend ? (1 | (u32(src) << 8) | (u32(dst) << 16)) : 0;

	ComPtr<ID3D11BlendState> & blend = m_blends[key];
	if (!blend) {
		D3D11_BLEND_DESC desc = {};
		D3D11_RENDER_TARGET_BLEND_DESC & target = desc.RenderTarget[0];
		target.BlendEnable = m_blend;
		target.SrcBlend = target.SrcBlendAlpha = src;
		target.DestBlend = target.DestBlendAlpha = dst;
		target.BlendOp = target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
		target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
		const HRESULT hr = device().dev()->CreateBlendState(&desc, &blend);
		if (FAILED(hr))
			logFailure("CreateBlendState", hr);
	}
	if (blend.Get() != m_setBlend || m_blendAlpha != m_setBlendAlpha) {
		m_setBlend = blend.Get();
		m_setBlendAlpha = m_blendAlpha;
		const f32 factor[4] = { m_blendAlpha, m_blendAlpha, m_blendAlpha, m_blendAlpha };
		device().ctx()->OMSetBlendState(m_setBlend, factor, 0xFFFFFFFF);
	}
}

void StateCache::_applyDepth()
{
	const u32 key = m_depthTest ? (1 | (m_depthWrite ? 2 : 0) | (m_depthFunc << 2)) : 0;
	ComPtr<ID3D11DepthStencilState> & depth = m_depths[key];
	if (!depth) {
		D3D11_DEPTH_STENCIL_DESC desc = {};
		desc.DepthEnable = m_depthTest;
		desc.DepthWriteMask = m_depthWrite ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
		switch (m_depthFunc) {
		case GL_LEQUAL: desc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL; break;
		case GL_ALWAYS: desc.DepthFunc = D3D11_COMPARISON_ALWAYS; break;
		default: desc.DepthFunc = D3D11_COMPARISON_LESS; break;
		}
		const HRESULT hr = device().dev()->CreateDepthStencilState(&desc, &depth);
		if (FAILED(hr))
			logFailure("CreateDepthStencilState", hr);
	}
	if (depth.Get() != m_setDepth) {
		m_setDepth = depth.Get();
		device().ctx()->OMSetDepthStencilState(m_setDepth, 0);
	}
}

void StateCache::_applyViewport()
{
	const bool window = isTargetWindow();
	const u32 windowHeight = device().height();
	const auto clampCoord = [](s32 _v) { return std::min(std::max(_v, -32768), 32767); };

	{
		const s32 width = std::min(std::max(m_viewport[2], 0), 16384);
		const s32 height = std::min(std::max(m_viewport[3], 0), 16384);
		D3D11_VIEWPORT viewport;
		viewport.TopLeftX = static_cast<f32>(clampCoord(m_viewport[0]));
		viewport.TopLeftY = static_cast<f32>(clampCoord(convert::topRow(m_viewport[1], height, window, windowHeight)));
		viewport.Width = static_cast<f32>(width);
		viewport.Height = static_cast<f32>(height);
		viewport.MinDepth = 0.0f;
		viewport.MaxDepth = 1.0f;
		if (memcmp(&viewport, &m_setViewport, sizeof(viewport)) != 0) {
			m_setViewport = viewport;
			device().ctx()->RSSetViewports(1, &viewport);
		}
	}

	{
		const s32 width = std::max(m_scissor[2], 0);
		const s32 height = std::max(m_scissor[3], 0);
		const s32 top = convert::topRow(m_scissor[1], height, window, windowHeight);
		D3D11_RECT rect;
		rect.left = std::max(m_scissor[0], 0);
		rect.top = std::max(top, 0);
		rect.right = std::max(m_scissor[0] + width, 0);
		rect.bottom = std::max(top + height, 0);
		if (memcmp(&rect, &m_setScissor, sizeof(rect)) != 0) {
			m_setScissor = rect;
			device().ctx()->RSSetScissorRects(1, &rect);
		}
	}
}

}
