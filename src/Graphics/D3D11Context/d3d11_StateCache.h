#pragma once
#include <array>
#include <map>
#include <Graphics/Context.h>
#include <Graphics/Parameters.h>
#include "d3d11_Device.h"

namespace d3d11 {

	struct Texture;

	// Shaders of one program. Objects are owned by the program.
	struct GpuProgram
	{
		ID3D11VertexShader * vs = nullptr;
		ID3D11InputLayout * layout = nullptr;
		ID3D11PixelShader * ps = nullptr;
	};

	// Keeps the state in terms of the core and converts it to D3D11 objects right before a draw call.
	class StateCache
	{
	public:
		static const u32 numTextureUnits = 8;
		static const u32 firstImageUnit = 2;
		static const u32 numImageUnits = 2;

		void init();
		void destroy();

		// Forget what is set in the device context. Must be called after any direct use of it.
		void invalidate();

		void enable(u32 _parameter, bool _enable);
		bool isEnabled(u32 _parameter) const;
		void setCullFace(u32 _mode) { m_cullMode = _mode; }
		void setDepthWrite(bool _enable) { m_depthWrite = _enable; }
		void setDepthCompare(u32 _mode) { m_depthFunc = _mode; }
		void setClampMode(graphics::ClampMode _mode) { m_clampMode = _mode; }
		graphics::ClampMode getClampMode() const { return m_clampMode; }
		void setPolygonOffset(f32 _factor, f32 _units) { m_offsetFactor = _factor; m_offsetUnits = _units; }
		void setBlending(u32 _src, u32 _dst) { m_blendSrc = _src; m_blendDst = _dst; }
		void setBlendColor(f32 _alpha) { m_blendAlpha = _alpha; }
		void setViewport(s32 _x, s32 _y, s32 _width, s32 _height) { m_viewport = { _x, _y, _width, _height }; }
		void setScissor(s32 _x, s32 _y, s32 _width, s32 _height) { m_scissor = { _x, _y, _width, _height }; }

		void bindTexture(u32 _unit, u32 _handle);
		void bindImage(u32 _unit, u32 _handle);
		void bindFramebuffer(u32 _target, u32 _handle);
		u32 drawFramebuffer() const { return m_drawFbo; }
		u32 readFramebuffer() const { return m_readFbo; }
		bool isTargetWindow() const { return m_drawFbo == 0; }

		void textureDeleted(u32 _handle);
		void textureChanged(u32 _handle);
		void samplerChanged(u32 _handle) {}
		void framebufferDeleted(u32 _handle);

		void setProgram(const GpuProgram * _program) { m_program = _program; }
		const GpuProgram * program() const { return m_program; }

		void clearColor(const f32 _color[4]);
		void clearDepth();

		// Sets all the state for a draw call. Returns false when there is nothing to draw.
		bool apply(bool _triangles);

		// Render targets are unbound by presentation.
		void targetsUnbound() { m_targetsValid = false; }

	private:
		typedef std::array<s32, 4> Rect;

		void _syncDepth();
		void _applyTargetsAndTextures();
		void _applyRasterizer(bool _triangles);
		void _applyBlend();
		void _applyDepth();
		void _applyViewport();

		// State of the core
		bool m_blend = false;
		bool m_cull = false;
		bool m_depthTest = false;
		bool m_depthWrite = true;
		bool m_polygonOffset = false;
		bool m_scissorTest = false;
		u32 m_otherEnables = 0;
		u32 m_cullMode = 0;
		u32 m_depthFunc = 0;
		u32 m_blendSrc = 0;
		u32 m_blendDst = 0;
		f32 m_blendAlpha = 0.0f;
		f32 m_offsetFactor = 0.0f;
		f32 m_offsetUnits = 0.0f;
		graphics::ClampMode m_clampMode = graphics::ClampMode::ClippingEnabled;
		Rect m_viewport{};
		Rect m_scissor{};
		std::array<u32, numTextureUnits> m_textures{};
		std::array<u32, numImageUnits> m_images{};
		u32 m_drawFbo = 0;
		u32 m_readFbo = 0;
		const GpuProgram * m_program = nullptr;

		// State of the device context
		bool m_targetsValid = false;
		bool m_stateValid = false;
		GpuProgram m_setProgram;
		std::array<ID3D11ShaderResourceView *, numTextureUnits> m_setViews{};
		std::array<ID3D11SamplerState *, numTextureUnits> m_setSamplers{};
		ID3D11RenderTargetView * m_setRtv = nullptr;
		ID3D11DepthStencilView * m_setDsv = nullptr;
		std::array<ID3D11UnorderedAccessView *, numImageUnits> m_setUavs{};
		ID3D11RasterizerState * m_setRasterizer = nullptr;
		ID3D11BlendState * m_setBlend = nullptr;
		f32 m_setBlendAlpha = 0.0f;
		ID3D11DepthStencilState * m_setDepth = nullptr;
		D3D11_VIEWPORT m_setViewport{};
		D3D11_RECT m_setScissor{};

		std::map<std::array<u32, 3>, ComPtr<ID3D11RasterizerState>> m_rasterizers;
		std::map<u32, ComPtr<ID3D11BlendState>> m_blends;
		std::map<u32, ComPtr<ID3D11DepthStencilState>> m_depths;
	};

	StateCache & state();
}
