// Self Nametag with HP & Armor Bar for SA-MP 0.3.DL-R1 (ASI Plugin - Tanpa MoonLoader)
// Compile: Visual Studio (Release | Win32 / x86) -> Dynamic Library (.dll) -> Rename ke .asi
// Requirements: DirectX 9 SDK (d3d9.h, d3dx9.h)

#include <windows.h>
#include <d3d9.h>
#include <d3dx9.h>
#include <cstdio>
#include <cmath>
#include <cstring>

#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "d3dx9.lib")

// ---------------- KONFIGURASI DEFAULT ----------------
struct Config {
    bool enabled = true;
    char command[32] = "/tagon";
    float offsetZ = 1.05f;
    float barWidth = 46.0f;
    float barHeight = 6.0f;
    float borderSize = 1.0f;
    bool showOnlyWhenArmor = true;
} g_cfg;

// ---------------- OFFSET SA-MP 0.3.DL-R1 ----------------
// Catatan: Offset ini khusus untuk samp.dll versi 0.3.DL-R1
namespace SAMP_DL {
    constexpr DWORD SAMP_INFO_PTR        = 0x2ACA24; // stSAMP*
    constexpr DWORD FUNC_ADD_CHAT_MSG    = 0x67BE0;
    constexpr DWORD FUNC_REGISTER_CMD    = 0x691B0;
    constexpr DWORD OFFSET_POOLS         = 0x3DE;    // stSAMPPools*
    constexpr DWORD OFFSET_PLAYER_POOL   = 0x8;      // stPlayerPool*
    constexpr DWORD OFFSET_LOCAL_ID      = 0x2F1C;   // uint16_t sLocalPlayerID
    constexpr DWORD OFFSET_LOCAL_NAME    = 0x2F22;   // char[24] (std::string SSO / direct)
    constexpr DWORD OFFSET_REMOTE_INFO   = 0x4;      // (alternatif)
    constexpr DWORD OFFSET_PLAYER_COLOR  = 0x18F;    // fallback
}

// ---------------- D3D9 GLOBAL ----------------
using EndScene_t = HRESULT(__stdcall*)(IDirect3DDevice9*);
using Reset_t    = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);

static EndScene_t oEndScene = nullptr;
static Reset_t    oReset    = nullptr;
static ID3DXFont* g_font    = nullptr;
static DWORD      g_sampBase = 0;

// ---------------- UTIL: BACA INI ----------------
void LoadConfig(HMODULE hMod) {
    char path[MAX_PATH];
    GetModuleFileNameA(hMod, path, MAX_PATH);
    char* slash = strrchr(path, '\\');
    if (slash) strcpy_s(slash + 1, MAX_PATH - (slash + 1 - path), "tagOnPlayer.ini");

    GetPrivateProfileStringA("Settings", "Command", "/tagon", g_cfg.command, sizeof(g_cfg.command), path);
    g_cfg.enabled = GetPrivateProfileIntA("Settings", "EnabledByDefault", 1, path) != 0;
}

// ---------------- UTIL: W2S GTA SA ----------------
struct CVector { float x, y, z; };

bool WorldToScreen(const CVector& world, CVector& screen) {
    // Fungsi bawaan GTA SA: CSprite::CalcScreenCoors (0x70CE30)
    typedef bool(__cdecl* CalcScreenCoors_t)(const CVector*, CVector*, float*, float*, bool, bool);
    auto CalcScreenCoors = reinterpret_cast<CalcScreenCoors_t>(0x70CE30);
    float w = 0.0f, h = 0.0f;
    return CalcScreenCoors(&world, &screen, &w, &h, true, true);
}

// ---------------- UTIL: DRAW D3D9 ----------------
struct Vertex {
    float x, y, z, rhw;
    D3DCOLOR color;
};

void DrawRect(IDirect3DDevice9* dev, float x, float y, float w, float h, D3DCOLOR color) {
    Vertex v[4] = {
        { x,     y,     0.0f, 1.0f, color },
        { x + w, y,     0.0f, 1.0f, color },
        { x,     y + h, 0.0f, 1.0f, color },
        { x + w, y + h, 0.0f, 1.0f, color }
    };
    dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    dev->SetTexture(0, nullptr);
    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(Vertex));
}

void DrawBar(IDirect3DDevice9* dev, float x, float y, float w, float h, float ratio,
             D3DCOLOR fillCol, D3DCOLOR bgCol, D3DCOLOR borderCol) {
    float b = g_cfg.borderSize;
    DrawRect(dev, x - b, y - b, w + (b * 2.0f), h + (b * 2.0f), borderCol);
    DrawRect(dev, x, y, w, h, bgCol);
    if (ratio > 0.0f) {
        if (ratio > 1.0f) ratio = 1.0f;
        DrawRect(dev, x, y, w * ratio, h, fillCol);
    }
}

void DrawTextCentered(float cx, float y, const char* text, D3DCOLOR color) {
    if (!g_font) return;
    RECT rc = { (LONG)(cx - 200), (LONG)y, (LONG)(cx + 200), (LONG)(y + 30) };
    // Outline hitam tipis
    RECT rcOut = rc;
    const int off[4][2] = { {-1,0}, {1,0}, {0,-1}, {0,1} };
    for (int i = 0; i < 4; ++i) {
        rcOut.left   = rc.left + off[i][0];
        rcOut.right  = rc.right + off[i][0];
        rcOut.top    = rc.top + off[i][1];
        rcOut.bottom = rc.bottom + off[i][1];
        g_font->DrawTextA(nullptr, text, -1, &rcOut, DT_CENTER | DT_NOCLIP, D3DCOLOR_ARGB(255, 0, 0, 0));
    }
    g_font->DrawTextA(nullptr, text, -1, &rc, DT_CENTER | DT_NOCLIP, color);
}

// ---------------- BACA PLAYER PED GTA SA ----------------
DWORD GetLocalPlayerPed() {
    return *reinterpret_cast<DWORD*>(0xB6F5F0); // CPlayerPed* (FindPlayerPed)
}

bool GetPedInfo(DWORD ped, CVector& pos, float& hp, float& armor) {
    if (!ped) return false;
    DWORD matrix = *reinterpret_cast<DWORD*>(ped + 0x14);
    if (!matrix) return false;
    pos.x = *reinterpret_cast<float*>(matrix + 0x30);
    pos.y = *reinterpret_cast<float*>(matrix + 0x34);
    pos.z = *reinterpret_cast<float*>(matrix + 0x38);
    hp    = *reinterpret_cast<float*>(ped + 0x540);
    armor = *reinterpret_cast<float*>(ped + 0x548);
    if (hp < 0.0f) hp = 0.0f;
    if (hp > 100.0f) hp = 100.0f;
    if (armor < 0.0f) armor = 0.0f;
    if (armor > 100.0f) armor = 100.0f;
    return true;
}

// ---------------- BACA NAMA & ID DARI SAMP.DL ----------------
bool GetLocalSampNameAndId(char* outName, size_t maxLen, unsigned short& outId) {
    if (!g_sampBase) return false;
    DWORD pSamp = *reinterpret_cast<DWORD*>(g_sampBase + SAMP_DL::SAMP_INFO_PTR);
    if (!pSamp) return false;
    DWORD pPools = *reinterpret_cast<DWORD*>(pSamp + SAMP_DL::OFFSET_POOLS);
    if (!pPools) return false;
    DWORD pPlayerPool = *reinterpret_cast<DWORD*>(pPools + SAMP_DL::OFFSET_PLAYER_POOL);
    if (!pPlayerPool) return false;

    outId = *reinterpret_cast<unsigned short*>(pPlayerPool + SAMP_DL::OFFSET_LOCAL_ID);
    const char* namePtr = reinterpret_cast<const char*>(pPlayerPool + SAMP_DL::OFFSET_LOCAL_NAME);
    // Support SSO std::string (panjang >= 16 memakai pointer)
    DWORD strLen = *reinterpret_cast<DWORD*>(pPlayerPool + SAMP_DL::OFFSET_LOCAL_NAME + 0x10);
    if (strLen >= 16 && strLen < 32) {
        namePtr = *reinterpret_cast<const char**>(namePtr);
    }
    if (!namePtr) return false;
    strncpy_s(outName, maxLen, namePtr, _TRUNCATE);
    return true;
}

// ---------------- HOOK ENDSCENE ----------------
HRESULT __stdcall hkEndScene(IDirect3DDevice9* dev) {
    if (!g_font) {
        D3DXCreateFontA(dev, 15, 0, FW_BOLD, 1, FALSE, DEFAULT_CHARSET,
                        OUT_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                        "Arial", &g_font);
    }

    // Toggle sederhana dengan tombol Insert (opsional selain /tagon)
    if (GetAsyncKeyState(VK_INSERT) & 1) {
        g_cfg.enabled = !g_cfg.enabled;
    }

    if (g_cfg.enabled) {
        DWORD ped = GetLocalPlayerPed();
        CVector pos, scr;
        float hp = 0.0f, armor = 0.0f;
        if (GetPedInfo(ped, pos, hp, armor)) {
            pos.z += g_cfg.offsetZ;
            if (WorldToScreen(pos, scr)) {
                char name[32] = "Lee_Shang";
                unsigned short id = 0;
                char label[64];
                if (GetLocalSampNameAndId(name, sizeof(name), id)) {
                    sprintf_s(label, "%s (%u)", name, id);
                } else {
                    sprintf_s(label, "%s", name);
                }

                // Gambar teks nama + ID
                DrawTextCentered(scr.x, scr.y - 26.0f, label, D3DCOLOR_ARGB(255, 255, 255, 255));

                float barX = scr.x - (g_cfg.barWidth / 2.0f);
                float hpY  = scr.y - 6.0f;

                // Armor bar (di atas HP bar)
                if (armor > 0.0f || !g_cfg.showOnlyWhenArmor) {
                    float armorY = hpY - g_cfg.barHeight - 2.0f;
                    DrawBar(dev, barX, armorY, g_cfg.barWidth, g_cfg.barHeight, armor / 100.0f,
                            D3DCOLOR_ARGB(255, 230, 230, 230),
                            D3DCOLOR_ARGB(255, 64, 64, 64),
                            D3DCOLOR_ARGB(255, 0, 0, 0));
                }

                // HP bar (merah khas SA-MP)
                DrawBar(dev, barX, hpY, g_cfg.barWidth, g_cfg.barHeight, hp / 100.0f,
                        D3DCOLOR_ARGB(255, 184, 48, 48),
                        D3DCOLOR_ARGB(255, 74, 18, 18),
                        D3DCOLOR_ARGB(255, 0, 0, 0));
            }
        }
    }

    return oEndScene(dev);
}

HRESULT __stdcall hkReset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pPresentationParameters) {
    if (g_font) { g_font->Release(); g_font = nullptr; }
    return oReset(dev, pPresentationParameters);
}

// ---------------- THREAD UTAMA ----------------
DWORD WINAPI MainThread(LPVOID lpParam) {
    HMODULE hMod = static_cast<HMODULE>(lpParam);
    LoadConfig(hMod);

    while (!g_sampBase) {
        g_sampBase = reinterpret_cast<DWORD>(GetModuleHandleA("samp.dll"));
        Sleep(200);
    }

    // Hook VTable Direct3D9 dari device GTA SA (0xC97C28)
    DWORD pDevice = 0;
    while (!pDevice) {
        pDevice = *reinterpret_cast<DWORD*>(0xC97C28);
        Sleep(100);
    }

    void** vtable = *reinterpret_cast<void***>(pDevice);
    DWORD oldProt = 0;
    VirtualProtect(&vtable[16], sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProt);
    oReset = reinterpret_cast<Reset_t>(vtable[16]);
    vtable[16] = reinterpret_cast<void*>(hkReset);
    VirtualProtect(&vtable[16], sizeof(void*), oldProt, &oldProt);

    VirtualProtect(&vtable[42], sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProt);
    oEndScene = reinterpret_cast<EndScene_t>(vtable[42]);
    vtable[42] = reinterpret_cast<void*>(hkEndScene);
    VirtualProtect(&vtable[42], sizeof(void*), oldProt, &oldProt);

    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        CreateThread(nullptr, 0, MainThread, hModule, 0, nullptr);
    }
    return TRUE;
}
