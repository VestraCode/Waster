// Waster - internal x86 DLL for CS 1.6 (OpenGL renderer). Run the game with -insecure.
#include <windows.h>
#include <gl/GL.h>
#include <cmath>
#include <cstring>
#include <MinHook.h>
#include <imgui.h>
#include <imgui_impl_opengl2.h>
#include <imgui_impl_win32.h>
#include "offsets.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace off = Offsets;

constexpr int   kMenuKey      = VK_INSERT;
constexpr int   kExitKey      = VK_END;
constexpr int   kMaxPlayers   = 32;
constexpr DWORD kPlayerStride = 0x250; // sizeof(player_info_t)
constexpr float kHalfHeight   = 36.f;
constexpr float kSelfRadius   = 40.f;

struct Config {
    bool esp = true, box = true, name = true, dist = true, lines = false;
    bool cross = false, bhop = false;
    int  filter = 0; // 0 all, 1 CT only, 2 T only
    float ct[3] = {0.25f, 0.65f, 1.f};
    float t[3]  = {1.f, 0.35f, 0.25f};
} cfg;

using SwapFn   = BOOL(WINAPI*)(HDC);
using GetFvFn  = void(APIENTRY*)(GLenum, GLfloat*);
using CursorFn = BOOL(WINAPI*)(int, int);

static SwapFn   oSwap;
static GetFvFn  oGetFv;
static CursorFn oSetCursor;
static WNDPROC  oWndProc;
static HWND     gWnd;
static BYTE*    gHw;
static BYTE*    gClient;
static float    gModel[16], gProj[16];
static bool     gMatrix, gMenu, gInit, gDown;
static volatile bool gUnload;

// GoldSrc asks for the world modelview right after building the 3D view.
static void APIENTRY hkGetFv(GLenum name, GLfloat* out) {
    oGetFv(name, out);
    if (name != GL_MODELVIEW_MATRIX) return;
    float proj[16];
    oGetFv(GL_PROJECTION_MATRIX, proj);
    if (proj[11] > -0.5f) return; // skip ortho passes
    memcpy(gModel, out, sizeof(gModel));
    memcpy(gProj, proj, sizeof(gProj));
    gMatrix = true;
}

static BOOL WINAPI hkSetCursor(int x, int y) {
    return gMenu ? TRUE : oSetCursor(x, y);
}

static LRESULT CALLBACK hkWndProc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (gMenu) {
        ImGui_ImplWin32_WndProcHandler(w, m, wp, lp);
        if ((m >= WM_MOUSEFIRST && m <= WM_MOUSELAST) || m == WM_INPUT ||
            (m == WM_KEYDOWN && wp != kMenuKey && wp != kExitKey) || m == WM_CHAR)
            return 0;
    }
    return CallWindowProc(oWndProc, w, m, wp, lp);
}

// OpenGL column-major: clip = proj * model * world. Screen Y is flipped.
static bool W2S(const float* p, ImVec2& s) {
    float e[4], c[4];
    for (int r = 0; r < 4; r++)
        e[r] = gModel[r] * p[0] + gModel[4 + r] * p[1] + gModel[8 + r] * p[2] + gModel[12 + r];
    for (int r = 0; r < 4; r++)
        c[r] = gProj[r] * e[0] + gProj[4 + r] * e[1] + gProj[8 + r] * e[2] + gProj[12 + r] * e[3];
    if (c[3] < 0.1f) return false;
    ImVec2 d = ImGui::GetIO().DisplaySize;
    s.x = (c[0] / c[3] + 1.f) * 0.5f * d.x;
    s.y = (1.f - c[1] / c[3]) * 0.5f * d.y;
    return true;
}

static void CameraPos(float* cam) {
    for (int i = 0; i < 3; i++)
        cam[i] = -(gModel[i * 4] * gModel[12] + gModel[i * 4 + 1] * gModel[13] + gModel[i * 4 + 2] * gModel[14]);
}

static int TeamOf(const char* model) {
    static const char* ct[] = {"urban", "gsg9", "sas", "gign", "vip"};
    static const char* tt[] = {"terror", "leet", "arctic", "guerilla"};
    for (auto m : ct) if (!_stricmp(model, m)) return 1;
    for (auto m : tt) if (!_stricmp(model, m)) return 2;
    return 0;
}

static bool ReadPlayer(int i, char* name, char* model, float* pos) {
    DWORD step = i * kPlayerStride;
    __try {
        memcpy(name,  gHw + off::Name + step, 32);
        memcpy(model, gHw + off::Model + step, 64);
        memcpy(pos,   gHw + off::Posithion + step, 12);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    name[31] = model[63] = 0;
    return name[0] && (pos[0] || pos[1] || pos[2]);
}

static void DrawEsp() {
    if (!cfg.esp || !gMatrix) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    ImVec2 screen = ImGui::GetIO().DisplaySize;
    float cam[3];
    CameraPos(cam);

    for (int i = 0; i < kMaxPlayers; i++) {
        char name[32], model[64];
        float pos[3];
        if (!ReadPlayer(i, name, model, pos)) continue;

        float dx = pos[0] - cam[0], dy = pos[1] - cam[1], dz = pos[2] - cam[2];
        if (dx * dx + dy * dy < kSelfRadius * kSelfRadius && fabsf(dz) < 64.f) continue; // self

        int team = TeamOf(model);
        if (cfg.filter && team != cfg.filter) continue;

        float head[3] = {pos[0], pos[1], pos[2] + kHalfHeight};
        float feet[3] = {pos[0], pos[1], pos[2] - kHalfHeight};
        ImVec2 h, f;
        if (!W2S(head, h) || !W2S(feet, f)) continue;

        float height = f.y - h.y, half = height * 0.25f;
        const float* c = team == 1 ? cfg.ct : cfg.t;
        ImU32 col = ImGui::ColorConvertFloat4ToU32(ImVec4(c[0], c[1], c[2], 1.f));
        ImVec2 a(h.x - half, h.y), b(h.x + half, f.y);

        if (cfg.box) {
            dl->AddRect(ImVec2(a.x - 1, a.y - 1), ImVec2(b.x + 1, b.y + 1), IM_COL32(0, 0, 0, 180), 0.f, 0, 3.f);
            dl->AddRect(a, b, col);
        }
        if (cfg.name) {
            ImVec2 sz = ImGui::CalcTextSize(name);
            dl->AddText(ImVec2(h.x - sz.x * 0.5f, a.y - sz.y - 2), IM_COL32_WHITE, name);
        }
        if (cfg.dist) {
            char txt[16];
            wsprintfA(txt, "%d m", (int)(sqrtf(dx * dx + dy * dy + dz * dz) * 0.0254f));
            dl->AddText(ImVec2(h.x - ImGui::CalcTextSize(txt).x * 0.5f, b.y + 2), col, txt);
        }
        if (cfg.lines) dl->AddLine(ImVec2(screen.x * 0.5f, screen.y), ImVec2(h.x, f.y), col);
    }
}

static void Bhop() {
    if (!cfg.bhop || gMenu || GetForegroundWindow() != gWnd) return;
    // FILL: if nothing happens, find in_jump in Cheat Engine (changes while space is held)
    int* jump = (int*)(gClient + off::dwForceJump);
    __try {
        if (GetAsyncKeyState(VK_SPACE) & 0x8000) {
            *jump = *(int*)(gHw + off::OnGround) ? 5 : 4;
            gDown = true;
        } else if (gDown) {
            *jump = 4;
            gDown = false;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { cfg.bhop = false; }
}

static void Style() {
    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 8.f;
    s.FrameRounding = s.TabRounding = s.GrabRounding = 4.f;
    s.WindowPadding = ImVec2(14, 14);
    s.ItemSpacing = ImVec2(10, 8);
    s.WindowTitleAlign = ImVec2(0.5f, 0.5f);
    ImVec4 accent(0.55f, 0.30f, 0.95f, 1.f), dim(0.35f, 0.20f, 0.60f, 1.f);
    s.Colors[ImGuiCol_WindowBg] = ImVec4(0.07f, 0.06f, 0.10f, 0.96f);
    s.Colors[ImGuiCol_TitleBg] = s.Colors[ImGuiCol_TitleBgActive] = dim;
    s.Colors[ImGuiCol_CheckMark] = s.Colors[ImGuiCol_SliderGrab] = accent;
    s.Colors[ImGuiCol_Tab] = s.Colors[ImGuiCol_Button] = dim;
    s.Colors[ImGuiCol_TabHovered] = s.Colors[ImGuiCol_TabSelected] = accent;
    s.Colors[ImGuiCol_ButtonHovered] = s.Colors[ImGuiCol_FrameBgHovered] = dim;
}

static void Menu() {
    ImGui::SetNextWindowSize(ImVec2(340, 300), ImGuiCond_FirstUseEver);
    ImGui::Begin("Waster", &gMenu, ImGuiWindowFlags_NoCollapse);
    if (ImGui::BeginTabBar("tabs")) {
        if (ImGui::BeginTabItem("Visuals")) {
            ImGui::Checkbox("ESP", &cfg.esp);
            ImGui::Checkbox("Box", &cfg.box);
            ImGui::Checkbox("Name", &cfg.name);
            ImGui::Checkbox("Distance", &cfg.dist);
            ImGui::Checkbox("Snaplines", &cfg.lines);
            ImGui::Combo("Show", &cfg.filter, "All\0CT only\0T only\0");
            ImGui::ColorEdit3("CT", cfg.ct, ImGuiColorEditFlags_NoInputs);
            ImGui::SameLine();
            ImGui::ColorEdit3("T", cfg.t, ImGuiColorEditFlags_NoInputs);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Misc")) {
            ImGui::Checkbox("Crosshair", &cfg.cross);
            ImGui::Checkbox("Bhop (hold space)", &cfg.bhop);
            if (ImGui::Button("Unload")) gUnload = true;
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

static BOOL WINAPI hkSwap(HDC dc) {
    static bool dead = false;
    if (dead) return oSwap(dc);

    if (!gInit) {
        gWnd = WindowFromDC(dc);
        if (!gWnd) return oSwap(dc);
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;
        Style();
        ImGui_ImplWin32_InitForOpenGL(gWnd);
        ImGui_ImplOpenGL2_Init();
        oWndProc = (WNDPROC)SetWindowLongPtr(gWnd, GWLP_WNDPROC, (LONG_PTR)hkWndProc);
        gInit = true;
    }

    static bool prev = false;
    bool now = (GetAsyncKeyState(kMenuKey) & 0x8000) != 0;
    if (now && !prev) gMenu = !gMenu;
    prev = now;
    if (GetAsyncKeyState(kExitKey) & 0x8000) gUnload = true;

    if (gUnload) {
        gMenu = false;
        SetWindowLongPtr(gWnd, GWLP_WNDPROC, (LONG_PTR)oWndProc);
        ImGui_ImplOpenGL2_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        dead = true;
        return oSwap(dc);
    }

    Bhop();
    ImGui_ImplOpenGL2_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::GetIO().MouseDrawCursor = gMenu;
    if (gMenu) ClipCursor(nullptr);
    ImGui::NewFrame();

    DrawEsp();
    gMatrix = false;
    if (cfg.cross) {
        ImVec2 d = ImGui::GetIO().DisplaySize;
        ImGui::GetBackgroundDrawList()->AddCircleFilled(ImVec2(d.x * 0.5f, d.y * 0.5f), 2.5f, IM_COL32(0, 255, 120, 255));
    }
    if (gMenu) Menu();

    ImGui::Render();
    ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData());
    return oSwap(dc);
}

static DWORD WINAPI Main(LPVOID self) {
    while (!(gHw = (BYTE*)GetModuleHandleA("hw.dll")) ||
           !(gClient = (BYTE*)GetModuleHandleA("client.dll")))
        Sleep(100);

    if (MH_Initialize() == MH_OK &&
        MH_CreateHookApi(L"opengl32.dll", "wglSwapBuffers", (LPVOID)hkSwap, (LPVOID*)&oSwap) == MH_OK &&
        MH_CreateHookApi(L"opengl32.dll", "glGetFloatv", (LPVOID)hkGetFv, (LPVOID*)&oGetFv) == MH_OK &&
        MH_CreateHookApi(L"user32.dll", "SetCursorPos", (LPVOID)hkSetCursor, (LPVOID*)&oSetCursor) == MH_OK &&
        MH_EnableHook(MH_ALL_HOOKS) == MH_OK) {
        while (!gUnload) Sleep(50);
        Sleep(300); // let the render thread clean up
        MH_DisableHook(MH_ALL_HOOKS);
        Sleep(200);
    }
    MH_Uninitialize();
    FreeLibraryAndExitThread((HMODULE)self, 0);
}

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(mod);
        if (HANDLE t = CreateThread(nullptr, 0, Main, mod, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}
