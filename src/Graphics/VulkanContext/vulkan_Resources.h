#pragma once
#include <memory>
#include <unordered_map>
#include <vector>
#include <Graphics/Context.h>
#include <Graphics/Parameters.h>
#include "vulkan_Commands.h"
#include "vulkan_Convert.h"

namespace vulkan {

	enum class TextureKind { Color, Depth };

	// Texture in terms of OpenGL. Row 0 is the bottom row of the picture.
	struct Texture
	{
		TextureKind kind = TextureKind::Color;
		Vulkan::ImageHandle image;
		VkFormat format = VK_FORMAT_UNDEFINED;
		u32 width = 0;
		u32 height = 0;
		u32 levels = 1;
		u32 samples = 1;
		u32 writes = 0;		// number of draws, clears and blits to this texture

		// Maintained by class Commands
		Usage usage = Usage::None;
		u64 submissionNumber = 0;
		// The last render pass, where the texture was used as a storage image
		u64 storagePass = 0;

		// Texture parameters. Defaults are those of OpenGL.
		u32 minFilter;
		u32 magFilter;
		u32 wrapS;
		u32 wrapT;
		u32 maxLevel = 1000;
		f32 maxAnisotropy = 1.0f;
		const Vulkan::Sampler * sampler = nullptr;	// owned by the sampler cache

		Texture();
	};

	struct Framebuffer
	{
		u32 color = 0;
		u32 depth = 0;
	};

	// Textures of these kinds are bound, when the core provides nothing suitable.
	enum class DummyKind { Float, Integer, Multisample, Storage, Count };

	// Handles of framebuffers and textures never overlap. The core sometimes
	// passes a handle of one kind where the other kind is expected.
	const u32 framebufferHandleBit = 0x40000000;

	class Resources
	{
	public:
		void init();
		void destroy();

		graphics::ObjectHandle createTexture();
		void deleteTexture(graphics::ObjectHandle _name);
		void init2DTexture(const graphics::Context::InitTextureParams & _params);
		void update2DTexture(const graphics::Context::UpdateTextureDataParams & _params);
		void setTextureParameters(const graphics::Context::TexParameters & _params);
		void initRenderbuffer(const graphics::Context::InitRenderbufferParams & _params);

		graphics::ObjectHandle createFramebuffer();
		void deleteFramebuffer(graphics::ObjectHandle _name);

		Texture * texture(u32 _handle) const
		{
			return _handle != 0 && _handle <= m_textures.size() ? m_textures[_handle - 1].get() : nullptr;
		}

		Framebuffer * framebuffer(u32 _handle) const
		{
			if ((_handle & framebufferHandleBit) == 0)
				return nullptr;
			const u32 index = _handle & ~framebufferHandleBit;
			return index < m_framebuffers.size() ? m_framebuffers[index].get() : nullptr;
		}

		// Textures of the framebuffer. The window is a framebuffer too. Null when there is none.
		Texture * colorOf(u32 _framebuffer) const;
		Texture * depthOf(u32 _framebuffer) const;

		const Vulkan::Sampler & sampler(Texture & _texture);
		const Vulkan::Sampler & blitSampler(bool _linear);
		Texture & dummy(DummyKind _kind);

		// The picture of the window. It is copied to the swap chain, when it is presented.
		void setWindowSize(u32 _width, u32 _height);
		Texture * window() const { return m_window.get(); }

		void setUnpackAlignment(s32 _alignment) { m_unpackAlignment = _alignment; }
		s32 getUnpackAlignment() const { return m_unpackAlignment; }

		// The nearest supported number of samples, which is not greater than requested.
		u32 supportedSamples(u32 _requested) const;

		bool createImage(Texture & _texture, bool _target);

	private:
		struct UploadFormat {
			VkFormat format;
			convert::Texels texels;
		};

		UploadFormat _uploadFormat(u32 _format, u32 _internalFormat, u32 _dataType) const;
		UploadFormat _uploadFormatFor(const Texture & _texture, u32 _format, u32 _dataType) const;
		// Rows and columns outside of the texture are skipped.
		void _upload(Texture & _texture, u32 _level, u32 _x, u32 _y, u32 _width, u32 _height,
			convert::Texels _texels, const void * _data, bool _discard);
		const Vulkan::Sampler & _sampler(const Vulkan::SamplerCreateInfo & _info);

		std::vector<std::unique_ptr<Texture>> m_textures;
		std::vector<u32> m_freeTextures;
		std::vector<std::unique_ptr<Framebuffer>> m_framebuffers;
		std::vector<u32> m_freeFramebuffers;
		std::unordered_map<u64, Vulkan::SamplerHandle> m_samplers;
		std::unique_ptr<Texture> m_dummies[static_cast<u32>(DummyKind::Count)];
		std::unique_ptr<Texture> m_window;
		s32 m_unpackAlignment = 4;
		bool m_has5551 = false;
		bool m_has4444 = false;
		bool m_has565 = false;
	};

	Resources & resources();
}
