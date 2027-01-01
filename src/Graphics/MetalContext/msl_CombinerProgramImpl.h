#pragma once
#include <Graphics/CombinerProgram.h>
#include <Graphics/NativeCommon/native_UniformFactory.h>
#include "msl_CombinerProgramBuilder.h"
#include "msl_Common.h"

namespace msl {

	class CombinerProgramImpl : public graphics::CombinerProgram
	{
	public:
		CombinerProgramImpl(const CombinerKey & _key,
			const CombinerInputs & _inputs,
			const metal::VertexShader & _vertexShader,
			const FragmentShader & _fragmentShader,
			native::UniformGroups && _uniforms);

		void activate() override;
		void update(bool _force) override;
		const CombinerKey & getKey() const override { return m_key; }

		bool usesTexture() const override { return m_inputs.usesTexture(); }
		bool usesTile(u32 _t) const override { return m_inputs.usesTile(_t); }
		bool usesShade() const override { return m_inputs.usesShade(); }
		bool usesLOD() const override { return m_inputs.usesLOD(); }
		bool usesHwLighting() const override { return m_inputs.usesHwLighting(); }

		// macOS has its own cache of compiled shaders.
		bool getBinaryForm(std::vector<char> &) override { return false; }

	private:
		CombinerKey m_key;
		CombinerInputs m_inputs;
		metal::Program m_program;
		native::UniformGroups m_uniforms;
	};

}
