#pragma once
#include <memory>
#include <Graphics/ShaderProgram.h>

namespace hlsl {

	class VertexShaders;

	class SpecialShadersFactory
	{
	public:
		SpecialShadersFactory();
		~SpecialShadersFactory();

		graphics::ShaderProgram * createShadowMapShader() const;

		graphics::TexrectDrawerShaderProgram * createTexrectDrawerDrawShader() const;

		graphics::ShaderProgram * createTexrectDrawerClearShader() const;

		graphics::ShaderProgram * createTexrectCopyShader() const;

		graphics::ShaderProgram * createGammaCorrectionShader() const;

		graphics::ShaderProgram * createOrientationCorrectionShader() const;

		graphics::ShaderProgram * createFXAAShader() const;

		graphics::TextDrawerShaderProgram * createTextDrawerShader() const;

	private:
		std::unique_ptr<VertexShaders> m_vertexShaders;
	};

}
