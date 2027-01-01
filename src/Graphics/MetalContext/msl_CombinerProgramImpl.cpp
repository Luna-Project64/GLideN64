#include "metal_StateCache.h"
#include "msl_CombinerProgramImpl.h"

using namespace msl;

CombinerProgramImpl::CombinerProgramImpl(const CombinerKey & _key,
	const CombinerInputs & _inputs,
	const metal::VertexShader & _vertexShader,
	const FragmentShader & _fragmentShader,
	native::UniformGroups && _uniforms)
	: m_key(_key)
	, m_inputs(_inputs)
	, m_program(_vertexShader, _fragmentShader.source(), _fragmentShader.writesDepth, _fragmentShader.usesImages)
	, m_uniforms(std::move(_uniforms))
{
}

void CombinerProgramImpl::activate()
{
	metal::state().setProgram(&m_program);
}

void CombinerProgramImpl::update(bool)
{
	// Constants are shared by all programs, and only changed ones are sent to the GPU,
	// so there is nothing to force.
	metal::state().setProgram(&m_program);
	for (auto & group : m_uniforms)
		group->update();
}
