#pragma once
#include <Graphics/CombinerProgram.h>

namespace hlsl {

	// Keeps compiled pixel shaders of combiners between launches.
	class ShaderStorage
	{
	public:
		bool saveShadersStorage(const graphics::Combiners & _combiners) const;

		bool loadShadersStorage(graphics::Combiners & _combiners) const;

	private:
		bool _saveCombinerKeys(const graphics::Combiners & _combiners) const;
		bool _loadFromCombinerKeys(graphics::Combiners & _combiners) const;
		bool _loadShaders(graphics::Combiners & _combiners) const;

		static const u32 m_formatVersion = 0x02U;
		static const u32 m_keysFormatVersion = 0x04;
	};

}
