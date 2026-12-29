#include "GLideN64_windows.h"
#include "../Config.h"
#include "../N64.h"
#include "../Config.h"
#include "../RSP.h"
#include "../PluginAPI.h"
#include "../GLideNUI/GLideNUI.h"
#include <DisplayWindow.h>
#ifndef DOWS
#include <Log.h>
#include <Graphics/D3D11Context/d3d11_Device.h>
#endif


Config config;

void Config_DoConfig(/*HWND hParent*/)
{
	char strIniFolderPath[PLUGIN_PATH_SIZE];
	api().FindPluginPath(strIniFolderPath);

	const bool bRestart = RunConfig(strIniFolderPath, api().isRomOpen() ? RSP.romname : nullptr, 8, 16);
	if (bRestart)
	{
		PluginAPI::get().Restart();
	}
}

void Config_LoadConfig()
{
	char strIniFolderPath[PLUGIN_PATH_SIZE];
	api().FindPluginPath(strIniFolderPath);
	LoadConfig(&config, strIniFolderPath);
	if (config.generalEmulation.enableCustomSettings != 0)
		LoadCustomRomSettings(&config, strIniFolderPath, RSP.romname);
	config.validate();

#ifndef DOWS
	if (config.angle.renderer == Config::arDirectX11Native && !d3d11::isSupported(config.frameBufferEmulation.enable != 0)) {
		// ANGLE also works on GPUs with feature level 10.0.
		// Not a part of validate(), because its result may be saved to the settings.
		LOG(LOG_WARNING, "D3D11: native DirectX 11 is not supported, use another renderer\n");
		config.angle.renderer = Config::arDirectX11;
		// Frame buffer emulation may need yet another renderer.
		config.validate();
	}
#endif

	DisplayWindow::reset();
}

void LoadMiniConfig(MiniConfig* miniConfig)
{
	char strIniFolderPath[PLUGIN_PATH_SIZE];
	api().FindPluginPath(strIniFolderPath);

	LoadConfig(&config, strIniFolderPath);
	miniConfig->fb = config.frameBufferEmulation.enable != 0;
	miniConfig->fbDepthCompare = config.frameBufferEmulation.N64DepthCompare != 0;
	miniConfig->fbDefault = config.isFbSettingsDefault();
	miniConfig->emuDefault = config.isGenericSettingsDefault();
	miniConfig->removeBlackBars = config.frameBufferEmulation.removeBlackBars != 0;
	miniConfig->reduceInputDelay = config.frameBufferEmulation.instantInput != 0;
	miniConfig->enableZeldaHacks = config.generalEmulation.hacksBase == (hack_ZeldaMonochrome | hack_ZeldaMM);
}

void SaveMiniConfig(const MiniConfig* miniConfig)
{
	char strIniFolderPath[PLUGIN_PATH_SIZE];
	api().FindPluginPath(strIniFolderPath);

	LoadConfig(&config, strIniFolderPath);

	config.frameBufferEmulation.enable = miniConfig->fb ? 1 : 0;
	config.frameBufferEmulation.N64DepthCompare = miniConfig->fbDepthCompare ? 1 : 0;
	if (miniConfig->fbDefault)
		config.resetFbSettings();
	if (miniConfig->emuDefault)
		config.resetGenericSettings();

	config.frameBufferEmulation.removeBlackBars = miniConfig->removeBlackBars ? 1 : 0;
	config.frameBufferEmulation.instantInput = miniConfig->reduceInputDelay ? 1 : 0;
	if (miniConfig->enableZeldaHacks)
		config.generalEmulation.hacksBase = (hack_ZeldaMonochrome | hack_ZeldaMM);
	else
		config.generalEmulation.hacksBase = 0;

	config.validate();

	SaveConfig(&config, strIniFolderPath);

	// Assuming not needed because it is a private API called with rom not being running.
	// PluginAPI::get().Restart();
}
