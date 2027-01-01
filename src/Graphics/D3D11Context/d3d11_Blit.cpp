#include <Graphics/OpenGLContext/GLFunctions.h>
#include "d3d11_Blit.h"
#include "d3d11_Drawer.h"
#include "d3d11_Resources.h"
#include "d3d11_StateCache.h"

using namespace graphics;

namespace d3d11 {

Blitter & blitter()
{
	static Blitter * instance = new Blitter;
	return *instance;
}

static const char * blitConstantsHlsl =
	"cbuffer BlitConstants : register(b7) { float2 uSrcOrigin; float2 uSrcSize; };\n";

// The viewport is set to the destination rectangle, so the quad always covers it all.
static const char * blitVertexShader =
	"void main(uint id : SV_VertexID, out float4 pos : SV_Position, out float2 tc : TEXCOORD0) {\n"
	"  float2 corner = float2(id & 1, id >> 1);\n"
	"  pos = float4(corner.x*2.0 - 1.0, 1.0 - corner.y*2.0, 0.0, 1.0);\n"
	"  tc = uSrcOrigin + corner*uSrcSize;\n"
	"}\n";

static const char * blitColorShader =
	"Texture2D uTex : register(t0);\n"
	"SamplerState uSampler : register(s0);\n"
	"float4 main(float4 pos : SV_Position, float2 tc : TEXCOORD0) : SV_Target {\n"
	"  return uTex.SampleLevel(uSampler, tc, 0.0);\n"
	"}\n";

static const char * blitDepthShader =
	"Texture2D<float> uTex : register(t0);\n"
	"float main(float4 pos : SV_Position, float2 tc : TEXCOORD0) : SV_Depth {\n"
	"  return uTex.Load(int3(int2(floor(tc)), 0));\n"
	"}\n";

static const char * blitDepthShaderMS =
	"Texture2DMS<float> uTex : register(t0);\n"
	"float main(float4 pos : SV_Position, float2 tc : TEXCOORD0) : SV_Depth {\n"
	"  return uTex.Load(int2(floor(tc)), 0);\n"
	"}\n";

// Runs for each sample, so the target must have as many samples as the source.
// Texture coordinates have no "sample" modifier, so they still belong to the center of the pixel.
static const char * blitDepthShaderAllSamples =
	"Texture2DMS<float> uTex : register(t0);\n"
	"float main(float4 pos : SV_Position, float2 tc : TEXCOORD0, uint index : SV_SampleIndex) : SV_Depth {\n"
	"  return uTex.Load(int2(floor(tc)), index);\n"
	"}\n";

ComPtr<ID3D11PixelShader> Blitter::_createPixelShader(const char * _source) const
{
	ComPtr<ID3D11PixelShader> shader;
	if (ComPtr<ID3DBlob> code = device().compile(_source, "ps"))
		device().dev()->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader);
	return shader;
}

bool Blitter::init()
{
	ID3D11Device * dev = device().dev();

	if (ComPtr<ID3DBlob> code = device().compile(std::string(blitConstantsHlsl) + blitVertexShader, "vs"))
		dev->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &m_vs);
	m_psColor = _createPixelShader(blitColorShader);
	m_psDepth = _createPixelShader(blitDepthShader);
	m_psDepthMS = _createPixelShader(blitDepthShaderMS);
	m_psDepthAllSamples = _createPixelShader(blitDepthShaderAllSamples);

	D3D11_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sampler.MaxAnisotropy = 1;
	sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
	dev->CreateSamplerState(&sampler, &m_point);
	sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
	dev->CreateSamplerState(&sampler, &m_linear);

	D3D11_RASTERIZER_DESC rasterizer = {};
	rasterizer.FillMode = D3D11_FILL_SOLID;
	rasterizer.CullMode = D3D11_CULL_NONE;
	dev->CreateRasterizerState(&rasterizer, &m_rasterizer);

	D3D11_DEPTH_STENCIL_DESC depth = {};
	dev->CreateDepthStencilState(&depth, &m_depthOff);
	depth.DepthEnable = TRUE;
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
	dev->CreateDepthStencilState(&depth, &m_depthWrite);

	return m_vs && m_psColor && m_psDepth && m_psDepthMS && m_psDepthAllSamples && m_constants.init();
}

void Blitter::destroy()
{
	m_vs.Reset();
	m_psColor.Reset();
	m_psDepth.Reset();
	m_psDepthMS.Reset();
	m_psDepthAllSamples.Reset();
	m_point.Reset();
	m_linear.Reset();
	m_rasterizer.Reset();
	m_depthOff.Reset();
	m_depthWrite.Reset();
	m_constants.destroy();
	m_resolve.reset();
}

Texture * Blitter::resolved(Texture & _texture)
{
	if (_texture.samples == 1)
		return &_texture;
	// Depth can't be resolved. Shaders read its first sample.
	if (_texture.kind == TextureKind::Depth)
		return nullptr;
	if (!m_resolve || m_resolve->format != _texture.format ||
		m_resolve->width != _texture.width || m_resolve->height != _texture.height) {
		m_resolve.reset(new Texture);
		m_resolve->format = _texture.format;
		m_resolve->bytesPerTexel = _texture.bytesPerTexel;
		m_resolve->width = _texture.width;
		m_resolve->height = _texture.height;
		if (!resources().createTextureObject(*m_resolve, false, nullptr)) {
			m_resolve.reset();
			return nullptr;
		}
	}
	device().ctx()->ResolveSubresource(m_resolve->tex.Get(), 0, _texture.tex.Get(), 0, _texture.format);
	return m_resolve.get();
}

void Blitter::_draw(Texture & _src, const Target & _dst, const Context::BlitFramebuffersParams & _params, bool _depth)
{
	Texture * src = &_src;
	if (!_depth) {
		src = resolved(_src);
		if (src == nullptr)
			return;
	}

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
	if (x0 == x1 || y0 == y1)
		return;
	if (_dst.isWindow)
		std::swap(v0, v1);

	const f32 scaleU = _depth ? 1.0f : 1.0f / static_cast<f32>(src->width);
	const f32 scaleV = _depth ? 1.0f : 1.0f / static_cast<f32>(src->height);
	BlitConstants constants = {};
	constants.srcOrigin[0] = u0 * scaleU;
	constants.srcOrigin[1] = v0 * scaleV;
	constants.srcSize[0] = (u1 - u0) * scaleU;
	constants.srcSize[1] = (v1 - v0) * scaleV;
	m_constants.upload(constants);

	ID3D11DeviceContext * ctx = device().ctx();
	ID3D11ShaderResourceView * noViews[StateCache::numTextureUnits] = {};
	ctx->PSSetShaderResources(0, StateCache::numTextureUnits, noViews);
	ctx->OMSetRenderTargets(_depth ? 0 : 1, _depth ? nullptr : &_dst.rtv, _depth ? _dst.dsv : nullptr);

	D3D11_VIEWPORT viewport = {};
	viewport.TopLeftX = static_cast<f32>(x0);
	viewport.TopLeftY = static_cast<f32>(convert::topRow(y0, y1 - y0, _dst.isWindow, _dst.height));
	viewport.Width = static_cast<f32>(x1 - x0);
	viewport.Height = static_cast<f32>(y1 - y0);
	viewport.MaxDepth = 1.0f;
	ctx->RSSetViewports(1, &viewport);
	ctx->RSSetState(m_rasterizer.Get());
	ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
	ctx->OMSetDepthStencilState(_depth ? m_depthWrite.Get() : m_depthOff.Get(), 0);

	ID3D11Buffer * buffer = m_constants.buffer();
	ID3D11SamplerState * sampler = u32(_params.filter) == GL_LINEAR ? m_linear.Get() : m_point.Get();
	ID3D11PixelShader * ps = m_psColor.Get();
	if (_depth) {
		if (src->samples == 1)
			ps = m_psDepth.Get();
		else
			ps = src->samples == _dst.samples ? m_psDepthAllSamples.Get() : m_psDepthMS.Get();
	}
	ctx->VSSetConstantBuffers(7, 1, &buffer);
	ctx->VSSetShader(m_vs.Get(), nullptr, 0);
	ctx->PSSetShader(ps, nullptr, 0);
	ctx->PSSetShaderResources(0, 1, src->srv.GetAddressOf());
	ctx->PSSetSamplers(0, 1, &sampler);
	ctx->IASetInputLayout(nullptr);
	ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	ctx->Draw(4, 0);

	ctx->PSSetShaderResources(0, 1, noViews);
	state().invalidate();
	drawer().invalidate();
}

void Blitter::copyDepth(Texture & _src, Texture & _dst)
{
	if (!device().isCreated() || !_src.srv || !_dst.dsv)
		return;
	device().countBlit();

	Target target;
	target.dsv = _dst.dsv.Get();
	target.resource = _dst.tex.Get();
	target.format = _dst.format;
	target.width = _dst.width;
	target.height = _dst.height;
	target.samples = _dst.samples;

	// Rows of framebuffers go in the order of OpenGL, so the common part starts at the first row.
	Context::BlitFramebuffersParams params;
	params.srcX0 = params.srcY0 = params.dstX0 = params.dstY0 = 0;
	params.srcX1 = params.dstX1 = static_cast<s32>(std::min(_src.width, _dst.width));
	params.srcY1 = params.dstY1 = static_cast<s32>(std::min(_src.height, _dst.height));
	params.filter = textureParameters::FILTER_NEAREST;
	_draw(_src, target, params, true);
}

bool Blitter::_blit(Texture & _src, const Target & _dst, const Context::BlitFramebuffersParams & _params, bool _depth)
{
	const s32 width = _params.srcX1 - _params.srcX0;
	const s32 height = _params.srcY1 - _params.srcY0;
	const bool sameSize = width > 0 && height > 0 &&
		width == _params.dstX1 - _params.dstX0 && height == _params.dstY1 - _params.dstY0;
	const bool sameFormat = !_dst.isWindow && _dst.format == _src.format;
	const bool wholeTexture = sameSize && _dst.width == _src.width && _dst.height == _src.height &&
		_params.srcX0 == 0 && _params.srcY0 == 0 && _params.dstX0 == 0 && _params.dstY0 == 0 &&
		width >= static_cast<s32>(_src.width) && height >= static_cast<s32>(_src.height);
	ID3D11DeviceContext * ctx = device().ctx();

	if (_dst.resource == _src.tex.Get())
		return true;

	if (sameFormat && wholeTexture) {
		if (_dst.samples == _src.samples) {
			ctx->CopyResource(_dst.resource, _src.tex.Get());
			return true;
		}
		if (!_depth && _dst.samples == 1) {
			ctx->ResolveSubresource(_dst.resource, 0, _src.tex.Get(), 0, _src.format);
			return true;
		}
	}

	// Parts of depth buffers and of multisampled textures can't be copied directly.
	if (sameFormat && sameSize && !_depth && _dst.samples == 1 && _src.samples == 1) {
		// Clip the rectangle to both textures.
		const s32 left = std::max({ 0, -_params.srcX0, -_params.dstX0 });
		const s32 top = std::max({ 0, -_params.srcY0, -_params.dstY0 });
		const s32 right = std::min({ width, static_cast<s32>(_src.width) - _params.srcX0, static_cast<s32>(_dst.width) - _params.dstX0 });
		const s32 bottom = std::min({ height, static_cast<s32>(_src.height) - _params.srcY0, static_cast<s32>(_dst.height) - _params.dstY0 });
		if (left >= right || top >= bottom)
			return true;
		D3D11_BOX box;
		box.left = _params.srcX0 + left;
		box.top = _params.srcY0 + top;
		box.front = 0;
		box.right = _params.srcX0 + right;
		box.bottom = _params.srcY0 + bottom;
		box.back = 1;
		ctx->CopySubresourceRegion(_dst.resource, 0, _params.dstX0 + left, _params.dstY0 + top, 0, _src.tex.Get(), 0, &box);
		return true;
	}

	if (_depth ? _dst.dsv == nullptr : _dst.rtv == nullptr)
		return false;
	_draw(_src, _dst, _params, _depth);
	return true;
}

bool Blitter::blit(const Context::BlitFramebuffersParams & _params)
{
	state().bindFramebuffer(GL_READ_FRAMEBUFFER, u32(_params.readBuffer));
	state().bindFramebuffer(GL_DRAW_FRAMEBUFFER, u32(_params.drawBuffer));

	Resources & res = resources();
	const Framebuffer * src = res.framebuffer(u32(_params.readBuffer));
	const Framebuffer * dst = res.framebuffer(u32(_params.drawBuffer));
	const u32 mask = u32(_params.mask);

	device().countBlit();
	bool result = src != nullptr;
	if (src != nullptr && (mask & GL_COLOR_BUFFER_BIT) != 0) {
		Target target;
		if (dst == nullptr) {
			target.rtv = device().backBufferView();
			target.width = device().width();
			target.height = device().height();
			target.isWindow = true;
		} else if (Texture * texture = res.texture(dst->color)) {
			++texture->writes;
			target.rtv = texture->rtv.Get();
			target.resource = texture->tex.Get();
			target.format = texture->format;
			target.width = texture->width;
			target.height = texture->height;
			target.samples = texture->samples;
		}
		Texture * texture = res.texture(src->color);
		result = texture != nullptr && texture->tex && _blit(*texture, target, _params, false);
	}
	if (src != nullptr && dst != nullptr && (mask & GL_DEPTH_BUFFER_BIT) != 0) {
		Texture * srcDepth = res.texture(src->depth);
		Texture * dstDepth = res.texture(dst->depth);
		if (srcDepth != nullptr && dstDepth != nullptr && srcDepth->tex && dstDepth->tex) {
			res.flushDepth(*srcDepth);
			res.flushDepth(*dstDepth);
			++dstDepth->writes;
			Target target;
			target.dsv = dstDepth->dsv.Get();
			target.resource = dstDepth->tex.Get();
			target.format = dstDepth->format;
			target.width = dstDepth->width;
			target.height = dstDepth->height;
			target.samples = dstDepth->samples;
			_blit(*srcDepth, target, _params, true);
		}
	}

	// Blit ignores scissor and leaves it enabled.
	state().enable(GL_SCISSOR_TEST, true);
	return result;
}

}
