module;

#include "../../LEPCommon/LEPMacros.hpp"
#include <Windows.h>
#include <CommCtrl.h>
#include <shellapi.h>

module LEP.Gui.InstalledAppDialog;

import LEP.Gui.Win32Ui;
import LEP.InstalledAppManager;

NAMESPACE_BEGIN(lep::gui)

namespace
{
    enum ControlId
    {
        kIdFilterEdit = 3101,
        kIdShowAllCheck,
        kIdUninstallList,
        kIdUninstallDetailLabel,
        kIdRelatedList,
        kIdRemoveBtn,
        kIdExportBtn,
        kIdCloseBtn,
        kIdStatusLabel,
    };

    struct InstalledAppDialogCtx
    {
        fs::path appDir;
        const I18n* pI18n = nullptr;
        fs::path targetPath;

        std::vector<InstalledAppEntry> allUninstalls;
        std::vector<size_t> visibleUninstallIndices;
        int selectedUninstallVisibleIdx = -1;

        std::vector<RelatedRegKeyEntry> relatedKeys;
        bool suppressingEvents = false;

        HFONT font = nullptr;
        HFONT boldFont = nullptr;
        HWND filterEdit = nullptr;
        HWND showAllCheck = nullptr;
        HWND uninstallList = nullptr;
        HWND uninstallDetailLabel = nullptr;
        HWND relatedList = nullptr;
        HWND removeBtn = nullptr;
        HWND exportBtn = nullptr;
        HWND statusLabel = nullptr;
    };

    const InstalledAppEntry* getSelectedUninstall(const InstalledAppDialogCtx& ctx)
    {
        if (ctx.selectedUninstallVisibleIdx < 0 ||
            (size_t)ctx.selectedUninstallVisibleIdx >= ctx.visibleUninstallIndices.size())
        {
            return nullptr;
        }
        const size_t realIdx = ctx.visibleUninstallIndices[(size_t)ctx.selectedUninstallVisibleIdx];
        if (realIdx >= ctx.allUninstalls.size()) {
            return nullptr;
        }
        return &ctx.allUninstalls[realIdx];
    }

    void updateButtonStates(const InstalledAppDialogCtx& ctx)
    {
        const InstalledAppEntry* sel = getSelectedUninstall(ctx);
        if (ctx.removeBtn) {
            EnableWindow(ctx.removeBtn, sel != nullptr);
            const bool needShield = sel && sel->needsAdmin && !isAdministrator();
            SendMessageW(ctx.removeBtn, BCM_SETSHIELD, 0, needShield ? TRUE : FALSE);
        }

        bool anyCheckedRelated = false;
        if (ctx.relatedList) {
            const int count = ListView_GetItemCount(ctx.relatedList);
            for (int i = 0; i < count; ++i) {
                if (ListView_GetCheckState(ctx.relatedList, i)) {
                    anyCheckedRelated = true;
                    break;
                }
            }
        }
        if (ctx.exportBtn) {
            EnableWindow(ctx.exportBtn, sel != nullptr || anyCheckedRelated);
        }

        if (ctx.uninstallDetailLabel) {
            if (sel) {
                setControlText(ctx.uninstallDetailLabel,
                    ctx.pI18n->tr("installed_app", "selected_reg_prefix", L"注册表位置：") + sel->fullRegPath);
            }
            else {
                setControlText(ctx.uninstallDetailLabel,
                    ctx.pI18n->tr("installed_app", "no_uninstall_selected", L"未选中已安装应用项（可勾选「显示全部已安装应用」手动查找，或直接导出下方关联注册表）。"));
            }
        }
    }

    void populateRelatedList(InstalledAppDialogCtx& ctx)
    {
        if (!ctx.relatedList) {
            return;
        }
        ctx.suppressingEvents = true;
        ListView_DeleteAllItems(ctx.relatedList);

        const InstalledAppEntry* sel = getSelectedUninstall(ctx);
        ctx.relatedKeys = scanRelatedRegistryKeys(ctx.appDir, ctx.targetPath, sel);

        for (size_t i = 0; i < ctx.relatedKeys.size(); ++i) {
            const auto& item = ctx.relatedKeys[i];
            LVITEMW lvi{};
            lvi.mask = LVIF_TEXT;
            lvi.iItem = (int)i;
            lvi.iSubItem = 0;
            lvi.pszText = const_cast<LPWSTR>(item.shortRegPath.c_str());
            const int row = ListView_InsertItem(ctx.relatedList, &lvi);
            if (row >= 0) {
                ListView_SetItemText(ctx.relatedList, row, 1, const_cast<LPWSTR>(item.matchReason.c_str()));
                ListView_SetItemText(ctx.relatedList, row, 2, const_cast<LPWSTR>(item.valuePreview.c_str()));
                ListView_SetCheckState(ctx.relatedList, row, item.defaultChecked ? TRUE : FALSE);
            }
        }

        ctx.suppressingEvents = false;
        updateButtonStates(ctx);
    }

    void populateUninstallList(InstalledAppDialogCtx& ctx, const bool autoSelectFirst)
    {
        if (!ctx.uninstallList) {
            return;
        }
        ctx.suppressingEvents = true;
        ListView_DeleteAllItems(ctx.uninstallList);
        ctx.visibleUninstallIndices.clear();
        ctx.selectedUninstallVisibleIdx = -1;

        const std::wstring filterLower = toLowerW(trimW(getControlText(ctx.filterEdit)));
        const bool showAll = ctx.showAllCheck &&
            (SendMessageW(ctx.showAllCheck, BM_GETCHECK, 0, 0) == BST_CHECKED);

        for (size_t i = 0; i < ctx.allUninstalls.size(); ++i) {
            const auto& e = ctx.allUninstalls[i];
            if (!showAll && filterLower.empty() && e.matchScore <= 0) {
                continue;
            }
            if (!filterLower.empty()) {
                const bool hit =
                    toLowerW(e.displayName).find(filterLower) != std::wstring::npos ||
                    toLowerW(e.publisher).find(filterLower) != std::wstring::npos ||
                    toLowerW(e.installLocation).find(filterLower) != std::wstring::npos ||
                    toLowerW(e.keyName).find(filterLower) != std::wstring::npos;
                if (!hit) {
                    continue;
                }
            }

            const int rowIdx = (int)ctx.visibleUninstallIndices.size();
            ctx.visibleUninstallIndices.push_back(i);

            const std::wstring matchCol = e.matchReason.empty() ? L"-" : e.matchReason;
            LVITEMW lvi{};
            lvi.mask = LVIF_TEXT;
            lvi.iItem = rowIdx;
            lvi.iSubItem = 0;
            lvi.pszText = const_cast<LPWSTR>(matchCol.c_str());
            const int inserted = ListView_InsertItem(ctx.uninstallList, &lvi);
            if (inserted >= 0) {
                ListView_SetItemText(ctx.uninstallList, inserted, 1, const_cast<LPWSTR>(e.displayName.c_str()));
                ListView_SetItemText(ctx.uninstallList, inserted, 2, const_cast<LPWSTR>(e.publisher.c_str()));
                ListView_SetItemText(ctx.uninstallList, inserted, 3, const_cast<LPWSTR>(e.installLocation.c_str()));
                ListView_SetItemText(ctx.uninstallList, inserted, 4, const_cast<LPWSTR>(e.shortRegPath.c_str()));
            }
        }

        if (autoSelectFirst && !ctx.visibleUninstallIndices.empty()) {
            const auto& first = ctx.allUninstalls[ctx.visibleUninstallIndices.front()];
            if (first.matchScore > 0) {
                ListView_SetItemState(ctx.uninstallList, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                ctx.selectedUninstallVisibleIdx = 0;
            }
        }

        ctx.suppressingEvents = false;
        populateRelatedList(ctx);
    }

    void rescanAll(InstalledAppDialogCtx& ctx)
    {
        ctx.allUninstalls = scanInstalledApps(ctx.targetPath);
        size_t matchedCount = 0;
        for (const auto& e : ctx.allUninstalls) {
            if (e.matchScore > 0) {
                ++matchedCount;
            }
        }

        // 若未自动匹配到任何卸载项，自动勾选「显示全部已安装应用」便于手动检索
        if (ctx.showAllCheck) {
            ctx.suppressingEvents = true;
            SendMessageW(ctx.showAllCheck, BM_SETCHECK, matchedCount == 0 ? BST_CHECKED : BST_UNCHECKED, 0);
            ctx.suppressingEvents = false;
        }

        populateUninstallList(ctx, matchedCount > 0);

        if (ctx.statusLabel) {
            const std::wstring msg = matchedCount > 0
                ? std::format(L"已自动匹配 {} 条已安装应用、{} 条关联注册表项。", matchedCount, ctx.relatedKeys.size())
                : std::format(L"未自动定位到卸载列表项（已展开全部 {} 条供搜索），扫描到 {} 条关联注册表项。",
                    ctx.allUninstalls.size(), ctx.relatedKeys.size());
            setControlText(ctx.statusLabel, msg);
        }
    }

    void handleRemoveSelectedUninstall(const HWND hwnd, InstalledAppDialogCtx& ctx)
    {
        const InstalledAppEntry* sel = getSelectedUninstall(ctx);
        if (!sel) {
            return;
        }

        const std::wstring ask = std::format(
            L"确定要从 Windows「已安装应用」列表中移除以下条目吗？\n\n"
            L"应用名称：{}\n"
            L"注册表项：{}\n\n"
            L"说明：此操作仅删除注册表中的卸载列表记录，不会删除任何游戏文件或存档。",
            sel->displayName,
            sel->fullRegPath);

        if (MessageBoxW(hwnd, ask.c_str(),
                ctx.pI18n->tr("app", "confirm", L"确认").c_str(),
                MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        {
            return;
        }

        const std::wstring removedName = sel->displayName;
        const auto res = removeInstalledAppEntry(*sel, hwnd);
        if (!res) {
            MessageBoxW(hwnd, res.error().c_str(),
                ctx.pI18n->tr("app", "error", L"错误").c_str(), MB_OK | MB_ICONERROR);
            return;
        }

        rescanAll(ctx);
        setControlText(ctx.statusLabel, L"已从「已安装应用」列表移除：" + removedName);
    }

    void handleGenerateScripts(const HWND hwnd, InstalledAppDialogCtx& ctx)
    {
        const InstalledAppEntry* sel = getSelectedUninstall(ctx);
        std::vector<RelatedRegKeyEntry> checked;
        if (ctx.relatedList) {
            const int count = ListView_GetItemCount(ctx.relatedList);
            for (int i = 0; i < count && (size_t)i < ctx.relatedKeys.size(); ++i) {
                if (ListView_GetCheckState(ctx.relatedList, i)) {
                    checked.push_back(ctx.relatedKeys[(size_t)i]);
                }
            }
        }

        if (!sel && checked.empty()) {
            MessageBoxW(hwnd,
                ctx.pI18n->tr("installed_app", "nothing_to_export", L"请先在上方选中已安装应用项，或在下方勾选至少一条关联注册表项。").c_str(),
                ctx.pI18n->tr("app", "info", L"提示").c_str(), MB_OK | MB_ICONINFORMATION);
            return;
        }

        // 默认保存到 <游戏目录>\_LEP_RegBackup；若目标目录不可写（如 Program Files / ISO），弹出目录选择器
        const fs::path gameDir = ctx.targetPath.parent_path();
        fs::path outputDir = gameDir / L"_LEP_RegBackup";
        const DirectoryWriteStatus dirSt = probeDirectoryWriteStatus(gameDir);
        if (dirSt != DirectoryWriteStatus::Writable) {
            const auto picked = browseSelectFolder(hwnd, gameDir);
            if (!picked) {
                return;
            }
            outputDir = *picked;
        }

        const auto genRes = generateRegScripts(ctx.targetPath, outputDir, sel, checked);
        if (!genRes) {
            MessageBoxW(hwnd, genRes.error().c_str(),
                ctx.pI18n->tr("app", "error", L"错误").c_str(), MB_OK | MB_ICONERROR);
            return;
        }

        std::wstring summary = L"已生成以下备份与清理脚本：\n\n目录：" + genRes->outputDir.wstring() + L"\n\n";
        summary += std::format(L"• 01_完整注册表备份.reg（含 {} 个键）\n", genRes->backupKeyCount);
        if (!genRes->portableBatPath.empty()) {
            summary += std::format(L"• 02_免安装绿化导入.bat（含 {} 个业务键，换目录/重装双击自动适配路径）\n", genRes->portableKeyCount);
        }
        else {
            summary += L"• （未勾选非卸载业务键，未生成免安装绿化导入脚本）\n";
        }
        summary += std::format(L"• 03_彻底清除游戏注册表.bat（覆盖 {} 个根项，删游戏前双击可彻底清理）\n", genRes->cleanupKeyCount);
        summary += L"\n是否立即打开所在文件夹？";

        setControlText(ctx.statusLabel, L"脚本已生成：" + genRes->outputDir.wstring());

        if (MessageBoxW(hwnd, summary.c_str(),
                ctx.pI18n->tr("installed_app", "export_done_title", L"脚本已生成").c_str(),
                MB_YESNO | MB_ICONINFORMATION) == IDYES)
        {
            ShellExecuteW(hwnd, L"open", genRes->outputDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
    }

    void addListViewColumn(const HWND lv, const int idx, const std::wstring& title, const int width)
    {
        LVCOLUMNW col{};
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        col.iSubItem = idx;
        col.cx = width;
        col.pszText = const_cast<LPWSTR>(title.c_str());
        ListView_InsertColumn(lv, idx, &col);
    }

    LRESULT CALLBACK installedAppDialogProc(const HWND hwnd, const UINT msg, const WPARAM wParam, const LPARAM lParam)
    {
        auto* ctx = (InstalledAppDialogCtx*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

        switch (msg)
        {
        case WM_NCCREATE:
        {
            auto* cs = (CREATESTRUCTW*)lParam;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
            return TRUE;
        }

        case WM_CREATE:
        {
            ctx = (InstalledAppDialogCtx*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
            const UINT dpi = getWindowDpi(hwnd);
            auto s = [&](const int px) { return scaleDpi(px, dpi); };

            ctx->font = createUiFont(dpi, 9, false);
            ctx->boldFont = createUiFont(dpi, 9, true);
            applyModernWindowChrome(hwnd);

            const auto& i18n = *ctx->pI18n;
            const int margin = s(14);
            const int fullW = s(732);
            int y = s(12);

            createLabel(hwnd, ctx->boldFont,
                i18n.tr("installed_app", "target_prefix", L"目标程序：") + ctx->targetPath.wstring(),
                margin, y, fullW, s(22), 0, SS_PATHELLIPSIS);
            y += s(26);

            // 区块 1：Windows 已安装应用列表项
            const int box1H = s(238);
            createGroupBox(hwnd, ctx->boldFont,
                i18n.tr("installed_app", "uninstall_group", L"Windows「已安装应用」列表项（卸载注册表）"),
                margin, y, fullW, box1H);

            const int innerX = margin + s(12);
            const int innerW = fullW - s(24);
            createLabel(hwnd, ctx->font, i18n.tr("installed_app", "filter_label", L"筛选："),
                innerX, y + s(26), s(46), s(22));
            ctx->filterEdit = createEdit(hwnd, ctx->font, L"",
                innerX + s(48), y + s(23), s(340), s(24), kIdFilterEdit);
            ctx->showAllCheck = createCheckbox(hwnd, ctx->font,
                i18n.tr("installed_app", "show_all", L"显示全部已安装应用（未自动匹配时可手动查找）"),
                innerX + s(402), y + s(24), s(304), s(22), kIdShowAllCheck);

            ctx->uninstallList = CreateWindowExW(
                WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
                innerX, y + s(54), innerW, s(150),
                hwnd, (HMENU)(INT_PTR)kIdUninstallList, GetModuleHandleW(nullptr), nullptr);
            SendMessageW(ctx->uninstallList, WM_SETFONT, (WPARAM)ctx->font, TRUE);
            ListView_SetExtendedListViewStyle(ctx->uninstallList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
            addListViewColumn(ctx->uninstallList, 0, i18n.tr("installed_app", "col_match", L"匹配"), s(96));
            addListViewColumn(ctx->uninstallList, 1, i18n.tr("installed_app", "col_name", L"应用名称"), s(185));
            addListViewColumn(ctx->uninstallList, 2, i18n.tr("installed_app", "col_publisher", L"发布者"), s(105));
            addListViewColumn(ctx->uninstallList, 3, i18n.tr("installed_app", "col_location", L"安装目录"), s(160));
            addListViewColumn(ctx->uninstallList, 4, i18n.tr("installed_app", "col_reg", L"注册表位置"), s(150));

            ctx->uninstallDetailLabel = createLabel(hwnd, ctx->font, L"",
                innerX, y + s(210), innerW, s(20), kIdUninstallDetailLabel, SS_PATHELLIPSIS);
            y += box1H + s(10);

            // 区块 2：关联的游戏注册表项
            const int box2H = s(214);
            createGroupBox(hwnd, ctx->boldFont,
                i18n.tr("installed_app", "related_group", L"扫描到的关联游戏注册表项（供备份 / 免安装绿化 / 彻底清理）"),
                margin, y, fullW, box2H);

            ctx->relatedList = CreateWindowExW(
                WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS,
                innerX, y + s(24), innerW, s(156),
                hwnd, (HMENU)(INT_PTR)kIdRelatedList, GetModuleHandleW(nullptr), nullptr);
            SendMessageW(ctx->relatedList, WM_SETFONT, (WPARAM)ctx->font, TRUE);
            ListView_SetExtendedListViewStyle(ctx->relatedList, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
            addListViewColumn(ctx->relatedList, 0, i18n.tr("installed_app", "col_reg_key", L"注册表键路径"), s(310));
            addListViewColumn(ctx->relatedList, 1, i18n.tr("installed_app", "col_reason", L"匹配依据"), s(96));
            addListViewColumn(ctx->relatedList, 2, i18n.tr("installed_app", "col_preview", L"键值预览"), s(285));

            createLabel(hwnd, ctx->font,
                i18n.tr("installed_app", "related_hint", L"勾选要纳入备份（.reg）、免安装绿化导入（.bat）与彻底清理脚本（.bat）的项；均不会删除游戏文件。"),
                innerX, y + s(186), innerW, s(20));
            y += box2H + s(12);

            // 底部按钮行（两个核心按钮 + 关闭）
            ctx->removeBtn = createButton(hwnd, ctx->boldFont,
                i18n.tr("installed_app", "btn_remove", L"从已安装应用列表中移除"),
                margin, y, s(206), s(32), kIdRemoveBtn, true);
            ctx->exportBtn = createButton(hwnd, ctx->font,
                i18n.tr("installed_app", "btn_export", L"生成备份与清理脚本"),
                margin + s(216), y, s(188), s(32), kIdExportBtn);
            createButton(hwnd, ctx->font,
                i18n.tr("app", "close", L"关闭"),
                margin + fullW - s(88), y, s(88), s(32), kIdCloseBtn);
            y += s(38);

            ctx->statusLabel = createLabel(hwnd, ctx->font, L"", margin, y, fullW, s(20), kIdStatusLabel, SS_PATHELLIPSIS);

            rescanAll(*ctx);
            return 0;
        }

        case WM_COMMAND:
        {
            if (!ctx || ctx->suppressingEvents) {
                return 0;
            }
            const WORD id = LOWORD(wParam);
            const WORD code = HIWORD(wParam);

            if (id == kIdFilterEdit && code == EN_CHANGE) {
                populateUninstallList(*ctx, false);
                return 0;
            }
            if (id == kIdShowAllCheck && code == BN_CLICKED) {
                populateUninstallList(*ctx, false);
                return 0;
            }
            if (id == kIdRemoveBtn) {
                handleRemoveSelectedUninstall(hwnd, *ctx);
                return 0;
            }
            if (id == kIdExportBtn) {
                handleGenerateScripts(hwnd, *ctx);
                return 0;
            }
            if (id == kIdCloseBtn || id == IDCANCEL) {
                DestroyWindow(hwnd);
                return 0;
            }
            return 0;
        }

        case WM_NOTIFY:
        {
            if (!ctx || ctx->suppressingEvents) {
                return 0;
            }
            const auto* hdr = (const NMHDR*)lParam;
            if (hdr->idFrom == kIdUninstallList && hdr->code == LVN_ITEMCHANGED) {
                const auto* nmlv = (const NMLISTVIEW*)lParam;
                if ((nmlv->uChanged & LVIF_STATE) &&
                    ((nmlv->uNewState ^ nmlv->uOldState) & LVIS_SELECTED))
                {
                    const int sel = ListView_GetNextItem(ctx->uninstallList, -1, LVNI_SELECTED);
                    if (sel != ctx->selectedUninstallVisibleIdx) {
                        ctx->selectedUninstallVisibleIdx = sel;
                        populateRelatedList(*ctx);
                    }
                }
                return 0;
            }
            if (hdr->idFrom == kIdRelatedList && hdr->code == LVN_ITEMCHANGED) {
                const auto* nmlv = (const NMLISTVIEW*)lParam;
                if ((nmlv->uChanged & LVIF_STATE) &&
                    ((nmlv->uNewState ^ nmlv->uOldState) & LVIS_STATEIMAGEMASK))
                {
                    updateButtonStates(*ctx);
                }
                return 0;
            }
            return 0;
        }

        case WM_CTLCOLORSTATIC:
        {
            SetBkMode((HDC)wParam, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
        }

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            if (ctx) {
                if (ctx->font) DeleteObject(ctx->font);
                if (ctx->boldFont) DeleteObject(ctx->boldFont);
            }
            PostQuitMessage(0);
            return 0;
        }

        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

void showInstalledAppDialog(
    const HWND owner,
    const fs::path& appDir,
    const I18n& i18n,
    const fs::path& targetPath)
{
    static constexpr wchar_t kClassName[] = L"LEP_InstalledAppDialog";
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = installedAppDialogProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszClassName = kClassName;
        wc.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101));
        RegisterClassExW(&wc);
        registered = true;
    }

    InstalledAppDialogCtx ctx;
    ctx.appDir = appDir;
    ctx.pI18n = &i18n;
    ctx.targetPath = targetPath;

    const UINT dpi = getWindowDpi(owner);
    const int winW = scaleDpi(776, dpi);
    const int winH = scaleDpi(608, dpi);

    const std::wstring title = i18n.tr("installed_app", "dialog_title", L"清理已安装列表与游戏注册表") +
        L" - " + targetPath.filename().wstring();

    const HWND hwnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kClassName,
        title.c_str(),
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, winW, winH,
        owner, nullptr, GetModuleHandleW(nullptr), &ctx);
    if (!hwnd) {
        return;
    }

    centerWindow(hwnd, owner);
    if (owner) {
        EnableWindow(owner, FALSE);
    }

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
}

NAMESPACE_END(lep::gui)
