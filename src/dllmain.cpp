// dinput8.dll proxy. The avatar is prepared after Windows has finished loading the game but before
// the game's own code runs, so its files are in place before the first asset is opened.
#include "install.h"
#include <windows.h>
#include <commctrl.h>
#include <wincodec.h>
#include <atomic>
#include <mutex>
static HMODULE g_real; static std::once_flag g_once, g_load; static const wchar_t* TITLE = L"VRoid Avatar for NieR:Automata";
static std::wstring wide(const std::string& s) { int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0); std::wstring w(size_t(n), 0); MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), w.data(), n); return w; }
static fs::path exeDir() { std::wstring b(32768, 0); b.resize(GetModuleFileNameW(nullptr, b.data(), DWORD(b.size()))); return fs::path(b).parent_path(); }

static Image decodeWic(const uint8_t* p, size_t n) {
    struct Rel { IUnknown* u = nullptr; ~Rel() { if (u) u->Release(); } }; auto ck = [](HRESULT h) { if (FAILED(h)) fail("A texture in the avatar could not be decoded"); };
    IWICImagingFactory* f; ck(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, (void**)&f)); Rel r0{f}; IWICStream* s; ck(f->CreateStream(&s)); Rel r1{s}; ck(s->InitializeFromMemory(const_cast<BYTE*>(p), DWORD(n)));
    IWICBitmapDecoder* d; ck(f->CreateDecoderFromStream(s, nullptr, WICDecodeMetadataCacheOnDemand, &d)); Rel r2{d}; IWICBitmapFrameDecode* fr; ck(d->GetFrame(0, &fr)); Rel r3{fr}; IWICFormatConverter* c; ck(f->CreateFormatConverter(&c)); Rel r4{c};
    ck(c->Initialize(fr, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)); UINT w, h; ck(c->GetSize(&w, &h)); if (!w || !h || w > 16384 || h > 16384) fail("A texture in the avatar is too large");
    Image im; im.w = int(w); im.h = int(h); im.rgba.resize(size_t(w) * h * 4); ck(c->CopyPixels(nullptr, w * 4, UINT(im.rgba.size()), im.rgba.data())); return im;
}

// ---- windows ----
struct Ui { HWND win = nullptr, text = nullptr, bar = nullptr, list = nullptr; int picked = -1; bool closed = false; };
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* u = reinterpret_cast<Ui*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (u && u->list && ((m == WM_COMMAND && (LOWORD(w) == IDOK || HIWORD(w) == LBN_DBLCLK)))) { u->picked = int(SendMessageW(u->list, LB_GETCURSEL, 0, 0)); u->closed = true; return 0; }
    if (m == WM_CLOSE) { if (u && u->list) { u->picked = int(SendMessageW(u->list, LB_GETCURSEL, 0, 0)); u->closed = true; } return 0; }
    return DefWindowProcW(h, m, w, l);
}
static HWND child(HWND p, const wchar_t* cls, const wchar_t* t, DWORD st, int x, int y, int w, int h, int id, HINSTANCE i) { HWND c = CreateWindowExW(0, cls, t, WS_CHILD | WS_VISIBLE | st, x, y, w, h, p, (HMENU)(INT_PTR)id, i, nullptr); SendMessageW(c, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), 1); return c; }
static void openWindow(Ui& u, int w, int h) {
    HINSTANCE i = GetModuleHandleW(nullptr); WNDCLASSW c{}; c.lpfnWndProc = proc; c.hInstance = i; c.lpszClassName = L"VRoidNier"; c.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1); c.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW); RegisterClassW(&c);
    RECT r{0, 0, w, h}; AdjustWindowRect(&r, WS_CAPTION | WS_SYSMENU, FALSE); int W = r.right - r.left, H = r.bottom - r.top;
    u.win = CreateWindowExW(WS_EX_TOPMOST, L"VRoidNier", TITLE, WS_CAPTION | WS_SYSMENU, (GetSystemMetrics(SM_CXSCREEN) - W) / 2, (GetSystemMetrics(SM_CYSCREEN) - H) / 2, W, H, nullptr, nullptr, i, nullptr); SetWindowLongPtrW(u.win, GWLP_USERDATA, (LONG_PTR)&u);
}
static void pump(HWND w) { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) if (!w || !IsDialogMessageW(w, &m)) { TranslateMessage(&m); DispatchMessageW(&m); } }
static int choose(const std::vector<fs::path>& v, const std::string& last) {
    Ui u; openWindow(u, 380, 300); HINSTANCE i = GetModuleHandleW(nullptr); child(u.win, L"STATIC", L"Who do you want to play as?", 0, 14, 12, 350, 18, 0, i); u.list = child(u.win, L"LISTBOX", L"", WS_BORDER | WS_VSCROLL | WS_TABSTOP | LBS_NOTIFY, 14, 34, 352, 220, 100, i);
    int sel = last == "2B" ? int(v.size()) : 0; for (size_t k = 0; k < v.size(); k++) { SendMessageW(u.list, LB_ADDSTRING, 0, (LPARAM)v[k].stem().c_str()); if (utf8(v[k].filename()) == last) sel = int(k); } SendMessageW(u.list, LB_ADDSTRING, 0, (LPARAM)L"2B (original)"); SendMessageW(u.list, LB_SETCURSEL, sel, 0);
    child(u.win, L"BUTTON", L"Play", BS_DEFPUSHBUTTON | WS_TABSTOP, 276, 262, 90, 26, IDOK, i); ShowWindow(u.win, SW_SHOW); SetForegroundWindow(u.win); SetFocus(u.list);
    while (!u.closed) { pump(u.win); if (!u.closed) MsgWaitForMultipleObjects(0, nullptr, FALSE, INFINITE, QS_ALLINPUT); } DestroyWindow(u.win); pump(nullptr); return u.picked;
}

struct Job { Installer in; fs::path vrm; std::string error, warning; std::atomic<int> pct{0}; std::atomic<const char*> msg{"Starting..."}; };
static DWORD WINAPI work(void* p) {
    auto& j = *static_cast<Job*>(p); CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    try { j.warning = j.in.apply(j.vrm); } catch (const std::bad_alloc&) { j.error = "Not enough memory."; } catch (const std::exception& e) { j.error = e.what(); }
    if (!j.error.empty()) { logf("ERROR: %s", j.error.c_str()); try { j.in.restore(); } catch (const std::exception& e) { logf("restore: %s", e.what()); } }
    CoUninitialize(); return 0;
}
static void prepare() {
    fs::path game = exeDir(); std::error_code ec; bool cpk = false; for (auto& e : fs::directory_iterator(game / "data", ec)) cpk |= lower(utf8(e.path().extension())) == ".cpk"; if (!cpk) return;      // not the game
    auto message = [](const std::string& s, UINT icon) { MessageBoxW(nullptr, wide(s).c_str(), TITLE, MB_OK | MB_TOPMOST | MB_SETFOREGROUND | icon); };
    try {
        Job j; j.in.game = game; j.in.modDir = game / "VRoid"; j.in.decode = decodeWic; fs::create_directories(j.in.modDir); auto v = j.in.avatars(); if (v.empty()) { j.in.restore(); return; }
        size_t k = 0; if (v.size() > 1) { int c = choose(v, j.in.lastChoice()); k = c < 0 ? 0 : size_t(c); j.in.setChoice(k < v.size() ? utf8(v[k].filename()) : "2B"); if (k >= v.size()) { j.in.restore(); return; } }
        j.vrm = v[k]; if (j.in.upToDate(j.vrm)) return; setLogFile(j.in.modDir / "log.txt"); j.in.progress = [&](int p, const char* s) { j.pct = p; j.msg = s; };
        INITCOMMONCONTROLSEX ic{sizeof ic, ICC_PROGRESS_CLASS}; InitCommonControlsEx(&ic); Ui u; openWindow(u, 380, 96); HINSTANCE i = GetModuleHandleW(nullptr);
        child(u.win, L"STATIC", (L"Preparing " + j.vrm.stem().wstring() + L" (only needed once per avatar)").c_str(), SS_ENDELLIPSIS | SS_NOPREFIX, 14, 12, 352, 18, 0, i); u.text = child(u.win, L"STATIC", L"", 0, 14, 34, 352, 18, 0, i); u.bar = child(u.win, PROGRESS_CLASSW, L"", 0, 14, 60, 352, 20, 0, i); ShowWindow(u.win, SW_SHOW); SetForegroundWindow(u.win);
        HANDLE t = CreateThread(nullptr, 8 << 20, work, &j, 0, nullptr); if (!t) fail("Could not start the converter"); const char* shown = nullptr;
        while (MsgWaitForMultipleObjects(1, &t, FALSE, 60, QS_ALLINPUT) != WAIT_OBJECT_0) { pump(nullptr); const char* m = j.msg; if (m != shown) { SetWindowTextW(u.text, wide(m).c_str()); shown = m; } SendMessageW(u.bar, PBM_SETPOS, WPARAM(int(j.pct)), 0); }
        CloseHandle(t); DestroyWindow(u.win); pump(nullptr);
        if (!j.error.empty()) message("Your avatar could not be used, so the game will start with the original 2B.\n\n" + j.error + "\n\nDetails were saved to VRoid\\log.txt in the game folder.", MB_ICONWARNING); else if (!j.warning.empty()) message(j.warning, MB_ICONINFORMATION);
    } catch (const std::exception& e) { message(std::string("The VRoid mod could not run:\n\n") + e.what(), MB_ICONWARNING); }
}
static void once() { std::call_once(g_once, prepare); }
static FARPROC real(const char* n) {
    std::call_once(g_load, [] { fs::path c = exeDir() / "dinput8_chain.dll"; if (fs::exists(c)) g_real = LoadLibraryW(c.c_str()); if (!g_real) { wchar_t d[MAX_PATH]; GetSystemDirectoryW(d, MAX_PATH); g_real = LoadLibraryW((std::wstring(d) + L"\\dinput8.dll").c_str()); } });
    return g_real ? GetProcAddress(g_real, n) : nullptr;
}
template <class R, class... A> static R call(const char* n, R bad, A... a) { auto f = reinterpret_cast<R(WINAPI*)(A...)>(reinterpret_cast<void*>(real(n))); return f ? f(a...) : bad; }
extern "C" {
HRESULT WINAPI P_DirectInput8Create(HINSTANCE a, DWORD b, REFIID c, void** d, IUnknown* e) { once(); return call<HRESULT, HINSTANCE, DWORD, const IID*, void**, IUnknown*>("DirectInput8Create", E_FAIL, a, b, &c, d, e); }
HRESULT WINAPI P_DllCanUnloadNow() { return S_FALSE; }
HRESULT WINAPI P_DllGetClassObject(REFCLSID a, REFIID b, void** c) { return call<HRESULT, const IID*, const IID*, void**>("DllGetClassObject", CLASS_E_CLASSNOTAVAILABLE, &a, &b, c); }
HRESULT WINAPI P_DllRegisterServer() { return call<HRESULT>("DllRegisterServer", E_FAIL); }
HRESULT WINAPI P_DllUnregisterServer() { return call<HRESULT>("DllUnregisterServer", E_FAIL); }
const void* WINAPI P_GetdfDIJoystick() { return call<const void*>("GetdfDIJoystick", nullptr); }
}
static void CALLBACK early(ULONG_PTR) { once(); if (fs::exists(exeDir() / "dinput8_chain.dll")) real("DirectInput8Create"); }
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID) { if (why == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(h); QueueUserAPC(early, GetCurrentThread(), 0); } return TRUE; }
