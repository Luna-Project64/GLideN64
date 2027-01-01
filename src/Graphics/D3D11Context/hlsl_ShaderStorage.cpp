#include <algorithm>
#include <clocale>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

#include <Combiner.h>
#include <Config.h>
#include <DisplayLoadProgress.h>
#include <GBI.h>
#include <Log.h>
#include <N64.h>
#include <PluginAPI.h>
#include <osal_files.h>
#include <Graphics/Context.h>
#include <Graphics/NativeCommon/native_UniformFactory.h>
#include "hlsl_CombinerProgramBuilder.h"
#include "hlsl_ShaderStorage.h"

using namespace hlsl;

static const char * shaderStorageFolderName = "shaders_v4";

static
std::string getStorageFileName(const char * _fileExtension)
{
	class SetLocale
	{
	public:
		SetLocale() : m_locale(setlocale(LC_CTYPE, NULL)) { setlocale(LC_CTYPE, ""); }
		~SetLocale() { setlocale(LC_CTYPE, m_locale.c_str()); }
	private:
		std::string m_locale;
	} setLocale;

	char strCacheFolderPath[PLUGIN_PATH_SIZE];
	api().GetUserCachePath(strCacheFolderPath);

	std::string folder = std::string(strCacheFolderPath) + "/" + shaderStorageFolderName;
	if (!osal_path_exists(folder.c_str()) || !osal_is_directory(folder.c_str())) {
		if (osal_mkdirp(folder.c_str()) != 0)
			folder = strCacheFolderPath;
	}

	const unsigned options =
		(DepthFragmentWrite != 0 ? 1 : 0) |
		((config.generalEmulation.enableLOD != 0) << 1) |
		((config.generalEmulation.enableNoise != 0) << 2) |
		((config.generalEmulation.enableLegacyBlending != 0) << 3) |
		((config.video.multisampling > 0) << 4) |
		((config.frameBufferEmulation.enable != 0) << 5) |
		((config.frameBufferEmulation.N64DepthCompare != 0) << 6) |
		((config.texture.enableHalosRemoval != 0) << 7) |
		((config.texture.bilinearMode & 3) << 8) |
		(((config.generalEmulation.hacks & hack_RE2) != 0) << 10);

	std::stringstream path;
	path << folder << (LegacySm64ToolsHacks ? "/OGRE." : "/GLideN64.") << std::hex << options << ".D3D11." << _fileExtension;
	return path.str();
}

// The cache is valid only for the code, which would be generated and compiled now.
struct StorageHeader
{
	u32 formatVersion;
	u32 optionsBits;
	u32 generatorVersion;
	u32 compilerVersion;
	u32 featureLevel;
};

static
StorageHeader currentHeader(u32 _formatVersion)
{
	return { _formatVersion,
		graphics::CombinerProgram::getShaderCombinerOptionsBits(),
		CombinerProgramBuilder::generatorVersion,
		d3d11::device().compilerVersion(),
		static_cast<u32>(d3d11::device().featureLevel()) };
}

class LoadProgress
{
public:
	LoadProgress(const char * _format, size_t _total)
	: m_format(_format)
	, m_total(static_cast<f32>(std::max<size_t>(_total, 1)))
	{
		displayLoadProgress(m_format, 0.0f);
	}

	~LoadProgress()
	{
		displayLoadProgress("");
	}

	void set(size_t _done)
	{
		const f32 percent = f32(_done) * 100.0f / m_total;
		if (percent - m_shown < 1.0f)
			return;
		m_shown = percent;
		displayLoadProgress(m_format, percent);
	}

private:
	const char * m_format;
	f32 m_total;
	f32 m_shown = 0.0f;
};

/*
Storage has text format:
line_1 Version in hex form
line_2 Hardware per pixel lighting support flag
line_3 Count - numbers of combiners keys in hex form
line_4..line_Count+3  combiners keys in hex form, one key per line
*/
bool ShaderStorage::_saveCombinerKeys(const graphics::Combiners & _combiners) const
{
	std::ofstream keysOut(getStorageFileName("keys"), std::ofstream::trunc);
	if (!keysOut)
		return false;

	std::vector<u64> keysData;
	keysData.reserve(_combiners.size());
	for (const auto & combiner : _combiners)
		keysData.push_back(combiner.first.getMux());
	std::sort(keysData.begin(), keysData.end());

	const auto write = [&keysOut](u64 _value, int _width) {
		keysOut << "0x" << std::hex << std::setfill('0') << std::setw(_width) << _value << "\n";
	};
	write(m_keysFormatVersion, 8);
	write(GBI.isHWLSupported() ? 1 : 0, 8);
	write(keysData.size(), 8);
	for (u64 key : keysData)
		write(key, 16);
	return keysOut.good();
}

/*
Storage format:
StorageHeader
uint32 - number of shaders
shaders in the form of CombinerProgramImpl::getBinaryForm()
*/
bool ShaderStorage::saveShadersStorage(const graphics::Combiners & _combiners) const
{
	if (!_saveCombinerKeys(_combiners))
		return false;

	if (gfxContext.isCombinerProgramBuilderObsolete())
		// Created shaders are obsolete due to changes in config, but we saved combiners keys.
		return true;

	std::ofstream shadersOut(getStorageFileName("shaders"), std::ofstream::binary | std::ofstream::trunc);
	if (!shadersOut)
		return false;

	u32 count = 0;
	std::vector<char> allShaderData;
	{
		LoadProgress progress("SAVE COMBINER SHADERS %.1f%%", _combiners.size());
		for (const auto & combiner : _combiners) {
			std::vector<char> data;
			// Shaders with compilation errors have no binary form.
			if (!combiner.second->getBinaryForm(data))
				continue;
			allShaderData.insert(allShaderData.end(), data.begin(), data.end());
			progress.set(++count);
		}
	}

	const StorageHeader header = currentHeader(m_formatVersion);
	shadersOut.write(reinterpret_cast<const char *>(&header), sizeof(header));
	shadersOut.write(reinterpret_cast<const char *>(&count), sizeof(count));
	shadersOut.write(allShaderData.data(), allShaderData.size());
	return shadersOut.good();
}

bool ShaderStorage::_loadFromCombinerKeys(graphics::Combiners & _combiners) const
{
	std::ifstream fin(getStorageFileName("keys"));
	if (!fin)
		return false;

	u32 version = 0;
	fin >> std::hex >> version;
	if (version != m_keysFormatVersion)
		return false;

	u32 hwlSupport = 0, count = 0;
	fin >> std::hex >> hwlSupport >> count;
	if (!fin)
		return false;
	GBI.setHWLSupported(hwlSupport != 0);

	{
		LoadProgress progress("LOAD COMBINER SHADERS %.1f%%", count);
		for (u32 i = 0; i < count; ++i) {
			u64 key = 0;
			fin >> std::hex >> key;
			if (!fin)
				break;
			graphics::CombinerProgram * pCombiner = Combiner_Compile(CombinerKey(key, false));
			pCombiner->update(true);
			_combiners[pCombiner->getKey()] = pCombiner;
			progress.set(i + 1);
		}
	}

	// Restore shaders storage
	return saveShadersStorage(_combiners);
}

bool ShaderStorage::_loadShaders(graphics::Combiners & _combiners) const
{
	std::ifstream fin(getStorageFileName("shaders"), std::ifstream::binary);
	if (!fin)
		return false;

	StorageHeader header = {};
	fin.read(reinterpret_cast<char *>(&header), sizeof(header));
	const StorageHeader expected = currentHeader(m_formatVersion);
	if (!fin || memcmp(&header, &expected, sizeof(header)) != 0)
		return false;

	u32 count = 0;
	fin.read(reinterpret_cast<char *>(&count), sizeof(count));
	if (!fin)
		return false;

	const VertexShaders vertexShaders;
	const native::CombinerProgramUniformFactory uniformFactory;
	LoadProgress progress("LOAD COMBINER SHADERS %.1f%%", count);
	for (u32 i = 0; i < count; ++i) {
		u64 key = 0;
		int inputs = 0;
		u32 size = 0;
		fin.read(reinterpret_cast<char *>(&key), sizeof(key));
		fin.read(reinterpret_cast<char *>(&inputs), sizeof(inputs));
		fin.read(reinterpret_cast<char *>(&size), sizeof(size));
		if (!fin || size == 0 || size > 1024 * 1024) {
			LOG(LOG_ERROR, "D3D11: shader cache is damaged\n");
			break;
		}
		std::vector<char> code(size);
		fin.read(code.data(), size);
		if (!fin) {
			LOG(LOG_ERROR, "D3D11: shader cache is damaged\n");
			break;
		}
		const CombinerKey cmbKey(key, false);
		if (_combiners.find(cmbKey) != _combiners.end())
			continue;
		graphics::CombinerProgram * pCombiner =
			CombinerProgramBuilder::createProgram(cmbKey, CombinerInputs(inputs), std::move(code), vertexShaders, uniformFactory);
		if (pCombiner == nullptr)
			continue;
		pCombiner->update(true);
		_combiners[pCombiner->getKey()] = pCombiner;
		progress.set(i + 1);
	}
	return true;
}

bool ShaderStorage::loadShadersStorage(graphics::Combiners & _combiners) const
{
	return _loadShaders(_combiners) || _loadFromCombinerKeys(_combiners);
}
