#pragma once
#include <memory>
#include <unordered_map>
#include <Graphics/Context.h>
#include "metal_Resources.h"

namespace metal {

	// Copies rectangles between framebuffers with the rules of glBlitFramebuffer.
	class Blitter
	{
	public:
		bool init();
		void destroy();

		bool blit(const graphics::Context::BlitFramebuffersParams & _params);

		// Returns the texture itself, or its copy with one sample per texel. Null for depth, which can't be resolved.
		Texture * resolved(Texture & _texture);

	private:
		void _blit(Texture & _src, Texture & _dst, const graphics::Context::BlitFramebuffersParams & _params);
		void _copy(Texture & _src, Texture & _dst, const graphics::Context::BlitFramebuffersParams & _params);
		void _resolve(Texture & _src, Texture & _dst);
		void _draw(Texture & _src, Texture & _dst, const graphics::Context::BlitFramebuffersParams & _params);
		MTL::RenderPipelineState * _pipeline(const Texture & _src, const Texture & _dst);

		Ptr<MTL::Library> m_library;
		std::unordered_map<u32, Ptr<MTL::RenderPipelineState>> m_pipelines;
		Ptr<MTL::DepthStencilState> m_depthWrite;
		Ptr<MTL::SamplerState> m_samplers[2];	// nearest and linear
		std::unique_ptr<Texture> m_resolved;
	};

	Blitter & blitter();
}
