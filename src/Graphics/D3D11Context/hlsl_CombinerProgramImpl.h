#pragma once
#include <memory>
#include <vector>
#include <Graphics/CombinerProgram.h>
#include "d3d11_StateCache.h"
#include "hlsl_CombinerProgramBuilder.h"

namespace hlsl {

	// Writes a group of values to the constant buffers.
	class UniformGroup {
	public:
		virtual ~UniformGroup() {}
		virtual void update() = 0;
	};

	typedef std::vector< std::unique_ptr<UniformGroup> > UniformGroups;

	class CombinerProgramImpl : public graphics::CombinerProgram
	{
	public:
		CombinerProgramImpl(const CombinerKey & _key,
			const CombinerInputs & _inputs,
			const VertexShaders::Shader & _vertexShader,
			const d3d11::ComPtr<ID3D11PixelShader> & _pixelShader,
			std::vector<char> && _pixelShaderCode,
			UniformGroups && _uniforms);
		~CombinerProgramImpl();

		void activate() override;
		void update(bool _force) override;
		const CombinerKey & getKey() const override;

		bool usesTexture() const override;
		bool usesTile(u32 _t) const override;
		bool usesShade() const override;
		bool usesLOD() const override;
		bool usesHwLighting() const override;

		bool getBinaryForm(std::vector<char> & _buffer) override;

	private:
		CombinerKey m_key;
		CombinerInputs m_inputs;
		VertexShaders::Shader m_vertexShader;
		d3d11::ComPtr<ID3D11PixelShader> m_pixelShader;
		std::vector<char> m_pixelShaderCode;
		d3d11::GpuProgram m_program;
		UniformGroups m_uniforms;
	};

}
