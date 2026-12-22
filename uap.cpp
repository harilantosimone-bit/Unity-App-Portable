#define UNICODE
#define _UNICODE
#include <windows.h>
#include <string>
#include <vector>

typedef int (WINAPI *UnityMainFunc)(HINSTANCE, HINSTANCE, LPWSTR, int);

static std::wstring FindDataFolder(const std::wstring& exeDir) {
    WIN32_FIND_DATAW ffd;
    std::wstring pattern = exeDir + L"\\*_Data";
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &ffd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                std::wstring folderName = ffd.cFileName;
                FindClose(hFind);
                return exeDir + L"\\" + folderName;
            }
        } while (FindNextFileW(hFind, &ffd));
        FindClose(hFind);
    }
    return L"";
}

static std::wstring GetExeDirectory() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);
    std::wstring fullPath(path);
    size_t pos = fullPath.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"." : fullPath.substr(0, pos);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nShowCmd) {
    (void)hPrevInstance;

    std::wstring exeDir = GetExeDirectory();
    std::wstring dllPath = exeDir + L"\\UnityPlayer.dll";

    HMODULE hUnity = LoadLibraryW(dllPath.c_str());
    if (!hUnity) {
        MessageBoxW(NULL, L"UnityPlayer.dll introuvable à côté de UAP.", L"UAP - Erreur", MB_ICONERROR);
        return 1;
    }

    UnityMainFunc UnityMain = (UnityMainFunc)GetProcAddress(hUnity, "UnityMain");
    if (!UnityMain) {
        FreeLibrary(hUnity);
        MessageBoxW(NULL, L"Symbole UnityMain introuvable dans UnityPlayer.dll.", L"UAP - Erreur", MB_ICONERROR);
        return 1;
    }

    std::wstring dataDir = FindDataFolder(exeDir);
    std::wstring cmdLine;

    if (!dataDir.empty()) {
        cmdLine += L"-dataPath \"" + dataDir + L"\" ";
    }
    if (lpCmdLine && lpCmdLine[0] != L'\0') {
        cmdLine += lpCmdLine;
    }

    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');

    int exitCode = UnityMain(hInstance, hPrevInstance, mutableCmd.data(), nShowCmd);
    FreeLibrary(hUnity);
    return exitCode;
}
