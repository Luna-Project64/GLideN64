#include <Log.h>
#include "vulkan_Commands.h"
#include "vulkan_Resources.h"

namespace vulkan {

Commands & commands()
{
	static Commands * instance = new Commands;
	return *instance;
}

namespace {
	struct UsageInfo
	{
		VkImageLayout layout;
		VkPipelineStageFlags2 stages;
		VkAccessFlags2 reads;
		VkAccessFlags2 writes;
	};
}

static const UsageInfo & usageInfo(Usage _usage)
{
	static const VkPipelineStageFlags2 depthStages =
		VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
	static const VkPipelineStageFlags2 transferStages =
		VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_RESOLVE_BIT |
		VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT;
	static const UsageInfo infos[] = {
		{ VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, 0, 0 },
		{ VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
			VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, 0 },
		{ VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT },
		{ VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, depthStages,
			VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT },
		// The store operation of the render pass counts as a write.
		{ VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL, depthStages | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
			VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
			VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT },
		{ VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
			VK_ACCESS_2_SHADER_STORAGE_READ_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT },
		{ VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, transferStages,
			VK_ACCESS_2_TRANSFER_READ_BIT, 0 },
		{ VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, transferStages,
			0, VK_ACCESS_2_TRANSFER_WRITE_BIT },
	};
	return infos[static_cast<u32>(_usage)];
}

VkImageLayout usageLayout(Usage _usage)
{
	return usageInfo(_usage).layout;
}

bool PassTargets::operator==(const PassTargets & _other) const
{
	return color == _other.color && depth == _other.depth && depthReadOnly == _other.depthReadOnly;
}

void Commands::destroy()
{
	if (m_main || m_updates)
		submit();
	m_submission.reset();
}

Vulkan::CommandBuffer & Commands::cmd()
{
	endPass();
	if (!m_main)
		m_main = device().dev().request_command_buffer();
	return *m_main;
}

Vulkan::CommandBuffer & Commands::updateCmd(const Texture & _texture)
{
	if (_texture.submissionNumber == m_submissionNumber)
		return cmd();
	if (!m_updates)
		m_updates = device().dev().request_command_buffer();
	return *m_updates;
}

void Commands::_barrier(Vulkan::CommandBuffer & _cmd, Texture & _texture, Usage _usage, bool _discard)
{
	const UsageInfo & from = usageInfo(_texture.usage);
	const UsageInfo & to = usageInfo(_usage);
	_cmd.image_barrier(*_texture.image, _discard ? VK_IMAGE_LAYOUT_UNDEFINED : from.layout, to.layout,
		from.stages, from.writes, to.stages, to.reads | to.writes);
	_texture.usage = _usage;
}

void Commands::_clearContent(Vulkan::CommandBuffer & _cmd, Texture & _texture)
{
	_barrier(_cmd, _texture, Usage::TransferDst, true);
	VkClearValue value = {};
	if (_texture.kind == TextureKind::Depth)
		value.depthStencil.depth = 1.0f;
	_cmd.clear_image(*_texture.image, value);
}

void Commands::use(Vulkan::CommandBuffer & _cmd, Texture & _texture, Usage _usage, bool _discard)
{
	if (&_cmd == m_main.get())
		_texture.submissionNumber = m_submissionNumber;
	if (_texture.usage == Usage::None && !_discard)
		_clearContent(_cmd, _texture);
	if (_texture.usage == _usage && usageInfo(_usage).writes == 0)
		return;
	_barrier(_cmd, _texture, _usage, _discard);
}

void Commands::touch(Texture & _texture)
{
	_texture.submissionNumber = m_submissionNumber;
}

void Commands::beginPass(const PassTargets & _targets, const VkClearColorValue * _color, const f32 * _depth)
{
	Vulkan::CommandBuffer & buffer = cmd();
	Vulkan::RenderPassInfo info;
	if (_targets.color != nullptr) {
		info.color_attachments[0] = &_targets.color->image->get_view();
		info.num_color_attachments = 1;
		info.store_attachments = 1;
		if (_color != nullptr) {
			info.clear_attachments = 1;
			info.clear_color[0] = *_color;
		} else {
			info.load_attachments = 1;
		}
	}
	if (_targets.depth != nullptr) {
		info.depth_stencil = &_targets.depth->image->get_view();
		info.op_flags = Vulkan::RENDER_PASS_OP_STORE_DEPTH_STENCIL_BIT;
		if (_targets.depthReadOnly)
			info.op_flags |= Vulkan::RENDER_PASS_OP_DEPTH_STENCIL_READ_ONLY_BIT;
		if (_depth != nullptr) {
			info.op_flags |= Vulkan::RENDER_PASS_OP_CLEAR_DEPTH_STENCIL_BIT;
			info.clear_depth_stencil.depth = *_depth;
		} else {
			info.op_flags |= Vulkan::RENDER_PASS_OP_LOAD_DEPTH_STENCIL_BIT;
		}
	}
	buffer.begin_render_pass(info);
	m_targets = _targets;
	m_inPass = true;
	++m_passNumber;
}

void Commands::endPass()
{
	if (!m_inPass)
		return;
	m_main->end_render_pass();
	m_inPass = false;
	m_targets = PassTargets();
}

std::shared_ptr<Submission> Commands::current()
{
	if (!m_submission)
		m_submission = std::make_shared<Submission>();
	return m_submission;
}

void Commands::submit()
{
	endPass();
	Vulkan::Device & dev = device().dev();
	if (m_updates)
		dev.submit(m_updates);
	m_updates.reset();
	if (m_main || m_submission) {
		if (!m_main)
			m_main = dev.request_command_buffer();
		// Without a waiting reader the fence isn't needed.
		dev.submit(m_main, m_submission ? &m_submission->fence : nullptr);
	}
	m_main.reset();
	if (m_submission)
		m_submission->submitted = true;
	m_submission.reset();
	++m_submissionNumber;
}

void Commands::wait(Submission & _submission)
{
	if (!_submission.submitted)
		submit();
	if (_submission.fence)
		_submission.fence->wait();
}

void Commands::textureReleased(const Texture & _texture)
{
	if (m_inPass && (m_targets.color == &_texture || m_targets.depth == &_texture))
		endPass();
}

}
