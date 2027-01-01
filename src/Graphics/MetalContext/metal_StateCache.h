#pragma once
#include <array>
#include <unordered_map>
#include <Graphics/Context.h>
#include <Graphics/Parameters.h>
#include <Graphics/NativeCommon/native_Constants.h>
#include "metal_Commands.h"
#include "metal_Program.h"

namespace metal {

	// Keeps the state in terms of the core and sets it right before a draw call.
	class StateCache
	{
	public:
		void init();
		void destroy();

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
		void bindFramebuffer(u32 _target, u32 _handle);
		u32 readFramebuffer() const { return m_readFbo; }

		void textureDeleted(u32 _handle);
		void framebufferDeleted(u32 _handle);

		void setProgram(Program * _program) { m_program = _program; }
		const Program * program() const { return m_program; }

		void clearColor(const f32 _color[4]);
		void clearDepth();

		// Sets all the state for a draw call. Returns nullptr when there is nothing to draw.
		MTL::RenderCommandEncoder * apply(bool _triangles);

	private:
		typedef std::array<s32, 4> Rect;

		// State of the current pass
		struct PassState
		{
			MTL::RenderPipelineState * pipeline = nullptr;
			std::array<MTL::Texture *, numTextureUnits> textures{};
			std::array<MTL::SamplerState *, numSamplers> samplers{};
			MTL::DepthStencilState * depth = nullptr;
			MTL::CullMode cull = MTL::CullModeNone;
			MTL::DepthClipMode clip = MTL::DepthClipModeClip;
			f32 offsetFactor = 0.0f;
			f32 offsetUnits = 0.0f;
			f32 blendAlpha = 0.0f;
			Rect viewport{};
			Rect scissor{};
			bool constantsValid = false;
			native::Constants constants;
		};

		PassTargets _targets() const;
		bool _clipScissor(const PassTargets & _targets, Rect & _rect) const;
		MTL::DepthStencilState * _depthState(bool _test, bool _write);
		void _applyConstants(MTL::RenderCommandEncoder * _encoder);

		// State of the core
		bool m_blend = false;
		bool m_cull = false;
		bool m_depthTest = false;
		bool m_depthWrite = true;
		bool m_polygonOffset = false;
		bool m_scissorTest = false;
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
		u32 m_drawFbo = 0;
		u32 m_readFbo = 0;
		Program * m_program = nullptr;

		u64 m_passNumber = 0;
		PassState m_set;
		std::unordered_map<u32, Ptr<MTL::DepthStencilState>> m_depths;
	};

	StateCache & state();
}
