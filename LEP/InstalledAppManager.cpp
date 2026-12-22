module;

#include "../LEPCommon/LEPMacros.hpp"
#include <Windows.h>
#include <shellapi.h>
#include <winver.h>

module LEP.InstalledAppManager;

NAMESPACE_BEGIN(lep)

namespace
{
    struct UninstallRootSpec
    {
        HKEY root = nullptr;
        const wchar_t* subKey = nullptr;
        const wchar_t* shortPrefix = nullptr;
        bool needsAdmin = false;
    };

    const UninstallRootSpec kUninstallRoots[] = {
        { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", L"HKLM (64位)\\Uninstall", true },
        { HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall", L"HKLM (32位)\\Uninstall", true },
        { HKEY_CURRENT_USER,  L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", L"HKCU (64位)\\Uninstall", false },
        { HKEY_CURRENT_USER,  L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall", L"HKCU (32位)\\Uninstall", false },
    };

    struct SoftwareRootSpec
    {
        HKEY root = nullptr;
        const wchar_t* subKey = nullptr;
        const wchar_t* shortPrefix = nullptr;
    };

    const SoftwareRootSpec kSoftwareRoots[] = {
        { HKEY_CURRENT_USER,  L"SOFTWARE", L"HKCU\\Software" },
        { HKEY_LOCAL_MACHINE, L"SOFTWARE", L"HKLM\\SOFTWARE" },
        { HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node", L"HKLM\\SOFTWARE\\WOW6432Node" },
    };

    std::wstring hiveFullName(const HKEY root)
    {
        if (root == HKEY_LOCAL_MACHINE) return L"HKEY_LOCAL_MACHINE";
        if (root == HKEY_CURRENT_USER) return L"HKEY_CURRENT_USER";
        return L"HKEY_CURRENT_USER";
    }

    std::wstring hiveShortName(const HKEY root)
    {
        if (root == HKEY_LOCAL_MACHINE) return L"HKLM";
        if (root == HKEY_CURRENT_USER) return L"HKCU";
        return L"HKCU";
    }

    std::wstring normalizeDirNoSlash(std::wstring s)
    {
        s = trimW(s);
        if (s.size() >= 2 && s.front() == L'"' && s.back() == L'"') {
            s = s.substr(1, s.size() - 2);
        }
        std::replace(s.begin(), s.end(), L'/', L'\\');
        while (s.size() > 3 && s.back() == L'\\') {
            s.pop_back();
        }
        return toLowerW(s);
    }

    std::wstring stripTrailingSlashPreserveCase(std::wstring s)
    {
        s = trimW(s);
        std::replace(s.begin(), s.end(), L'/', L'\\');
        while (s.size() > 3 && s.back() == L'\\') {
            s.pop_back();
        }
        return s;
    }

    bool isGenericRootOrContainerDir(const std::wstring& normDirLower)
    {
        if (normDirLower.size() <= 3) {
            return true; // e.g. "c:\"
        }
        static const std::vector<std::wstring> kGenericLeafNames = {
            L"program files", L"program files (x86)", L"programdata",
            L"windows", L"users", L"desktop", L"downloads", L"documents",
            L"games", L"game", L"gal", L"galgame", L"galgames", L"vn",
            L"bin", L"system", L"sys", L"data", L"x64", L"x86", L"win32", L"win64",
            L"temp", L"tmp", L"app", L"apps", L"software", L"common files",
        };
        const fs::path p(normDirLower);
        const std::wstring leaf = toLowerW(p.filename().wstring());
        for (const auto& g : kGenericLeafNames) {
            if (leaf == g) {
                return true;
            }
        }
        return false;
    }

    bool isGenericExeStem(const std::wstring& stemLower)
    {
        if (stemLower.size() < 2) {
            return true;
        }
        static const std::vector<std::wstring> kGenericStems = {
            L"game", L"start", L"launcher", L"setup", L"install", L"play",
            L"main", L"app", L"run", L"boot", L"loader", L"config", L"setting",
            L"advhd", L"bgi", L"ethornell", L"siglusengine", L"rio", L"cmvs",
            L"cmvs32", L"cmvs64", L"kirikiri", L"krkr", L"yuris", L"cs2",
            L"malie", L"pal", L"softpal", L"exhibit", L"qlie", L"retouch",
            L"nscripter", L"onscripter", L"renpy", L"unitycrashhandler32",
            L"unitycrashhandler64", L"nw", L"electron", L"uninstall", L"uninst", L"unins000",
        };
        for (const auto& g : kGenericStems) {
            if (stemLower == g) {
                return true;
            }
        }
        return false;
    }

    bool isExcludedSoftwareTopKey(const std::wstring& keyLower)
    {
        static const std::vector<std::wstring> kExcluded = {
            L"microsoft", L"windows", L"classes", L"policies", L"wow6432node",
            L"clients", L"registeredapplications", L"odbc", L"mozilla", L"google",
            L"chromium", L"valve", L"steam", L"nvidia corporation", L"amd", L"ati",
            L"intel", L"realtek", L"adobe", L"apple computer, inc.", L"apple inc.",
            L"oracle", L"python", L"gitforwindows", L"7-zip", L"winrar",
            L"localeemulatorplus", L"magpie", L"appdatalow", L"dotnet",
            L"khronos", L"vulkan", L"directx", L"installed components",
            L"windows nt", L"defaultuserenvironment", L"environment",
            L"internet settings", L"network", L"system", L"vmware, inc.",
            L"jetbrains", L"vscode", L"discord", L"tencent", L"netease",
            L"baidu", L"alibaba", L"mihoyo", L"hoyoverse", L"epic games",
            L"lav", L"gnu", L"haali", L"gabest", L"corecodec", L"divx", L"xvid",
            L"ac3filter", L"k-lite", L"mpc-hc", L"videolan", L"ffmpeg", L"avisynth",
            L"madvr", L"xysubfilter", L"vsfilter",
            L"sogouinput", L"sogou", L"sogoupy", L"baiduime", L"rime", L"weasel",
            L"googlepinyin", L"qqpinyin", L"atok",
            L"rivatuner", L"rivatuner statistics server", L"msi afterburner",
            L"obs", L"obs-studio", L"overwolf", L"bandicam", L"fraps",
            L"nahimic", L"razer", L"logitech", L"steelseries", L"asus", L"gigabyte",
            L"creative", L"dolby", L"asio", L"openal", L"qtproject", L"trolltech",
            L"bass", L"sdl", L"360", L"huorong", L"kaspersky", L"eset",
            L"mcafee", L"symantec", L"avast", L"avg", L"norton",
            L"sysinternals", L"cygwin", L"msys2", L"unity technologies", L"wine",
        };
        for (const auto& ex : kExcluded) {
            if (keyLower == ex) {
                return true;
            }
        }
        return false;
    }

    // 路径边界匹配：haystackLower 包含 needlePathLower 且紧随边界（末尾、\、/、"、,、空格、;）
    bool containsPathWithBoundary(const std::wstring& haystackLower, const std::wstring& needlePathLower)
    {
        if (needlePathLower.size() < 4) {
            return false;
        }
        size_t pos = 0;
        while ((pos = haystackLower.find(needlePathLower, pos)) != std::wstring::npos) {
            bool leftOk = (pos == 0);
            if (!leftOk) {
                const wchar_t prev = haystackLower[pos - 1];
                leftOk = (prev == L'"' || prev == L'\'' || prev == L' ' || prev == L'=' || prev == L';' || prev == L',');
            }
            const size_t endPos = pos + needlePathLower.size();
            bool rightOk = (endPos == haystackLower.size());
            if (!rightOk) {
                const wchar_t next = haystackLower[endPos];
                rightOk = (next == L'\\' || next == L'/' || next == L'"' || next == L'\'' ||
                           next == L' ' || next == L',' || next == L';' || next == L'\0');
            }
            if (leftOk && rightOk) {
                return true;
            }
            pos += 1;
        }
        return false;
    }

    // 提取命令行或 DisplayIcon 中的文件路径（去除引号、尾部 ,0 图标索引和命令行参数）
    std::wstring extractPathFromCommandOrIcon(const std::wstring& raw)
    {
        std::wstring s = trimW(raw);
        if (s.empty()) {
            return {};
        }
        if (s.front() == L'"') {
            const size_t closeQ = s.find(L'"', 1);
            if (closeQ != std::wstring::npos) {
                s = s.substr(1, closeQ - 1);
            }
            else {
                s.erase(0, 1);
            }
        }
        else {
            // 先去掉尾部图标索引 ",0" 或 ",-101"
            const size_t comma = s.rfind(L',');
            if (comma != std::wstring::npos && comma + 1 < s.size()) {
                bool allDigits = true;
                for (size_t i = comma + 1; i < s.size(); ++i) {
                    const wchar_t c = s[i];
                    if (!(c == L'-' && i == comma + 1) && !(c >= L'0' && c <= L'9')) {
                        allDigits = false;
                        break;
                    }
                }
                if (allDigits) {
                    s = trimW(s.substr(0, comma));
                }
            }
            // 若含 .exe 空格参数，截断到 .exe
            const std::wstring lower = toLowerW(s);
            const size_t exePos = lower.find(L".exe ");
            if (exePos != std::wstring::npos) {
                s = s.substr(0, exePos + 4);
            }
        }
        return normalizeDirNoSlash(s);
    }

    // Shift-JIS (CP932) <-> Host ACP 双向乱码转换（用于匹配未转区安装产生的乱码 DisplayName/键名）
    std::wstring convertCodePageMojibake(const std::wstring& src, const UINT encodeCp, const UINT decodeCp)
    {
        if (src.empty() || encodeCp == decodeCp) {
            return {};
        }
        BOOL usedDefault = FALSE;
        const int mbLen = WideCharToMultiByte(encodeCp, WC_NO_BEST_FIT_CHARS, src.c_str(), (int)src.size(), nullptr, 0, nullptr, &usedDefault);
        if (mbLen <= 0 || usedDefault) {
            return {};
        }
        std::string bytes((size_t)mbLen, '\0');
        WideCharToMultiByte(encodeCp, WC_NO_BEST_FIT_CHARS, src.c_str(), (int)src.size(), bytes.data(), mbLen, nullptr, nullptr);

        const int wLen = MultiByteToWideChar(decodeCp, 0, bytes.data(), mbLen, nullptr, 0);
        if (wLen <= 0) {
            return {};
        }
        std::wstring out((size_t)wLen, L'\0');
        MultiByteToWideChar(decodeCp, 0, bytes.data(), mbLen, out.data(), wLen);
        return out;
    }

    bool hasNonAscii(const std::wstring_view s)
    {
        for (const wchar_t c : s) {
            if (c > 0x7F) return true;
        }
        return false;
    }

    bool isWeakOrGenericNameCandidate(const std::wstring& lower)
    {
        if (lower.size() < 2) {
            return true;
        }
        // 纯数字 / 版本号（如 "1"、"01"、"1.0.5"、"v1.2"）绝不参与静态名称猜匹配
        bool onlyDigitsOrVer = true;
        for (size_t i = 0; i < lower.size(); ++i) {
            const wchar_t c = lower[i];
            const bool isVerPrefix = (i == 0 && (c == L'v' || c == L'r') && lower.size() >= 2 && (lower[1] >= L'0' && lower[1] <= L'9'));
            if (!isVerPrefix && !(c >= L'0' && c <= L'9') && c != L'.' && c != L'_' && c != L'-' && c != L' ') {
                onlyDigitsOrVer = false;
                break;
            }
        }
        if (onlyDigitsOrVer) {
            return true;
        }

        static const std::vector<std::wstring> kWeakNames = {
            L"test", L"new", L"new folder", L"新建文件夹", L"patch", L"update",
            L"ver", L"version", L"release", L"build", L"dist", L"out", L"output",
            L"backup", L"old", L"copy", L"doujin", L"eroge", L"gal", L"galgame",
            L"galgames", L"vn", L"game", L"games", L"cg", L"save", L"savedata",
            L"data", L"bin", L"system", L"win", L"win32", L"win64", L"x86", L"x64",
            L"cn", L"jp", L"en", L"chs", L"cht", L"crack", L"nodvd", L"cd", L"dvd",
            L"iso", L"install", L"setup", L"temp", L"tmp", L"download", L"downloads",
        };
        for (const auto& w : kWeakNames) {
            if (lower == w) {
                return true;
            }
        }
        return false;
    }

    void addCandidateName(std::vector<std::wstring>& out, const std::wstring& raw, const bool addMojibake)
    {
        const std::wstring trimmed = trimW(raw);
        if (isWeakOrGenericNameCandidate(toLowerW(trimmed))) {
            return;
        }
        auto pushUnique = [&](const std::wstring& v)
            {
                const std::wstring lower = toLowerW(trimW(v));
                if (isWeakOrGenericNameCandidate(lower)) return;
                if (std::find(out.begin(), out.end(), lower) == out.end()) {
                    out.push_back(lower);
                }
            };
        pushUnique(trimmed);
        if (addMojibake && hasNonAscii(trimmed)) {
            const UINT acp = GetACP();
            if (acp != 932) {
                if (const auto moji = convertCodePageMojibake(trimmed, 932, acp); !moji.empty()) {
                    pushUnique(moji);
                }
                if (const auto restored = convertCodePageMojibake(trimmed, acp, 932); !restored.empty()) {
                    pushUnique(restored);
                }
            }
        }
    }

    struct TargetHints
    {
        fs::path absExe;
        std::wstring exePathNorm;
        std::wstring exeDirNorm;
        std::wstring exeDirOrig;
        std::wstring exeFileNameLower;
        std::wstring parentDirNorm;
        bool hasSpecificParentDir = false;
        std::vector<std::wstring> gameNames;   // 游戏名候选（小写，含乱码双向变体）
        std::vector<std::wstring> vendorNames; // 开发商/社团名候选（小写，含乱码双向变体）
    };

    void readPeVersionStrings(const fs::path& exePath, std::wstring& outProduct, std::wstring& outDesc, std::wstring& outCompany)
    {
        DWORD handle = 0;
        const DWORD size = GetFileVersionInfoSizeW(exePath.c_str(), &handle);
        if (size == 0) {
            return;
        }
        std::vector<BYTE> buf(size);
        if (!GetFileVersionInfoW(exePath.c_str(), 0, size, buf.data())) {
            return;
        }

        struct LangAndCp { WORD lang; WORD cp; };
        LangAndCp* pTrans = nullptr;
        UINT transLen = 0;
        std::vector<std::wstring> prefixes;
        if (VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation", (void**)&pTrans, &transLen) && pTrans && transLen >= sizeof(LangAndCp)) {
            const size_t count = transLen / sizeof(LangAndCp);
            for (size_t i = 0; i < count; ++i) {
                prefixes.push_back(std::format(L"\\StringFileInfo\\{:04x}{:04x}\\", pTrans[i].lang, pTrans[i].cp));
            }
        }
        prefixes.push_back(L"\\StringFileInfo\\041103a4\\");
        prefixes.push_back(L"\\StringFileInfo\\040904b0\\");
        prefixes.push_back(L"\\StringFileInfo\\080404b0\\");

        auto queryOne = [&](const wchar_t* field) -> std::wstring
            {
                for (const auto& pre : prefixes) {
                    const std::wstring full = pre + field;
                    LPWSTR pVal = nullptr;
                    UINT valLen = 0;
                    if (VerQueryValueW(buf.data(), full.c_str(), (void**)&pVal, &valLen) && pVal && valLen > 0) {
                        const std::wstring s = trimW(std::wstring(pVal));
                        if (!s.empty()) {
                            return s;
                        }
                    }
                }
                return {};
            };

        outProduct = queryOne(L"ProductName");
        outDesc = queryOne(L"FileDescription");
        outCompany = queryOne(L"CompanyName");
    }

    TargetHints extractTargetHints(const fs::path& targetExe)
    {
        TargetHints hints;
        std::error_code ec;
        hints.absExe = fs::absolute(targetExe, ec);
        if (hints.absExe.empty()) {
            hints.absExe = targetExe;
        }
        hints.exePathNorm = normalizeDirNoSlash(hints.absExe.wstring());
        const fs::path exeDir = hints.absExe.parent_path();
        hints.exeDirOrig = stripTrailingSlashPreserveCase(exeDir.wstring());
        hints.exeDirNorm = normalizeDirNoSlash(exeDir.wstring());
        hints.exeFileNameLower = toLowerW(hints.absExe.filename().wstring());

        const fs::path parentDir = exeDir.parent_path();
        if (!parentDir.empty() && parentDir != exeDir) {
            hints.parentDirNorm = normalizeDirNoSlash(parentDir.wstring());
            hints.hasSpecificParentDir = !isGenericRootOrContainerDir(hints.parentDirNorm);
        }

        const std::wstring exeStem = hints.absExe.stem().wstring();
        if (!isGenericExeStem(toLowerW(exeStem))) {
            addCandidateName(hints.gameNames, exeStem, true);
        }

        const std::wstring dirName = exeDir.filename().wstring();
        if (!isGenericRootOrContainerDir(hints.exeDirNorm)) {
            addCandidateName(hints.gameNames, dirName, true);
        }

        const std::wstring parentName = parentDir.filename().wstring();
        if (hints.hasSpecificParentDir) {
            if (isGenericRootOrContainerDir(hints.exeDirNorm)) {
                // e.g. D:\Gal\Sabbat\bin\game.exe -> parentName is game name!
                addCandidateName(hints.gameNames, parentName, true);
            }
            else {
                // e.g. D:\Gal\Yuzusoft\Sabbat\game.exe -> parentName is vendor/brand!
                addCandidateName(hints.vendorNames, parentName, true);
            }
        }

        std::wstring peProduct, peDesc, peCompany;
        readPeVersionStrings(hints.absExe, peProduct, peDesc, peCompany);
        if (!peProduct.empty() && !isGenericExeStem(toLowerW(peProduct))) {
            addCandidateName(hints.gameNames, peProduct, true);
        }
        if (!peDesc.empty() && !isGenericExeStem(toLowerW(peDesc))) {
            addCandidateName(hints.gameNames, peDesc, true);
        }
        if (!peCompany.empty()) {
            addCandidateName(hints.vendorNames, peCompany, true);
        }

        return hints;
    }

    std::wstring readRegString(const HKEY hKey, const wchar_t* valueName)
    {
        DWORD type = 0;
        DWORD cb = 0;
        if (RegQueryValueExW(hKey, valueName, nullptr, &type, nullptr, &cb) != ERROR_SUCCESS || cb == 0) {
            return {};
        }
        if (type != REG_SZ && type != REG_EXPAND_SZ) {
            return {};
        }
        std::wstring buf(cb / sizeof(wchar_t) + 1, L'\0');
        if (RegQueryValueExW(hKey, valueName, nullptr, &type, (LPBYTE)buf.data(), &cb) != ERROR_SUCCESS) {
            return {};
        }
        const size_t nulPos = buf.find(L'\0');
        if (nulPos != std::wstring::npos) {
            buf.resize(nulPos);
        }
        if (type == REG_EXPAND_SZ && buf.find(L'%') != std::wstring::npos) {
            const DWORD expLen = ExpandEnvironmentStringsW(buf.c_str(), nullptr, 0);
            if (expLen > 1 && expLen < 32768) {
                std::wstring expanded(expLen, L'\0');
                if (ExpandEnvironmentStringsW(buf.c_str(), expanded.data(), expLen) > 0) {
                    const size_t n = expanded.find(L'\0');
                    if (n != std::wstring::npos) expanded.resize(n);
                    return trimW(expanded);
                }
            }
        }
        return trimW(buf);
    }

    std::optional<DWORD> readRegDword(const HKEY hKey, const wchar_t* valueName)
    {
        DWORD type = 0;
        DWORD val = 0;
        DWORD cb = sizeof(val);
        if (RegQueryValueExW(hKey, valueName, nullptr, &type, (LPBYTE)&val, &cb) == ERROR_SUCCESS && type == REG_DWORD) {
            return val;
        }
        return std::nullopt;
    }

    int scoreNameMatch(const std::wstring& regTextRaw, const std::vector<std::wstring>& candidates, bool& outWasMojibake)
    {
        outWasMojibake = false;
        if (regTextRaw.size() < 2 || candidates.empty()) {
            return 0;
        }
        const std::wstring regLower = toLowerW(trimW(regTextRaw));
        std::wstring regDecoded932;
        const UINT acp = GetACP();
        if (acp != 932 && hasNonAscii(regTextRaw)) {
            regDecoded932 = toLowerW(trimW(convertCodePageMojibake(regTextRaw, acp, 932)));
        }

        int best = 0;
        for (const auto& cand : candidates) {
            if (cand.size() < 2) continue;

            if (regLower == cand) {
                best = std::max(best, 650);
            }
            else if (cand.size() >= 3 && (regLower.find(cand) != std::wstring::npos || (regLower.size() >= 3 && cand.find(regLower) != std::wstring::npos))) {
                best = std::max(best, 480);
            }

            if (!regDecoded932.empty()) {
                if (regDecoded932 == cand) {
                    if (640 > best) {
                        best = 640;
                        outWasMojibake = true;
                    }
                }
                else if (cand.size() >= 3 && (regDecoded932.find(cand) != std::wstring::npos || (regDecoded932.size() >= 3 && cand.find(regDecoded932) != std::wstring::npos))) {
                    if (470 > best) {
                        best = 470;
                        outWasMojibake = true;
                    }
                }
            }
        }
        return best;
    }

    void scoreUninstallEntry(InstalledAppEntry& e, const TargetHints& hints)
    {
        int bestScore = 0;
        std::wstring reason;

        auto updateScore = [&](const int sc, const wchar_t* r)
            {
                if (sc > bestScore) {
                    bestScore = sc;
                    reason = r;
                }
            };

        const std::wstring iconPath = extractPathFromCommandOrIcon(e.displayIcon);
        const std::wstring uninstPath = extractPathFromCommandOrIcon(e.uninstallString);
        const std::wstring quietUninstPath = extractPathFromCommandOrIcon(e.quietUninstallString);
        const std::wstring instLocNorm = normalizeDirNoSlash(e.installLocation);
        const std::wstring uninstLower = toLowerW(e.uninstallString);

        // 1. 精确命中目标 .exe
        if (!iconPath.empty() && iconPath == hints.exePathNorm) {
            updateScore(1000, L"图标精确匹配");
        }
        if (!uninstPath.empty() && uninstPath == hints.exePathNorm) {
            updateScore(980, L"卸载路径匹配");
        }

        // 2. InstallLocation 精确等于游戏目录
        if (!instLocNorm.empty() && !isGenericRootOrContainerDir(instLocNorm)) {
            if (instLocNorm == hints.exeDirNorm) {
                updateScore(960, L"安装目录匹配");
            }
            else if (hints.hasSpecificParentDir && instLocNorm == hints.parentDirNorm) {
                updateScore(860, L"上级安装目录匹配");
            }
            else if (containsPathWithBoundary(hints.exeDirNorm, instLocNorm) && instLocNorm.size() >= 6) {
                // InstallLocation 是目标 exe 所在目录的父目录（且非根目录）
                updateScore(820, L"上级目录匹配");
            }
        }

        // 3. DisplayIcon / UninstallString 指向同一游戏目录内的文件
        if (!isGenericRootOrContainerDir(hints.exeDirNorm)) {
            if (containsPathWithBoundary(iconPath, hints.exeDirNorm)) {
                updateScore(920, L"图标目录匹配");
            }
            if (containsPathWithBoundary(uninstPath, hints.exeDirNorm) ||
                containsPathWithBoundary(quietUninstPath, hints.exeDirNorm) ||
                containsPathWithBoundary(uninstLower, hints.exeDirNorm))
            {
                updateScore(910, L"卸载程序目录匹配");
            }
        }
        else if (hints.hasSpecificParentDir) {
            if (containsPathWithBoundary(iconPath, hints.parentDirNorm)) {
                updateScore(850, L"图标目录匹配");
            }
            if (containsPathWithBoundary(uninstPath, hints.parentDirNorm) ||
                containsPathWithBoundary(uninstLower, hints.parentDirNorm))
            {
                updateScore(840, L"卸载程序目录匹配");
            }
        }

        // 4. 名称 / 乱码名称匹配（照顾无 InstallLocation 的 InstallShield/MSI 游戏）
        bool wasMoji = false;
        const int nameScore = scoreNameMatch(e.displayName, hints.gameNames, wasMoji);
        if (nameScore > 0) {
            int total = nameScore;
            bool pubMoji = false;
            if (scoreNameMatch(e.publisher, hints.vendorNames, pubMoji) > 0) {
                total += 120;
            }
            updateScore(total, wasMoji ? L"乱码名称匹配" : L"名称匹配");
        }
        else {
            bool keyMoji = false;
            const int keyScore = scoreNameMatch(e.keyName, hints.gameNames, keyMoji);
            if (keyScore >= 600) {
                updateScore(keyScore - 50, keyMoji ? L"乱码键名匹配" : L"键名匹配");
            }
        }

        e.matchScore = bestScore;
        e.matchReason = reason;
    }

    // 递归扫描 Software 树（深度 1..3）寻找业务关联注册表键
    void scanSoftwareTreeRecursive(
        const HKEY root,
        const std::wstring& shortRootPrefix,
        const std::wstring& curSubKey,
        const int depth,
        const TargetHints& hints,
        const std::vector<std::wstring>& extraGameNames,
        const std::wstring& extraInstallDirNorm,
        std::vector<RelatedRegKeyEntry>& out)
    {
        if (depth > 3) {
            return;
        }
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(root, curSubKey.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &hKey) != ERROR_SUCCESS) {
            return;
        }

        DWORD subKeyCount = 0;
        DWORD valueCount = 0;
        RegQueryInfoKeyW(hKey, nullptr, nullptr, nullptr, &subKeyCount, nullptr, nullptr, &valueCount, nullptr, nullptr, nullptr, nullptr);

        // 先枚举子键名
        std::vector<std::wstring> children;
        const DWORD maxSubKeys = (depth == 0) ? 2048 : 256;
        children.reserve(std::min(subKeyCount, maxSubKeys));
        wchar_t nameBuf[512]{};
        for (DWORD i = 0; i < subKeyCount && i < maxSubKeys; ++i) {
            DWORD nameLen = (DWORD)std::size(nameBuf);
            if (RegEnumKeyExW(hKey, i, nameBuf, &nameLen, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
                children.emplace_back(nameBuf, nameLen);
            }
        }

        bool selfMatched = false;
        if (depth >= 1) {
            // 读取当前键的值，检查路径命中并生成预览
            bool pathMatched = false;
            std::wstring matchedPreview;
            std::wstring fallbackPreview;
            const DWORD maxValues = std::min(valueCount, (DWORD)64);

            std::vector<wchar_t> valNameBuf(512);
            std::vector<BYTE> dataBuf(4096);
            for (DWORD vi = 0; vi < maxValues; ++vi) {
                DWORD vnLen = (DWORD)valNameBuf.size();
                DWORD dataLen = (DWORD)dataBuf.size();
                DWORD type = 0;
                const LONG rc = RegEnumValueW(hKey, vi, valNameBuf.data(), &vnLen, nullptr, &type, dataBuf.data(), &dataLen);
                if (rc != ERROR_SUCCESS) {
                    continue;
                }
                const std::wstring vName(valNameBuf.data(), vnLen);
                if (type == REG_SZ || type == REG_EXPAND_SZ) {
                    std::wstring strVal((const wchar_t*)dataBuf.data(), dataLen / sizeof(wchar_t));
                    const size_t nul = strVal.find(L'\0');
                    if (nul != std::wstring::npos) strVal.resize(nul);
                    const std::wstring strTrim = trimW(strVal);
                    const std::wstring strLower = toLowerW(replaceAllW(strTrim, L"/", L"\\"));

                    if (!strTrim.empty() && fallbackPreview.size() < 90) {
                        if (!fallbackPreview.empty()) fallbackPreview += L"; ";
                        fallbackPreview += (vName.empty() ? L"(默认)" : vName) + L"=" + strTrim.substr(0, 64);
                    }

                    bool hit = false;
                    if (!isGenericRootOrContainerDir(hints.exeDirNorm) &&
                        containsPathWithBoundary(strLower, hints.exeDirNorm))
                    {
                        hit = true;
                    }
                    else if (!extraInstallDirNorm.empty() && !isGenericRootOrContainerDir(extraInstallDirNorm) &&
                             containsPathWithBoundary(strLower, extraInstallDirNorm))
                    {
                        hit = true;
                    }
                    else if (hints.hasSpecificParentDir && isGenericRootOrContainerDir(hints.exeDirNorm) &&
                             containsPathWithBoundary(strLower, hints.parentDirNorm))
                    {
                        hit = true;
                    }

                    if (hit) {
                        pathMatched = true;
                        if (matchedPreview.empty()) {
                            matchedPreview = (vName.empty() ? L"(默认)" : vName) + L"=" + strTrim.substr(0, 80);
                        }
                    }
                }
                else if (type == REG_DWORD && dataLen >= sizeof(DWORD) && fallbackPreview.size() < 90) {
                    DWORD dw = 0;
                    memcpy(&dw, dataBuf.data(), sizeof(dw));
                    if (!fallbackPreview.empty()) fallbackPreview += L"; ";
                    fallbackPreview += std::format(L"{}={}", vName.empty() ? L"(默认)" : vName, dw);
                }
            }

            // 取当前键的叶名
            const size_t lastSlash = curSubKey.rfind(L'\\');
            const std::wstring leafName = (lastSlash != std::wstring::npos) ? curSubKey.substr(lastSlash + 1) : curSubKey;

            bool nameMoji = false;
            int nameScore = scoreNameMatch(leafName, hints.gameNames, nameMoji);
            if (!extraGameNames.empty()) {
                bool extraMoji = false;
                const int s2 = scoreNameMatch(leafName, extraGameNames, extraMoji);
                if (s2 > nameScore) {
                    nameScore = s2;
                    nameMoji = extraMoji;
                }
            }

            // 保护厂商父键：若在 depth==1 且有多个子键，只有自身直接包含路径值且子键都不是明显其他游戏时才考虑；
            // 否则继续往子键里找具体游戏子键，绝不误选整个社团父键！
            const bool looksLikeVendorContainer = (depth == 1 && children.size() >= 2 && nameScore < 600);

            if ((pathMatched && !looksLikeVendorContainer) || (nameScore >= 600 && !looksLikeVendorContainer)) {
                RelatedRegKeyEntry item;
                item.rootKey = root;
                item.subKey = curSubKey;
                item.fullRegPath = hiveFullName(root) + L"\\" + curSubKey;
                item.shortRegPath = shortRootPrefix + curSubKey.substr(curSubKey.find(L'\\') == std::wstring::npos ? curSubKey.size() : curSubKey.find(L'\\'));
                // 更直观的短路径
                if (toLowerW(curSubKey).starts_with(L"software\\wow6432node\\")) {
                    item.shortRegPath = hiveShortName(root) + L" (32位)\\" + curSubKey.substr(21);
                }
                else if (toLowerW(curSubKey).starts_with(L"software\\")) {
                    item.shortRegPath = hiveShortName(root) + L"\\Software\\" + curSubKey.substr(9);
                }
                else {
                    item.shortRegPath = hiveShortName(root) + L"\\" + curSubKey;
                }

                if (pathMatched) {
                    item.matchScore = 950;
                    item.matchReason = L"路径匹配";
                    item.valuePreview = matchedPreview;
                    item.defaultChecked = true;
                }
                else {
                    item.matchScore = nameScore;
                    item.matchReason = nameMoji ? L"乱码键名匹配" : L"名称匹配";
                    item.valuePreview = fallbackPreview;
                    item.defaultChecked = true;
                }
                out.push_back(std::move(item));
                selfMatched = true;
            }
        }

        RegCloseKey(hKey);

        // 若当前键已经整体命中（如 Software\Brand\TargetGame），则不再拆出它的内部子键（如 \Config），避免重复
        if (selfMatched) {
            return;
        }

        for (const auto& child : children) {
            const std::wstring childLower = toLowerW(child);
            if (depth == 0 && isExcludedSoftwareTopKey(childLower)) {
                continue;
            }
            // 跳过明显无关的子分支
            if (childLower == L"wow6432node" || childLower == L"classes") {
                continue;
            }
            const std::wstring nextSubKey = curSubKey + L"\\" + child;
            scanSoftwareTreeRecursive(
                root, shortRootPrefix, nextSubKey, depth + 1,
                hints, extraGameNames, extraInstallDirNorm, out);
        }
    }

    // 校验标准 Uninstall 路径前缀（供管理员提权删除做安全边界校验）
    bool isValidUninstallSubKeyPath(const std::wstring& subKey)
    {
        const std::wstring lower = toLowerW(subKey);
        if (lower.find(L"..") != std::wstring::npos) {
            return false;
        }
        const std::wstring p1 = L"software\\microsoft\\windows\\currentversion\\uninstall\\";
        const std::wstring p2 = L"software\\wow6432node\\microsoft\\windows\\currentversion\\uninstall\\";
        std::wstring tail;
        if (lower.starts_with(p1)) {
            tail = lower.substr(p1.size());
        }
        else if (lower.starts_with(p2)) {
            tail = lower.substr(p2.size());
        }
        else {
            return false;
        }
        // 只允许单级子键（不含额外的反斜杠）
        return !tail.empty() && tail.find(L'\\') == std::wstring::npos;
    }

    std::expected<void, std::wstring> deleteRegistrySubKey64(const HKEY root, const std::wstring& subKey)
    {
        const size_t slash = subKey.rfind(L'\\');
        if (slash == std::wstring::npos || slash + 1 >= subKey.size()) {
            return std::unexpected(L"无效的注册表子键路径。");
        }
        const std::wstring parentPath = subKey.substr(0, slash);
        const std::wstring leafName = subKey.substr(slash + 1);

        HKEY hParent = nullptr;
        const LONG openRc = RegOpenKeyExW(
            root, parentPath.c_str(), 0,
            KEY_WRITE | DELETE | KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE | KEY_WOW64_64KEY,
            &hParent);
        if (openRc == ERROR_FILE_NOT_FOUND) {
            return {};
        }
        if (openRc != ERROR_SUCCESS) {
            return std::unexpected(std::format(L"打开父注册表键失败，错误码 {}", openRc));
        }

        // 先递归清空子键内容，再按 64 位视图显式删除该键本身
        LONG rc = RegDeleteTreeW(hParent, leafName.c_str());
        if (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND) {
            const LONG delRc = RegDeleteKeyExW(hParent, leafName.c_str(), KEY_WOW64_64KEY, 0);
            if (delRc == ERROR_SUCCESS || delRc == ERROR_FILE_NOT_FOUND) {
                RegCloseKey(hParent);
                return {};
            }
            RegCloseKey(hParent);
            return std::unexpected(std::format(L"删除注册表键失败，错误码 {}", delRc));
        }

        RegCloseKey(hParent);
        return std::unexpected(std::format(L"递归删除注册表键失败，错误码 {}", rc));
    }

    std::expected<void, std::wstring> runSelfElevatedDeleteUninstall(
        const std::wstring& hiveName,
        const std::wstring& subKey,
        const HWND owner)
    {
        const fs::path selfExe = getModuleFilePath();
        const std::wstring args = std::format(
            L"--delete-uninstall-key {} {}",
            quoteCommandLineArg(hiveName),
            quoteCommandLineArg(subKey));

        SHELLEXECUTEINFOW sei{};
        sei.cbSize = sizeof(sei);
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.hwnd = owner;
        sei.lpVerb = L"runas";
        sei.lpFile = selfExe.c_str();
        sei.lpParameters = args.c_str();
        sei.nShow = SW_HIDE;

        if (!ShellExecuteExW(&sei)) {
            const DWORD err = GetLastError();
            if (err == ERROR_CANCELLED) {
                return std::unexpected(L"用户取消了管理员提权。");
            }
            return std::unexpected(std::format(L"提权执行失败，Win32 错误 {}", err));
        }

        DWORD exitCode = 1;
        if (sei.hProcess) {
            WaitForSingleObject(sei.hProcess, INFINITE);
            GetExitCodeProcess(sei.hProcess, &exitCode);
            CloseHandle(sei.hProcess);
        }
        if (exitCode != 0) {
            return std::unexpected(std::format(L"管理员提权删除失败（退出码 {}）。", exitCode));
        }
        return {};
    }

    // ==================== 注册表快照与序列化（.reg v5 + JSON + Base64） ====================

    struct RegValueSnapshot
    {
        std::wstring name;
        DWORD type = REG_NONE;
        std::vector<BYTE> data;
    };

    struct RegKeySnapshot
    {
        HKEY root = nullptr;
        std::wstring subKey;
        std::wstring fullPath;
        std::vector<RegValueSnapshot> values;
    };

    void snapshotKeyRecursive(const HKEY root, const std::wstring& subKey, std::vector<RegKeySnapshot>& out)
    {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(root, subKey.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &hKey) != ERROR_SUCCESS) {
            return;
        }

        DWORD subKeyCount = 0;
        DWORD maxSubKeyLen = 0;
        DWORD valueCount = 0;
        DWORD maxValueNameLen = 0;
        DWORD maxValueLen = 0;
        RegQueryInfoKeyW(
            hKey, nullptr, nullptr, nullptr,
            &subKeyCount, &maxSubKeyLen, nullptr,
            &valueCount, &maxValueNameLen, &maxValueLen, nullptr, nullptr);

        RegKeySnapshot snap;
        snap.root = root;
        snap.subKey = subKey;
        snap.fullPath = hiveFullName(root) + L"\\" + subKey;

        std::vector<wchar_t> vNameBuf((size_t)maxValueNameLen + 4);
        std::vector<BYTE> vDataBuf((size_t)maxValueLen + 8);
        for (DWORD i = 0; i < valueCount; ++i) {
            DWORD vnLen = (DWORD)vNameBuf.size();
            DWORD vdLen = (DWORD)vDataBuf.size();
            DWORD type = 0;
            if (RegEnumValueW(hKey, i, vNameBuf.data(), &vnLen, nullptr, &type, vDataBuf.data(), &vdLen) == ERROR_SUCCESS) {
                RegValueSnapshot vs;
                vs.name.assign(vNameBuf.data(), vnLen);
                vs.type = type;
                vs.data.assign(vDataBuf.data(), vDataBuf.data() + vdLen);
                snap.values.push_back(std::move(vs));
            }
        }
        out.push_back(std::move(snap));

        std::vector<std::wstring> childNames;
        childNames.reserve(subKeyCount);
        std::vector<wchar_t> skBuf((size_t)maxSubKeyLen + 4);
        for (DWORD i = 0; i < subKeyCount; ++i) {
            DWORD skLen = (DWORD)skBuf.size();
            if (RegEnumKeyExW(hKey, i, skBuf.data(), &skLen, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS) {
                childNames.emplace_back(skBuf.data(), skLen);
            }
        }
        RegCloseKey(hKey);

        for (const auto& child : childNames) {
            snapshotKeyRecursive(root, subKey + L"\\" + child, out);
        }
    }

    std::wstring escapeRegString(const std::wstring_view s)
    {
        std::wstring out;
        out.reserve(s.size() + 8);
        for (const wchar_t c : s) {
            if (c == L'\\' || c == L'"') {
                out.push_back(L'\\');
            }
            out.push_back(c);
        }
        return out;
    }

    std::wstring formatRegHexBytes(const std::wstring& prefix, const std::vector<BYTE>& bytes)
    {
        std::wstring out = prefix;
        size_t col = prefix.size();
        for (size_t i = 0; i < bytes.size(); ++i) {
            if (i > 0) {
                out.push_back(L',');
                ++col;
                if (col >= 77) {
                    out += L"\\\r\n  ";
                    col = 2;
                }
            }
            out += std::format(L"{:02x}", bytes[i]);
            col += 2;
        }
        return out;
    }

    std::wstring extractWideFromRegBytes(const std::vector<BYTE>& bytes)
    {
        if (bytes.size() < sizeof(wchar_t)) {
            return {};
        }
        std::wstring s((const wchar_t*)bytes.data(), bytes.size() / sizeof(wchar_t));
        const size_t nul = s.find(L'\0');
        if (nul != std::wstring::npos) {
            s.resize(nul);
        }
        return s;
    }

    std::wstring serializeSnapshotsToRegV5(const std::vector<RegKeySnapshot>& snaps)
    {
        std::wstring out = L"Windows Registry Editor Version 5.00\r\n\r\n";
        for (const auto& k : snaps) {
            out += L"[" + k.fullPath + L"]\r\n";
            for (const auto& v : k.values) {
                const std::wstring lhs = v.name.empty()
                    ? L"@"
                    : (L"\"" + escapeRegString(v.name) + L"\"");

                if (v.type == REG_SZ) {
                    const std::wstring strVal = extractWideFromRegBytes(v.data);
                    out += lhs + L"=\"" + escapeRegString(strVal) + L"\"\r\n";
                }
                else if (v.type == REG_DWORD && v.data.size() >= sizeof(DWORD)) {
                    DWORD dw = 0;
                    memcpy(&dw, v.data.data(), sizeof(dw));
                    out += std::format(L"{}=dword:{:08x}\r\n", lhs, dw);
                }
                else if (v.type == REG_BINARY) {
                    out += formatRegHexBytes(lhs + L"=hex:", v.data) + L"\r\n";
                }
                else {
                    out += formatRegHexBytes(std::format(L"{}=hex({:x}):", lhs, v.type), v.data) + L"\r\n";
                }
            }
            out += L"\r\n";
        }
        return out;
    }

    std::string base64Encode(const BYTE* data, const size_t len)
    {
        static constexpr char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        out.reserve(((len + 2) / 3) * 4);
        size_t i = 0;
        while (i + 2 < len) {
            const uint32_t v = ((uint32_t)data[i] << 16) | ((uint32_t)data[i + 1] << 8) | (uint32_t)data[i + 2];
            out.push_back(kTable[(v >> 18) & 0x3F]);
            out.push_back(kTable[(v >> 12) & 0x3F]);
            out.push_back(kTable[(v >> 6) & 0x3F]);
            out.push_back(kTable[v & 0x3F]);
            i += 3;
        }
        if (i < len) {
            uint32_t v = (uint32_t)data[i] << 16;
            if (i + 1 < len) v |= (uint32_t)data[i + 1] << 8;
            out.push_back(kTable[(v >> 18) & 0x3F]);
            out.push_back(kTable[(v >> 12) & 0x3F]);
            out.push_back((i + 1 < len) ? kTable[(v >> 6) & 0x3F] : '=');
            out.push_back('=');
        }
        return out;
    }

    std::string jsonEscapeUtf8(const std::wstring_view ws)
    {
        const std::string s = wide2Utf8(ws);
        std::string out;
        out.reserve(s.size() + 8);
        out.push_back('"');
        for (const unsigned char c : s) {
            switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    out += std::format("\\u{:04x}", (unsigned)c);
                }
                else {
                    out.push_back((char)c);
                }
                break;
            }
        }
        out.push_back('"');
        return out;
    }

    std::vector<std::wstring> extractMultiSzFromBytes(const std::vector<BYTE>& bytes)
    {
        std::vector<std::wstring> out;
        const size_t wCount = bytes.size() / sizeof(wchar_t);
        const auto* p = (const wchar_t*)bytes.data();
        size_t start = 0;
        while (start < wCount) {
            size_t end = start;
            while (end < wCount && p[end] != L'\0') {
                ++end;
            }
            if (end == start) {
                break; // double-NUL terminator
            }
            out.emplace_back(p + start, end - start);
            start = end + 1;
        }
        return out;
    }

    std::string serializePortablePayloadJson(
        const std::wstring& exeFileName,
        const std::vector<std::wstring>& origDirsToReplace,
        const std::vector<RegKeySnapshot>& snaps)
    {
        std::string j = "{";
        j += "\"exeName\":" + jsonEscapeUtf8(exeFileName) + ",";
        j += "\"origDirs\":[";
        for (size_t i = 0; i < origDirsToReplace.size(); ++i) {
            if (i > 0) j.push_back(',');
            j += jsonEscapeUtf8(origDirsToReplace[i]);
        }
        j += "],\"keys\":[";
        for (size_t ki = 0; ki < snaps.size(); ++ki) {
            const auto& k = snaps[ki];
            if (ki > 0) j.push_back(',');
            j += "{\"hive\":" + jsonEscapeUtf8(hiveShortName(k.root)) + ",";
            j += "\"subKey\":" + jsonEscapeUtf8(k.subKey) + ",";
            j += "\"values\":[";
            for (size_t vi = 0; vi < k.values.size(); ++vi) {
                const auto& v = k.values[vi];
                if (vi > 0) j.push_back(',');
                j += "{\"name\":" + jsonEscapeUtf8(v.name) + ",";
                j += std::format("\"type\":{},", v.type);
                if (v.type == REG_SZ || v.type == REG_EXPAND_SZ) {
                    j += "\"str\":" + jsonEscapeUtf8(extractWideFromRegBytes(v.data));
                }
                else if (v.type == REG_MULTI_SZ) {
                    const auto strs = extractMultiSzFromBytes(v.data);
                    j += "\"multi\":[";
                    for (size_t si = 0; si < strs.size(); ++si) {
                        if (si > 0) j.push_back(',');
                        j += jsonEscapeUtf8(strs[si]);
                    }
                    j += "]";
                }
                else if (v.type == REG_DWORD && v.data.size() >= sizeof(DWORD)) {
                    uint32_t dw = 0;
                    memcpy(&dw, v.data.data(), sizeof(dw));
                    j += std::format("\"num\":{}", dw);
                }
                else if (v.type == REG_QWORD && v.data.size() >= sizeof(uint64_t)) {
                    uint64_t qw = 0;
                    memcpy(&qw, v.data.data(), sizeof(qw));
                    j += std::format("\"num\":{}", qw);
                }
                else {
                    j += "\"b64\":\"" + base64Encode(v.data.data(), v.data.size()) + "\"";
                }
                j.push_back('}');
            }
            j += "]}";
        }
        j += "]}";
        return j;
    }

    std::string serializeCleanupPayloadJson(const std::vector<std::pair<HKEY, std::wstring>>& keysToDelete)
    {
        std::string j = "{\"keys\":[";
        for (size_t i = 0; i < keysToDelete.size(); ++i) {
            if (i > 0) j.push_back(',');
            j += "{\"hive\":" + jsonEscapeUtf8(hiveShortName(keysToDelete[i].first)) + ",";
            j += "\"subKey\":" + jsonEscapeUtf8(keysToDelete[i].second) + "}";
        }
        j += "]}";
        return j;
    }

    void appendBase64PayloadLines(std::string& batUtf8, const std::string& jsonUtf8)
    {
        const std::string b64 = base64Encode((const BYTE*)jsonUtf8.data(), jsonUtf8.size());
        constexpr size_t kChunk = 100;
        for (size_t i = 0; i < b64.size(); i += kChunk) {
            batUtf8 += "::LEP_PAYLOAD:";
            batUtf8.append(b64, i, std::min(kChunk, b64.size() - i));
            batUtf8 += "\r\n";
        }
    }

    std::expected<void, std::wstring> writeUtf16LeFile(const fs::path& path, const std::wstring& content)
    {
        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            return std::unexpected(std::format(L"无法写入文件：{}", path.wstring()));
        }
        const BYTE bom[2] = { 0xFF, 0xFE };
        ofs.write((const char*)bom, 2);
        ofs.write((const char*)content.data(), (std::streamsize)(content.size() * sizeof(wchar_t)));
        if (!ofs.good()) {
            return std::unexpected(std::format(L"写入文件失败：{}", path.wstring()));
        }
        return {};
    }

    std::expected<void, std::wstring> writeUtf8FileNoBom(const fs::path& path, const std::string& content)
    {
        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            return std::unexpected(std::format(L"无法写入文件：{}", path.wstring()));
        }
        ofs.write(content.data(), (std::streamsize)content.size());
        if (!ofs.good()) {
            return std::unexpected(std::format(L"写入文件失败：{}", path.wstring()));
        }
        return {};
    }

    std::string buildPortableBatContent(
        const fs::path& targetExe,
        const bool needsAdmin,
        const std::vector<std::wstring>& origDirs,
        const std::vector<RegKeySnapshot>& portableSnaps)
    {
        std::string bat;
        bat += "@echo off\r\n";
        bat += "chcp 65001 >nul\r\n";
        bat += "setlocal\r\n";
        bat += "rem ============================================================\r\n";
        bat += "rem Locale Emulator Plus - 免安装绿化注册表导入脚本\r\n";
        bat += "rem 目标程序: " + wide2Utf8(targetExe.filename().wstring()) + "\r\n";
        bat += "rem 说明: 自动检测当前游戏目录并替换旧安装路径后导入以下注册表项：\r\n";
        for (const auto& k : portableSnaps) {
            bat += "rem   - " + wide2Utf8(k.fullPath) + "\r\n";
        }
        bat += "rem 支持参数: /y 静默执行（不暂停等待按键）\r\n";
        bat += "rem ============================================================\r\n";
        bat += "set \"LEP_BAT=%~f0\"\r\n";
        bat += "set \"LEP_ARG=%~1\"\r\n";
        bat += "set \"LEP_QUIET=0\"\r\n";
        bat += "if /i \"%~1\"==\"/y\" set \"LEP_QUIET=1\"\r\n";
        bat += "if /i \"%~1\"==\"--yes\" set \"LEP_QUIET=1\"\r\n";
        if (needsAdmin) {
            bat += "net session >nul 2>&1\r\n";
            bat += "if errorlevel 1 (\r\n";
            bat += "    echo [LEP] 包含 HKLM 注册表项，正在请求管理员权限...\r\n";
            bat += "    powershell -NoProfile -ExecutionPolicy Bypass -Command \"$q=[char]34; Start-Process -FilePath 'cmd.exe' -ArgumentList ('/c ' + $q + $q + $env:LEP_BAT + $q + ' ' + $env:LEP_ARG + $q) -Verb RunAs -Wait\"\r\n";
            bat += "    exit /b %errorlevel%\r\n";
            bat += ")\r\n";
        }
        bat += "set \"PSModulePath=\"\r\n";
        bat += "powershell -NoProfile -ExecutionPolicy Bypass -Command \""
               "$ErrorActionPreference='Stop'; "
               "$lines = Get-Content -LiteralPath $env:LEP_BAT -Encoding UTF8 | Where-Object { $_.StartsWith('::LEP_PAYLOAD:') } | ForEach-Object { $_.Substring(14) }; "
               "$json = [System.Text.Encoding]::UTF8.GetString([System.Convert]::FromBase64String(($lines -join ''))); "
               "$data = $json | ConvertFrom-Json; "
               "$batDir = Split-Path -Parent $env:LEP_BAT; "
               "$parentDir = Split-Path -Parent $batDir; "
               "if (Test-Path -LiteralPath (Join-Path $batDir $data.exeName)) { $gameDir = $batDir } "
               "elseif ($parentDir -and (Test-Path -LiteralPath (Join-Path $parentDir $data.exeName))) { $gameDir = $parentDir } "
               "else { $gameDir = $batDir }; "
               "$gameDir = $gameDir.TrimEnd('\\'); "
               "$gameDirFwd = $gameDir -replace '\\\\', '/'; "
               "Write-Host ('[LEP] 目标游戏目录: ' + $gameDir); "
               "function Replace-GameDir([string]$s) { "
               "  if ([string]::IsNullOrEmpty($s)) { return $s }; "
               "  foreach ($od in $data.origDirs) { "
               "    if ([string]::IsNullOrEmpty($od)) { continue }; "
               "    $odTrim = $od.TrimEnd('\\'); "
               "    $pat = [Regex]::Escape($odTrim); "
               "    $s = [Regex]::Replace($s, $pat, [System.Text.RegularExpressions.MatchEvaluator]{ param($m) $gameDir }, [System.Text.RegularExpressions.RegexOptions]::IgnoreCase); "
               "    $odFwd = $odTrim -replace '\\\\', '/'; "
               "    $patFwd = [Regex]::Escape($odFwd); "
               "    $s = [Regex]::Replace($s, $patFwd, [System.Text.RegularExpressions.MatchEvaluator]{ param($m) $gameDirFwd }, [System.Text.RegularExpressions.RegexOptions]::IgnoreCase); "
               "  }; "
               "  return $s "
               "}; "
               "foreach ($k in $data.keys) { "
               "  $rh = if ($k.hive -eq 'HKLM') { [Microsoft.Win32.RegistryHive]::LocalMachine } else { [Microsoft.Win32.RegistryHive]::CurrentUser }; "
               "  $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey($rh, [Microsoft.Win32.RegistryView]::Registry64); "
               "  $rk = $base.CreateSubKey($k.subKey, $true); "
               "  Write-Host ('  [写入] ' + $k.hive + '\\' + $k.subKey); "
               "  foreach ($v in $k.values) { "
               "    $t = [int]$v.type; "
               "    if ($t -eq 1) { $rk.SetValue($v.name, (Replace-GameDir $v.str), [Microsoft.Win32.RegistryValueKind]::String) } "
               "    elseif ($t -eq 2) { $rk.SetValue($v.name, (Replace-GameDir $v.str), [Microsoft.Win32.RegistryValueKind]::ExpandString) } "
               "    elseif ($t -eq 7) { $arr = @($v.multi | ForEach-Object { Replace-GameDir $_ }); $rk.SetValue($v.name, [string[]]$arr, [Microsoft.Win32.RegistryValueKind]::MultiString) } "
               "    elseif ($t -eq 4) { $dw = [BitConverter]::ToInt32([BitConverter]::GetBytes([uint32]$v.num), 0); $rk.SetValue($v.name, $dw, [Microsoft.Win32.RegistryValueKind]::DWord) } "
               "    elseif ($t -eq 11) { $qw = [BitConverter]::ToInt64([BitConverter]::GetBytes([uint64]$v.num), 0); $rk.SetValue($v.name, $qw, [Microsoft.Win32.RegistryValueKind]::QWord) } "
               "    elseif ($t -eq 3) { $rk.SetValue($v.name, [System.Convert]::FromBase64String($v.b64), [Microsoft.Win32.RegistryValueKind]::Binary) } "
               "    else { $rk.SetValue($v.name, [System.Convert]::FromBase64String($v.b64), [Microsoft.Win32.RegistryValueKind]::Binary) } "
               "  }; "
               "  $rk.Close(); $base.Close(); "
               "}; "
               "Write-Host '[LEP] 注册表免安装绿化导入完成！'\"\r\n";
        bat += "set \"RC=%errorlevel%\"\r\n";
        bat += "if \"%LEP_QUIET%\"==\"0\" pause\r\n";
        bat += "exit /b %RC%\r\n";
        bat += "\r\n";

        const std::string json = serializePortablePayloadJson(targetExe.filename().wstring(), origDirs, portableSnaps);
        appendBase64PayloadLines(bat, json);
        return bat;
    }

    std::string buildCleanupBatContent(
        const fs::path& targetExe,
        const bool needsAdmin,
        const std::vector<std::pair<HKEY, std::wstring>>& keysToDelete)
    {
        std::string bat;
        bat += "@echo off\r\n";
        bat += "chcp 65001 >nul\r\n";
        bat += "setlocal\r\n";
        bat += "rem ============================================================\r\n";
        bat += "rem Locale Emulator Plus - 彻底清除游戏注册表脚本\r\n";
        bat += "rem 目标程序: " + wide2Utf8(targetExe.filename().wstring()) + "\r\n";
        bat += "rem 将彻底删除以下注册表项（不会删除任何游戏文件）：\r\n";
        for (const auto& [h, sk] : keysToDelete) {
            bat += "rem   - " + wide2Utf8(hiveFullName(h) + L"\\" + sk) + "\r\n";
        }
        bat += "rem 支持参数: /y 跳过确认直接执行\r\n";
        bat += "rem ============================================================\r\n";
        bat += "set \"LEP_BAT=%~f0\"\r\n";
        bat += "set \"LEP_ARG=%~1\"\r\n";
        bat += "set \"LEP_QUIET=0\"\r\n";
        bat += "if /i \"%~1\"==\"/y\" set \"LEP_QUIET=1\"\r\n";
        bat += "if /i \"%~1\"==\"--yes\" set \"LEP_QUIET=1\"\r\n";
        if (needsAdmin) {
            bat += "net session >nul 2>&1\r\n";
            bat += "if errorlevel 1 (\r\n";
            bat += "    echo [LEP] 包含 HKLM 注册表项，正在请求管理员权限...\r\n";
            bat += "    powershell -NoProfile -ExecutionPolicy Bypass -Command \"$q=[char]34; Start-Process -FilePath 'cmd.exe' -ArgumentList ('/c ' + $q + $q + $env:LEP_BAT + $q + ' ' + $env:LEP_ARG + $q) -Verb RunAs -Wait\"\r\n";
            bat += "    exit /b %errorlevel%\r\n";
            bat += ")\r\n";
        }
        bat += "if \"%LEP_QUIET%\"==\"0\" (\r\n";
        bat += "    echo 即将删除该游戏的以下注册表项（不会删除游戏本体文件）：\r\n";
        for (const auto& [h, sk] : keysToDelete) {
            bat += "    echo   - " + wide2Utf8(hiveShortName(h) + L"\\" + sk) + "\r\n";
        }
        bat += "    echo.\r\n";
        bat += "    set /p \"ANS=确认彻底清除以上注册表项？(输入 Y 继续，其他键取消): \"\r\n";
        bat += "    if /i not \"%ANS%\"==\"Y\" (\r\n";
        bat += "        echo 已取消。\r\n";
        bat += "        pause\r\n";
        bat += "        exit /b 0\r\n";
        bat += "    )\r\n";
        bat += ")\r\n";
        bat += "set \"PSModulePath=\"\r\n";
        bat += "powershell -NoProfile -ExecutionPolicy Bypass -Command \""
               "$ErrorActionPreference='Stop'; "
               "$lines = Get-Content -LiteralPath $env:LEP_BAT -Encoding UTF8 | Where-Object { $_.StartsWith('::LEP_PAYLOAD:') } | ForEach-Object { $_.Substring(14) }; "
               "$json = [System.Text.Encoding]::UTF8.GetString([System.Convert]::FromBase64String(($lines -join ''))); "
               "$data = $json | ConvertFrom-Json; "
               "$protectedParents = @('software','software\\wow6432node','software\\microsoft\\windows\\currentversion\\uninstall','software\\wow6432node\\microsoft\\windows\\currentversion\\uninstall','software\\microsoft\\windows\\currentversion\\app paths'); "
               "foreach ($k in $data.keys) { "
               "  $rh = if ($k.hive -eq 'HKLM') { [Microsoft.Win32.RegistryHive]::LocalMachine } else { [Microsoft.Win32.RegistryHive]::CurrentUser }; "
               "  $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey($rh, [Microsoft.Win32.RegistryView]::Registry64); "
               "  $idx = $k.subKey.LastIndexOf('\\'); "
               "  if ($idx -gt 0) { "
               "    $parentPath = $k.subKey.Substring(0, $idx); "
               "    $leaf = $k.subKey.Substring($idx + 1); "
               "    $pk = $base.OpenSubKey($parentPath, $true); "
               "    if ($pk) { "
               "      $exists = $pk.OpenSubKey($leaf, $false); "
               "      if ($exists) { "
               "        $exists.Close(); "
               "        $pk.DeleteSubKeyTree($leaf, $false); "
               "        Write-Host ('  [已删除] ' + $k.hive + '\\' + $k.subKey); "
               "      } else { "
               "        Write-Host ('  [不存在] ' + $k.hive + '\\' + $k.subKey); "
               "      }; "
               "      $subCnt = $pk.SubKeyCount; $valCnt = $pk.ValueCount; "
               "      $pk.Close(); "
               "      if ($subCnt -eq 0 -and $valCnt -eq 0 -and ($protectedParents -notcontains $parentPath.ToLowerInvariant())) { "
               "        $pIdx = $parentPath.LastIndexOf('\\'); "
               "        if ($pIdx -gt 0) { "
               "          $gpPath = $parentPath.Substring(0, $pIdx); "
               "          $pLeaf = $parentPath.Substring($pIdx + 1); "
               "          $gpk = $base.OpenSubKey($gpPath, $true); "
               "          if ($gpk) { "
               "            $gpk.DeleteSubKey($pLeaf, $false); "
               "            Write-Host ('  [清理空父键] ' + $k.hive + '\\' + $parentPath); "
               "            $gpk.Close(); "
               "          } "
               "        } "
               "      } "
               "    } "
               "  }; "
               "  $base.Close(); "
               "}; "
               "Write-Host '[LEP] 游戏注册表清除完成！'\"\r\n";
        bat += "set \"RC=%errorlevel%\"\r\n";
        bat += "if \"%LEP_QUIET%\"==\"0\" pause\r\n";
        bat += "exit /b %RC%\r\n";
        bat += "\r\n";

        const std::string json = serializeCleanupPayloadJson(keysToDelete);
        appendBase64PayloadLines(bat, json);
        return bat;
    }
}

std::vector<InstalledAppEntry> scanInstalledApps(const fs::path& targetExe)
{
    const TargetHints hints = extractTargetHints(targetExe);
    std::vector<InstalledAppEntry> results;

    for (const auto& spec : kUninstallRoots) {
        HKEY hRoot = nullptr;
        if (RegOpenKeyExW(spec.root, spec.subKey, 0, KEY_READ | KEY_WOW64_64KEY, &hRoot) != ERROR_SUCCESS) {
            continue;
        }

        DWORD subCount = 0;
        RegQueryInfoKeyW(hRoot, nullptr, nullptr, nullptr, &subCount, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);

        wchar_t nameBuf[512]{};
        for (DWORD i = 0; i < subCount; ++i) {
            DWORD nameLen = (DWORD)std::size(nameBuf);
            if (RegEnumKeyExW(hRoot, i, nameBuf, &nameLen, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
                continue;
            }
            const std::wstring keyName(nameBuf, nameLen);
            HKEY hItem = nullptr;
            if (RegOpenKeyExW(hRoot, keyName.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &hItem) != ERROR_SUCCESS) {
                continue;
            }

            const auto sysComp = readRegDword(hItem, L"SystemComponent");
            const std::wstring parentKey = readRegString(hItem, L"ParentKeyName");
            const std::wstring displayName = readRegString(hItem, L"DisplayName");

            if ((!sysComp || *sysComp == 0) && parentKey.empty() && !displayName.empty()) {
                InstalledAppEntry e;
                e.rootKey = spec.root;
                e.keyName = keyName;
                e.subKey = std::wstring(spec.subKey) + L"\\" + keyName;
                e.fullRegPath = hiveFullName(spec.root) + L"\\" + e.subKey;
                e.shortRegPath = std::wstring(spec.shortPrefix) + L"\\" + keyName;
                e.displayName = displayName;
                e.publisher = readRegString(hItem, L"Publisher");
                e.installLocation = readRegString(hItem, L"InstallLocation");
                e.displayIcon = readRegString(hItem, L"DisplayIcon");
                e.uninstallString = readRegString(hItem, L"UninstallString");
                e.quietUninstallString = readRegString(hItem, L"QuietUninstallString");
                e.installDate = readRegString(hItem, L"InstallDate");
                e.needsAdmin = spec.needsAdmin;

                scoreUninstallEntry(e, hints);
                results.push_back(std::move(e));
            }
            RegCloseKey(hItem);
        }
        RegCloseKey(hRoot);
    }

    std::stable_sort(results.begin(), results.end(), [](const InstalledAppEntry& a, const InstalledAppEntry& b) {
        if (a.matchScore != b.matchScore) {
            return a.matchScore > b.matchScore;
        }
        if (a.installDate != b.installDate) {
            return a.installDate > b.installDate;
        }
        return toLowerW(a.displayName) < toLowerW(b.displayName);
    });
    return results;
}

    std::wstring formatShortSoftwareRegPath(const HKEY root, const std::wstring& subKey)
    {
        const std::wstring lower = toLowerW(subKey);
        if (lower.starts_with(L"software\\wow6432node\\")) {
            return hiveShortName(root) + L" (32位)\\" + subKey.substr(21);
        }
        if (lower.starts_with(L"software\\")) {
            return hiveShortName(root) + L"\\Software\\" + subKey.substr(9);
        }
        return hiveShortName(root) + L"\\" + subKey;
    }

    std::wstring buildKeyValuePreview(const HKEY hKey)
    {
        DWORD valueCount = 0;
        RegQueryInfoKeyW(hKey, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &valueCount, nullptr, nullptr, nullptr, nullptr);
        const DWORD maxValues = std::min(valueCount, (DWORD)16);
        std::vector<wchar_t> nameBuf(512);
        std::vector<BYTE> dataBuf(2048);
        std::wstring preview;
        for (DWORD i = 0; i < maxValues && preview.size() < 110; ++i) {
            DWORD nLen = (DWORD)nameBuf.size();
            DWORD dLen = (DWORD)dataBuf.size();
            DWORD type = 0;
            if (RegEnumValueW(hKey, i, nameBuf.data(), &nLen, nullptr, &type, dataBuf.data(), &dLen) != ERROR_SUCCESS) {
                continue;
            }
            const std::wstring vn(nameBuf.data(), nLen);
            const std::wstring dispName = vn.empty() ? L"(默认)" : vn;
            if (type == REG_SZ || type == REG_EXPAND_SZ) {
                std::wstring sv((const wchar_t*)dataBuf.data(), dLen / sizeof(wchar_t));
                const size_t nul = sv.find(L'\0');
                if (nul != std::wstring::npos) sv.resize(nul);
                sv = trimW(sv);
                if (!preview.empty()) preview += L"; ";
                preview += dispName + L"=" + sv.substr(0, 64);
            }
            else if (type == REG_DWORD && dLen >= sizeof(DWORD)) {
                DWORD dw = 0;
                memcpy(&dw, dataBuf.data(), sizeof(dw));
                if (!preview.empty()) preview += L"; ";
                preview += std::format(L"{}={}", dispName, dw);
            }
            else if (type == REG_BINARY) {
                if (!preview.empty()) preview += L"; ";
                preview += std::format(L"{}=<BIN {}B>", dispName, dLen);
            }
        }
        return preview;
    }

    // 判断某条捕获到的键是否是 Software\<厂商> 一级共享父键（存在未被本次游戏写入的其他兄弟子键）
    bool isSharedVendorContainerKey(
        const HKEY root,
        const std::wstring& subKey,
        const std::vector<std::wstring>& allCapturedFullLowers)
    {
        const std::wstring lower = toLowerW(subKey);
        std::wstring tail;
        if (lower.starts_with(L"software\\wow6432node\\")) {
            tail = lower.substr(21);
        }
        else if (lower.starts_with(L"software\\")) {
            tail = lower.substr(9);
        }
        else {
            return false;
        }
        // 只对 1 级顶层键（不含额外反斜杠，如 Software\Yuzusoft）做共享厂商父键判定
        if (tail.empty() || tail.find(L'\\') != std::wstring::npos) {
            return false;
        }

        HKEY hKey = nullptr;
        if (RegOpenKeyExW(root, subKey.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &hKey) != ERROR_SUCCESS) {
            return false;
        }

        DWORD subCount = 0;
        RegQueryInfoKeyW(hKey, nullptr, nullptr, nullptr, &subCount, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
        if (subCount < 2) {
            RegCloseKey(hKey);
            return false;
        }

        const std::wstring parentFullLower = toLowerW(hiveFullName(root) + L"\\" + subKey);
        bool hasUncapturedSibling = false;
        wchar_t childBuf[512]{};
        const DWORD limit = std::min(subCount, (DWORD)128);
        for (DWORD i = 0; i < limit; ++i) {
            DWORD len = (DWORD)std::size(childBuf);
            if (RegEnumKeyExW(hKey, i, childBuf, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) {
                continue;
            }
            const std::wstring childFullLower = parentFullLower + L"\\" + toLowerW(std::wstring_view(childBuf, len));
            const bool touchedByCapture = std::any_of(allCapturedFullLowers.begin(), allCapturedFullLowers.end(),
                [&](const std::wstring& cap) {
                    return cap == childFullLower ||
                        (cap.size() > childFullLower.size() + 1 && cap.starts_with(childFullLower) && cap[childFullLower.size()] == L'\\');
                });
            if (!touchedByCapture) {
                hasUncapturedSibling = true;
                break;
            }
        }
        RegCloseKey(hKey);
        return hasUncapturedSibling;
    }

    void loadCapturedRegistryKeys(
        const fs::path& appDir,
        const fs::path& targetExe,
        std::vector<RelatedRegKeyEntry>& out)
    {
        const fs::path captureFile = resolveRegCaptureFilePath(appDir, targetExe);
        std::error_code ec;
        if (!fs::is_regular_file(captureFile, ec)) {
            return;
        }
        std::ifstream ifs(captureFile, std::ios::binary);
        if (!ifs) {
            return;
        }
        std::vector<BYTE> raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        if (raw.size() < sizeof(wchar_t)) {
            return;
        }
        std::wstring text((const wchar_t*)raw.data(), raw.size() / sizeof(wchar_t));
        size_t pos = (!text.empty() && text.front() == (wchar_t)0xFEFF) ? 1 : 0;

        std::vector<std::pair<HKEY, std::wstring>> parsedEntries;
        std::vector<std::wstring> allCapturedFullLowers;

        while (pos < text.size()) {
            const size_t lineStart = pos;
            while (pos < text.size() && text[pos] != L'\r' && text[pos] != L'\n') {
                ++pos;
            }
            const std::wstring line = trimW(text.substr(lineStart, pos - lineStart));
            while (pos < text.size() && (text[pos] == L'\r' || text[pos] == L'\n')) {
                ++pos;
            }

            const size_t sep = line.find(L'|');
            if (sep == std::wstring::npos || sep == 0 || sep + 1 >= line.size()) {
                continue;
            }
            const std::wstring hiveStr = line.substr(0, sep);
            std::wstring subKey = line.substr(sep + 1);
            while (!subKey.empty() && subKey.back() == L'\\') {
                subKey.pop_back();
            }
            if (subKey.empty()) {
                continue;
            }

            HKEY root = nullptr;
            if (equalsIgnoreCaseW(hiveStr, L"HKCU")) root = HKEY_CURRENT_USER;
            else if (equalsIgnoreCaseW(hiveStr, L"HKLM")) root = HKEY_LOCAL_MACHINE;
            else continue;

            // 二次兜底黑名单过滤（防止旧捕获文件里残留新加的黑名单项）
            const std::wstring subLower = toLowerW(subKey);
            std::wstring topPart;
            if (subLower.starts_with(L"software\\wow6432node\\")) {
                topPart = subLower.substr(21);
            }
            else if (subLower.starts_with(L"software\\")) {
                topPart = subLower.substr(9);
            }
            const size_t topSlash = topPart.find(L'\\');
            if (topSlash != std::wstring::npos) topPart.resize(topSlash);
            if (!topPart.empty() && isExcludedSoftwareTopKey(topPart)) {
                continue;
            }

            allCapturedFullLowers.push_back(toLowerW(hiveFullName(root) + L"\\" + subKey));
            parsedEntries.emplace_back(root, std::move(subKey));
        }

        for (const auto& [root, subKey] : parsedEntries) {
            // 仅展示当前仍存在于注册表中的项
            HKEY hKey = nullptr;
            if (RegOpenKeyExW(root, subKey.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &hKey) != ERROR_SUCCESS) {
                continue;
            }
            const std::wstring preview = buildKeyValuePreview(hKey);
            RegCloseKey(hKey);

            const bool sharedParent = isSharedVendorContainerKey(root, subKey, allCapturedFullLowers);

            RelatedRegKeyEntry item;
            item.rootKey = root;
            item.subKey = subKey;
            item.fullRegPath = hiveFullName(root) + L"\\" + subKey;
            item.shortRegPath = formatShortSoftwareRegPath(root, subKey);
            item.valuePreview = preview;
            item.isSharedVendorParent = sharedParent;
            if (sharedParent) {
                item.matchScore = 300;
                item.matchReason = L"共享父键(慎选)";
                item.defaultChecked = false;
            }
            else {
                item.matchScore = 1000;
                item.matchReason = L"运行捕获";
                item.defaultChecked = true;
            }
            out.push_back(std::move(item));
        }
    }

std::vector<RelatedRegKeyEntry> scanRelatedRegistryKeys(
    const fs::path& appDir,
    const fs::path& targetExe,
    const InstalledAppEntry* selectedUninstall)
{
    const TargetHints hints = extractTargetHints(targetExe);
    std::vector<std::wstring> extraNames;
    std::wstring extraInstallDirNorm;
    if (selectedUninstall) {
        addCandidateName(extraNames, selectedUninstall->displayName, true);
        if (!selectedUninstall->installLocation.empty()) {
            extraInstallDirNorm = normalizeDirNoSlash(selectedUninstall->installLocation);
        }
    }

    std::vector<RelatedRegKeyEntry> results;

    // 0. 优先合并该游戏通过 LEP 运行时自动捕获的注册表写入项（100% 精准，适用于免安装/乱码/无路径特征的注册表存档）
    loadCapturedRegistryKeys(appDir, targetExe, results);

    for (const auto& spec : kSoftwareRoots) {
        scanSoftwareTreeRecursive(
            spec.root, spec.shortPrefix, spec.subKey, 0,
            hints, extraNames, extraInstallDirNorm, results);
    }

    // 检查 App Paths\<exeFileName>
    for (const HKEY root : { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE }) {
        const std::wstring appPathSub = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + hints.absExe.filename().wstring();
        HKEY hApp = nullptr;
        if (RegOpenKeyExW(root, appPathSub.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &hApp) == ERROR_SUCCESS) {
            const std::wstring defVal = readRegString(hApp, nullptr);
            const std::wstring pathVal = readRegString(hApp, L"Path");
            RegCloseKey(hApp);
            const std::wstring defLower = normalizeDirNoSlash(defVal);
            const std::wstring pathLower = normalizeDirNoSlash(pathVal);
            if (defLower == hints.exePathNorm || containsPathWithBoundary(defLower, hints.exeDirNorm) ||
                containsPathWithBoundary(pathLower, hints.exeDirNorm))
            {
                RelatedRegKeyEntry item;
                item.rootKey = root;
                item.subKey = appPathSub;
                item.fullRegPath = hiveFullName(root) + L"\\" + appPathSub;
                item.shortRegPath = hiveShortName(root) + L"\\App Paths\\" + hints.absExe.filename().wstring();
                item.matchScore = 920;
                item.matchReason = L"App Paths 匹配";
                item.valuePreview = defVal.empty() ? pathVal : defVal;
                item.defaultChecked = true;
                results.push_back(std::move(item));
            }
        }
    }

    // 去重（按完整路径不区分大小写，保留高分/运行捕获项）并折叠已被祖先键覆盖的子键
    std::stable_sort(results.begin(), results.end(), [](const RelatedRegKeyEntry& a, const RelatedRegKeyEntry& b) {
        if (a.matchScore != b.matchScore) {
            return a.matchScore > b.matchScore;
        }
        return toLowerW(a.fullRegPath) < toLowerW(b.fullRegPath);
    });

    std::vector<RelatedRegKeyEntry> unique;
    for (auto& item : results) {
        const std::wstring lower = toLowerW(item.fullRegPath);
        const bool dup = std::any_of(unique.begin(), unique.end(), [&](const RelatedRegKeyEntry& u) {
            return toLowerW(u.fullRegPath) == lower;
        });
        if (!dup) {
            unique.push_back(std::move(item));
        }
    }

    // 若同时存在父键（如 HKCU\Software\Brand\Game）与子键（如 HKCU\Software\Brand\Game\Config），
    // 折叠子键避免重复导出/显示（递归导出与清理已完整覆盖所有子键）
    std::vector<std::wstring> uniqueLowers;
    uniqueLowers.reserve(unique.size());
    for (const auto& u : unique) {
        uniqueLowers.push_back(toLowerW(u.fullRegPath));
    }

    std::vector<RelatedRegKeyEntry> collapsed;
    for (size_t i = 0; i < unique.size(); ++i) {
        const std::wstring& lowerI = uniqueLowers[i];
        bool coveredByAncestor = false;
        for (size_t j = 0; j < uniqueLowers.size(); ++j) {
            if (i == j) continue;
            // 共享厂商父键绝不能吞并具体游戏子键，否则会误把同社团其他游戏一起导出/删除！
            if (unique[j].isSharedVendorParent) continue;
            const std::wstring& lowerJ = uniqueLowers[j];
            if (lowerI.size() > lowerJ.size() + 1 &&
                lowerI.starts_with(lowerJ) &&
                lowerI[lowerJ.size()] == L'\\')
            {
                coveredByAncestor = true;
                break;
            }
        }
        if (!coveredByAncestor) {
            collapsed.push_back(std::move(unique[i]));
        }
    }
    return collapsed;
}

std::expected<void, std::wstring> executeElevatedDeleteUninstallKey(
    const std::wstring& hiveName,
    const std::wstring& subKey)
{
    HKEY root = nullptr;
    if (equalsIgnoreCaseW(hiveName, L"HKLM") || equalsIgnoreCaseW(hiveName, L"HKEY_LOCAL_MACHINE")) {
        root = HKEY_LOCAL_MACHINE;
    }
    else if (equalsIgnoreCaseW(hiveName, L"HKCU") || equalsIgnoreCaseW(hiveName, L"HKEY_CURRENT_USER")) {
        root = HKEY_CURRENT_USER;
    }
    else {
        return std::unexpected(L"不支持的注册表根键。");
    }

    if (!isValidUninstallSubKeyPath(subKey)) {
        return std::unexpected(L"安全校验失败：仅允许删除标准 Uninstall 列表下的单条应用项。");
    }
    return deleteRegistrySubKey64(root, subKey);
}

std::expected<void, std::wstring> removeInstalledAppEntry(
    const InstalledAppEntry& entry,
    const HWND owner)
{
    if (!isValidUninstallSubKeyPath(entry.subKey)) {
        return std::unexpected(L"安全校验失败：非标准 Uninstall 注册表项。");
    }
    if (entry.needsAdmin && !isAdministrator()) {
        return runSelfElevatedDeleteUninstall(hiveShortName(entry.rootKey), entry.subKey, owner);
    }
    return deleteRegistrySubKey64(entry.rootKey, entry.subKey);
}

std::expected<GeneratedScriptsResult, std::wstring> generateRegScripts(
    const fs::path& targetExe,
    const fs::path& outputDir,
    const InstalledAppEntry* selectedUninstall,
    const std::vector<RelatedRegKeyEntry>& checkedRelatedKeys)
{
    if (!selectedUninstall && checkedRelatedKeys.empty()) {
        return std::unexpected(L"没有可导出的注册表项，请先选择已安装应用或勾选至少一项关联注册表。");
    }

    std::error_code ec;
    fs::create_directories(outputDir, ec);
    if (ec) {
        return std::unexpected(std::format(L"无法创建输出目录 {}：{}", outputDir.wstring(), utf82Wide(ec.message())));
    }

    const TargetHints hints = extractTargetHints(targetExe);

    // 收集需要替换为当前游戏目录的原始目录（按长度降序，优先匹配更具体的路径）
    std::vector<std::wstring> origDirs;
    auto addOrigDir = [&](const std::wstring& raw)
        {
            const std::wstring clean = stripTrailingSlashPreserveCase(raw);
            if (clean.size() < 4 || isGenericRootOrContainerDir(toLowerW(clean))) {
                return;
            }
            const bool dup = std::any_of(origDirs.begin(), origDirs.end(), [&](const std::wstring& e) {
                return equalsIgnoreCaseW(e, clean);
            });
            if (!dup) {
                origDirs.push_back(clean);
            }
        };
    addOrigDir(hints.exeDirOrig);
    if (selectedUninstall && !selectedUninstall->installLocation.empty()) {
        addOrigDir(selectedUninstall->installLocation);
    }
    std::sort(origDirs.begin(), origDirs.end(), [](const std::wstring& a, const std::wstring& b) {
        return a.size() > b.size();
    });

    // 1. 快照全部待备份项（Uninstall + 勾选的关联项）与纯业务项（不含 Uninstall，供免安装绿化脚本用）
    std::vector<RegKeySnapshot> allBackupSnaps;
    std::vector<RegKeySnapshot> portableSnaps;
    std::vector<std::pair<HKEY, std::wstring>> cleanupRoots;
    bool portableNeedsAdmin = false;
    bool cleanupNeedsAdmin = false;

    auto addCleanupRoot = [&](const HKEY root, const std::wstring& subKey)
        {
            const std::wstring fullLower = toLowerW(hiveFullName(root) + L"\\" + subKey);
            const bool dup = std::any_of(cleanupRoots.begin(), cleanupRoots.end(), [&](const auto& p) {
                return toLowerW(hiveFullName(p.first) + L"\\" + p.second) == fullLower;
            });
            if (!dup) {
                cleanupRoots.emplace_back(root, subKey);
                if (root == HKEY_LOCAL_MACHINE) {
                    cleanupNeedsAdmin = true;
                }
            }
        };

    if (selectedUninstall) {
        snapshotKeyRecursive(selectedUninstall->rootKey, selectedUninstall->subKey, allBackupSnaps);
        addCleanupRoot(selectedUninstall->rootKey, selectedUninstall->subKey);
    }

    for (const auto& item : checkedRelatedKeys) {
        snapshotKeyRecursive(item.rootKey, item.subKey, allBackupSnaps);
        if (!item.isUninstallKey) {
            snapshotKeyRecursive(item.rootKey, item.subKey, portableSnaps);
            if (item.rootKey == HKEY_LOCAL_MACHINE) {
                portableNeedsAdmin = true;
            }
        }
        addCleanupRoot(item.rootKey, item.subKey);
    }

    GeneratedScriptsResult result;
    result.outputDir = outputDir;
    result.backupRegPath = outputDir / L"01_完整注册表备份.reg";
    result.portableBatPath = outputDir / L"02_免安装绿化导入.bat";
    result.cleanupBatPath = outputDir / L"03_彻底清除游戏注册表.bat";
    result.backupKeyCount = allBackupSnaps.size();
    result.portableKeyCount = portableSnaps.size();
    result.cleanupKeyCount = cleanupRoots.size();

    // 写 01_完整注册表备份.reg
    const std::wstring regContent = serializeSnapshotsToRegV5(allBackupSnaps);
    if (auto res = writeUtf16LeFile(result.backupRegPath, regContent); !res) {
        return std::unexpected(res.error());
    }

    // 写 02_免安装绿化导入.bat（若勾选了业务项，则生成绿化导入脚本）
    if (!portableSnaps.empty()) {
        const std::string portableBat = buildPortableBatContent(targetExe, portableNeedsAdmin, origDirs, portableSnaps);
        if (auto res = writeUtf8FileNoBom(result.portableBatPath, portableBat); !res) {
            return std::unexpected(res.error());
        }
    }
    else {
        result.portableBatPath.clear();
    }

    // 写 03_彻底清除游戏注册表.bat
    const std::string cleanupBat = buildCleanupBatContent(targetExe, cleanupNeedsAdmin, cleanupRoots);
    if (auto res = writeUtf8FileNoBom(result.cleanupBatPath, cleanupBat); !res) {
        return std::unexpected(res.error());
    }

    return result;
}

NAMESPACE_END(lep)
