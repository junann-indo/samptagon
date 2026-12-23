// Self Nametag + HP/Armor Bar (SA-MP 0.3.DL-R1) - Pure D3D9 Texture Font + State Guard
#include <windows.h>
#include <d3d9.h>
#include <cstdio>
#include <cstring>

#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "user32.lib")

struct Config {
    bool enabled = true;
    bool debugFallback = true; // Tampilkan indikator di pojok kiri atas untuk tes hook
    float offsetZ = 1.05f;
    float barWidth = 52.0f;
    float barHeight = 6.0f;
    float borderSize = 1.0f;
    bool showOnlyWhenArmor = true;
} g_cfg;

namespace SAMP_DL {
    constexpr DWORD SAMP_INFO_PTR      = 0x2ACA24;
    constexpr DWORD OFFSET_POOLS       = 0x3DE;
    constexpr DWORD OFFSET_PLAYER_POOL = 0x8;
    constexpr DWORD OFFSET_LOCAL_ID    = 0x2F1C;
    constexpr DWORD OFFSET_LOCAL_NAME  = 0x2F22;
}

using EndScene_t = HRESULT(__stdcall*)(IDirect3DDevice9*);
using Reset_t    = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);

static EndScene_t oEndScene = nullptr;
static Reset_t    oReset    = nullptr;
static DWORD      g_sampBase = 0;

static IDirect3DTexture9* g_fontTex = nullptr;
static IDirect3DStateBlock9* g_stateBlock = nullptr;
static bool g_hooked = false;

struct CVector { float x, y, z; };

struct RHWVertex {
    float x, y, z, rhw;
    D3DCOLOR color;
    float u, v;
};

#define FVF_RHW_TEX (D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1)

// Bitmap 5x7 sederhana untuk karakter ASCII printable (32..126) -> texture 16x6 sel (tiap sel 8x8)
static const unsigned char FONT5X7[95][7] = {
    {0,0,0,0,0,0,0}, // ' '
    {4,4,4,4,4,0,4}, {10,10,10,0,0,0,0}, {10,31,10,10,31,10,0}, {4,15,20,14,5,30,4},
    {24,25,2,4,8,19,3}, {12,18,20,8,21,18,13}, {12,12,8,16,0,0,0}, {2,4,8,8,8,4,2},
    {8,4,2,2,2,4,8}, {0,21,14,31,14,21,0}, {0,4,4,31,4,4,0}, {0,0,0,0,12,12,8},
    {0,0,0,31,0,0,0}, {0,0,0,0,0,12,12}, {1,2,4,8,16,0,0}, {14,17,19,21,25,17,14},
    {4,12,4,4,4,4,14}, {30,1,2,12,16,16,31}, {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2},
    {31,16,16,30,1,1,30}, {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14}, {0,12,12,0,12,12,0}, {0,12,12,0,12,12,8}, {2,4,8,16,8,4,2},
    {0,0,31,0,31,0,0}, {16,8,4,2,4,8,16}, {14,17,2,4,4,0,4}, {14,17,23,21,23,16,14},
    {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {14,17,16,16,16,17,14}, {28,18,17,17,17,18,28},
    {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16}, {14,17,16,23,17,17,14}, {17,17,17,31,17,17,17},
    {14,4,4,4,4,4,14}, {7,2,2,2,2,18,12}, {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17}, {17,25,21,19,17,17,17}, {14,17,17,17,17,17,14}, {30,17,17,30,16,16,16},
    {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17}, {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4},
    {17,17,17,17,17,17,14}, {17,17,17,17,17,10,4}, {17,17,17,21,21,27,17}, {17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31}, {14,8,8,8,8,8,14}, {16,8,4,2,1,0,0},
    {14,2,2,2,2,2,14}, {4,10,17,0,0,0,0}, {0,0,0,0,0,0,31}, {8,4,2,0,0,0,0},
    {0,0,14,1,15,17,15}, {16,16,30,17,17,17,30}, {0,0,14,16,16,16,14}, {1,1,15,17,17,17,15},
    {0,0,14,17,31,16,14}, {6,8,8,28,8,8,8}, {0,0,15,17,15,1,14}, {16,16,30,17,17,17,17},
    {4,0,12,4,4,4,14}, {2,0,6,2,2,18,12}, {16,16,18,20,24,20,18}, {12,4,4,4,4,4,14},
    {0,0,26,21,21,21,21}, {0,0,30,17,17,17,17}, {0,0,14,17,17,17,14}, {0,0,30,17,17,30,16},
    {0,0,15,17,17,15,1}, {0,0,22,25,16,16,16}, {0,0,15,16,14,1,30}, {8,8,28,8,8,10,4},
    {0,0,17,17,17,17,15}, {0,0,17,17,17,10,4}, {0,0,17,17,21,21,10}, {0,0,17,10,4,10,17},
    {0,0,17,17,15,1,14}, {0,0,31,2,4,8,31}, {6,8,8,16,8,8,6}, {4,4,4,4,4,4,4},
    {12,2,2,1,2,2,12}, {0,8,21,2,0,0,0}
};

void ReleaseD3DResources() {
    if (g_fontTex) { g_fontTex->Release(); g_fontTex = nullptr; }
    if (g_stateBlock) { g_stateBlock->Release(); g_stateBlock = nullptr; }
}

bool EnsureFontTexture(IDirect3DDevice9* dev) {
    if (g_fontTex) return true;
    const int cols = 16, rows = 6, cell = 8;
    const int texW = cols * cell;
    const int texH = rows * cell;

    if (FAILED(dev->CreateTexture(texW, texH, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &g_fontTex, nullptr))) {
        return false;
    }

    D3DLOCKED_RECT lr{};
    if (FAILED(g_fontTex->LockRect(0, &lr, nullptr, D3DLOCK_DISCARD))) {
        ReleaseD3DResources();
        return false;
    }

    auto* dst = reinterpret_cast<DWORD*>(lr.pBits);
    int pitchDw = lr.Pitch / 4;
    for (int i = 0; i < texH * pitchDw; ++i) dst[i] = 0x00000000;

    for (int idx = 0; idx < 95; ++idx) {
        int c = idx % cols;
        int r = idx / cols;
        int bx = c * cell;
        int by = r * cell;
        for (int y = 0; y < 7; ++y) {
            unsigned char rowBits = FONT5X7[idx][y];
            for (int x = 0; x < 5; ++x) {
                if (rowBits & (1 << (4 - x))) {
                    dst[(by + y + 1) * pitchDw + (bx + x + 1)] = 0xFFFFFFFF;
                }
            }
        }
    }

    g_fontTex->UnlockRect(0);
    return true;
}

void LoadConfig(HMODULE hMod) {
    char path[MAX_PATH];
    GetModuleFileNameA(hMod, path, MAX_PATH);
    char* slash = strrchr(path, '\\');
    if (slash) strcpy_s(slash + 1, MAX_PATH - (slash + 1 - path), "tagOnPlayer.ini");

    g_cfg.enabled = GetPrivateProfileIntA("Settings", "EnabledByDefault", 1, path) != 0;
    g_cfg.debugFallback = GetPrivateProfileIntA("Settings", "DebugHUD", 1, path) != 0;
}

bool WorldToScreen(const CVector& world, CVector& screen) {
    typedef bool(__cdecl* CalcScreenCoors_t)(const CVector*, CVector*, float*, float*, bool, bool);
    auto CalcScreenCoors = reinterpret_cast<CalcScreenCoors_t>(0x70CE30);
    float w = 0.0f, h = 0.0f;
    return CalcScreenCoors(&world, &screen, &w, &h, true, true);
}

void SetRenderStatesFor2D(IDirect3DDevice9* dev) {
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetRenderState(D3DRS_LIGHTING, FALSE);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
    dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
    dev->SetFVF(FVF_RHW_TEX);
}

void DrawRect(IDirect3DDevice9* dev, float x, float y, float w, float h, D3DCOLOR color) {
    dev->SetTexture(0, nullptr);
    RHWVertex v[4] = {
        { x,     y,     0.0f, 1.0f, color, 0.0f, 0.0f },
        { x + w, y,     0.0f, 1.0f, color, 0.0f, 0.0f },
        { x,     y + h, 0.0f, 1.0f, color, 0.0f, 0.0f },
        { x + w, y + h, 0.0f, 1.0f, color, 0.0f, 0.0f }
    };
    dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(RHWVertex));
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

void DrawTextTex(IDirect3DDevice9* dev, float cx, float y, float scale, const char* text, D3DCOLOR color) {
    if (!EnsureFontTexture(dev)) return;
    int len = (int)strlen(text);
    if (len <= 0) return;

    const float cellW = 8.0f * scale;
    const float cellH = 8.0f * scale;
    float startX = cx - (len * cellW * 0.5f);

    dev->SetTexture(0, g_fontTex);
    const int cols = 16, rows = 6;
    const float du = 1.0f / cols;
    const float dv = 1.0f / rows;

    for (int i = 0; i < len; ++i) {
        unsigned char ch = (unsigned char)text[i];
        if (ch < 32 || ch > 126) ch = '?';
        int idx = ch - 32;
        float u0 = (idx % cols) * du;
        float v0 = (idx / cols) * dv;
        float u1 = u0 + du;
        float v1 = v0 + dv;

        float x = startX + i * cellW;
        // Shadow tipis
        RHWVertex sh[4] = {
            { x + 1,         y + 1,         0.0f, 1.0f, 0xD0000000, u0, v0 },
            { x + cellW + 1, y + 1,         0.0f, 1.0f, 0xD0000000, u1, v0 },
            { x + 1,         y + cellH + 1, 0.0f, 1.0f, 0xD0000000, u0, v1 },
            { x + cellW + 1, y + cellH + 1, 0.0f, 1.0f, 0xD0000000, u1, v1 }
        };
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, sh, sizeof(RHWVertex));

        RHWVertex v[4] = {
            { x,         y,         0.0f, 1.0f, color, u0, v0 },
            { x + cellW, y,         0.0f, 1.0f, color, u1, v0 },
            { x,         y + cellH, 0.0f, 1.0f, color, u0, v1 },
            { x + cellW, y + cellH, 0.0f, 1.0f, color, u1, v1 }
        };
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(RHWVertex));
    }
}

DWORD GetLocalPlayerPed() {
    return *reinterpret_cast<DWORD*>(0xB6F5F0);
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

HRESULT __stdcall hkEndScene(IDirect3DDevice9* dev) {
    if (GetAsyncKeyState(VK_INSERT) & 1) {
        g_cfg.enabled = !g_cfg.enabled;
    }

    if (g_cfg.enabled) {
        IDirect3DStateBlock9* prev = nullptr;
        bool saved = SUCCEEDED(dev->CreateStateBlock(D3DSBT_ALL, &prev)) && prev;
        if (saved) prev->Capture();

        SetRenderStatesFor2D(dev);

        if (g_cfg.debugFallback) {
            DrawTextTex(dev, 90.0f, 16.0f, 1.5f, "TAG_DL_HOOK_OK", 0xFF00FF66);
        }

        DWORD ped = GetLocalPlayerPed();
        CVector pos, scr;
        float hp = 0.0f, armor = 0.0f;
        if (GetPedInfo(ped, pos, hp, armor)) {
            pos.z += g_cfg.offsetZ;
            if (WorldToScreen(pos, scr)) {
                char label[64];
                sprintf_s(label, "HP:%.0f AR:%.0f", hp, armor);

                float barX = scr.x - (g_cfg.barWidth * 0.5f);
                float hpY  = scr.y - 6.0f;

                if (armor > 0.0f || !g_cfg.showOnlyWhenArmor) {
                    float armorY = hpY - g_cfg.barHeight - 2.0f;
                    DrawBar(dev, barX, armorY, g_cfg.barWidth, g_cfg.barHeight, armor / 100.0f,
                            0xFFE6E6E6, 0xFF404040, 0xFF000000);
                }

                DrawBar(dev, barX, hpY, g_cfg.barWidth, g_cfg.barHeight, hp / 100.0f,
                        0xFFB83030, 0xFF4A1212, 0xFF000000);

                DrawTextTex(dev, scr.x, scr.y - 22.0f, 1.5f, label, 0xFFFFFFFF);
            }
        }

        if (saved) {
            prev->Apply();
            prev->Release();
        }
    }

    return oEndScene(dev);
}

HRESULT __stdcall hkReset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pPresentationParameters) {
    ReleaseD3DResources();
    return oReset(dev, pPresentationParameters);
}

DWORD WINAPI MainThread(LPVOID lpParam) {
    HMODULE hMod = static_cast<HMODULE>(lpParam);
    LoadConfig(hMod);

    while (!g_sampBase) {
        g_sampBase = reinterpret_cast<DWORD>(GetModuleHandleA("samp.dll"));
        Sleep(250);
    }

    DWORD pDevice = 0;
    while (!pDevice) {
        pDevice = *reinterpret_cast<DWORD*>(0xC97C28);
        Sleep(250);
    }

    if (!g_hooked) {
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

        g_hooked = true;
    }

    return 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID lpReserved) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hModule);
        CreateThread(nullptr, 0, MainThread, hModule, 0, nullptr);
    } else if (ul_reason_for_call == DLL_PROCESS_DETACH) {
        ReleaseD3DResources();
    }
    return TRUE;
}
