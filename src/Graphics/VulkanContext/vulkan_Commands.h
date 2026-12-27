#pragma once
#include <memory>
#include "vulkan_Device.h"

namespace vulkan {

	struct Texture;

	// What a texture is used for. Defines its layout and synchronization.
	enum class Usage {
		None,			// has no content yet
		Sampled,
		ColorTarget,
		DepthTarget,
		DepthReadOnly,	// depth buffer without writes, which can be sampled
		Storage,
		TransferSrc,
		TransferDst
	};

	VkImageLayout usageLayout(Usage _usage);

	// Commands of one submission. Keeps the fence, which is known only after the submission.
	struct Submission
	{
		Vulkan::Fence fence;
		bool submitted = false;
	};

	struct PassTargets
	{
		Texture * color = nullptr;
		Texture * depth = nullptr;
		bool depthReadOnly = false;

		bool operator==(const PassTargets & _other) const;
	};

	// Records commands, tracks layouts of textures and render passes.
	class Commands
	{
	public:
		void destroy();

		// Command buffer outside of a render pass.
		Vulkan::CommandBuffer & cmd();

		// Command buffer to update the texture. Updates of textures, which are not used since the last
		// submission, are executed before all other commands, so they don't break the render pass.
		Vulkan::CommandBuffer & updateCmd(const Texture & _texture);

		// Makes the texture ready for the usage. Must be called with the result of cmd() or updateCmd().
		// _discard means that all the content will be replaced.
		void use(Vulkan::CommandBuffer & _cmd, Texture & _texture, Usage _usage, bool _discard = false);

		// Tells that the texture is used by the current pass without a change of its usage.
		void touch(Texture & _texture);

		// Textures of the pass must be ready for that. Null means load.
		void beginPass(const PassTargets & _targets, const VkClearColorValue * _color = nullptr, const f32 * _depth = nullptr);
		void endPass();
		bool isInPass() const { return m_inPass; }
		bool isInPass(const PassTargets & _targets) const { return m_inPass && m_targets == _targets; }
		// Every pass has its own number. Bindings of a command buffer are lost, when a new pass begins.
		u64 passNumber() const { return m_passNumber; }
		// Valid only inside of the pass.
		Vulkan::CommandBuffer & passCmd() { return *m_main; }

		std::shared_ptr<Submission> current();
		void submit();
		void wait(Submission & _submission);

		void textureReleased(const Texture & _texture);

	private:
		void _clearContent(Vulkan::CommandBuffer & _cmd, Texture & _texture);
		void _barrier(Vulkan::CommandBuffer & _cmd, Texture & _texture, Usage _usage, bool _discard);

		Vulkan::CommandBufferHandle m_updates;
		Vulkan::CommandBufferHandle m_main;
		std::shared_ptr<Submission> m_submission;
		PassTargets m_targets;
		u64 m_submissionNumber = 1;
		u64 m_passNumber = 1;
		bool m_inPass = false;
	};

	Commands & commands();
}
