#pragma once
#include <array>
#include <Graphics/Context.h>
#include <Graphics/Parameters.h>
#include "vulkan_Commands.h"

namespace vulkan {

	class Program;

	// Keeps the state in terms of the core and applies it right before a draw call.
	class StateCache
	{
	public:
		static const u32 numTextureUnits = 32;
		static const u32 numImageUnits = 8;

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
		void setBlendColor(const f32 _color[4]) { std::copy(_color, _color + 4, m_blendColor.begin()); }
		void setViewport(s32 _x, s32 _y, s32 _width, s32 _height) { m_viewport = { _x, _y, _width, _height }; }
		void setScissor(s32 _x, s32 _y, s32 _width, s32 _height) { m_scissor = { _x, _y, _width, _height }; }

		void bindTexture(u32 _unit, u32 _handle);
		void bindImage(u32 _unit, u32 _handle);
		void bindFramebuffer(u32 _target, u32 _handle);
		u32 drawFramebuffer() const { return m_drawFbo; }
		u32 readFramebuffer() const { return m_readFbo; }

		void textureDeleted(u32 _handle);
		void framebufferDeleted(u32 _handle);
		void programDeleted(const Program * _program);

		void setProgram(Program * _program) { m_program = _program; }

		void clearColor(const f32 _color[4]);
		void clearDepth();

		// Starts a render pass and sets all the state for a draw call.
		// Returns nullptr when there is nothing to draw.
		Vulkan::CommandBuffer * apply(VkPrimitiveTopology _topology);

	private:
		typedef std::array<s32, 4> Rect;

		struct BoundTexture
		{
			Texture * texture;
			u32 binding;
		};

		bool _calcRects(const PassTargets & _targets, VkViewport & _viewport, VkRect2D & _scissor) const;
		void _collectTextures(PassTargets & _targets);
		void _prepareTextures(const PassTargets & _targets);
		void _bindTextures(Vulkan::CommandBuffer & _cmd, const PassTargets & _targets);
		void _applyState(Vulkan::CommandBuffer & _cmd, VkPrimitiveTopology _topology) const;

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
		std::array<f32, 4> m_blendColor{};
		f32 m_offsetFactor = 0.0f;
		f32 m_offsetUnits = 0.0f;
		graphics::ClampMode m_clampMode = graphics::ClampMode::ClippingEnabled;
		Rect m_viewport{};
		Rect m_scissor{};
		std::array<u32, numTextureUnits> m_textures{};
		std::array<u32, numImageUnits> m_images{};
		u32 m_drawFbo = 0;
		u32 m_readFbo = 0;
		Program * m_program = nullptr;

		// State of the command buffer
		const Program * m_setProgram = nullptr;
		u64 m_setPass = 0;

		// Textures of the current draw call
		std::vector<BoundTexture> m_sampled;
		std::vector<BoundTexture> m_storage;
	};

	StateCache & state();
}
