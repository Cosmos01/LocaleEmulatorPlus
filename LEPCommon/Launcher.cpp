module;

#include "LEPMacros.hpp"
#include "LaunchProtocol.hpp"
#include <Windows.h>
#include <shellapi.h>
#include <ShlObj.h>

module LEPCommon.Launcher;

import LEPCommon.StringUtils;
import LEPCommon.SystemInfo;
import LEPCommon.MagpieBridge;

NAMESPACE_BEGIN(lep)

namespace
{
    std::atomic<uint32_t> g_helperSequence{ 0 };

    template<size_t N>
    void copyWideFixed(WCHAR (&dst)[N], const std::wstring_view src)
    {
        std::memset(dst, 0, sizeof(dst));
        const size_t count = std::min(src.size(), N - 1);
        if (count > 0) {
            std::memcpy(dst, src.data(), count * sizeof(WCHAR));
        }
    }

    std::wstring replaceAllIgnoreCaseW(std::wstring_view input, std::wstring_view from, std::wstring_view to)
    {
        if (from.empty()) {
            return std::wstring(input);
        }
        const std::wstring lowerInput = toLowerW(input);
        const std::wstring lowerFrom = toLowerW(from);
        std::wstring result;
        result.reserve(input.size());
        size_t pos = 0;
        while (true) {
            const size_t found = lowerInput.find(lowerFrom, pos);
            if (found == std::wstring::npos) {
                result.append(input.substr(pos));
                break;
            }
            result.append(input.substr(pos, found - pos));
            result.append(to);
            pos = found + lowerFrom.size();
        }
        return result;
    }

    std::wstring expandWindowsEnvVars(const std::wstring& input)
    {
        if (input.find(L'%') == std::wstring::npos) {
            return input;
        }
        const DWORD needed = ExpandEnvironmentStringsW(input.c_str(), nullptr, 0);
        if (needed == 0 || needed > 32768) {
            return input;
        }
        std::wstring out(needed, L'\0');
        const DWORD written = ExpandEnvironmentStringsW(input.c_str(), out.data(), needed);
        if (written == 0 || written > needed) {
            return input;
        }
        if (!out.empty() && out.back() == L'\0') {
            out.pop_back();
        }
        return out;
    }

    std::expected<std::wstring, std::wstring> resolveSaveDirectory(
        const std::wstring& rawTemplate,
        const fs::path& actualTarget)
    {
        std::wstring tmpl = trimW(rawTemplate);
        if (tmpl.empty()) {
            tmpl = L"%GAME_DIR%\\LE_SaveData";
        }

        std::wstring gameDir = actualTarget.parent_path().wstring();
        while (gameDir.size() > 3 && (gameDir.back() == L'\\' || gameDir.back() == L'/')) {
            gameDir.pop_back();
        }
        const std::wstring gameName = actualTarget.stem().wstring();

        std::wstring expanded = replaceAllIgnoreCaseW(tmpl, L"%GAME_DIR%", gameDir);
        expanded = replaceAllIgnoreCaseW(expanded, L"%GAME_NAME%", gameName);
        expanded = expandWindowsEnvVars(expanded);
        expanded = trimW(expanded);

        if (expanded.empty()) {
            return std::unexpected(L"存档重定向目录无效或为空。");
        }

        fs::path resolved(expanded);
        std::error_code ec;
        if (resolved.is_relative()) {
            resolved = actualTarget.parent_path() / resolved;
        }
        resolved = fs::absolute(resolved, ec).lexically_normal();
        if (ec || resolved.empty()) {
            return std::unexpected(std::format(L"无法解析存档重定向目录：{}", expanded));
        }

        std::wstring result = resolved.wstring();
        while (result.size() > 3 && (result.back() == L'\\' || result.back() == L'/')) {
            result.pop_back();
        }

        if (result.size() > 220) {
            return std::unexpected(std::format(L"存档重定向目录路径过长（超过 220 字符）：{}", result));
        }

        // 不再提前创建 LE_SaveData 与 7 个空子目录；核心层会在游戏实际写入或迁移旧存档时按需创建。
        return result;
    }

    struct CaseInsensitiveEnvLess
    {
        bool operator()(const std::wstring& a, const std::wstring& b) const
        {
            return _wcsicmp(a.c_str(), b.c_str()) < 0;
        }
    };

    std::vector<wchar_t> buildCustomEnvironmentBlock(
        const std::wstring& saveRoot,
        const int proxyMode,
        const std::optional<ParsedProxyAddress>& parsedProxy,
        const std::wstring& regCaptureFile)
    {
        std::map<std::wstring, std::wstring, CaseInsensitiveEnvLess> envMap;
        if (LPWCH rawBlock = GetEnvironmentStringsW()) {
            for (const wchar_t* cur = rawBlock; *cur != L'\0'; ) {
                const size_t len = wcslen(cur);
                const std::wstring_view entry(cur, len);
                const size_t eqPos = entry.find(L'=', 1);
                if (eqPos != std::wstring_view::npos) {
                    envMap[std::wstring(entry.substr(0, eqPos))] = std::wstring(entry.substr(eqPos + 1));
                }
                cur += len + 1;
            }
            FreeEnvironmentStringsW(rawBlock);
        }

        if (!saveRoot.empty()) {
            auto joinSub = [&](std::wstring_view sub) -> std::wstring
                {
                    if (saveRoot.ends_with(L'\\')) {
                        return saveRoot + std::wstring(sub);
                    }
                    return saveRoot + L"\\" + std::wstring(sub);
                };

            envMap[L"APPDATA"] = joinSub(L"AppData\\Roaming");
            envMap[L"LOCALAPPDATA"] = joinSub(L"AppData\\Local");
            envMap[L"PROGRAMDATA"] = joinSub(L"ProgramData");
            envMap[L"ALLUSERSPROFILE"] = joinSub(L"ProgramData");
            envMap[L"USERPROFILE"] = saveRoot;
            envMap[L"PUBLIC"] = joinSub(L"Public");

            if (saveRoot.size() >= 3 && saveRoot[1] == L':' && (saveRoot[2] == L'\\' || saveRoot[2] == L'/')) {
                envMap[L"HOMEDRIVE"] = saveRoot.substr(0, 2);
                envMap[L"HOMEPATH"] = saveRoot.substr(2);
            }

            // 通过环境变量传递宿主原始目录映射，免去预先创建 LE_SaveData\.lep_orig_dirs.ini 空目录
            struct KnownFolderMap { std::wstring_view category; REFKNOWNFOLDERID folderId; };
            const KnownFolderMap kOrigFolders[] = {
                { L"Documents",         FOLDERID_Documents },
                { L"AppData\\Roaming",  FOLDERID_RoamingAppData },
                { L"AppData\\Local",    FOLDERID_LocalAppData },
                { L"AppData\\LocalLow", FOLDERID_LocalAppDataLow },
                { L"ProgramData",       FOLDERID_ProgramData },
                { L"Public\\Documents", FOLDERID_PublicDocuments },
                { L"Saved Games",       FOLDERID_SavedGames },
            };
            std::wstring origDirsVal = std::format(L"HostACP={}", GetACP());
            for (const auto& entry : kOrigFolders) {
                PWSTR pReal = nullptr;
                if (SUCCEEDED(SHGetKnownFolderPath(entry.folderId, 0, nullptr, &pReal)) && pReal) {
                    origDirsVal.push_back(L'|');
                    origDirsVal.append(entry.category);
                    origDirsVal.push_back(L'=');
                    origDirsVal.append(pReal);
                    CoTaskMemFree(pReal);
                }
            }
            envMap[L"LEP_ORIG_DIRS"] = std::move(origDirsVal);
        }

        if ((proxyMode == 1 || proxyMode == 2) && parsedProxy) {
            const std::wstring scheme = (proxyMode == 1) ? L"socks5h" : L"http";
            const std::wstring proxyUrl = std::format(L"{}://{}:{}", scheme, parsedProxy->host, parsedProxy->port);
            envMap[L"HTTP_PROXY"] = proxyUrl;
            envMap[L"HTTPS_PROXY"] = proxyUrl;
            envMap[L"ALL_PROXY"] = proxyUrl;
            envMap[L"NO_PROXY"] = L"localhost,127.0.0.1,::1";
        }

        if (!regCaptureFile.empty()) {
            envMap[L"LEP_REG_CAPTURE_FILE"] = regCaptureFile;
        }

        std::vector<wchar_t> block;
        for (const auto& [k, v] : envMap) {
            block.insert(block.end(), k.begin(), k.end());
            block.push_back(L'=');
            block.insert(block.end(), v.begin(), v.end());
            block.push_back(L'\0');
        }
        block.push_back(L'\0');
        return block;
    }

    std::expected<LaunchResult, std::wstring> launchDirectX64(
        const fs::path& appDir,
        const LEP::LEPB& env,
        const std::wstring& appPath,
        const std::wstring& cmdLine,
        const std::wstring& workDir,
        const DWORD creationFlags,
        const std::vector<wchar_t>& envBlock,
        const bool waitForExit)
    {
        const fs::path loaderPath = appDir / L"LoaderDll_x64.dll";
        const HMODULE hLoader = LoadLibraryW(loaderPath.c_str());
        if (!hLoader) {
            return std::unexpected(std::format(
                L"无法加载 {}（Win32 错误 {}）。请确认核心 DLL 完整且未被杀毒软件拦截。",
                loaderPath.filename().wstring(), GetLastError()));
        }

        const auto pCreate = (LEP::LepCreateProcess2_t)GetProcAddress(hLoader, "LepCreateProcess2");
        if (!pCreate) {
            FreeLibrary(hLoader);
            return std::unexpected(L"LoaderDll_x64.dll 中未找到 LepCreateProcess2 导出。");
        }

        LEP::LEPB mutableEnv = env;
        std::wstring mutableCmd = cmdLine;
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};

        const DWORD effectiveFlags = envBlock.empty()
            ? creationFlags
            : (creationFlags | CREATE_UNICODE_ENVIRONMENT);

        const LEP::NTSTATUS status = pCreate(
            &mutableEnv,
            appPath.empty() ? nullptr : appPath.c_str(),
            mutableCmd.empty() ? nullptr : mutableCmd.data(),
            workDir.empty() ? nullptr : workDir.c_str(),
            effectiveFlags,
            &si,
            &pi,
            nullptr,
            nullptr,
            envBlock.empty() ? nullptr : const_cast<wchar_t*>(envBlock.data()),
            nullptr);

        FreeLibrary(hLoader);

        if (status < 0) {
            return std::unexpected(std::format(L"LepCreateProcess2 (x64) 失败，NTSTATUS = 0x{:08X}", (uint32_t)status));
        }

        LaunchResult res{ .processId = pi.dwProcessId };
        if (pi.hThread) {
            CloseHandle(pi.hThread);
        }
        if (pi.hProcess) {
            if (waitForExit) {
                WaitForSingleObject(pi.hProcess, INFINITE);
                DWORD exitCode = 0;
                if (GetExitCodeProcess(pi.hProcess, &exitCode)) {
                    res.exitCode = exitCode;
                }
            }
            CloseHandle(pi.hProcess);
        }
        return res;
    }

    std::expected<LaunchResult, std::wstring> launchViaHelperX86(
        const fs::path& appDir,
        const LEP::LEPB& env,
        const std::wstring& appPath,
        const std::wstring& cmdLine,
        const std::wstring& workDir,
        const DWORD creationFlags,
        const std::vector<wchar_t>& envBlock,
        const bool waitForExit)
    {
        const fs::path helperExe = appDir / L"LEPHelper_x86.exe";
        std::error_code ec;
        if (!fs::is_regular_file(helperExe, ec)) {
            return std::unexpected(L"未找到 LEPHelper_x86.exe，无法启动 32 位目标程序。");
        }

        const uint32_t appBytes = (uint32_t)((appPath.size() + 1) * sizeof(wchar_t));
        const uint32_t cmdBytes = (uint32_t)((cmdLine.size() + 1) * sizeof(wchar_t));
        const uint32_t dirBytes = (uint32_t)((workDir.size() + 1) * sizeof(wchar_t));
        const uint32_t envBlockBytes = (uint32_t)(envBlock.size() * sizeof(wchar_t));
        const uint32_t totalSize = (uint32_t)sizeof(LaunchHelperPacket) + appBytes + cmdBytes + dirBytes + envBlockBytes;
        if (totalSize > kLaunchHelperMaxSize) {
            return std::unexpected(L"启动命令行或环境块过长。");
        }

        const uint32_t seq = ++g_helperSequence;
        const std::wstring mapName = std::format(L"Local\\LEP_LAUNCH_{}_{}", GetCurrentProcessId(), seq);
        const HANDLE hMap = CreateFileMappingW(
            INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, totalSize, mapName.c_str());
        if (!hMap) {
            return std::unexpected(std::format(L"CreateFileMappingW 失败，Win32 错误 {}", GetLastError()));
        }

        auto* pPacket = (LaunchHelperPacket*)MapViewOfFile(hMap, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, totalSize);
        if (!pPacket) {
            const DWORD err = GetLastError();
            CloseHandle(hMap);
            return std::unexpected(std::format(L"MapViewOfFile 失败，Win32 错误 {}", err));
        }

        std::memset(pPacket, 0, totalSize);
        pPacket->magic = kLaunchHelperMagic;
        pPacket->version = kLaunchHelperVersion;
        pPacket->totalSize = totalSize;
        pPacket->creationFlags = creationFlags;
        pPacket->status = (int32_t)0xC0000001L; // STATUS_UNSUCCESSFUL
        std::memcpy(pPacket->lepbBytes, &env, sizeof(env));

        uint32_t cursor = (uint32_t)sizeof(LaunchHelperPacket);
        auto writeStrFunc = [&](const std::wstring& str, uint32_t& outOffset, uint32_t& outChars)
            {
                if (str.empty()) {
                    outOffset = 0;
                    outChars = 0;
                    return;
                }
                outOffset = cursor;
                outChars = (uint32_t)str.size();
                std::memcpy((uint8_t*)pPacket + cursor, str.c_str(), (str.size() + 1) * sizeof(wchar_t));
                cursor += (uint32_t)((str.size() + 1) * sizeof(wchar_t));
            };

        writeStrFunc(appPath, pPacket->appOffset, pPacket->appChars);
        writeStrFunc(cmdLine, pPacket->cmdOffset, pPacket->cmdChars);
        writeStrFunc(workDir, pPacket->dirOffset, pPacket->dirChars);
        if (envBlockBytes > 0) {
            pPacket->envOffset = cursor;
            pPacket->envBytes = envBlockBytes;
            std::memcpy((uint8_t*)pPacket + cursor, envBlock.data(), envBlockBytes);
            cursor += envBlockBytes;
        }

        std::wstring helperCmd = std::format(L"{} {}", quoteCommandLineArg(helperExe.wstring()), mapName);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(
                helperExe.c_str(),
                helperCmd.data(),
                nullptr, nullptr, FALSE,
                CREATE_NO_WINDOW,
                nullptr,
                appDir.c_str(),
                &si, &pi))
        {
            const DWORD err = GetLastError();
            UnmapViewOfFile(pPacket);
            CloseHandle(hMap);
            return std::unexpected(std::format(L"启动 LEPHelper_x86.exe 失败，Win32 错误 {}", err));
        }

        WaitForSingleObject(pi.hProcess, INFINITE);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);

        const int32_t status = pPacket->status;
        const uint32_t win32Err = pPacket->win32Error;
        const uint32_t targetPid = pPacket->targetPid;

        UnmapViewOfFile(pPacket);
        CloseHandle(hMap);

        if (win32Err != 0) {
            return std::unexpected(std::format(L"LEPHelper_x86.exe 报告错误，Win32 错误 {}", win32Err));
        }
        if (status < 0) {
            return std::unexpected(std::format(L"LepCreateProcess2 (x86) 失败，NTSTATUS = 0x{:08X}", (uint32_t)status));
        }

        LaunchResult res{ .processId = targetPid };
        if (waitForExit && targetPid != 0) {
            if (const HANDLE hTarget = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, targetPid)) {
                WaitForSingleObject(hTarget, INFINITE);
                DWORD exitCode = 0;
                if (GetExitCodeProcess(hTarget, &exitCode)) {
                    res.exitCode = exitCode;
                }
                CloseHandle(hTarget);
            }
        }
        return res;
    }

    std::expected<LaunchResult, std::wstring> elevateViaSelf(const LaunchRequest& req)
    {
        const fs::path selfExe = getModuleFilePath();
        std::wstring args = L"run ";
        args += L"--locale " + quoteCommandLineArg(req.profile.locale) + L" ";
        args += L"--tz " + quoteCommandLineArg(req.profile.timezone) + L" ";
        args += std::format(L"--reg {} --ui {} ", req.profile.registryRedirection, req.profile.uiLanguageMode);
        if (req.profile.runWithSuspend) {
            args += L"--suspend ";
        }
        if (req.profile.redirectSaveDir) {
            const std::wstring saveArg = trimW(req.profile.saveDir).empty()
                ? L"%GAME_DIR%\\LE_SaveData"
                : trimW(req.profile.saveDir);
            args += L"--save-dir " + quoteCommandLineArg(saveArg) + L" ";
            if (req.profile.autoMoveOldSaves) {
                args += L"--auto-move-saves ";
            }
        }
        if (req.profile.enableFakeTime && !trimW(req.profile.fakeTime).empty()) {
            args += L"--fake-time " + quoteCommandLineArg(trimW(req.profile.fakeTime)) + L" ";
        }
        if (req.profile.disableFullscreen) {
            args += L"--disable-fullscreen ";
        }
        if (req.profile.magpieAutoScale) {
            args += L"--magpie ";
        }
        if ((req.profile.proxyMode == 1 || req.profile.proxyMode == 2) && !trimW(req.profile.proxyAddress).empty()) {
            const std::wstring prefix = (req.profile.proxyMode == 1) ? L"socks5://" : L"http://";
            if (const auto parsed = parseProxyAddress(req.profile.proxyAddress)) {
                args += L"--proxy " + quoteCommandLineArg(std::format(L"{}{}:{}", prefix, parsed->host, parsed->port)) + L" ";
            }
        }
        args += quoteCommandLineArg(req.targetPath.wstring());

        const std::wstring combinedExtra = !req.profile.arguments.empty()
            ? req.profile.arguments
            : req.extraArguments;
        if (!trimW(combinedExtra).empty()) {
            args += L" -- " + trimW(combinedExtra);
        }

        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.hwnd = req.ownerWindow;
        sei.lpVerb = L"runas";
        sei.lpFile = selfExe.c_str();
        sei.lpParameters = args.c_str();
        sei.nShow = SW_HIDE;

        if (!ShellExecuteExW(&sei)) {
            const DWORD err = GetLastError();
            if (err == ERROR_CANCELLED) {
                return std::unexpected(L"用户取消了管理员提权请求。");
            }
            return std::unexpected(std::format(L"请求管理员提权失败，Win32 错误 {}", err));
        }
        if (sei.hProcess) {
            if (req.waitForExit) {
                WaitForSingleObject(sei.hProcess, INFINITE);
            }
            CloseHandle(sei.hProcess);
        }
        return LaunchResult{};
    }

    // Microsoft Store 打包版位于受 WindowsApps 条件 ACL 保护的目录中，非打包子进程（如提权 rundll32.exe 代理）
    // 无法直接 LoadLibrary WindowsApps 内的 DLL。将 5 个核心运行时文件同步到 LocalState\runtime 后即可无障碍加载。
    fs::path resolveRuntimeDirectory(const fs::path& appDir)
    {
        if (!isPackagedApp()) {
            return appDir;
        }

        const fs::path runtimeDir = resolveGlobalConfigPath(appDir).parent_path() / L"runtime";
        std::error_code ec;
        fs::create_directories(runtimeDir, ec);
        if (ec) {
            return appDir;
        }

        constexpr std::array<std::wstring_view, 5> kRuntimeFiles = {
            L"LoaderDll_x64.dll",
            L"LocaleEmulatorPlus_x64.dll",
            L"LoaderDll_x86.dll",
            L"LocaleEmulatorPlus_x86.dll",
            L"LEPHelper_x86.exe",
        };

        for (const auto fileName : kRuntimeFiles) {
            const fs::path src = appDir / fileName;
            const fs::path dst = runtimeDir / fileName;
            if (!fs::is_regular_file(src, ec)) {
                continue;
            }
            bool needCopy = !fs::is_regular_file(dst, ec);
            if (!needCopy) {
                const auto srcSize = fs::file_size(src, ec);
                const auto dstSize = fs::file_size(dst, ec);
                const auto srcTime = fs::last_write_time(src, ec);
                const auto dstTime = fs::last_write_time(dst, ec);
                if (ec || srcSize != dstSize || srcTime != dstTime) {
                    needCopy = true;
                }
            }
            if (needCopy) {
                if (!CopyFileW(src.c_str(), dst.c_str(), FALSE)) {
                    // 若目标文件已存在且正被运行中的转区进程占用，继续沿用现有副本
                    if (!fs::is_regular_file(dst, ec)) {
                        return appDir;
                    }
                }
            }
        }

        return runtimeDir;
    }
}

std::expected<LEP::LEPB, std::wstring> buildEnvironmentBlock(
    const Profile& profile,
    const std::wstring_view resolvedSaveDir)
{
    const auto localeOpt = resolveLocaleDetails(profile.locale);
    if (!localeOpt && (!profile.ansiCodePage || !profile.localeId)) {
        return std::unexpected(std::format(L"无法解析区域名称：{}", profile.locale));
    }

    LEP::LEPB env{};
    env.Size = sizeof(env);
    env.Version = LEP::LEP_ENVIRONMENT_VERSION;
    env.AnsiCodePage = profile.ansiCodePage.value_or(localeOpt ? localeOpt->ansiCodePage : 932);
    env.OemCodePage = profile.oemCodePage.value_or(localeOpt ? localeOpt->oemCodePage : env.AnsiCodePage);
    env.LocaleId = profile.localeId.value_or(localeOpt ? localeOpt->lcid : 0x0411);
    env.FontCharset = profile.fontCharset.value_or(charsetFromAnsiCodePage(env.AnsiCodePage));
    env.RegistryRedirectionMode = (ULONG)std::clamp(profile.registryRedirection, 0, 2);
    env.HookUILanguageMode = (ULONG)std::clamp(profile.uiLanguageMode, 0, 2);

    const std::wstring tz = profile.timezone.empty() ? L"Tokyo Standard Time" : profile.timezone;
    copyWideFixed(env.TimezoneId, tz);
    if (!profile.standardNameOverride.empty()) {
        copyWideFixed(env.StandardNameOverride, profile.standardNameOverride);
    }
    if (!profile.daylightNameOverride.empty()) {
        copyWideFixed(env.DaylightNameOverride, profile.daylightNameOverride);
    }
    if (profile.redirectSaveDir && !resolvedSaveDir.empty()) {
        env.RedirectSaveDir = 1;
        env.SaveDirFlags = profile.autoMoveOldSaves
            ? LEP::LEP_SAVEDIR_FLAG_AUTO_MIGRATE_MOVE
            : LEP::LEP_SAVEDIR_FLAG_AUTO_MIGRATE_COPY;
        copyWideFixed(env.SaveDirPath, resolvedSaveDir);
    }
    if (profile.enableFakeTime) {
        const auto parsedTime = parseFakeTimeString(profile.fakeTime);
        if (!parsedTime) {
            return std::unexpected(std::format(
                L"伪造时间格式无效：「{}」。请使用 YYYY-MM-DD HH:MM:SS 格式（例如 2024-12-25 12:00:00）。",
                profile.fakeTime));
        }
        env.EnableFakeTime = 1;
        env.FakeTimeFlags = 0;
        env.FakeLocalTime = *parsedTime;
    }
    if (profile.disableFullscreen) {
        env.DisableFullscreen = 1;
        env.DisplayFlags = 0;
    }
    if (profile.proxyMode == 1 || profile.proxyMode == 2) {
        const auto parsedProxy = parseProxyAddress(profile.proxyAddress);
        if (!parsedProxy) {
            return std::unexpected(std::format(
                L"代理地址格式无效：「{}」。请使用 主机:端口 格式（例如 127.0.0.1:7890）。",
                profile.proxyAddress));
        }
        env.ProxyMode = (ULONG)profile.proxyMode;
        env.ProxyPort = parsedProxy->port;
        copyWideFixed(env.ProxyHost, parsedProxy->host);
    }

    return env;
}

std::expected<LaunchResult, std::wstring> launchTarget(const LaunchRequest& req)
{
    if (req.targetPath.empty()) {
        return std::unexpected(L"目标程序路径为空。");
    }

    std::error_code ec;
    fs::path actualTarget = fs::absolute(req.targetPath, ec);
    if (ec || actualTarget.empty()) {
        actualTarget = req.targetPath;
    }

    std::wstring extraArgs = !req.extraArguments.empty() ? req.extraArguments : req.profile.arguments;

    // 若用户直接拖入 .lnk 快捷方式，先解出目标路径
    if (equalsIgnoreCaseW(actualTarget.extension().wstring(), L".lnk")) {
        if (const auto lnk = resolveShortcutTarget(actualTarget)) {
            actualTarget = lnk->targetPath;
            if (extraArgs.empty() && !lnk->arguments.empty()) {
                extraArgs = lnk->arguments;
            }
        }
    }

    if (!fs::is_regular_file(actualTarget, ec)) {
        return std::unexpected(std::format(L"找不到目标文件：{}", actualTarget.wstring()));
    }

    if (req.profile.runAsAdmin && !isAdministrator()) {
        LaunchRequest elevatedReq = req;
        elevatedReq.targetPath = actualTarget;
        elevatedReq.extraArguments = extraArgs;
        return elevateViaSelf(elevatedReq);
    }

    if (req.profile.runWithSuspend && req.confirmSuspended) {
        const int answer = MessageBoxW(
            req.ownerWindow,
            L"当前配置勾选了「创建后保持挂起（CREATE_SUSPENDED）」。\n\n"
            L"点击「是」后程序将以挂起状态创建，等待你用调试器附加后手动恢复执行。",
            L"Locale Emulator Plus",
            MB_YESNO | MB_ICONINFORMATION);
        if (answer != IDYES) {
            return LaunchResult{};
        }
    }

    std::wstring resolvedSaveDir;
    if (req.profile.redirectSaveDir) {
        const auto saveDirExp = resolveSaveDirectory(req.profile.saveDir, actualTarget);
        if (!saveDirExp) {
            return std::unexpected(saveDirExp.error());
        }
        resolvedSaveDir = *saveDirExp;
    }

    std::optional<ParsedProxyAddress> parsedProxy;
    if (req.profile.proxyMode == 1 || req.profile.proxyMode == 2) {
        parsedProxy = parseProxyAddress(req.profile.proxyAddress);
        if (!parsedProxy) {
            return std::unexpected(std::format(
                L"代理地址格式无效：「{}」。请使用 主机:端口 格式（例如 127.0.0.1:7890）。",
                req.profile.proxyAddress));
        }
    }

    const std::wstring regCaptureFile = resolveRegCaptureFilePath(req.appDir, actualTarget).wstring();

    std::vector<wchar_t> envBlock;
    if (!resolvedSaveDir.empty() || parsedProxy || !regCaptureFile.empty()) {
        envBlock = buildCustomEnvironmentBlock(resolvedSaveDir, req.profile.proxyMode, parsedProxy, regCaptureFile);
    }

    const auto envExp = buildEnvironmentBlock(req.profile, resolvedSaveDir);
    if (!envExp) {
        return std::unexpected(envExp.error());
    }

    fs::path executable = actualTarget;
    std::wstring commandLine;
    if (equalsIgnoreCaseW(actualTarget.extension().wstring(), L".exe")) {
        commandLine = quoteCommandLineArg(actualTarget.wstring());
        const std::wstring trimmed = trimW(extraArgs);
        if (!trimmed.empty()) {
            commandLine += L" " + trimmed;
        }
    }
    else {
        const auto assoc = resolveFileAssociation(actualTarget);
        if (!assoc || assoc->executablePath.empty()) {
            return std::unexpected(std::format(L"找不到与 {} 关联的可执行程序。", actualTarget.extension().wstring()));
        }
        executable = assoc->executablePath;
        if (!assoc->commandTemplate.empty()) {
            commandLine = replaceAllW(assoc->commandTemplate, L"%1", actualTarget.wstring());
            commandLine = replaceAllW(commandLine, L"%L", actualTarget.wstring());
            commandLine = replaceAllW(commandLine, L"%*", trimW(extraArgs));
        }
        else {
            commandLine = quoteCommandLineArg(executable.wstring()) + L" " + quoteCommandLineArg(actualTarget.wstring());
        }
    }

    const std::wstring workDir = actualTarget.parent_path().wstring();
    const DWORD creationFlags = req.profile.runWithSuspend ? CREATE_SUSPENDED : 0;

    const PeArch arch = detectPeArchitecture(executable);
    if (arch == PeArch::Unknown) {
        return std::unexpected(std::format(L"无法识别目标程序的 PE 架构：{}", executable.wstring()));
    }

    const fs::path runtimeDir = resolveRuntimeDirectory(req.appDir);
    auto result = (arch == PeArch::X86)
        ? launchViaHelperX86(runtimeDir, *envExp, executable.wstring(), commandLine, workDir, creationFlags, envBlock, req.waitForExit)
        : launchDirectX64(runtimeDir, *envExp, executable.wstring(), commandLine, workDir, creationFlags, envBlock, req.waitForExit);

    // 若目标带 requireAdministrator 清单导致非管理员 CreateProcess 返回 ERROR_ELEVATION_REQUIRED (0xC00702E4 / 740)，自动提权重试
    if (!result && !isAdministrator() && result.error().contains(L"02E4")) {
        LaunchRequest elevatedReq = req;
        elevatedReq.targetPath = actualTarget;
        elevatedReq.extraArguments = extraArgs;
        return elevateViaSelf(elevatedReq);
    }

    if (result && result->processId != 0 && req.profile.magpieAutoScale && !req.profile.runWithSuspend) {
        std::wstring configuredMagpie = req.magpiePath;
        if (trimW(configuredMagpie).empty()) {
            if (const auto gcfg = loadGlobalConfigReadOnly(resolveGlobalConfigPath(req.appDir))) {
                configuredMagpie = gcfg->magpiePath;
            }
        }
        const fs::path magpieExe = resolveMagpiePath(req.appDir, configuredMagpie);
        if (!magpieExe.empty()) {
            (void)spawnMagpieWatchHelper(getModuleFilePath(), result->processId, magpieExe);
        }
    }

    return result;
}

NAMESPACE_END(lep)
