#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <string>
#include <vector>

typedef int (WINAPI *UnityMainFunc)(HINSTANCE, HINSTANCE, LPWSTR, int);

static std::wstring GetExeDirectory() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);
    std::wstring fullPath(path);
    size_t pos = fullPath.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? L"." : fullPath.substr(0, pos);
}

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

static std::wstring DescribeLoadError(DWORD err) {
    std::wstring msg = L"Echec LoadLibraryW sur UnityPlayer.dll\nCode erreur Windows : " + std::to_wstring(err);
    if (err == 193) {
        msg += L"\n(Architecture incompatible : x86 vs x64)";
    } else if (err == 126) {
        msg += L"\n(Une DLL dependante de UnityPlayer.dll est introuvable)";
    } else if (err == 127) {
        msg += L"\n(Une fonction systeme requise est absente de cette version de Windows)";
    }
    return msg;
}

struct SplashState {
    bool skip = false;
    BITMAPINFO bmi{};
    std::vector<BYTE> frameRgb;
    int width = 0;
    int height = 0;
    CRITICAL_SECTION cs{};
};

static LRESULT CALLBACK SplashWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SplashState* st = reinterpret_cast<SplashState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE || wParam == VK_SPACE || wParam == VK_RETURN) {
                if (st) st->skip = true;
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (st) st->skip = true;
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) {
                EnterCriticalSection(&st->cs);
                if (!st->frameRgb.empty() && st->width > 0 && st->height > 0) {
                    RECT rc;
                    GetClientRect(hwnd, &rc);
                    StretchDIBits(
                        hdc,
                        0, 0, rc.right - rc.left, rc.bottom - rc.top,
                        0, 0, st->width, st->height,
                        st->frameRgb.data(), &st->bmi, DIB_RGB_COLORS, SRCCOPY
                    );
                }
                LeaveCriticalSection(&st->cs);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

static void PlayHelloMotoSplash(HINSTANCE hInstance, const std::wstring& videoPath) {
    if (GetFileAttributesW(videoPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return;
    }

    HRESULT hrCo = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    HRESULT hrMf = MFStartup(MF_VERSION);
    if (FAILED(hrMf)) {
        if (SUCCEEDED(hrCo)) CoUninitialize();
        return;
    }

    SplashState state;
    InitializeCriticalSection(&state.cs);

    WNDCLASSW wc{};
    wc.lpfnWndProc = SplashWndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"UAP_HelloMotoSplash";
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    RegisterClassW(&wc);

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int w = (sw >= 1280) ? 1280 : sw;
    int h = (sh >= 720) ? 720 : sh;

    HWND hwnd = CreateWindowExW(
        WS_EX_TOPMOST,
        wc.lpszClassName,
        L"Hello Moto",
        WS_POPUP | WS_VISIBLE,
        (sw - w) / 2, (sh - h) / 2, w, h,
        NULL, NULL, hInstance, &state
    );

    IMFAttributes* attrs = NULL;
    IMFSourceReader* reader = NULL;
    IMFMediaType* outType = NULL;

    if (SUCCEEDED(MFCreateAttributes(&attrs, 1))) {
        attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    }

    if (SUCCEEDED(MFCreateSourceReaderFromURL(videoPath.c_str(), attrs, &reader))) {
        MFCreateMediaType(&outType);
        outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        reader->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, outType);

        IMFMediaType* curType = NULL;
        UINT32 fw = 0, fh = 0;
        if (SUCCEEDED(reader->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &curType))) {
            MFGetAttributeSize(curType, MF_MT_FRAME_SIZE, &fw, &fh);
            curType->Release();
        }

        state.width = (int)fw;
        state.height = (int)fh;
        state.bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        state.bmi.bmiHeader.biWidth = state.width;
        state.bmi.bmiHeader.biHeight = -state.height;
        state.bmi.bmiHeader.biPlanes = 1;
        state.bmi.bmiHeader.biBitCount = 32;
        state.bmi.bmiHeader.biCompression = BI_RGB;

        MSG msg{};
        DWORD lastTick = GetTickCount();

        while (!state.skip) {
            while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) {
                    state.skip = true;
                    break;
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (state.skip) break;

            DWORD now = GetTickCount();
            if (now - lastTick < 30) {
                Sleep(5);
                continue;
            }
            lastTick = now;

            DWORD streamIndex = 0, flags = 0;
            LONGLONG ts = 0;
            IMFSample* sample = NULL;
            HRESULT hr = reader->ReadSample(
                (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM,
                0, &streamIndex, &flags, &ts, &sample
            );
            if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
                if (sample) sample->Release();
                break;
            }
            if (sample) {
                IMFMediaBuffer* buf = NULL;
                if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf))) {
                    BYTE* data = NULL;
                    DWORD maxLen = 0, curLen = 0;
                    if (SUCCEEDED(buf->Lock(&data, &maxLen, &curLen))) {
                        EnterCriticalSection(&state.cs);
                        state.frameRgb.assign(data, data + curLen);
                        LeaveCriticalSection(&state.cs);
                        buf->Unlock();
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    buf->Release();
                }
                sample->Release();
            }
        }
    }

    if (outType) outType->Release();
    if (reader) reader->Release();
    if (attrs) attrs->Release();

    if (hwnd) DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, hInstance);
    DeleteCriticalSection(&state.cs);

    MFShutdown();
    if (SUCCEEDED(hrCo)) CoUninitialize();
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPWSTR lpCmdLine, int nShowCmd) {
    (void)hPrevInstance;

    std::wstring exeDir = GetExeDirectory();
    std::wstring splashVideo = exeDir + L"\\hello moto_(720P_HD).mp4";

    PlayHelloMotoSplash(hInstance, splashVideo);

    std::wstring dllPath = exeDir + L"\\UnityPlayer.dll";
    HMODULE hUnity = LoadLibraryW(dllPath.c_str());
    if (!hUnity) {
        std::wstring msg = DescribeLoadError(GetLastError());
        MessageBoxW(NULL, msg.c_str(), L"UAP - Erreur", MB_ICONERROR);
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
