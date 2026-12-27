#pragma once
#include <memory>
#include <Graphics/Context.h>
#include "vulkan_Resources.h"

namespace vulkan {

	// Copies rectangles between framebuffers with the rules of glBlitFramebuffer.
	class Blitter
	{
	public:
		bool init();
		void destroy();

		bool blit(const graphics::Context::BlitFramebuffersParams & _params);

		// Returns the texture itself, or its copy with one sample per texel. Null for depth, which can't be resolved.
		Texture * resolved(Texture & _texture);

		// Returns a copy of the texture, to read it while the texture itself is written.
		Texture * snapshot(Texture & _texture);

	private:
		static Texture * _createCopy(std::unique_ptr<Texture> & _copy, const Texture & _texture, u32 _samples);
		void _blit(Texture & _src, Texture & _dst, const graphics::Context::BlitFramebuffersParams & _params);
		void _copy(Texture & _src, Texture & _dst, const graphics::Context::BlitFramebuffersParams & _params);
		void _resolve(Texture & _src, Texture & _dst);
		void _draw(Texture & _src, Texture & _dst, const graphics::Context::BlitFramebuffersParams & _params);

		Vulkan::Program * m_color = nullptr;
		Vulkan::Program * m_depth = nullptr;
		Vulkan::Program * m_depthMS = nullptr;
		std::unique_ptr<Texture> m_resolved;
		std::unique_ptr<Texture> m_snapshots[2];	// color and depth
	};

	Blitter & blitter();
}
