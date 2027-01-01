#include "config-angle.h"
#include "UIConfig.h"
#include "Language.h"
#include "resource.h"

CAngleTab::CAngleTab() :
	CConfigTab(IDD_TAB_ANGLE)
{
}

#ifdef DOWS
// Hides a control, which takes a whole row, and closes the gap.
void CAngleTab::RemoveRow(int id) {
	CRect step(0, 0, 0, 13); // distance between rows in GLideNUI.rc
	MapDialogRect(&step);

	CWindow row = GetDlgItem(id);
	CRect rowRect;
	row.GetWindowRect(&rowRect);
	row.ShowWindow(SW_HIDE);

	for (CWindow child = GetWindow(GW_CHILD); child.m_hWnd != NULL; child = child.GetWindow(GW_HWNDNEXT)) {
		CRect rect;
		child.GetWindowRect(&rect);
		if (rect.top > rowRect.top)
			rect.OffsetRect(0, -step.bottom);
		else if (rect.bottom > rowRect.bottom) // group box around the row
			rect.bottom -= step.bottom;
		else
			continue;
		ScreenToClient(&rect);
		child.MoveWindow(&rect);
	}
}
#endif

BOOL CAngleTab::OnInitDialog(CWindow /*wndFocus*/, LPARAM /*lInitParam*/) {
	// Only show what works on this platform, see Config::isRendererSupported().
	// GLideNUI.rc has the layout for Windows.
#ifdef DOWS
#ifdef __APPLE__
	// Both are at the same place.
	GetDlgItem(IDC_RADIO_DIRECT3D_NATIVE).ShowWindow(SW_HIDE);
	GetDlgItem(IDC_RADIO_METAL).ShowWindow(SW_SHOW);
	SetDlgItemText(IDC_RADIO_OPENGL, L"OpenGL [fallback, no N64 Depth Compare]");
#else
	RemoveRow(IDC_RADIO_DIRECT3D_NATIVE);
	SetDlgItemText(IDC_RADIO_OPENGL, L"OpenGL [default]");
#endif
	RemoveRow(IDC_RADIO_DIRECT3D);
	RemoveRow(IDC_RADIO_VULKAN);
	// DirectX only
	RemoveRow(IDC_CHECK_DIRECT_COMPOSITION);
	RemoveRow(IDC_CHECK_FLIP_MODEL);
	RemoveRow(IDC_CHECK_ALLOW_TEARING);
#endif
	return true;
}

void CAngleTab::ApplyLanguage(void) {
}

LRESULT CAngleTab::OnColorStatic(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/) {
	return (LRESULT)GetStockObject(WHITE_BRUSH);
}

void CAngleTab::LoadSettings(bool /*blockCustomSettings*/) {
	const Config::AngleRenderer renderer = Config::isRendererSupported(config.angle.renderer) ? config.angle.renderer : Config::getDefaultRenderer();
#if notyet
	CButton(GetDlgItem(IDC_RADIO_RENDER_AUTOMATIC)).SetCheck(renderer == Config::arAdaptive ? BST_CHECKED : BST_UNCHECKED);
#endif
	CButton(GetDlgItem(IDC_RADIO_VULKAN)).SetCheck(renderer == Config::arVulkan ? BST_CHECKED : BST_UNCHECKED);
	CButton(GetDlgItem(IDC_RADIO_OPENGL)).SetCheck(renderer == Config::arOpenGL ? BST_CHECKED : BST_UNCHECKED);
	CButton(GetDlgItem(IDC_RADIO_DIRECT3D_NATIVE)).SetCheck(renderer == Config::arDirectX11Native ? BST_CHECKED : BST_UNCHECKED);
	CButton(GetDlgItem(IDC_RADIO_METAL)).SetCheck(renderer == Config::arMetal ? BST_CHECKED : BST_UNCHECKED);
	CButton(GetDlgItem(IDC_RADIO_DIRECT3D)).SetCheck(renderer == Config::arDirectX11 ? BST_CHECKED : BST_UNCHECKED);
	CButton(GetDlgItem(IDC_CHECK_DIRECT_COMPOSITION)).SetCheck((config.angle.directComposition) != 0 ? BST_CHECKED : BST_UNCHECKED);
	CButton(GetDlgItem(IDC_CHECK_FLIP_MODEL)).SetCheck(config.angle.flipModel != 0 ? BST_CHECKED : BST_UNCHECKED);
	CButton(GetDlgItem(IDC_CHECK_ALLOW_TEARING)).SetCheck(config.angle.allowTearing != 0 ? BST_CHECKED : BST_UNCHECKED);
	CButton(GetDlgItem(IDC_RADIO_DEPTH_WRITE_ADAPTIVE)).SetCheck(config.generalEmulation.enableFragmentDepthWrite == Config::FragDepthWriteMode::adaptive ? BST_CHECKED : BST_UNCHECKED);
	CButton(GetDlgItem(IDC_RADIO_DEPTH_WRITE_ENABLED)).SetCheck(config.generalEmulation.enableFragmentDepthWrite == Config::FragDepthWriteMode::enabled ? BST_CHECKED : BST_UNCHECKED);
	CButton(GetDlgItem(IDC_RADIO_DEPTH_WRITE_DISABLED)).SetCheck(config.generalEmulation.enableFragmentDepthWrite == Config::FragDepthWriteMode::disabled ? BST_CHECKED : BST_UNCHECKED);
	CEdit(GetDlgItem(IDC_EDIT_SHADOW_DELIMITER)).SetWindowText(std::to_wstring(config.angle.shadowDelimiter).c_str());
}

void CAngleTab::SaveSettings() {
#if notyet
	if (CButton(GetDlgItem(IDC_RADIO_RENDER_AUTOMATIC)).GetCheck() == BST_CHECKED)
	{
		config.angle.renderer = Config::arAdaptive;
	}
#endif
	if (CButton(GetDlgItem(IDC_RADIO_DIRECT3D)).GetCheck() == BST_CHECKED)
	{
		config.angle.renderer = Config::arDirectX11;
	}
	if (CButton(GetDlgItem(IDC_RADIO_VULKAN)).GetCheck() == BST_CHECKED)
	{
		config.angle.renderer = Config::arVulkan;
	}
	if (CButton(GetDlgItem(IDC_RADIO_OPENGL)).GetCheck() == BST_CHECKED)
	{
		config.angle.renderer = Config::arOpenGL;
	}
	if (CButton(GetDlgItem(IDC_RADIO_DIRECT3D_NATIVE)).GetCheck() == BST_CHECKED)
	{
		config.angle.renderer = Config::arDirectX11Native;
	}
	if (CButton(GetDlgItem(IDC_RADIO_METAL)).GetCheck() == BST_CHECKED)
	{
		config.angle.renderer = Config::arMetal;
	}
	config.angle.directComposition = CButton(GetDlgItem(IDC_CHECK_DIRECT_COMPOSITION)).GetCheck() == BST_CHECKED;
	config.angle.flipModel = CButton(GetDlgItem(IDC_CHECK_FLIP_MODEL)).GetCheck() == BST_CHECKED;
	config.angle.allowTearing = CButton(GetDlgItem(IDC_CHECK_ALLOW_TEARING)).GetCheck() == BST_CHECKED;
	if (CButton(GetDlgItem(IDC_RADIO_DEPTH_WRITE_ADAPTIVE)).GetCheck() == BST_CHECKED)
	{
		config.generalEmulation.enableFragmentDepthWrite = Config::FragDepthWriteMode::adaptive;
	}
	if (CButton(GetDlgItem(IDC_RADIO_DEPTH_WRITE_ENABLED)).GetCheck() == BST_CHECKED)
	{
		config.generalEmulation.enableFragmentDepthWrite = Config::FragDepthWriteMode::enabled;
	}
	if (CButton(GetDlgItem(IDC_RADIO_DEPTH_WRITE_DISABLED)).GetCheck() == BST_CHECKED)
	{
		config.generalEmulation.enableFragmentDepthWrite = Config::FragDepthWriteMode::disabled;
	}

	int maxLen = 5;
	std::wstring path;
	path.resize(maxLen + 1);
	CEdit(GetDlgItem(IDC_EDIT_SHADOW_DELIMITER)).GetWindowText((wchar_t*)path.data(), static_cast<int>(path.size()));

	config.angle.shadowDelimiter = std::stoi(path.c_str());
}
