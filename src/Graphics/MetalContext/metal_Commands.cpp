#include <algorithm>
#include <Log.h>
#include "metal_Commands.h"
#include "metal_Device.h"
#include "metal_Resources.h"

namespace metal {

static const u32 chunkSize = 4 * 1024 * 1024;
static const size_t maxFramesInFlight = 2;

Commands & commands()
{
	static Commands * instance = new Commands;
	return *instance;
}

/*---------------PassTargets-------------*/

bool PassTargets::contains(const Texture & _texture) const
{
	return depth == &_texture || std::find(color.begin(), color.end(), &_texture) != color.end();
}

u32 PassTargets::width() const
{
	u32 res = depth != nullptr ? depth->width : ~0u;
	for (const Texture * texture : color)
		res = texture != nullptr ? std::min(res, texture->width) : res;
	return res;
}

u32 PassTargets::height() const
{
	u32 res = depth != nullptr ? depth->height : ~0u;
	for (const Texture * texture : color)
		res = texture != nullptr ? std::min(res, texture->height) : res;
	return res;
}

/*---------------Commands-------------*/

void Commands::destroy()
{
	submit();
	if (m_current > 1)
		wait(m_current - 1);
	// Numbers are not reset, because textures and readers keep them.
	m_frames.clear();
	m_chunk = Chunk();
	m_usedChunks.clear();
}

MTL::CommandBuffer * Commands::cmd()
{
	if (!m_cmd) {
		AutoreleaseScope scope;
		m_cmd = keep(device().queue()->commandBuffer());
	}
	return m_cmd.get();
}

static void setAttachment(MTL::RenderPassAttachmentDescriptor * _attachment, Texture & _texture)
{
	_attachment->setTexture(_texture.tex.get());
	_attachment->setLoadAction(_texture.clearPending ? MTL::LoadActionClear : MTL::LoadActionLoad);
	_attachment->setStoreAction(MTL::StoreActionStore);
}

MTL::RenderCommandEncoder * Commands::beginPass(const PassTargets & _targets)
{
	if (m_render && m_targets == _targets)
		return m_render.get();

	// A pass clears only the common part of its textures.
	const u32 width = _targets.width();
	const u32 height = _targets.height();
	const auto prepare = [&](Texture * _texture) {
		if (_texture != nullptr && _texture->clearPending && (_texture->width != width || _texture->height != height))
			flushClear(*_texture);
	};
	for (Texture * texture : _targets.color)
		prepare(texture);
	prepare(_targets.depth);
	endPass();

	AutoreleaseScope scope;
	const auto desc = own(MTL::RenderPassDescriptor::alloc()->init());
	for (u32 i = 0; i < numColorTargets; ++i) {
		Texture * texture = _targets.color[i];
		if (texture == nullptr)
			continue;
		MTL::RenderPassColorAttachmentDescriptor * color = desc->colorAttachments()->object(i);
		setAttachment(color, *texture);
		color->setClearColor(MTL::ClearColor(texture->clearValue[0], texture->clearValue[1], texture->clearValue[2], texture->clearValue[3]));
		texture->clearPending = false;
		used(*texture);
	}
	if (Texture * texture = _targets.depth) {
		setAttachment(desc->depthAttachment(), *texture);
		desc->depthAttachment()->setClearDepth(texture->clearValue[0]);
		texture->clearPending = false;
		used(*texture);
	}
	m_render = keep(cmd()->renderCommandEncoder(desc.get()));
	m_targets = _targets;
	m_depthWritten = false;
	++m_passNumber;
	return m_render.get();
}

MTL::BlitCommandEncoder * Commands::blit()
{
	if (!m_blit) {
		endPass();
		AutoreleaseScope scope;
		m_blit = keep(cmd()->blitCommandEncoder());
	}
	return m_blit.get();
}

void Commands::endPass()
{
	if (m_render)
		m_render->endEncoding();
	if (m_blit)
		m_blit->endEncoding();
	m_render.reset();
	m_blit.reset();
	m_targets = PassTargets();
}

void Commands::clear(Texture & _texture, const f32 _color[4])
{
	if (isInPass(_texture))
		endPass();
	std::copy_n(_color, 4, _texture.clearValue);
	_texture.clearPending = true;
}

void Commands::flushClear(Texture & _texture)
{
	if (!_texture.clearPending)
		return;
	PassTargets targets;
	(_texture.kind == TextureKind::Depth ? targets.depth : targets.color[0]) = &_texture;
	beginPass(targets);
	endPass();
}

void Commands::used(Texture & _texture) const
{
	_texture.lastUse = m_current;
}

bool Commands::isInUse(const Texture & _texture)
{
	if (_texture.lastUse > m_completed)
		_checkCompleted();
	return _texture.lastUse > m_completed;
}

/*---------------Submissions-------------*/

void Commands::_popSubmission()
{
	const Submission & submission = m_submissions.front();
	if (submission.cmd->status() == MTL::CommandBufferStatusError) {
		AutoreleaseScope scope;
		LOG(LOG_ERROR, "Metal: commands failed: %s\n", errorText(submission.cmd->error()));
	}
	m_completed = submission.number;
	m_submissions.pop_front();
}

void Commands::_checkCompleted()
{
	while (!m_submissions.empty() && m_submissions.front().cmd->status() >= MTL::CommandBufferStatusCompleted)
		_popSubmission();
}

void Commands::submit()
{
	endPass();
	if (!m_cmd)
		return;
	m_cmd->commit();
	m_submissions.push_back({ m_current, m_cmd });
	m_cmd.reset();
	++m_current;
	_checkCompleted();
}

void Commands::wait(u64 _submission)
{
	if (_submission == m_current)
		submit();
	while (!m_submissions.empty() && m_submissions.front().number <= _submission) {
		m_submissions.front().cmd->waitUntilCompleted();
		_popSubmission();
	}
}

void Commands::frameEnded()
{
	m_frames.push_back(m_current - 1);
	while (m_frames.size() > maxFramesInFlight) {
		wait(m_frames.front());
		m_frames.pop_front();
	}
}

/*---------------Memory-------------*/

Commands::Allocation Commands::allocate(u32 _size, u32 _alignment)
{
	u32 offset = (m_chunk.offset + _alignment - 1) / _alignment * _alignment;
	if (!m_chunk.buffer || offset > m_chunk.size || _size > m_chunk.size - offset) {
		if (m_chunk.buffer)
			m_usedChunks.push_back(m_chunk);
		m_chunk = Chunk();
		offset = 0;

		_checkCompleted();
		while (!m_usedChunks.empty() && m_usedChunks.front().submission <= m_completed) {
			Chunk chunk = m_usedChunks.front();
			m_usedChunks.pop_front();
			// Chunks of a larger size are made for one allocation, don't keep them.
			if (chunk.size == chunkSize && chunk.size >= _size) {
				m_chunk = chunk;
				break;
			}
		}
		if (!m_chunk.buffer) {
			m_chunk.size = std::max(_size, chunkSize);
			m_chunk.buffer = own(device().dev()->newBuffer(m_chunk.size,
				MTL::ResourceStorageModeShared | MTL::ResourceCPUCacheModeWriteCombined));
			if (!m_chunk.buffer) {
				LOG(LOG_ERROR, "Metal: can't create a buffer of %u bytes\n", m_chunk.size);
				m_chunk = Chunk();
				return {};
			}
		}
	}
	m_chunk.offset = offset + _size;
	m_chunk.submission = m_current;
	return { m_chunk.buffer.get(), offset, static_cast<u8 *>(m_chunk.buffer->contents()) + offset };
}

}
