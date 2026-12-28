#pragma once
#include <Graphics/Context.h>
#include "d3d11_Constants.h"
#include "d3d11_Device.h"

namespace d3d11 {

	struct Texture;

	// Copies rectangles between framebuffers with the rules of glBlitFramebuffer.
	class Blitter
	{
	public:
		bool init();
		void destroy();

		bool blit(const graphics::Context::BlitFramebuffersParams & _params);

		// Copies the common part of two depth buffers of different sizes.
		void copyDepth(Texture & _src, Texture & _dst);

		// Returns the texture itself, or its copy with one sample per texel.
		Texture * resolved(Texture & _texture);

	private:
		struct BlitConstants
		{
			f32 srcOrigin[2]; f32 srcSize[2];	// in texture coordinates for color, in texels for depth
		};

		struct Target
		{
			ID3D11RenderTargetView * rtv = nullptr;
			ID3D11DepthStencilView * dsv = nullptr;
			ID3D11Resource * resource = nullptr;
			DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
			u32 width = 0;
			u32 height = 0;
			u32 samples = 1;
			bool isWindow = false;
		};

		bool _blit(Texture & _src, const Target & _dst, const graphics::Context::BlitFramebuffersParams & _params, bool _depth);
		void _draw(Texture & _src, const Target & _dst, const graphics::Context::BlitFramebuffersParams & _params, bool _depth);
		ComPtr<ID3D11PixelShader> _createPixelShader(const char * _source) const;

		ComPtr<ID3D11VertexShader> m_vs;
		ComPtr<ID3D11PixelShader> m_psColor;
		ComPtr<ID3D11PixelShader> m_psDepth;
		ComPtr<ID3D11PixelShader> m_psDepthMS;
		ComPtr<ID3D11PixelShader> m_psDepthAllSamples;
		ComPtr<ID3D11SamplerState> m_point;
		ComPtr<ID3D11SamplerState> m_linear;
		ComPtr<ID3D11RasterizerState> m_rasterizer;
		ComPtr<ID3D11DepthStencilState> m_depthOff;
		ComPtr<ID3D11DepthStencilState> m_depthWrite;
		ConstantBuffer<BlitConstants> m_constants;
		std::unique_ptr<Texture> m_resolve;
	};

	Blitter & blitter();
}
