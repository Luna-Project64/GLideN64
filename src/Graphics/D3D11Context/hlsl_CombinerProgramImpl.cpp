#include "hlsl_CombinerProgramImpl.h"

using namespace hlsl;

CombinerProgramImpl::CombinerProgramImpl(const CombinerKey & _key,
	const CombinerInputs & _inputs,
	const VertexShaders::Shader & _vertexShader,
	const d3d11::ComPtr<ID3D11PixelShader> & _pixelShader,
	std::vector<char> && _pixelShaderCode,
	native::UniformGroups && _uniforms)
: m_key(_key)
, m_inputs(_inputs)
, m_vertexShader(_vertexShader)
, m_pixelShader(_pixelShader)
, m_pixelShaderCode(std::move(_pixelShaderCode))
, m_uniforms(std::move(_uniforms))
{
	m_program.vs = m_vertexShader.vs.Get();
	m_program.layout = m_vertexShader.layout.Get();
	m_program.ps = m_pixelShader.Get();
}

CombinerProgramImpl::~CombinerProgramImpl()
{
	if (d3d11::state().program() == &m_program)
		d3d11::state().setProgram(nullptr);
}

void CombinerProgramImpl::activate()
{
	d3d11::state().setProgram(&m_program);
}

void CombinerProgramImpl::update(bool)
{
	// Constants are shared by all programs, and only changed ones are sent to the GPU,
	// so there is nothing to force.
	d3d11::state().setProgram(&m_program);
	for (auto & group : m_uniforms)
		group->update();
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

/*
u64 - combiner key
int - combiner inputs
u32 - size of compiled pixel shader
compiled pixel shader
*/
bool CombinerProgramImpl::getBinaryForm(std::vector<char> & _buffer)
{
	if (m_pixelShaderCode.empty())
		return false;

	const u64 key = m_key.getMux();
	const int inputs(m_inputs);
	const u32 size = static_cast<u32>(m_pixelShaderCode.size());

	const auto append = [&_buffer](const void * _data, size_t _size) {
		const char * data = static_cast<const char *>(_data);
		_buffer.insert(_buffer.end(), data, data + _size);
	};
	_buffer.clear();
	append(&key, sizeof(key));
	append(&inputs, sizeof(inputs));
	append(&size, sizeof(size));
	append(m_pixelShaderCode.data(), size);
	return true;
}
