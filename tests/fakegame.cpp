// Stand-in for the game: imports dinput8.dll and reports whether the avatar files existed before main ran.
#include <windows.h>
#include <cstdio>
extern "C" HRESULT WINAPI DirectInput8Create(HINSTANCE, DWORD, const IID*, void**, void*);
static bool have(const wchar_t* p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }
int main() {
    bool a = have(L"data\\pl\\pl0000.dtt"), b = have(L"data\\pl\\pl0000.dat"); void* d = nullptr;
    static const IID iid = {0xBF798031, 0x483A, 0x4DA2, {0xAA, 0x99, 0x5D, 0x64, 0xED, 0x36, 0x97, 0x00}};
    HRESULT h = DirectInput8Create(GetModuleHandleW(nullptr), 0x0800, &iid, &d, nullptr);
    printf("files before main: dtt=%d dat=%d; DirectInput8Create=%08lx object=%d\n", a, b, h, d != nullptr); return 0;
}
