#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <sstream>
#include <iomanip>

#pragma comment(lib, "Comctl32.lib")
#pragma comment(lib, "Shell32.lib")

static const wchar_t* APP_TITLE = L"KeyLite";
static const UINT WM_TRAY = WM_APP + 10;
static const UINT ID_TRAY = 1;
static const UINT ID_SOURCE = 101, ID_TARGET = 102, ID_ADD = 103, ID_REMOVE = 104;
static const UINT ID_LIST = 105, ID_STARTUP = 106, ID_ENABLED = 107, ID_HIDE = 108;
static const UINT ID_EXIT = 109;

struct Shortcut { UINT vk = 0; UINT mods = 0; };
struct Mapping { Shortcut from, to; };

enum { KEYMOD_CTRL = 1, KEYMOD_ALT = 2, KEYMOD_SHIFT = 4, KEYMOD_WIN = 8 };

HINSTANCE g_instance;
HWND g_window, g_list, g_status, g_sourceLabel, g_targetLabel;
HHOOK g_hook = nullptr;
NOTIFYICONDATAW g_tray = {};
std::vector<Mapping> g_maps;
Shortcut g_source, g_target;
bool g_haveSource = false, g_haveTarget = false;
bool g_captureSource = false, g_captureTarget = false;
bool g_enabled = true, g_startup = false, g_inTray = false;
bool g_fired = false;
UINT g_firedVk = 0;
std::wstring g_iniPath;

std::wstring KeyName(UINT vk) {
    if (!vk) return L"(not set)";
    UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    LONG lp = (scan << 16);
    if (vk == VK_LEFT || vk == VK_UP || vk == VK_RIGHT || vk == VK_DOWN ||
        vk == VK_PRIOR || vk == VK_NEXT || vk == VK_END || vk == VK_HOME ||
        vk == VK_INSERT || vk == VK_DELETE || vk == VK_DIVIDE ||
        vk == VK_NUMLOCK || vk == VK_RCONTROL || vk == VK_RMENU)
        lp |= (1L << 24);
    wchar_t name[128] = {};
    if (GetKeyNameTextW(lp, name, 128) && name[0]) return name;
    std::wstringstream ss; ss << L"VK " << vk; return ss.str();
}
std::wstring ShortcutName(const Shortcut& s) {
    std::wstring out;
    if (s.mods & KEYMOD_CTRL) out += L"Ctrl + ";
    if (s.mods & KEYMOD_ALT) out += L"Alt + ";
    if (s.mods & KEYMOD_SHIFT) out += L"Shift + ";
    if (s.mods & KEYMOD_WIN) out += L"Win + ";
    out += KeyName(s.vk);
    return out;
}
UINT CurrentMods() {
    UINT m = 0;
    if (GetAsyncKeyState(VK_CONTROL) & 0x8000) m |= KEYMOD_CTRL;
    if (GetAsyncKeyState(VK_MENU) & 0x8000) m |= KEYMOD_ALT;
    if (GetAsyncKeyState(VK_SHIFT) & 0x8000) m |= KEYMOD_SHIFT;
    if ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) m |= KEYMOD_WIN;
    return m;
}
std::wstring ModKey(UINT bit, bool down) {
    (void)down;
    return L"";
}
WORD ModVk(UINT bit) {
    switch (bit) {
    case KEYMOD_CTRL: return VK_CONTROL;
    case KEYMOD_ALT: return VK_MENU;
    case KEYMOD_SHIFT: return VK_SHIFT;
    case KEYMOD_WIN: return VK_LWIN;
    }
    return 0;
}
void SendKey(WORD vk, bool up) {
    INPUT in = {}; in.type = INPUT_KEYBOARD; in.ki.wVk = vk;
    if (up) in.ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(1, &in, sizeof(INPUT));
}
void EmitShortcut(const Shortcut& dest, UINT sourceMods) {
    // Temporarily release held source modifiers so they do not contaminate the output shortcut.
    const UINT bits[] = { KEYMOD_CTRL, KEYMOD_ALT, KEYMOD_SHIFT, KEYMOD_WIN };
    for (UINT b : bits) if (sourceMods & b) SendKey(ModVk(b), true);
    for (UINT b : bits) if (dest.mods & b) SendKey(ModVk(b), false);
    SendKey((WORD)dest.vk, false);
    SendKey((WORD)dest.vk, true);
    for (int i = 3; i >= 0; --i) if (dest.mods & bits[i]) SendKey(ModVk(bits[i]), true);
    for (UINT b : bits) if (sourceMods & b) SendKey(ModVk(b), false);
}
bool IsModifier(UINT vk) {
    return vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
           vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
           vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
           vk == VK_LWIN || vk == VK_RWIN;
}
LRESULT CALLBACK KeyboardProc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION) {
        KBDLLHOOKSTRUCT* k = (KBDLLHOOKSTRUCT*)lp;
        if (k->flags & LLKHF_INJECTED) return CallNextHookEx(g_hook, code, wp, lp);
        bool down = (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN);
        bool up = (wp == WM_KEYUP || wp == WM_SYSKEYUP);

        if (g_captureSource || g_captureTarget) {
            if (down && !IsModifier(k->vkCode)) {
                Shortcut s; s.vk = k->vkCode; s.mods = CurrentMods();
                if (g_captureSource) { g_source = s; g_haveSource = true; g_captureSource = false; }
                else { g_target = s; g_haveTarget = true; g_captureTarget = false; }
                PostMessageW(g_window, WM_APP + 20, 0, 0);
                return 1;
            }
            return CallNextHookEx(g_hook, code, wp, lp);
        }

        if (g_fired && k->vkCode == g_firedVk) {
            if (up) { g_fired = false; g_firedVk = 0; }
            return 1; // Suppress key-repeat events and the matching key-up.
        }
        if (g_enabled && down && !IsModifier(k->vkCode)) {
            UINT mods = CurrentMods();
            for (const auto& m : g_maps) {
                if (m.from.vk == k->vkCode && m.from.mods == mods) {
                    g_fired = true;
                    g_firedVk = k->vkCode;
                    EmitShortcut(m.to, mods);
                    return 1;
                }
            }
        }
    }
    return CallNextHookEx(g_hook, code, wp, lp);
}
void RefreshList() {
    SendMessageW(g_list, LB_RESETCONTENT, 0, 0);
    for (const auto& m : g_maps) {
        std::wstring line = ShortcutName(m.from) + L"    \x2192    " + ShortcutName(m.to);
        SendMessageW(g_list, LB_ADDSTRING, 0, (LPARAM)line.c_str());
    }
}
void SetStatus(const std::wstring& s) { SetWindowTextW(g_status, s.c_str()); }
void SaveConfig() {
    WritePrivateProfileStringW(L"Settings", L"Enabled", g_enabled ? L"1" : L"0", g_iniPath.c_str());
    WritePrivateProfileStringW(L"Settings", L"Count", std::to_wstring(g_maps.size()).c_str(), g_iniPath.c_str());
    for (size_t i = 0; i < g_maps.size(); ++i) {
        std::wstring sec = L"Map" + std::to_wstring(i);
        WritePrivateProfileStringW(sec.c_str(), L"FromVK", std::to_wstring(g_maps[i].from.vk).c_str(), g_iniPath.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"FromMods", std::to_wstring(g_maps[i].from.mods).c_str(), g_iniPath.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"ToVK", std::to_wstring(g_maps[i].to.vk).c_str(), g_iniPath.c_str());
        WritePrivateProfileStringW(sec.c_str(), L"ToMods", std::to_wstring(g_maps[i].to.mods).c_str(), g_iniPath.c_str());
    }
}
UINT ReadNum(const wchar_t* section, const wchar_t* key, UINT def = 0) {
    return GetPrivateProfileIntW(section, key, def, g_iniPath.c_str());
}
void LoadConfig() {
    g_enabled = ReadNum(L"Settings", L"Enabled", 1) != 0;
    UINT count = ReadNum(L"Settings", L"Count", 0);
    for (UINT i = 0; i < count && i < 100; ++i) {
        std::wstring sec = L"Map" + std::to_wstring(i);
        Mapping m;
        m.from.vk = ReadNum(sec.c_str(), L"FromVK");
        m.from.mods = ReadNum(sec.c_str(), L"FromMods");
        m.to.vk = ReadNum(sec.c_str(), L"ToVK");
        m.to.mods = ReadNum(sec.c_str(), L"ToMods");
        if (m.from.vk && m.to.vk) g_maps.push_back(m);
    }
}
bool StartupEnabled() {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return false;
    DWORD type = 0, size = 0;
    LONG r = RegQueryValueExW(key, APP_TITLE, nullptr, &type, nullptr, &size);
    RegCloseKey(key);
    return r == ERROR_SUCCESS;
}
void SetStartup(bool enabled) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
    if (enabled) {
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        std::wstring cmd = L"\"" + std::wstring(exe) + L"\"";
        RegSetValueExW(key, APP_TITLE, 0, REG_SZ, (const BYTE*)cmd.c_str(), (DWORD)((cmd.size() + 1) * sizeof(wchar_t)));
    } else RegDeleteValueW(key, APP_TITLE);
    RegCloseKey(key);
    g_startup = enabled;
}
void AddTray() {
    g_tray = {}; g_tray.cbSize = sizeof(g_tray); g_tray.hWnd = g_window;
    g_tray.uID = ID_TRAY; g_tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_tray.uCallbackMessage = WM_TRAY; g_tray.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(g_tray.szTip, APP_TITLE);
    Shell_NotifyIconW(NIM_ADD, &g_tray);
    g_inTray = true;
}
void RemoveTray() { if (g_inTray) { Shell_NotifyIconW(NIM_DELETE, &g_tray); g_inTray = false; } }
void ShowWindowFromTray() { ShowWindow(g_window, SW_SHOW); ShowWindow(g_window, SW_RESTORE); SetForegroundWindow(g_window); }
void CreateControls(HWND w) {
    HFONT font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    auto label = [&](const wchar_t* text, int x, int y, int width, int height) {
        HWND h = CreateWindowW(L"STATIC", text, WS_CHILD | WS_VISIBLE, x, y, width, height, w, nullptr, g_instance, nullptr);
        SendMessageW(h, WM_SETFONT, (WPARAM)font, TRUE); return h;
    };
    auto button = [&](const wchar_t* text, int id, int x, int y, int width) {
        HWND h = CreateWindowW(L"BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, x, y, width, 28, w, (HMENU)(INT_PTR)id, g_instance, nullptr);
        SendMessageW(h, WM_SETFONT, (WPARAM)font, TRUE); return h;
    };
    label(L"KeyLite", 16, 12, 300, 28);
    label(L"Capture shortcuts by pressing the key combination.", 16, 40, 380, 20);
    button(L"Set source shortcut...", ID_SOURCE, 16, 70, 175);
    button(L"Set output shortcut...", ID_TARGET, 205, 70, 175);
    g_sourceLabel = label(L"Source: (not set)", 16, 104, 365, 20);
    g_targetLabel = label(L"Output: (not set)", 16, 126, 365, 20);
    button(L"Add mapping", ID_ADD, 16, 154, 110);
    button(L"Remove selected", ID_REMOVE, 136, 154, 130);
    g_list = CreateWindowW(L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOTIFY, 16, 190, 364, 125, w, (HMENU)(INT_PTR)ID_LIST, g_instance, nullptr);
    SendMessageW(g_list, WM_SETFONT, (WPARAM)font, TRUE);
    g_status = label(L"Ready", 16, 325, 360, 20);
    HWND en = CreateWindowW(L"BUTTON", L"Enable remapping", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 16, 352, 160, 24, w, (HMENU)(INT_PTR)ID_ENABLED, g_instance, nullptr);
    SendMessageW(en, WM_SETFONT, (WPARAM)font, TRUE); SendMessageW(en, BM_SETCHECK, g_enabled ? BST_CHECKED : BST_UNCHECKED, 0);
    HWND st = CreateWindowW(L"BUTTON", L"Start with Windows", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 190, 352, 170, 24, w, (HMENU)(INT_PTR)ID_STARTUP, g_instance, nullptr);
    SendMessageW(st, WM_SETFONT, (WPARAM)font, TRUE);
    g_startup = StartupEnabled(); SendMessageW(st, BM_SETCHECK, g_startup ? BST_CHECKED : BST_UNCHECKED, 0);
    button(L"Minimize to tray", ID_HIDE, 16, 386, 145);
    label(L"Closing the window keeps KeyLite in the system tray.", 170, 391, 215, 20);
}
void Capture(bool source) {
    g_captureSource = source; g_captureTarget = !source;
    SetStatus(source ? L"Press the source shortcut now..." : L"Press the output shortcut now...");
}
void UpdateCaptured() {
    SetWindowTextW(g_sourceLabel, (L"Source: " + (g_haveSource ? ShortcutName(g_source) : L"(not set)")).c_str());
    SetWindowTextW(g_targetLabel, (L"Output: " + (g_haveTarget ? ShortcutName(g_target) : L"(not set)")).c_str());
    SetStatus(L"Shortcut captured.");
}
LRESULT CALLBACK WndProc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        CreateControls(w); RefreshList();
        g_hook = SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardProc, g_instance, 0);
        if (!g_hook) MessageBoxW(w, L"Could not install keyboard hook.", APP_TITLE, MB_ICONERROR);
        return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_SOURCE: Capture(true); break;
        case ID_TARGET: Capture(false); break;
        case ID_ADD:
            if (!g_haveSource || !g_haveTarget) { MessageBoxW(w, L"Capture both shortcuts first.", APP_TITLE, MB_ICONINFORMATION); break; }
            if (g_source.vk == g_target.vk && g_source.mods == g_target.mods) { MessageBoxW(w, L"Source and output shortcuts are identical.", APP_TITLE, MB_ICONWARNING); break; }
            for (const auto& m : g_maps) if (m.from.vk == g_source.vk && m.from.mods == g_source.mods) {
                MessageBoxW(w, L"That source shortcut is already mapped.", APP_TITLE, MB_ICONWARNING); return 0;
            }
            g_maps.push_back({ g_source, g_target }); SaveConfig(); RefreshList(); SetStatus(L"Mapping added."); break;
        case ID_REMOVE: {
            int i = (int)SendMessageW(g_list, LB_GETCURSEL, 0, 0);
            if (i != LB_ERR) { g_maps.erase(g_maps.begin() + i); SaveConfig(); RefreshList(); }
            break;
        }
        case ID_ENABLED:
            g_enabled = SendMessageW(GetDlgItem(w, ID_ENABLED), BM_GETCHECK, 0, 0) == BST_CHECKED;
            SaveConfig(); SetStatus(g_enabled ? L"Remapping enabled." : L"Remapping paused."); break;
        case ID_STARTUP:
            SetStartup(SendMessageW(GetDlgItem(w, ID_STARTUP), BM_GETCHECK, 0, 0) == BST_CHECKED); break;
        case ID_HIDE: ShowWindow(w, SW_HIDE); AddTray(); break;
        }
        return 0;
    case WM_APP + 20: UpdateCaptured(); return 0;
    case WM_TRAY:
        if (lp == WM_LBUTTONDBLCLK) ShowWindowFromTray();
        else if (lp == WM_RBUTTONUP) {
            POINT p; GetCursorPos(&p); HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, 1, L"Open KeyLite");
            AppendMenuW(menu, MF_STRING, 2, L"Exit");
            SetForegroundWindow(w);
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, w, nullptr);
            DestroyMenu(menu);
            if (cmd == 1) ShowWindowFromTray();
            if (cmd == 2) DestroyWindow(w);
        }
        return 0;
    case WM_CLOSE:
        ShowWindow(w, SW_HIDE); AddTray(); return 0;
    case WM_DESTROY:
        RemoveTray();
        if (g_hook) { UnhookWindowsHookEx(g_hook); g_hook = nullptr; }
        PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(w, msg, wp, lp);
}
int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int show) {
    g_instance = hInst;
    wchar_t appdata[MAX_PATH] = {};
    GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    std::wstring dir = std::wstring(appdata) + L"\\KeyLite";
    CreateDirectoryW(dir.c_str(), nullptr);
    g_iniPath = dir + L"\\settings.ini";
    LoadConfig();

    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES }; InitCommonControlsEx(&icc);
    WNDCLASSW wc = {}; wc.lpfnWndProc = WndProc; wc.hInstance = hInst;
    wc.lpszClassName = L"KeyLiteWindow"; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION); wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
    g_window = CreateWindowExW(0, wc.lpszClassName, APP_TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 410, 465, nullptr, nullptr, hInst, nullptr);
    if (!g_window) return 1;
    ShowWindow(g_window, show); UpdateWindow(g_window);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return (int)msg.wParam;
}
