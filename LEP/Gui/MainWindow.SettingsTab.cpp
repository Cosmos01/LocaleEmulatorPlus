module;

#include "../../LEPCommon/LEPMacros.hpp"
#include <Windows.h>
#include <shellapi.h>

module LEP.Gui.MainWindow;

import LEP.Gui.Win32Ui;
import LEP.Updater;

NAMESPACE_BEGIN(lep::gui)

void MainWindow::buildSettingsTab(const HWND page)
{
    const int margin = s(12);
    const int boxW = s(696);
    const int innerX = margin + s(14);
    int y = margin;

    // 1. 语言与基本状态
    createLabel(page, m_font, m_i18n.tr("settings", "lang_label"), margin, y + s(4), s(110), s(20));
    m_settingsLangCombo = createComboBox(page, m_font, margin + s(116), y, s(220), s(180), kIdSettingsLangCombo);
    int selectedLang = 0;
    for (size_t i = 0; i < m_languages.size(); ++i) {
        SendMessageW(m_settingsLangCombo, CB_ADDSTRING, 0, (LPARAM)m_languages[i].displayName.c_str());
        if (equalsIgnoreCaseW(m_languages[i].code, m_config.language)) {
            selectedLang = (int)i;
        }
    }
    SendMessageW(m_settingsLangCombo, CB_SETCURSEL, selectedLang, 0);
    createLabel(page, m_font, m_i18n.tr("settings", "lang_apply_hint"), margin + s(348), y + s(4), s(350), s(20));
    y += s(38);

    createLabel(page, m_boldFont,
        std::format(L"{} {}", m_i18n.tr("settings", "version_label"), LEP_APP_VERSION_WSTR),
        margin, y, s(260), s(22));
    createLabel(page, m_font,
        isPackagedApp() ? m_i18n.tr("settings", "mode_store") : m_i18n.tr("settings", "mode_portable"),
        margin + s(270), y, s(420), s(22));
    y += s(28);

    createLabel(page, m_font, m_i18n.tr("settings", "config_path_label"), margin, y + s(3), s(110), s(20));
    createEdit(page, m_font, m_configPath.wstring(), margin + s(116), y, boxW - s(116), s(24), 0, ES_READONLY);
    y += s(40);

    // 2. 核心组件自检卡片
    const auto comps = inspectCoreComponents(m_appDir);
    const int boxH = s(36) + (int)comps.size() * s(24);
    createGroupBox(page, m_boldFont, m_i18n.tr("settings", "core_status_group"), margin, y, boxW, boxH);
    int cy = y + s(26);
    for (const auto& c : comps) {
        const std::wstring badge = c.present ? L"[OK] " : L"[MISSING] ";
        const std::wstring stateText = c.present ? m_i18n.tr("settings", "core_ok") : m_i18n.tr("settings", "core_missing");
        createLabel(page, m_font, badge + c.fileName + L"  -  " + stateText, innerX, cy, boxW - s(28), s(20));
        cy += s(24);
    }
    y += boxH + s(14);

    // 3. Magpie 便携版窗口放大联动
    const int magpieBoxH = s(96);
    createGroupBox(page, m_boldFont, m_i18n.tr("settings", "magpie_group"), margin, y, boxW, magpieBoxH);
    const int my = y + s(24);
    const int openBtnW = s(106);
    const int browseBtnW = s(78);
    const int btnGap = s(6);
    createLabel(page, m_font, m_i18n.tr("settings", "magpie_path_label"), innerX, my + s(3), s(96), s(20));
    const int editX = innerX + s(100);
    const int editW = boxW - s(28) - s(100) - browseBtnW - openBtnW - btnGap * 2;
    m_settingsMagpiePathEdit = createEdit(page, m_font, m_config.magpiePath, editX, my, editW, s(24), kIdSettingsMagpiePathEdit, ES_READONLY);
    createButton(page, m_font, m_i18n.tr("launch", "browse"), editX + editW + btnGap, my - s(1), browseBtnW, s(26), kIdSettingsMagpieBrowseBtn);
    createButton(page, m_font, m_i18n.tr("settings", "magpie_open"), editX + editW + btnGap + browseBtnW + btnGap, my - s(1), openBtnW, s(26), kIdSettingsMagpieOpenBtn);
    m_settingsMagpieStatusLabel = createLabel(page, m_font, L"", innerX, my + s(34), boxW - s(28), s(32));
    y += magpieBoxH + s(14);

    // 4. 快捷打开目录按钮 + 便携版检查更新按钮（Store 版不显示更新检查，走微软商店自动更新）
    createButton(page, m_font, m_i18n.tr("settings", "open_config_dir"), margin, y, s(140), s(30), kIdSettingsOpenConfigDirBtn);
    createButton(page, m_font, m_i18n.tr("settings", "open_log_dir"), margin + s(152), y, s(140), s(30), kIdSettingsOpenLogDirBtn);
    createButton(page, m_font, m_i18n.tr("settings", "open_app_dir"), margin + s(304), y, s(140), s(30), kIdSettingsOpenAppDirBtn);
    m_settingsCheckUpdateBtn = nullptr;
    if (!isPackagedApp()) {
        m_settingsCheckUpdateBtn = createButton(
            page, m_font, m_i18n.tr("settings", "check_update"),
            margin + s(456), y, s(150), s(30), kIdSettingsCheckUpdateBtn);
    }
}

void MainWindow::handleUpdateCheckDone(const LPARAM lParam)
{
    m_updateCheckInFlight = false;
    if (m_settingsCheckUpdateBtn && IsWindow(m_settingsCheckUpdateBtn)) {
        EnableWindow(m_settingsCheckUpdateBtn, TRUE);
    }

    auto* pResult = (std::expected<ReleaseUpdateInfo, std::wstring>*)lParam;
    if (!pResult) {
        return;
    }
    std::unique_ptr<std::expected<ReleaseUpdateInfo, std::wstring>> guard(pResult);

    if (!*guard) {
        setStatus(m_i18n.tr("settings", "update_failed"));
        MessageBoxW(m_hwnd,
            (m_i18n.tr("settings", "update_failed") + L"\n" + guard->error()).c_str(),
            m_i18n.tr("app", "error").c_str(), MB_OK | MB_ICONWARNING);
        return;
    }

    const auto& info = **guard;
    if (info.hasUpdate) {
        setStatus(std::format(L"{} v{}", m_i18n.tr("settings", "update_found_status"), info.latestVersion));
        const std::wstring msg = std::format(
            L"{} v{} -> v{}\n\n{}",
            m_i18n.tr("settings", "update_found_prefix"),
            LEP_APP_VERSION_WSTR,
            info.latestVersion,
            m_i18n.tr("settings", "update_open_prompt"));
        if (MessageBoxW(m_hwnd, msg.c_str(), m_i18n.tr("app", "info").c_str(), MB_YESNO | MB_ICONINFORMATION) == IDYES) {
            ShellExecuteW(m_hwnd, L"open", info.releaseUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
    }
    else {
        setStatus(m_i18n.tr("settings", "update_latest"));
        MessageBoxW(m_hwnd,
            std::format(L"{} (v{})", m_i18n.tr("settings", "update_latest"), LEP_APP_VERSION_WSTR).c_str(),
            m_i18n.tr("app", "info").c_str(), MB_OK | MB_ICONINFORMATION);
    }
}

void MainWindow::refreshSettingsTab()
{
    if (m_settingsMagpiePathEdit) {
        setControlText(m_settingsMagpiePathEdit, m_config.magpiePath);
    }
    if (m_settingsMagpieStatusLabel) {
        const fs::path resolved = resolveMagpiePath(m_appDir, m_config.magpiePath);
        if (!resolved.empty()) {
            setControlText(m_settingsMagpieStatusLabel,
                m_i18n.tr("settings", "magpie_status_ready") + resolved.wstring());
        }
        else {
            setControlText(m_settingsMagpieStatusLabel, m_i18n.tr("settings", "magpie_status_missing"));
        }
    }
}

bool MainWindow::handleSettingsCommand(const WORD id, const WORD notifyCode)
{
    if (id == kIdSettingsLangCombo && notifyCode == CBN_SELCHANGE) {
        const LRESULT idx = SendMessageW(m_settingsLangCombo, CB_GETCURSEL, 0, 0);
        if (idx >= 0 && (size_t)idx < m_languages.size()) {
            const std::wstring newLang = m_languages[(size_t)idx].code;
            if (!equalsIgnoreCaseW(newLang, m_config.language)) {
                m_config.language = newLang;
                (void)saveGlobalConfig(m_configPath, m_config);
                m_i18n.load(m_appDir, m_config.language);
                rebuildUi();
            }
        }
        return true;
    }

    if (id == kIdSettingsMagpieBrowseBtn) {
        const fs::path cur = resolveMagpiePath(m_appDir, m_config.magpiePath);
        const fs::path initDir = !cur.empty() ? cur.parent_path() : m_appDir;
        if (const auto chosen = browseOpenTargetFile(m_hwnd, initDir)) {
            m_config.magpiePath = chosen->wstring();
            (void)saveGlobalConfig(m_configPath, m_config);
            refreshSettingsTab();
            setStatus(m_i18n.tr("profiles", "saved_ok"));
        }
        return true;
    }

    if (id == kIdSettingsMagpieOpenBtn) {
        const fs::path resolved = resolveMagpiePath(m_appDir, m_config.magpiePath);
        if (resolved.empty()) {
            MessageBoxW(m_hwnd, m_i18n.tr("settings", "magpie_status_missing").c_str(),
                m_i18n.tr("app", "info").c_str(), MB_OK | MB_ICONINFORMATION);
        }
        else {
            ShellExecuteW(m_hwnd, L"open", resolved.c_str(), nullptr, resolved.parent_path().c_str(), SW_SHOWNORMAL);
        }
        return true;
    }

    if (id == kIdSettingsOpenConfigDirBtn) {
        const fs::path dir = m_configPath.parent_path();
        std::error_code ec;
        fs::create_directories(dir, ec);
        ShellExecuteW(m_hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return true;
    }

    if (id == kIdSettingsOpenLogDirBtn) {
        const fs::path dir = isPackagedApp() ? (m_configPath.parent_path() / L"Log") : (m_appDir / L"Log");
        std::error_code ec;
        fs::create_directories(dir, ec);
        ShellExecuteW(m_hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return true;
    }

    if (id == kIdSettingsOpenAppDirBtn) {
        ShellExecuteW(m_hwnd, L"open", m_appDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return true;
    }

    if (id == kIdSettingsCheckUpdateBtn && !m_updateCheckInFlight) {
        m_updateCheckInFlight = true;
        if (m_settingsCheckUpdateBtn) {
            EnableWindow(m_settingsCheckUpdateBtn, FALSE);
        }
        setStatus(m_i18n.tr("settings", "update_checking"));
        const HWND targetHwnd = m_hwnd;
        std::thread([targetHwnd]()
            {
                auto* pRes = new std::expected<ReleaseUpdateInfo, std::wstring>(
                    checkGithubReleaseUpdate(L"julixian", L"LocaleEmulatorPlus", LEP_APP_VERSION_WSTR));
                if (!PostMessageW(targetHwnd, kMsgUpdateCheckDone, 0, (LPARAM)pRes)) {
                    delete pRes;
                }
            }).detach();
        return true;
    }

    return false;
}

NAMESPACE_END(lep::gui)
