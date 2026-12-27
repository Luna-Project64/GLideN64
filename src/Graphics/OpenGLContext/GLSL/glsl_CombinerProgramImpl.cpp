#include <Combiner.h>
#include "glsl_CombinerProgramImpl.h"

using namespace glsl;

CombinerProgramImpl::CombinerProgramImpl(const CombinerKey & _key,
	std::unique_ptr<Program> && _program,
	const CombinerInputs & _inputs,
	UniformGroups && _uniforms)
: m_bNeedUpdate(true)
, m_key(_key)
, m_program(std::move(_program))
, m_inputs(_inputs)
, m_uniforms(std::move(_uniforms))
{
}

void CombinerProgramImpl::activate()
{
	m_program->use();
}

void CombinerProgramImpl::update(bool _force)
{
	_force |= m_bNeedUpdate;
	m_bNeedUpdate = false;
	m_program->use();
	for (auto it = m_uniforms.begin(); it != m_uniforms.end(); ++it)
		(*it)->update(_force);
}

const CombinerKey & CombinerProgramImpl::getKey() const
{
	return m_key;
}

bool CombinerProgramImpl::usesTexture() const
{
	return m_inputs.usesTexture();
}

bool CombinerProgramImpl::usesTile(u32 _t) const
{
	return m_inputs.usesTile(_t);
}

bool CombinerProgramImpl::usesShade() const
{
	return m_inputs.usesShade();
}

bool CombinerProgramImpl::usesLOD() const
{
	return m_inputs.usesLOD();
}

bool CombinerProgramImpl::usesHwLighting() const
{
	return m_inputs.usesHwLighting();
}

bool CombinerProgramImpl::getBinaryForm(std::vector<char> & _buffer)
{
	const u64 key = m_key.getMux();
	const int inputs(m_inputs);

	const char * keyData = reinterpret_cast<const char *>(&key);
	const char * inputData = reinterpret_cast<const char *>(&inputs);
	_buffer.assign(keyData, keyData + sizeof(key));
	_buffer.insert(_buffer.end(), inputData, inputData + sizeof(inputs));

	return m_program->getBinary(_buffer);
}
