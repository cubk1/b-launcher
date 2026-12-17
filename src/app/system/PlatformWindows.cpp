#include "app/system/Platform.h"
#include "app/system/Pixels.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>
#include <core/base/win_util.hpp>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <cstdio>
#include <map>
#include <string>

namespace Platform {

    namespace {
        const wchar_t* const STORE_KEY = L"Software\\BLAUNCHER";

        using b_launcher_base::detail::utf8_to_wide;
        using b_launcher_base::detail::wide_to_utf8;

        class ComApartment {
        public:
            explicit ComApartment(DWORD flags = COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)
                : status(CoInitializeEx(nullptr, flags)) {}
            ComApartment(const ComApartment&) = delete;
            ComApartment& operator=(const ComApartment&) = delete;
            ~ComApartment() {
                if (SUCCEEDED(status)) {
                    CoUninitialize();
                }
            }

        private:
            HRESULT status;
        };

        void setDialogFolder(IFileDialog* dialog, const std::filesystem::path& folder) {
            IShellItem* start = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(folder.wstring().c_str(), nullptr, IID_PPV_ARGS(&start)))) {
                dialog->SetFolder(start);
                start->Release();
            }
        }

        std::optional<std::filesystem::path> shellPath(IShellItem* item) {
            PWSTR name = nullptr;
            if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &name))) {
                return std::nullopt;
            }
            std::filesystem::path path(name);
            CoTaskMemFree(name);
            return path;
        }

        HWND activeOwner(void* explicitOwner = nullptr) {
            if (explicitOwner != nullptr) {
                return (HWND) explicitOwner;
            }
            if (dialogOwner != nullptr) {
                if (void* current = dialogOwner()) {
                    return (HWND) current;
                }
            }
            return (HWND) window;
        }

        std::optional<std::filesystem::path> showFile(IFileDialog* dialog, HWND owner) {
            std::optional<std::filesystem::path> picked;
            IShellItem* item = nullptr;
            if (SUCCEEDED(dialog->Show(owner)) && SUCCEEDED(dialog->GetResult(&item))) {
                picked = shellPath(item);
                item->Release();
            }
            return picked;
        }

        struct CaseLess {
            bool operator()(const std::wstring& a, const std::wstring& b) const {
                return _wcsicmp(a.c_str(), b.c_str()) < 0;
            }
        };

        std::vector<wchar_t> environmentBlock(const Environment& extra) {
            std::map<std::wstring, std::wstring, CaseLess> variables;
            std::vector<std::wstring> hidden;
            if (LPWCH strings = GetEnvironmentStringsW()) {
                for (LPWCH entry = strings; *entry != 0; entry += std::wcslen(entry) + 1) {
                    std::wstring text(entry);
                    size_t equals = text.find(L'=', 1);
                    if (text[0] == L'=' || equals == std::wstring::npos) {
                        hidden.push_back(text);
                        continue;
                    }
                    variables[text.substr(0, equals)] = text.substr(equals + 1);
                }
                FreeEnvironmentStringsW(strings);
            }
            for (const auto& [name, value] : extra) {
                if (!name.empty()) {
                    variables[utf8_to_wide(name)] = utf8_to_wide(value);
                }
            }
            std::vector<wchar_t> block;
            for (const std::wstring& text : hidden) {
                block.insert(block.end(), text.begin(), text.end());
                block.push_back(0);
            }
            for (const auto& [name, value] : variables) {
                block.insert(block.end(), name.begin(), name.end());
                block.push_back(L'=');
                block.insert(block.end(), value.begin(), value.end());
                block.push_back(0);
            }
            block.push_back(0);
            return block;
        }

        HANDLE spawn(const std::string& command, const Environment& environment, const std::filesystem::path& directory,
                     std::string& error, HANDLE job = nullptr) {
            const wchar_t* comspec = _wgetenv(L"ComSpec");
            std::wstring shell = comspec != nullptr && *comspec != 0 ? comspec : L"cmd.exe";
            std::wstring line = L"\"" + shell + L"\" /d /s /c \"" + utf8_to_wide(command) + L"\"";
            std::vector<wchar_t> buffer(line.begin(), line.end());
            buffer.push_back(0);
            std::vector<wchar_t> block = environmentBlock(environment);
            std::error_code missing;
            std::wstring folder = !directory.empty() && std::filesystem::is_directory(directory, missing)
                    ? directory.wstring()
                    : std::wstring();
            STARTUPINFOW startup = {};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION info = {};
            if (!CreateProcessW(nullptr, buffer.data(), nullptr, nullptr, FALSE,
                                CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | (job ? CREATE_SUSPENDED : 0),
                                block.data(), folder.empty() ? nullptr : folder.c_str(), &startup, &info)) {
                error = I18n::trf("system.platform.command.run_failed", GetLastError());
                return nullptr;
            }
            if (job != nullptr &&
                (!AssignProcessToJobObject(job, info.hProcess) || ResumeThread(info.hThread) == (DWORD) -1)) {
                error = I18n::trf("system.platform.command.prepare_failed", GetLastError());
                TerminateProcess(info.hProcess, 1);
                CloseHandle(info.hThread);
                CloseHandle(info.hProcess);
                return nullptr;
            }
            CloseHandle(info.hThread);
            return info.hProcess;
        }
    }

    std::filesystem::path executablePath() {
        std::wstring buffer(MAX_PATH, L'\0');
        for (;;) {
            DWORD length = GetModuleFileNameW(nullptr, buffer.data(), (DWORD) buffer.size());
            if (length == 0) {
                return {};
            }
            if (length < buffer.size()) {
                buffer.resize(length);
                return std::filesystem::path(std::move(buffer));
            }
            if (buffer.size() >= 65536) {
                return {};
            }
            buffer.resize(buffer.size() * 2);
        }
    }

    std::filesystem::path exeDirectory() {
        std::filesystem::path exe = executablePath();
        return exe.empty() ? std::filesystem::current_path() : exe.parent_path();
    }

    std::filesystem::path defaultMinecraft() {
        const wchar_t* appData = _wgetenv(L"APPDATA");
        if (appData == nullptr || *appData == 0) {
            return {};
        }
        return std::filesystem::path(appData) / L".minecraft";
    }

    bool open(const std::filesystem::path& path) {
        std::error_code error;
        if (!std::filesystem::exists(path, error)) {
            return false;
        }
        HINSTANCE result =
                ShellExecuteW((HWND) window, L"open", path.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return (INT_PTR) result > 32;
    }

    std::wstring widen(const std::string& text) {
        return utf8_to_wide(text);
    }

    namespace {
        const wchar_t* const MAIN_MARK = L"b-launcher.main";

        std::wstring folded(std::wstring text) {
            for (wchar_t& c : text) {
                c = (wchar_t) towlower(c);
            }
            return text;
        }

        std::wstring selfPath() {
            return executablePath().wstring();
        }

        std::wstring processPath(DWORD pid) {
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (process == nullptr) {
                return {};
            }
            wchar_t buffer[32768];
            DWORD length = (DWORD) (sizeof(buffer) / sizeof(buffer[0]));
            std::wstring out = QueryFullProcessImageNameW(process, 0, buffer, &length) ? std::wstring(buffer, length)
                                                                                       : std::wstring();
            CloseHandle(process);
            return out;
        }

        struct Running {
            std::wstring self;
            HWND found = nullptr;
        };

        BOOL CALLBACK findRunning(HWND hwnd, LPARAM data) {
            Running* search = (Running*) data;
            if (GetPropW(hwnd, MAIN_MARK) == nullptr) {
                return TRUE;
            }
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            if (pid == GetCurrentProcessId() || folded(processPath(pid)) != search->self) {
                return TRUE;
            }
            search->found = hwnd;
            return FALSE;
        }
    }

    std::string narrow(const std::wstring& text) {
        return wide_to_utf8(text);
    }

    std::filesystem::path desktopDirectory() {
        std::filesystem::path folder;
        PWSTR desktop = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desktop)) && desktop != nullptr) {
            folder = desktop;
        }
        CoTaskMemFree(desktop);
        return folder;
    }

    bool insideLauncher(const std::filesystem::path& path) {
        std::wstring root = folded(exeDirectory().lexically_normal().wstring());
        std::wstring file = folded(path.lexically_normal().wstring());
        if (!root.empty() && root.back() != L'\\') {
            root.push_back(L'\\');
        }
        return !root.empty() && file.size() > root.size() && file.compare(0, root.size(), root) == 0;
    }

    std::vector<unsigned char> iconPixels(const std::filesystem::path& file, int size) {
        std::vector<unsigned char> rgba;
        HICON icon = (HICON) LoadImageW(nullptr, file.c_str(), IMAGE_ICON, size, size, LR_LOADFROMFILE);
        if (icon == nullptr) {
            return rgba;
        }
        ICONINFO parts = {};
        if (GetIconInfo(icon, &parts) && parts.hbmColor != nullptr) {
            BITMAP shape = {};
            GetObjectW(parts.hbmColor, sizeof(shape), &shape);
            int w = shape.bmWidth;
            int h = shape.bmHeight;
            if (w > 0 && h > 0 && w == size && h == size) {
                BITMAPINFO info = {};
                info.bmiHeader.biSize = sizeof(info.bmiHeader);
                info.bmiHeader.biWidth = w;
                info.bmiHeader.biHeight = -h;
                info.bmiHeader.biPlanes = 1;
                info.bmiHeader.biBitCount = 32;
                info.bmiHeader.biCompression = BI_RGB;
                std::vector<unsigned char> color((size_t) w * h * 4);
                std::vector<unsigned char> mask((size_t) w * h * 4);
                HDC screen = GetDC(nullptr);
                bool read = screen != nullptr &&
                        GetDIBits(screen, parts.hbmColor, 0, h, color.data(), &info, DIB_RGB_COLORS) == h;
                bool masked = read && parts.hbmMask != nullptr &&
                        GetDIBits(screen, parts.hbmMask, 0, h, mask.data(), &info, DIB_RGB_COLORS) == h;
                if (screen != nullptr) {
                    ReleaseDC(nullptr, screen);
                }
                if (read) {
                    bool alpha = false;
                    for (size_t i = 3; i < color.size(); i += 4) {
                        alpha = alpha || color[i] != 0;
                    }
                    rgba.resize(color.size());
                    for (size_t i = 0; i < color.size(); i += 4) {
                        rgba[i] = color[i + 2];
                        rgba[i + 1] = color[i + 1];
                        rgba[i + 2] = color[i];
                        rgba[i + 3] = alpha ? color[i + 3] : (masked && mask[i] != 0 ? 0 : 255);
                    }
                }
            }
        }
        if (parts.hbmColor != nullptr) {
            DeleteObject(parts.hbmColor);
        }
        if (parts.hbmMask != nullptr) {
            DeleteObject(parts.hbmMask);
        }
        DestroyIcon(icon);
        return rgba;
    }

    std::string createShortcut(const Shortcut& shortcut) {
        std::filesystem::path file = shortcut.file;
        if (folded(file.extension().wstring()) != L".lnk") {
            file += L".lnk";
        }
        std::wstring exe = selfPath();
        ComApartment com(COINIT_APARTMENTTHREADED);
        IShellLinkW* link = nullptr;
        HRESULT result = CoCreateInstance(__uuidof(ShellLink), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link));
        if (SUCCEEDED(result)) {
            link->SetPath(exe.c_str());
            link->SetArguments(utf8_to_wide(shortcut.arguments).c_str());
            link->SetDescription(utf8_to_wide(shortcut.description).c_str());
            if (shortcut.relative) {
                link->SetWorkingDirectory(L"");
                link->SetRelativePath(file.c_str(), 0);
            } else {
                link->SetWorkingDirectory(exeDirectory().wstring().c_str());
            }
            if (!shortcut.icon.empty()) {
                link->SetIconLocation(shortcut.icon.c_str(), 0);
            } else if (!shortcut.relative) {
                link->SetIconLocation(exe.c_str(), 0);
            }
            IPersistFile* store = nullptr;
            result = link->QueryInterface(IID_PPV_ARGS(&store));
            if (SUCCEEDED(result)) {
                result = store->Save(file.c_str(), TRUE);
                store->Release();
            }
            link->Release();
            if (SUCCEEDED(result)) {
                SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, file.c_str(), nullptr);
            }
        }
        if (FAILED(result)) {
            char code[16];
            std::snprintf(code, sizeof(code), "%08lX", (unsigned long) result);
            return I18n::trf("system.platform.shortcut.create_failed_code", code);
        }
        return {};
    }

    std::string launchArgument() {
        int count = 0;
        LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
        if (args == nullptr) {
            return {};
        }
        std::string key;
        for (int i = 1; i + 1 < count; i++) {
            if (std::wcscmp(args[i], L"--launch") == 0) {
                key = wide_to_utf8(args[i + 1]);
            }
        }
        LocalFree(args);
        return key;
    }

    bool headlessArgument() {
        int count = 0;
        LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
        if (args == nullptr) {
            return false;
        }
        bool found = false;
        for (int i = 1; i < count; i++) {
            found = found || std::wcscmp(args[i], L"--headless") == 0;
        }
        LocalFree(args);
        return found;
    }

    std::string uiArgument() {
        int count = 0;
        LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
        if (args == nullptr) {
            return {};
        }
        std::string style;
        for (int i = 1; i < count; i++) {
            if (std::wcsncmp(args[i], L"--ui=", 5) == 0) {
                style = wide_to_utf8(args[i] + 5);
            }
        }
        LocalFree(args);
        return style;
    }

    std::string rendererArgument() {
        int count = 0;
        LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
        if (args == nullptr) {
            return {};
        }
        std::string backend;
        for (int i = 1; i < count; i++) {
            if (std::wcsncmp(args[i], L"--renderer=", 11) == 0) {
                backend = wide_to_utf8(args[i] + 11);
            }
        }
        LocalFree(args);
        return backend;
    }

    bool restart() {
        static bool started = false;
        if (started) {
            return false;
        }
        std::wstring exe = selfPath();
        std::wstring command = L"\"" + exe + L"\" --wait-for=" + std::to_wstring(GetCurrentProcessId());
        STARTUPINFOW startup = {};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process = {};
        if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup,
                            &process)) {
            return false;
        }
        started = true;
        AllowSetForegroundWindow(process.dwProcessId);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        closeWindow();
        return true;
    }

    void waitForPrevious() {
        int count = 0;
        LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
        if (args == nullptr) {
            return;
        }
        DWORD pid = 0;
        for (int i = 1; i < count; i++) {
            if (std::wcsncmp(args[i], L"--wait-for=", 11) == 0) {
                pid = (DWORD) std::wcstoul(args[i] + 11, nullptr, 10);
            }
        }
        LocalFree(args);
        HANDLE previous = pid != 0 ? OpenProcess(SYNCHRONIZE, FALSE, pid) : nullptr;
        if (previous != nullptr) {
            WaitForSingleObject(previous, 30000);
            CloseHandle(previous);
        }
    }

    bool forwardLaunch(const std::string& key, bool quiet) {
        Running search{folded(selfPath())};
        EnumWindows(findRunning, (LPARAM) &search);
        if (search.found == nullptr) {
            return false;
        }
        DWORD pid = 0;
        GetWindowThreadProcessId(search.found, &pid);
        AllowSetForegroundWindow(pid);
        std::wstring text = utf8_to_wide(key);
        COPYDATASTRUCT data = {(ULONG_PTR) (quiet ? LAUNCH_QUIET_MESSAGE : LAUNCH_MESSAGE),
                               (DWORD) ((text.size() + 1) * sizeof(wchar_t)), (PVOID) text.c_str()};
        DWORD_PTR answer = 0;
        return SendMessageTimeoutW(search.found, WM_COPYDATA, 0, (LPARAM) &data, SMTO_ABORTIFHUNG, 5000, &answer) !=
                0 &&
                answer == 1;
    }

    void claimTaskbar() {
        SetCurrentProcessExplicitAppUserModelID(L"cubk1.BLauncher.Shortcut");
    }

    void claimLaunches() {
        if (window != nullptr) {
            SetPropW((HWND) window, MAIN_MARK, (HANDLE) 1);
        }
    }

    void pollLaunches() {}

    bool openUrl(const std::string& url) {
        if (!webUrl(url)) {
            return false;
        }
        HINSTANCE result =
                ShellExecuteW((HWND) window, L"open", utf8_to_wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return (INT_PTR) result > 32;
    }

    void reveal(const std::filesystem::path& path) {
        ComApartment com;
        PIDLIST_ABSOLUTE item = ILCreateFromPathW(path.wstring().c_str());
        if (item != nullptr) {
            SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
            ILFree(item);
        } else {
            open(path.parent_path());
        }
    }

    bool setClipboardText(const std::string& text) {
        std::wstring wide = utf8_to_wide(text);
        size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
        HGLOBAL hGlobal = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (hGlobal == nullptr) {
            return false;
        }
        void* mem = GlobalLock(hGlobal);
        if (mem == nullptr) {
            GlobalFree(hGlobal);
            return false;
        }
        std::memcpy(mem, wide.c_str(), bytes);
        GlobalUnlock(hGlobal);
        if (!OpenClipboard((HWND) window)) {
            GlobalFree(hGlobal);
            return false;
        }
        EmptyClipboard();
        HANDLE result = SetClipboardData(CF_UNICODETEXT, hGlobal);
        CloseClipboard();
        if (result == nullptr) {
            GlobalFree(hGlobal);
            return false;
        }
        return true;
    }

    bool setClipboardImage(const Pixels& pixels) {
        if (pixels.width <= 0 || pixels.height <= 0 ||
            pixels.rgba.size() < (size_t) pixels.width * (size_t) pixels.height * 4) {
            return false;
        }
        int w = pixels.width;
        int h = pixels.height;
        size_t stride = (size_t) w * 4;
        size_t imageSize = stride * h;
        size_t total = sizeof(BITMAPV5HEADER) + imageSize;
        HGLOBAL hGlobal = GlobalAlloc(GMEM_MOVEABLE, total);
        if (hGlobal == nullptr) {
            return false;
        }
        auto* mem = (BYTE*) GlobalLock(hGlobal);
        if (mem == nullptr) {
            GlobalFree(hGlobal);
            return false;
        }
        auto* bih = (BITMAPV5HEADER*) mem;
        ZeroMemory(bih, sizeof(BITMAPV5HEADER));
        bih->bV5Size = sizeof(BITMAPV5HEADER);
        bih->bV5Width = w;
        bih->bV5Height = h;
        bih->bV5Planes = 1;
        bih->bV5BitCount = 32;
        bih->bV5Compression = BI_BITFIELDS;
        bih->bV5SizeImage = (DWORD) imageSize;
        bih->bV5RedMask = 0x00FF0000;
        bih->bV5GreenMask = 0x0000FF00;
        bih->bV5BlueMask = 0x000000FF;
        bih->bV5AlphaMask = 0xFF000000;
        bih->bV5CSType = LCS_WINDOWS_COLOR_SPACE;
        bih->bV5Intent = LCS_GM_IMAGES;
        BYTE* dst = mem + sizeof(BITMAPV5HEADER);
        for (int y = 0; y < h; y++) {
            const unsigned char* src = pixels.rgba.data() + (size_t) (h - 1 - y) * stride;
            BYTE* row = dst + (size_t) y * stride;
            for (int x = 0; x < w; x++) {
                row[0] = src[2];
                row[1] = src[1];
                row[2] = src[0];
                row[3] = src[3];
                src += 4;
                row += 4;
            }
        }
        GlobalUnlock(hGlobal);
        if (!OpenClipboard((HWND) window)) {
            GlobalFree(hGlobal);
            return false;
        }
        EmptyClipboard();
        HANDLE result = SetClipboardData(CF_DIBV5, hGlobal);
        CloseClipboard();
        if (result == nullptr) {
            GlobalFree(hGlobal);
            return false;
        }
        return true;
    }

    namespace {
        DWORD registryNumber(HKEY root, const std::wstring& key, const wchar_t* name) {
            DWORD value = 0;
            DWORD size = sizeof(value);
            if (RegGetValueW(root, key.c_str(), name, RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS) {
                return 0;
            }
            return value;
        }

        std::wstring mountOf(const std::filesystem::path& path) {
            wchar_t mount[MAX_PATH] = {};
            if (path.empty() || !GetVolumePathNameW(path.c_str(), mount, MAX_PATH)) {
                return {};
            }
            return mount;
        }

        struct Bin {
            bool nuke = false;
            unsigned long long capacity = 0;
        };

        Bin binOf(const std::wstring& mount) {
            Bin bin;
            wchar_t volume[MAX_PATH] = {};
            if (mount.empty() || !GetVolumeNameForVolumeMountPointW(mount.c_str(), volume, MAX_PATH)) {
                return bin;
            }
            std::wstring name = volume;
            size_t open = name.find(L'{');
            size_t close = open == std::wstring::npos ? std::wstring::npos : name.find(L'}', open);
            if (close == std::wstring::npos) {
                return bin;
            }
            std::wstring key = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\BitBucket\\Volume\\" +
                    name.substr(open, close - open + 1);
            bin.nuke = registryNumber(HKEY_CURRENT_USER, key, L"NukeOnDelete") != 0;
            bin.capacity =
                    (unsigned long long) registryNumber(HKEY_CURRENT_USER, key, L"MaxCapacity") * 1024ULL * 1024ULL;
            return bin;
        }

        unsigned long long sizeOf(const std::filesystem::path& path, unsigned long long stop) {
            std::error_code error;
            if (!std::filesystem::is_directory(std::filesystem::symlink_status(path, error))) {
                unsigned long long size = std::filesystem::file_size(path, error);
                return error ? 0 : size;
            }
            unsigned long long total = 0;
            std::filesystem::recursive_directory_iterator it(
                    path, std::filesystem::directory_options::skip_permission_denied, error);
            std::filesystem::recursive_directory_iterator end;
            for (; !error && it != end && total <= stop; it.increment(error)) {
                std::error_code entry;
                if (!it->is_symlink(entry) && it->is_regular_file(entry)) {
                    unsigned long long size = it->file_size(entry);
                    if (!entry) {
                        total += size;
                    }
                }
            }
            return total;
        }

        std::string refusal(const std::filesystem::path& path, bool& tooLarge) {
            const std::wstring policy = L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer";
            if (registryNumber(HKEY_CURRENT_USER, policy, L"NoRecycleFiles") != 0 ||
                registryNumber(HKEY_LOCAL_MACHINE, policy, L"NoRecycleFiles") != 0) {
                return std::string(I18n::tr("system.platform.recycle.policy_disabled"));
            }
            std::wstring mount = mountOf(path);
            UINT type = mount.empty() ? DRIVE_UNKNOWN : GetDriveTypeW(mount.c_str());
            if (type == DRIVE_REMOTE) {
                return std::string(I18n::tr("system.platform.recycle.network_drive"));
            }
            if (type == DRIVE_REMOVABLE) {
                return std::string(I18n::tr("system.platform.recycle.removable_drive"));
            }
            Bin bin = binOf(mount);
            if (bin.nuke) {
                return std::string(I18n::tr("system.platform.recycle.nuke_on_delete"));
            }
            if (bin.capacity > 0 && sizeOf(path, bin.capacity) > bin.capacity) {
                tooLarge = true;
                return std::string(I18n::tr("system.platform.recycle.too_large"));
            }
            return {};
        }

        std::string failure(int code) {
            switch (code) {
                case ERROR_FILE_NOT_FOUND:
                case ERROR_PATH_NOT_FOUND: return std::string(I18n::tr("system.platform.recycle.not_found"));
                case ERROR_ACCESS_DENIED:
                case 0x78: return std::string(I18n::tr("system.platform.recycle.access_denied"));
                case ERROR_SHARING_VIOLATION:
                case ERROR_LOCK_VIOLATION: return std::string(I18n::tr("system.platform.recycle.in_use"));
                case ERROR_CANCELLED:
                case 0x75: return std::string(I18n::tr("system.platform.recycle.cancelled"));
                case 0x79: return std::string(I18n::tr("system.platform.recycle.path_too_deep"));
                case 0x7C: return std::string(I18n::tr("system.platform.recycle.invalid_path"));
                case 0x81: return std::string(I18n::tr("system.platform.recycle.name_too_long"));
                default: break;
            }
            char hex[16];
            std::snprintf(hex, sizeof(hex), "%X", (unsigned) code);
            return I18n::trf("system.platform.recycle.system_error", hex);
        }

        int shellDelete(const std::filesystem::path& path, FILEOP_FLAGS flags) {
            std::wstring from = path.wstring();
            from.push_back(L'\0');
            SHFILEOPSTRUCTW operation = {};
            operation.hwnd = (HWND) window;
            operation.wFunc = FO_DELETE;
            operation.pFrom = from.c_str();
            operation.fFlags = flags;
            int code = SHFileOperationW(&operation);
            return code == 0 && operation.fAnyOperationsAborted ? ERROR_CANCELLED : code;
        }
    }

    bool recycle(const std::filesystem::path& path) {
        return shellDelete(path, FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI) == 0;
    }

    RecycleResult recycleDetailed(const std::filesystem::path& path) {
        RecycleResult result;
        std::error_code error;
        if (path.empty() || !std::filesystem::exists(std::filesystem::symlink_status(path, error))) {
            result.reason = I18n::tr("system.platform.recycle.not_found");
            return result;
        }
        result.reason = refusal(path, result.tooLarge);
        if (!result.reason.empty()) {
            result.refused = true;
            return result;
        }
        int code = shellDelete(path,
                               FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI | FOF_WANTNUKEWARNING);
        if (code != 0) {
            result.reason = failure(code);
            return result;
        }
        result.ok = true;
        return result;
    }

    RecycleResult recycleAll(const std::vector<std::filesystem::path>& paths) {
        RecycleResult result;
        std::wstring from;
        for (const std::filesystem::path& path : paths) {
            std::error_code error;
            if (!std::filesystem::exists(std::filesystem::symlink_status(path, error))) {
                continue;
            }
            result.reason = refusal(path, result.tooLarge);
            if (!result.reason.empty()) {
                result.refused = true;
                return result;
            }
            from += path.wstring();
            from.push_back(L'\0');
        }
        if (from.empty()) {
            result.ok = true;
            return result;
        }
        SHFILEOPSTRUCTW operation = {};
        operation.hwnd = (HWND) window;
        operation.wFunc = FO_DELETE;
        operation.pFrom = from.c_str();
        operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI | FOF_WANTNUKEWARNING;
        int code = SHFileOperationW(&operation);
        if (code == 0 && operation.fAnyOperationsAborted) {
            code = ERROR_CANCELLED;
        }
        if (code != 0) {
            result.reason = failure(code);
            return result;
        }
        result.ok = true;
        return result;
    }

    RecycleSpace recycleSpace(const std::filesystem::path& path) {
        RecycleSpace space;
        std::wstring mount = mountOf(path);
        if (mount.empty()) {
            return space;
        }
        SHQUERYRBINFO info = {};
        info.cbSize = sizeof(info);
        if (SUCCEEDED(SHQueryRecycleBinW(mount.c_str(), &info)) && info.i64Size >= 0) {
            space.known = true;
            space.usedBytes = (unsigned long long) info.i64Size;
            space.limitBytes = binOf(mount).capacity;
        }
        return space;
    }

    std::optional<std::filesystem::path> pickFolder(const std::filesystem::path& initial, const wchar_t* title) {
        std::wstring defaultTitle;
        if (title == nullptr || *title == L'\0') {
            defaultTitle = I18n::trw("system.platform.dialog.pick_game_dir");
            title = defaultTitle.c_str();
        }
        ComApartment com;
        std::optional<std::filesystem::path> picked;
        IFileOpenDialog* dialog = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
            DWORD options = 0;
            dialog->GetOptions(&options);
            dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
            dialog->SetTitle(title);
            std::error_code error;
            if (!initial.empty() && std::filesystem::exists(initial, error)) {
                setDialogFolder(dialog, initial);
            }
            picked = showFile(dialog, activeOwner());
            dialog->Release();
        }
        return picked;
    }

    namespace {
        std::optional<std::filesystem::path> pickFile(const std::filesystem::path& initial, const wchar_t* title,
                                                      const COMDLG_FILTERSPEC* filters, UINT filterCount) {
            ComApartment com;
            std::optional<std::filesystem::path> picked;
            IFileOpenDialog* dialog = nullptr;
            if (SUCCEEDED(
                        CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
                DWORD options = 0;
                dialog->GetOptions(&options);
                dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
                dialog->SetTitle(title);
                dialog->SetFileTypes(filterCount, filters);
                std::error_code error;
                std::filesystem::path folder =
                        std::filesystem::is_directory(initial, error) ? initial : initial.parent_path();
                if (!folder.empty() && std::filesystem::is_directory(folder, error)) {
                    setDialogFolder(dialog, folder);
                }
                picked = showFile(dialog, activeOwner());
                dialog->Release();
            }
            return picked;
        }
    }

    std::optional<std::filesystem::path> pickJava(const std::filesystem::path& initial) {
        std::wstring title = I18n::trw("system.platform.dialog.pick_java");
        std::wstring exeLabel = I18n::trw("system.platform.filter.executables");
        const COMDLG_FILTERSPEC filters[] = {{L"Java (java.exe, javaw.exe)", L"java.exe;javaw.exe"},
                                             {exeLabel.c_str(), L"*.exe"}};
        return pickFile(initial, title.c_str(), filters, 2);
    }

    std::vector<std::filesystem::path> pickFiles(const std::filesystem::path& initial, const wchar_t* title,
                                                 const wchar_t* typeName, const wchar_t* pattern) {
        ComApartment com;
        std::vector<std::filesystem::path> picked;
        IFileOpenDialog* dialog = nullptr;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
            DWORD options = 0;
            dialog->GetOptions(&options);
            dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_ALLOWMULTISELECT);
            dialog->SetTitle(title);
            std::wstring allFiles = I18n::trw("system.platform.filter.all_files");
            const COMDLG_FILTERSPEC filters[] = {{typeName, pattern}, {allFiles.c_str(), L"*.*"}};
            dialog->SetFileTypes(2, filters);
            std::error_code error;
            if (!initial.empty() && std::filesystem::is_directory(initial, error)) {
                setDialogFolder(dialog, initial);
            }
            IShellItemArray* items = nullptr;
            if (SUCCEEDED(dialog->Show(activeOwner())) && SUCCEEDED(dialog->GetResults(&items))) {
                DWORD count = 0;
                items->GetCount(&count);
                for (DWORD i = 0; i < count; i++) {
                    IShellItem* item = nullptr;
                    if (SUCCEEDED(items->GetItemAt(i, &item))) {
                        if (auto path = shellPath(item)) {
                            picked.push_back(std::move(*path));
                        }
                        item->Release();
                    }
                }
                items->Release();
            }
            dialog->Release();
        }
        return picked;
    }

    namespace {
        std::optional<std::filesystem::path> saveDialog(const std::filesystem::path& suggested, const wchar_t* title,
                                                        void* owner, const COMDLG_FILTERSPEC* filters, UINT filterCount,
                                                        const wchar_t* extension) {
            ComApartment com;
            std::optional<std::filesystem::path> picked;
            IFileSaveDialog* dialog = nullptr;
            if (SUCCEEDED(
                        CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
                DWORD options = 0;
                dialog->GetOptions(&options);
                dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT | FOS_NODEREFERENCELINKS);
                dialog->SetTitle(title);
                dialog->SetFileTypes(filterCount, filters);
                dialog->SetDefaultExtension(extension);
                dialog->SetFileName(suggested.filename().wstring().c_str());
                std::error_code error;
                std::filesystem::path folder = suggested.parent_path();
                if (!folder.empty() && std::filesystem::is_directory(folder, error)) {
                    setDialogFolder(dialog, folder);
                }
                picked = showFile(dialog, activeOwner(owner));
                dialog->Release();
            }
            return picked;
        }
    }

    std::optional<std::filesystem::path> pickSaveFile(const std::filesystem::path& suggested, const wchar_t* title,
                                                      void* owner) {
        std::wstring logLabel = I18n::trw("system.platform.filter.log_files");
        std::wstring txtLabel = I18n::trw("system.platform.filter.text_files");
        const COMDLG_FILTERSPEC filters[] = {{logLabel.c_str(), L"*.log"}, {txtLabel.c_str(), L"*.txt"}};
        return saveDialog(suggested, title, owner, filters, 2, L"log");
    }

    std::optional<std::filesystem::path> pickSaveAs(const std::filesystem::path& suggested) {
        std::wstring title = I18n::trw("system.platform.dialog.save_as");
        std::wstring allFiles = I18n::trw("system.platform.filter.all_files");
        std::wstring extension = suggested.extension().wstring();
        if (!extension.empty()) {
            extension.erase(0, 1);
        }
        if (extension.empty()) {
            const COMDLG_FILTERSPEC filters[] = {{allFiles.c_str(), L"*.*"}};
            return saveDialog(suggested, title.c_str(), nullptr, filters, 1, L"");
        }
        std::wstring upper = extension;
        std::transform(upper.begin(), upper.end(), upper.begin(), [](wchar_t c) { return (wchar_t) towupper(c); });
        std::wstring name =
                I18n::trwf("system.platform.filter.extension_file", wide_to_utf8(upper), wide_to_utf8(extension));
        std::wstring pattern = L"*." + extension;
        const COMDLG_FILTERSPEC filters[] = {{name.c_str(), pattern.c_str()}, {allFiles.c_str(), L"*.*"}};
        return saveDialog(suggested, title.c_str(), nullptr, filters, 2, extension.c_str());
    }

    std::optional<std::filesystem::path> pickShortcut(const std::filesystem::path& suggested) {
        std::wstring title = I18n::trw("system.platform.dialog.save_shortcut");
        std::wstring shortcutLabel = I18n::trw("system.platform.filter.shortcut_lnk");
        const COMDLG_FILTERSPEC filters[] = {{shortcutLabel.c_str(), L"*.lnk"}};
        return saveDialog(suggested, title.c_str(), nullptr, filters, 1, L"lnk");
    }

    std::optional<std::filesystem::path> pickIcon(const std::filesystem::path& initial) {
        std::wstring title = I18n::trw("system.platform.dialog.pick_icon");
        std::wstring iconLabel = I18n::trw("system.platform.filter.icon_or_image");
        std::wstring allFiles = I18n::trw("system.platform.filter.all_files");
        const COMDLG_FILTERSPEC filters[] = {{iconLabel.c_str(), L"*.ico;*.png;*.jpg;*.jpeg;*.bmp;*.gif"},
                                             {allFiles.c_str(), L"*.*"}};
        return pickFile(initial, title.c_str(), filters, 2);
    }

    std::optional<std::filesystem::path> pickSavePack(const std::filesystem::path& suggested) {
        std::wstring title = I18n::trw("system.platform.dialog.export_modpack");
        std::wstring packLabel = I18n::trw("system.platform.filter.mrpack");
        const COMDLG_FILTERSPEC filters[] = {{packLabel.c_str(), L"*.mrpack"}};
        return saveDialog(suggested, title.c_str(), nullptr, filters, 1, L"mrpack");
    }

    std::optional<std::filesystem::path> pickImage(const std::filesystem::path& initial) {
        std::wstring title = I18n::trw("system.platform.dialog.pick_background");
        std::wstring imgLabel = I18n::trw("system.platform.filter.images");
        std::wstring allFiles = I18n::trw("system.platform.filter.all_files");
        const COMDLG_FILTERSPEC filters[] = {{imgLabel.c_str(), L"*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp"},
                                             {allFiles.c_str(), L"*.*"}};
        return pickFile(initial, title.c_str(), filters, 2);
    }

    std::optional<std::filesystem::path> pickLogo(const std::filesystem::path& initial) {
        std::wstring title = I18n::trw("system.platform.dialog.pick_logo");
        std::wstring imgLabel = I18n::trw("system.platform.filter.images");
        std::wstring allFiles = I18n::trw("system.platform.filter.all_files");
        const COMDLG_FILTERSPEC filters[] = {{imgLabel.c_str(), L"*.png;*.svg;*.ico;*.jpg;*.jpeg;*.bmp;*.gif;*.webp"},
                                             {allFiles.c_str(), L"*.*"}};
        return pickFile(initial, title.c_str(), filters, 2);
    }

    std::optional<std::filesystem::path> pickSound(const std::filesystem::path& initial) {
        std::wstring title = I18n::trw("system.platform.dialog.pick_sound");
        std::wstring wavLabel = I18n::trw("system.platform.filter.wav_files");
        std::wstring allFiles = I18n::trw("system.platform.filter.all_files");
        const COMDLG_FILTERSPEC filters[] = {{wavLabel.c_str(), L"*.wav"}, {allFiles.c_str(), L"*.*"}};
        return pickFile(initial, title.c_str(), filters, 2);
    }

    std::optional<std::string> loadValue(const std::string& name) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, STORE_KEY, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
            return std::nullopt;
        }
        std::wstring valueName = utf8_to_wide(name);
        DWORD type = 0;
        DWORD size = 0;
        std::optional<std::string> out;
        if (RegQueryValueExW(key, valueName.c_str(), nullptr, &type, nullptr, &size) == ERROR_SUCCESS) {
            std::string bytes(size, '\0');
            if (RegQueryValueExW(key, valueName.c_str(), nullptr, &type, (BYTE*) bytes.data(), &size) ==
                ERROR_SUCCESS) {
                bytes.resize(size);
                if (type == REG_SZ || type == REG_EXPAND_SZ) {
                    std::wstring text((const wchar_t*) bytes.data(), bytes.size() / sizeof(wchar_t));
                    while (!text.empty() && text.back() == L'\0') {
                        text.pop_back();
                    }
                    out = wide_to_utf8(text);
                } else {
                    out = std::move(bytes);
                }
            }
        }
        RegCloseKey(key);
        return out;
    }

    bool storeValue(const std::string& name, const std::string& data, bool text) {
        HKEY key = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, STORE_KEY, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) !=
            ERROR_SUCCESS) {
            return false;
        }
        std::wstring valueName = utf8_to_wide(name);
        LSTATUS status;
        if (text) {
            std::wstring value = utf8_to_wide(data);
            status = RegSetValueExW(key, valueName.c_str(), 0, REG_SZ, (const BYTE*) value.c_str(),
                                    (DWORD) ((value.size() + 1) * sizeof(wchar_t)));
        } else {
            status = RegSetValueExW(key, valueName.c_str(), 0, REG_BINARY, (const BYTE*) data.data(),
                                    (DWORD) data.size());
        }
        RegCloseKey(key);
        return status == ERROR_SUCCESS;
    }

    std::string display(const std::filesystem::path& path) {
        std::string text = b_launcher_base::path_to_utf8(path);
        std::replace(text.begin(), text.end(), '/', '\\');
        return text;
    }

    std::string systemLocale() {
        ULONG count = 0;
        ULONG length = 0;
        if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &length) && length > 1) {
            std::wstring list(length, L'\0');
            if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, list.data(), &length) && count > 0) {
                std::wstring first(list.c_str());
                if (!first.empty()) {
                    return wide_to_utf8(first);
                }
            }
        }
        wchar_t locale[LOCALE_NAME_MAX_LENGTH] = {};
        if (GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH) > 0 && locale[0] != L'\0') {
            return wide_to_utf8(locale);
        }
        return {};
    }

    Memory memory() {
        MEMORYSTATUSEX status = {};
        status.dwLength = sizeof(status);
        Memory out;
        if (!GlobalMemoryStatusEx(&status)) {
            out.totalMb = 8192;
            out.availableMb = 4096;
            return out;
        }
        out.totalMb = (uint32_t) (status.ullTotalPhys / (1024ull * 1024ull));
        out.availableMb = (uint32_t) (status.ullAvailPhys / (1024ull * 1024ull));
        return out;
    }

    std::string runCommand(const std::string& command, const Environment& environment,
                           const std::filesystem::path& directory, const std::function<bool()>& cancelled) {
        if (cancelled && cancelled()) return std::string(I18n::tr("common.cancelled"));
        HANDLE job = CreateJobObjectW(nullptr, nullptr);
        if (job == nullptr) {
            return I18n::trf("system.platform.command.create_job_failed", GetLastError());
        }
        std::string error;
        HANDLE process = spawn(command, environment, directory, error, job);
        if (process == nullptr) {
            CloseHandle(job);
            return error;
        }
        for (;;) {
            DWORD waited = WaitForSingleObject(process, 100);
            if (waited == WAIT_OBJECT_0) break;
            if (waited == WAIT_FAILED) {
                error = I18n::trf("system.platform.command.wait_failed", GetLastError());
                TerminateJobObject(job, 1);
                break;
            }
            if (cancelled && cancelled()) {
                if (TerminateJobObject(job, 1)) {
                    WaitForSingleObject(process, 5000);
                    error = I18n::tr("common.cancelled");
                } else {
                    error = I18n::trf("system.platform.command.cancel_failed", GetLastError());
                }
                break;
            }
        }
        DWORD code = 0;
        if (error.empty() && !GetExitCodeProcess(process, &code)) {
            error = I18n::trf("system.platform.command.read_exit_failed", GetLastError());
        } else if (error.empty() && code != 0) {
            error = I18n::trf("system.platform.command.exit_failed", code);
        }
        CloseHandle(process);
        CloseHandle(job);
        return error;
    }

    std::string startCommand(const std::string& command, const Environment& environment,
                             const std::filesystem::path& directory) {
        std::string error;
        HANDLE process = spawn(command, environment, directory, error);
        if (process != nullptr) {
            CloseHandle(process);
        }
        return error;
    }

    bool setPriority(int pid, int level) {
        static const DWORD CLASSES[] = {IDLE_PRIORITY_CLASS, BELOW_NORMAL_PRIORITY_CLASS, NORMAL_PRIORITY_CLASS,
                                        ABOVE_NORMAL_PRIORITY_CLASS, HIGH_PRIORITY_CLASS};
        if (pid <= 0 || level < 0 || level > 4) {
            return false;
        }
        HANDLE process = OpenProcess(PROCESS_SET_INFORMATION, FALSE, (DWORD) pid);
        if (process == nullptr) {
            return false;
        }
        bool done = SetPriorityClass(process, CLASSES[level]) != 0;
        CloseHandle(process);
        return done;
    }

    void minimizeWindow() {
        if (window != nullptr) {
            bool tool = (GetWindowLongPtrW((HWND) window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0;
            ShowWindow((HWND) window, tool ? SW_HIDE : SW_MINIMIZE);
        }
    }

    void hideWindow() {
        if (window != nullptr) {
            ShowWindow((HWND) window, SW_HIDE);
        }
    }

    void showWindow() {
        if (window == nullptr) {
            return;
        }
        HWND hwnd = (HWND) window;
        ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(hwnd);
    }

    void raiseWindow() {
        if (window == nullptr) {
            return;
        }
        HWND hwnd = (HWND) window;
        ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOW);
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        HWND foreground = GetForegroundWindow();
        DWORD other = foreground != nullptr ? GetWindowThreadProcessId(foreground, nullptr) : 0;
        DWORD self = GetCurrentThreadId();
        bool attached = other != 0 && other != self && AttachThreadInput(other, self, TRUE);
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
        SetActiveWindow(hwnd);
        if (attached) {
            AttachThreadInput(other, self, FALSE);
        }
        FLASHWINFO flash{sizeof(FLASHWINFO), hwnd, FLASHW_TRAY | FLASHW_TIMERNOFG, 0, 0};
        FlashWindowEx(&flash);
    }

    void closeWindow() {
        if (window != nullptr) {
            PostMessageW((HWND) window, WM_CLOSE, 0, 0);
        }
    }

    namespace {
        constexpr UINT WM_APP_WAKE = WM_APP + 0x73;
        std::atomic<bool> mainLoopWakePending{false};
    }

    void wakeMainLoop() {
        HWND hwnd = (HWND) window;
        if (hwnd != nullptr && !mainLoopWakePending.exchange(true, std::memory_order_acq_rel)) {
            PostMessageW(hwnd, WM_APP_WAKE, 0, 0);
        }
    }

    void clearMainLoopWake() {
        mainLoopWakePending.store(false, std::memory_order_release);
    }
}
