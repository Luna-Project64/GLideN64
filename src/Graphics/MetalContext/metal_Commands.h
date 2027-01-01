#pragma once
#include <array>
#include <deque>
#include <Types.h>
#include "metal_Api.h"

namespace metal {

	struct Texture;

	const u32 numColorTargets = 3;	// color and two depth images for N64 Depth Compare

	struct PassTargets
	{
		std::array<Texture *, numColorTargets> color{};
		Texture * depth = nullptr;

		bool operator==(const PassTargets & _other) const { return color == _other.color && depth == _other.depth; }
		bool contains(const Texture & _texture) const;
		// Textures may have different sizes, then only their common part is drawn.
		u32 width() const;
		u32 height() const;
	};

	// Records commands. A pass starts when the first draw call needs it and lasts until something else is done.
	class Commands
	{
	public:
		// Memory, which is written by the CPU and is read by the GPU once.
		struct Allocation
		{
			MTL::Buffer * buffer = nullptr;
			u32 offset = 0;
			u8 * data = nullptr;
		};

		void destroy();

		MTL::CommandBuffer * cmd();

		// Continues the current pass, if it has the same targets.
		MTL::RenderCommandEncoder * beginPass(const PassTargets & _targets);
		MTL::BlitCommandEncoder * blit();
		void endPass();
		bool isInPass(const Texture & _texture) const { return m_render && m_targets.contains(_texture); }

		// Changes each time when a pass starts. A new pass has no state set.
		u64 passNumber() const { return m_passNumber; }

		// The pass writes to its depth buffer.
		void depthWritten() { m_depthWritten = true; }
		bool isDepthWritten() const { return m_depthWritten; }

		// The clear is done by the next pass.
		void clear(Texture & _texture, const f32 _color[4]);
		// Does the delayed clear now. Must be called before the texture is read or is partially written by other commands.
		void flushClear(Texture & _texture);

		// Marks that recorded commands use the texture.
		void used(Texture & _texture) const;
		bool isInUse(const Texture & _texture);

		Allocation allocate(u32 _size, u32 _alignment);

		// Number of the command buffer, which is being recorded.
		u64 current() const { return m_current; }
		void submit();
		void wait(u64 _submission);

		// Limits the number of frames, which are waiting for the GPU.
		void frameEnded();

	private:
		struct Submission
		{
			u64 number = 0;
			Ptr<MTL::CommandBuffer> cmd;
		};

		struct Chunk
		{
			Ptr<MTL::Buffer> buffer;
			u32 size = 0;
			u32 offset = 0;
			u64 submission = 0;	// the last one, which uses the chunk
		};

		void _checkCompleted();
		void _popSubmission();

		Ptr<MTL::CommandBuffer> m_cmd;
		Ptr<MTL::RenderCommandEncoder> m_render;
		Ptr<MTL::BlitCommandEncoder> m_blit;
		PassTargets m_targets;
		u64 m_passNumber = 0;
		bool m_depthWritten = false;

		u64 m_current = 1;
		u64 m_completed = 0;
		std::deque<Submission> m_submissions;
		std::deque<u64> m_frames;

		Chunk m_chunk;
		std::deque<Chunk> m_usedChunks;
	};

	Commands & commands();
}
