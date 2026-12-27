// SPDX-License-Identifier: GPL-2.0-or-later
// The Options menu (F1, or L3 + R3): the dcp.ini settings it offers, how each applies and where it saves. Settings the
// launcher alone owns have no row.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <span>
#include <string>
#include <string_view>

#include <SDL3/SDL_scancode.h>

#include "dcp_graphics.h"
#include "dcp_keys.h"
#include "dcp_menu_input.h"
#include "dcp_renderer.h"
#include "dcp_settings.h"

namespace DcpOptions {

inline constexpr int kKey = SDL_SCANCODE_F1;
inline constexpr char kTitle[] = "OPTIONS";

#ifdef DCP_SWITCH_OPENGL_ONLY
enum class Page { Switch, Display, Graphics, Gameplay, Online, Controls, Cheats, Mods, Room, Friends, Lobby, Trophies, Rankings, Settings, Help };
// No Display page on Switch: window mode, VSync (on the Switch page) and wider aspect ratios are PC-only.
// No Cheats page on Switch either (PS4NX).
// PS4NX tab order: Online first (what Switch players come here for), the Switch page last.
inline constexpr Page kFrameSettingsPage = Page::Switch;
#ifdef __SWITCH__
// PS4NX: Help (the settings manual) is the last tab.
inline constexpr std::array kPages{Page::Online, Page::Rankings, Page::Trophies, Page::Friends,
                                   Page::Lobby, Page::Settings, Page::Switch, Page::Help};
// PS4NX: Mods is its own tab under Settings (receiving mods from a phone, switching packs on and off, restart).
inline constexpr std::array kSettingsTabs{Page::Graphics, Page::Controls, Page::Gameplay, Page::Mods};
#else
inline constexpr std::array kPages{Page::Online, Page::Trophies, Page::Friends, Page::Lobby, Page::Controls, Page::Gameplay,
                                   Page::Graphics, Page::Mods, Page::Switch};
#endif
#else
enum class Page { Display, Graphics, Gameplay, Online, Controls, Cheats };
inline constexpr Page kFrameSettingsPage = Page::Gameplay;
inline constexpr std::array kPages{Page::Display, Page::Graphics, Page::Gameplay,
                                   Page::Online,  Page::Controls, Page::Cheats};
#endif

struct PageList {
    std::array<Page, kPages.size()> pages{};
    size_t count = 0;
};

// The pages on offer: Online Play replaces the Cheats page, which is locked then, with the Online page.
constexpr PageList VisiblePages(bool online_play) {
    PageList list;
    for (const Page page : kPages) {
#ifdef DCP_SWITCH_OPENGL_ONLY
        (void)online_play; // PS4NX: the Online page is where Switch players turn it on
#else
        if (page == (online_play ? Page::Cheats : Page::Online)) {
            continue;
        }
#endif
        list.pages[list.count++] = page;
    }
    return list;
}

constexpr int PageIndex(const PageList& list, Page page) {
    for (size_t i = 0; i < list.count; ++i) {
        if (list.pages[i] == page) {
            return int(i);
        }
    }
    return -1;
}

// The index of the selected page, or of Controls when that page is no longer on offer.
constexpr int RecoverPage(const PageList& list, Page selected) {
    const int index = PageIndex(list, selected);
    return index >= 0 ? index : std::max(PageIndex(list, Page::Controls), 0);
}

constexpr const char* PageName(Page page) {
    switch (page) {
#ifdef DCP_SWITCH_OPENGL_ONLY
    case Page::Rankings: return "Rankings"; // PS4NX: short, so the Help tab still fits on the tab row
    case Page::Settings: return "Settings";
    case Page::Switch: return "System";
    case Page::Mods: return "Mods";
    case Page::Room: return "Chat";
    case Page::Friends: return "Friend list";
    case Page::Lobby: return "Lobby";
    case Page::Trophies: return "Trophies";
    case Page::Help: return "Help";
#endif
    case Page::Display: return "Display";
    case Page::Graphics: return "Graphics";
    case Page::Gameplay: return "Gameplay";
    case Page::Online: return "Online";
    case Page::Controls: return "Controls";
    case Page::Cheats: return "Cheats";
    }
    return "";
}

constexpr const char* PageNote(Page page) {
#ifdef DCP_SWITCH_OPENGL_ONLY
    // The PC notes point at the launcher, which the Switch build does not have.
    switch (page) {
    case Page::Switch: return "Saves to nx.ini on the SD card right away. Live changes apply immediately.";
    case Page::Mods: return "Each mod is a folder: switch/ps4nx/CUSA10209/mods/<mod name>/DRACRO.CPK/... Changes apply after a restart.";
    case Page::Room: return "Chat with the players in your online room. Messages also pop up during play.";
    case Page::Friends: return "";
    case Page::Rankings:
    case Page::Settings:
    case Page::Trophies: return "";
    case Page::Help: return "Settings manual. Move up and down to read each item.";
    case Page::Lobby:
        return "Lists your online name so players on other systems can send you a friend request, and shows who else is "
               "listed. It is not a room browser: play together after you are friends.";
    case Page::Display: return "";
    case Page::Graphics: return "Resolution changes apply after a restart.";
    case Page::Gameplay: return "";
    case Page::Online: return "Online name, friends and friend requests are managed in the launcher.";
    case Page::Controls: return "Saves to nx.ini on the SD card right away. Live changes apply immediately.";
    case Page::Cheats: return "Session only: nothing here is saved.";
    }
    return "";
#endif
    switch (page) {
    case Page::Display:
        return "Window size, Monitor and Graphics card are launcher-only: change them before pressing Play.";
    case Page::Graphics:
        return "Renderer, render resolution and texture filtering apply after a restart.";
    case Page::Gameplay:
        return "Language and Arachnophobia Safe Mode are launcher-only.";
    case Page::Online:
        return "Online name, friends and friend requests are managed in the launcher.";
    case Page::Controls:
        return "Keyboard bindings, port hotkeys and controller prompts are launcher-only.";
    case Page::Cheats:
        return "Session only: nothing here is saved to the launcher.";
    }
    return "";
}

inline constexpr int kDefaultWindowHeight = 1080;

inline constexpr char kRestartNote[] = "Some changes apply after a restart.";

// Live: the game reads it every frame. Restart: saved now, read once at the start.
enum class Apply { Live, Restart };

struct Choice {
    std::string_view value;
    std::string_view label;
};

inline constexpr Choice kOffOn[] = {{"0", "Off"}, {"1", "On"}};
inline constexpr Choice kHiddenShown[] = {{"0", "Hidden"}, {"1", "Shown"}};
inline constexpr Choice kRenderers[] = {
    {"auto", "Auto"},
    {"vulkan", "Vulkan"},
    {"opengl", "OpenGL (experimental)"},
#ifdef _WIN32
    {"d3d11", "Direct3D 11 (experimental)"},
#endif
};
#ifdef _WIN32
inline constexpr char kRendererHelp[] =
    "Vulkan is the supported renderer. OpenGL and Direct3D 11 are experimental. Direct3D 11 is intended mainly for "
    "Windows systems where Vulkan or OpenGL has problems. Auto uses OpenGL only when Vulkan cannot run.";
#else
inline constexpr char kRendererHelp[] =
    "Vulkan is the supported renderer. OpenGL is experimental. Auto uses OpenGL only when Vulkan cannot run.";
#endif
#ifdef DCP_SWITCH_OPENGL_ONLY
// Switch: the screen is at most 1080p; larger targets were only slower. PS4NX: 480p removed (the game's memory got
// overwritten with screen data at 480p: crashes on loading).
inline constexpr Choice kRenderResolutions[] = {{"native", "1080p"}, {"720p", "720p (default)"}};
#else
inline constexpr Choice kRenderResolutions[] = {{"native", "Native (1080p)"}, {"480p", "480p"},   {"720p", "720p"},
                                                {"1440p", "1440p"},           {"1800p", "1800p"}, {"4K", "4K"}};
#endif
inline constexpr Choice kAspectRatios[] = {{"16:9", "16:9 Original"},
                                           {"16:10", "16:10"},
                                           {"21:9", "21:9 Ultrawide"},
                                           {"32:9", "32:9 Super Ultrawide"},
                                           {"4:3", "4:3"},
                                           {"5:4", "5:4"}};
inline constexpr Choice kUpscaling[] = {{"0", "Off"}, {"1", "FSR 1"}};
inline constexpr Choice kAntiAliasing[] = {{"0", "Off"}, {"1", "SMAA"}};
inline constexpr Choice kDisplayModes[] = {{"windowed", "Windowed"}, {"borderless", "Borderless Fullscreen"}};
inline constexpr Choice kPresentations[] = {{"letterbox", "Letterbox"}, {"stretch", "Stretch"}};
#ifndef DCP_SWITCH_OPENGL_ONLY
inline constexpr Choice kAnisotropy[] = {{"0", "Game"}, {"2", "2x"}, {"4", "4x"}, {"8", "8x"}, {"16", "16x"}};
#endif
#ifdef DCP_SWITCH_OPENGL_ONLY
// Switch: the screen refreshes at 60 Hz.
inline constexpr Choice kFrameRates[] = {{"30", "30 FPS"}, {"60", "60 FPS (Original)"}};
#else
inline constexpr Choice kFrameRates[] = {{"30", "30 FPS"},   {"60", "60 FPS (Original)"}, {"90", "90 FPS"},
                                         {"120", "120 FPS"}, {"144", "144 FPS"},         {"165", "165 FPS"},
                                         {"240", "240 FPS"}, {"0", "Unlimited"}};
#endif
inline constexpr Choice kStrengths[] = {
    {"0", "0%"},   {"5", "5%"},   {"10", "10%"}, {"15", "15%"}, {"20", "20%"}, {"25", "25%"}, {"30", "30%"},
    {"35", "35%"}, {"40", "40%"}, {"45", "45%"}, {"50", "50%"}, {"55", "55%"}, {"60", "60%"}, {"65", "65%"},
    {"70", "70%"}, {"75", "75%"}, {"80", "80%"}, {"85", "85%"}, {"90", "90%"}, {"95", "95%"}, {"100", "100%"}};

inline constexpr Choice kMouseSensitivities[] = {{"25", "25%"}, {"30", "30%"}, {"35", "35%"}, {"40", "40%"}, {"45", "45%"}, {"50", "50%"}, {"55", "55%"}, {"60", "60%"}, {"65", "65%"}, {"70", "70%"}, {"75", "75%"}, {"80", "80%"}, {"85", "85%"}, {"90", "90%"}, {"95", "95%"}, {"100", "100%"}, {"105", "105%"}, {"110", "110%"}, {"115", "115%"}, {"120", "120%"}, {"125", "125%"}, {"130", "130%"}, {"135", "135%"}, {"140", "140%"}, {"145", "145%"}, {"150", "150%"}, {"155", "155%"}, {"160", "160%"}, {"165", "165%"}, {"170", "170%"}, {"175", "175%"}, {"180", "180%"}, {"185", "185%"}, {"190", "190%"}, {"195", "195%"}, {"200", "200%"}};

enum class Id {
    DisplayMode,
    VSync,
    AspectRatio,
    TrueUltrawide,
    Renderer,
    RenderResolution,
    Presentation,
    Upscaling,
    Sharpening,
    SharpeningStrength,
    AntiAliasing,
#ifndef DCP_SWITCH_OPENGL_ONLY
    TextureFiltering,
#endif
#ifndef DCP_SWITCH_OPENGL_ONLY
    SkipIntro,
    JapaneseNpcVoices,
#endif
    JapaneseMenuButtons,
    ControllerRumble,
    MouseControls,
    MouseSensitivity,
    FrameRate,
    FrameRateInTitle,
    ResolutionInTitle,
    FrameCounter,
    StorySkipOffer,
    TutorialSkipOffer,
    UnlockGallery,
    EnableBossBattle,
    UnlockLabyrinth,
    UnlockUltimateTower,
};

struct Setting {
    Id id;
    Page page;
    const char* key; ///< the dcp.ini line the launcher writes
    const char* label;
    const char* help;
    Apply apply;
    std::span<const Choice> choices;
    unsigned feature = 0; ///< DcpSettings::Feature the game build must support; 0: every build
};

inline constexpr Setting kSettings[] = {
    {Id::DisplayMode, Page::Display, "display_mode", "Display mode",
     "Borderless Fullscreen fills the monitor. F11 also switches it.", Apply::Live, kDisplayModes},
    {Id::VSync, Page::Display, "vsync", "VSync",
     "On prevents tearing. Off allows it, for the lowest latency and G-Sync/FreeSync.", Apply::Live, kOffOn},
    {Id::AspectRatio, Page::Display, "aspect_ratio", "Aspect Ratio",
     "The shape the game renders in. The saved window width follows it.", Apply::Restart,
     kAspectRatios, DcpSettings::RenderResolution},
    {Id::TrueUltrawide, Page::Display, "true_ultrawide", "True Ultrawide",
     "Experimental. Expands gameplay beyond 16:9. Some scenes may show unintended background elements. Available with "
     "21:9 and 32:9.",
     Apply::Restart, kOffOn, DcpSettings::TrueUltrawide},
    {Id::Renderer, Page::Graphics, "renderer", "Renderer",
     kRendererHelp,
     Apply::Restart, kRenderers},
#ifdef DCP_SWITCH_OPENGL_ONLY
    {Id::RenderResolution, Page::Graphics, "render_resolution", "Resolution",
     "Select the game resolution. The default is 720p.",
#else
    {Id::RenderResolution, Page::Graphics, "render_resolution", "Render resolution",
     "The resolution the game renders at. It is separate from the window size: the picture is scaled to the window. "
     "1440p and above need a powerful graphics card.",
#endif
     Apply::Restart, kRenderResolutions, DcpSettings::RenderResolution},
    {Id::Presentation, Page::Graphics, "presentation", "Presentation",
     "How the picture fits a window or display with a different aspect ratio.", Apply::Live, kPresentations},
    {Id::Upscaling, Page::Graphics, "fsr1", "Upscaling",
     "Enlarges the picture to a bigger window with AMD FidelityFX Super Resolution 1.", Apply::Live, kUpscaling},
    {Id::Sharpening, Page::Graphics, "rcas", "Sharpening",
     "Sharpens the final picture (AMD RCAS), alone or together with FSR 1 in a bigger window.", Apply::Live, kOffOn},
    {Id::SharpeningStrength, Page::Graphics, "rcas_strength", "Sharpening strength", "How strong the sharpening is.",
     Apply::Live, kStrengths},
    {Id::AntiAliasing, Page::Graphics, "smaa", "Anti-aliasing",
     "SMAA smooths jagged edges on the finished picture, at a small cost in speed.", Apply::Live, kAntiAliasing},
#ifndef DCP_SWITCH_OPENGL_ONLY
    {Id::TextureFiltering, Page::Graphics, "anisotropy", "Texture filtering",
     "Sharper textures seen at an angle. Game uses the game's own filtering.", Apply::Restart, kAnisotropy},
#endif
#ifndef DCP_SWITCH_OPENGL_ONLY
    {Id::SkipIntro, Page::Gameplay, "skip_intro", "Skip Intro",
     "Skips the startup logo and starts at the title screen.", Apply::Restart, kOffOn},
    {Id::JapaneseNpcVoices, Page::Gameplay, "dcp_japanese_npc_voices", "Japanese NPC Voices",
     "Use Japanese voices for NPCs, enemies and AI allies", Apply::Restart, kOffOn, DcpSettings::JapaneseNpcVoices},
#endif
    {Id::JapaneseMenuButtons, Page::Controls, "japanese_menu_buttons", "Japanese Menu Buttons",
     "Swaps Confirm and Cancel in the menus, as in the Japanese release. Combat controls do not change.", Apply::Restart, kOffOn},
    {Id::ControllerRumble, Page::Controls, "controller_rumble", "Controller Rumble",
     "Off disables controller vibration.", Apply::Live, kOffOn},
    {Id::MouseControls, Page::Controls, "mouse_controls", "Mouse Controls",
     "Enables mouse buttons, wheel and pointer controls during gameplay.", Apply::Live, kOffOn},
    {Id::MouseSensitivity, Page::Controls, "mouse_pointer_sensitivity", "Mouse Sensitivity",
     "Controls how fast mouse movement moves the game's pointer.", Apply::Live, kMouseSensitivities},
    {Id::FrameRate, kFrameSettingsPage, "frame_rate", "Frame rate",
     "60 FPS is the original game rate. Faster targets show the last frame again; game speed does not change.",
     Apply::Restart, kFrameRates},
    {Id::FrameRateInTitle, Page::Gameplay, "show_fps_title", "Frame rate in title",
     "Shows the frame rate in the window title.", Apply::Live, kOffOn},
    {Id::ResolutionInTitle, Page::Gameplay, "show_resolution_title", "Render resolution in title",
     "Shows the game's render resolution in the window title.", Apply::Live, kOffOn},
    {Id::FrameCounter, kFrameSettingsPage, "show_fps", "Frame counter",
     "Shows the frame rate and frame time in a corner of the game. F2 also switches it for this session.",
     Apply::Live, kHiddenShown},
    {Id::StorySkipOffer, Page::Gameplay, "story_skip_offer", "Story Skip Offer",
     "Offers the game's built-in story skip when creating a new character.", Apply::Restart, kOffOn},
    {Id::TutorialSkipOffer, Page::Gameplay, "tutorial_skip_offer", "Tutorial Skip Offer",
     "Lets new characters choose whether to begin the tutorial.", Apply::Restart, kOffOn},
    {Id::UnlockGallery, Page::Gameplay, "unlock_gallery", "Unlock Gallery",
     "Unlocks all Gallery content while enabled without changing save progress.", Apply::Restart, kOffOn,
     DcpSettings::UnlockGallery},
    {Id::EnableBossBattle, Page::Gameplay, "enable_boss_battle", "Enable Boss Battle",
     "Adds Boss Battle to the Dragon's Haven Inn menu, after Report adventurers. Applies the next time the Inn menu "
     "opens. Fights there never change campaign progress. Online, only the host needs this option.",
     Apply::Live, kOffOn, DcpSettings::BossBattle},
    {Id::UnlockLabyrinth, Page::Gameplay, "unlock_labyrinth", "Unlock Labyrinth of Chaos",
     "Opens the Labyrinth of Chaos as soon as the Stables are available. Floors, rewards and progress stay the game's own.",
     Apply::Restart, kOffOn},
    {Id::UnlockUltimateTower, Page::Gameplay, "unlock_ultimate_tower", "Unlock Ultimate + Tower of Mirages",
     "Lets the Temple change the difficulty to Ultimate as soon as the Stables are available. On Ultimate, the Stables "
     "lead to the Tower of Mirages. Nothing is marked as cleared. A character on Ultimate stays on it when this is "
     "turned Off: change back to Normal at the Temple first.",
     Apply::Restart, kOffOn},
};

#ifdef DCP_SWITCH_OPENGL_ONLY
// PC-only rows: window/monitor modes, the renderer choice (Switch is always GLES), window-title readouts, the mouse.
constexpr bool SwitchHidden(Id id) {
    switch (id) {
    case Id::DisplayMode:
    case Id::VSync:
    case Id::AspectRatio:
    case Id::TrueUltrawide:
    case Id::Renderer:
    case Id::FrameRate:     // PS4NX: removed; the game runs at its own 60 FPS
    case Id::FrameCounter:  // PS4NX: removed
    case Id::FrameRateInTitle:
    case Id::ResolutionInTitle:
    case Id::MouseControls:
    case Id::MouseSensitivity:
    // The OpenGL renderer has no FSR 1, RCAS or SMAA, and the 16:9 screen makes Presentation a no-op.
    case Id::Presentation:
    case Id::Upscaling:
    case Id::Sharpening:
    case Id::SharpeningStrength:
    case Id::AntiAliasing: return true;
#ifdef __SWITCH__
    case Id::StorySkipOffer:    // PS4NX: always offered (skip_offers.c)
    case Id::TutorialSkipOffer: return true;
#endif
    default: return false;
    }
}
#endif

constexpr const Setting& SettingOf(Id id) {
    return kSettings[size_t(id)];
}

constexpr bool SettingsInOrder() {
    for (size_t i = 0; i < std::size(kSettings); ++i) {
        if (size_t(kSettings[i].id) != i) {
            return false;
        }
    }
    return true;
}
static_assert(SettingsInOrder());

inline int ChoiceIndex(std::span<const Choice> choices, std::string_view value) {
    for (size_t i = 0; i < choices.size(); ++i) {
        if (choices[i].value == value) {
            return int(i);
        }
    }
    return -1;
}

inline int ChoiceIndex(const Setting& setting, std::string_view value) {
    return ChoiceIndex(setting.choices, value);
}

#ifdef DCP_SWITCH_OPENGL_ONLY
struct NxSetting {
    const char* env_key;
    const char* label;
    const char* help;
    Apply apply;
    std::span<const Choice> choices;
};

inline constexpr Choice kNxSafeChoices[] = {{"1", "Safe"}, {"0", "Performance"}};
inline constexpr Choice kNxGlModeChoices[] = {{"core", "Desktop GL"}, {"gles", "GLES 3.2"}};
inline constexpr Choice kNxAudioChoices[] = {{"sdl", "On"}, {"none", "Off"}};
inline constexpr Choice kNxBoostChoices[] = {{"1", "Boosted"}, {"0", "Stock"}};
inline constexpr Choice kNxPadMapChoices[] = {
    {"", "Default"},
    {"cross=b,circle=a", "Swap A / B"},
    {"cross=b,circle=a,square=y,triangle=x", "Swap A/B + X/Y"},
};
inline constexpr Choice kNxSchedChoices[] = {{"spread", "Spread"}, {"mapped", "Mapped"}, {"off", "Off"}};
inline constexpr Choice kNxGpuThreadChoices[] = {
    {"", "Default (48)"}, {"44:2", "High (44:2)"}, {"59:2", "Shared (59:2)"}, {"off", "Off"}};
inline constexpr Choice kNxRingChoices[] = {{"1", "On"}, {"0", "Off"}};
inline constexpr Choice kNxFrameDumpChoices[] = {{"0", "Off"}, {"300", "300f"}, {"600", "600f"}};

// Expose each of the player-facing nx.ini settings on its own tab.
constexpr bool NxSettingOffered(Page page, std::string_view key) {
    switch (page) {
    case Page::Controls: return key == "PAD_MAP" || key == "TOUCH_ABS" || key == "VOICE_PTT";
    case Page::Gameplay: return key == "VOICE" || key == "CHAT";
    case Page::Online: return key == "LOBBY_PICK";
    // PS4NX: V-Sync stays off, not offered. The performance diagnostic is here while the slowdowns are being chased.
    case Page::Switch: return key == "NX_BOOST" || key == "NX_PROFILE" || key == "DRAW_FAST" || key == "FRAME_AHEAD";
    case Page::Graphics: return key == "TEX_HALF";
    default: return false;
    }
}

inline constexpr Choice kNxTouchAbsChoices[] = {{"1", "On"}, {"0", "Off"}};
inline constexpr Choice kNxVoiceChoices[] = {{"0", "Off"}, {"1", "On"}};
// SDL gamepad buttons: left stick click, right stick click, minus.
inline constexpr Choice kNxVoicePttChoices[] = {{"ZL", "ZL"}, {"7", "L stick click"}, {"8", "R stick click"}, {"4", "Minus (-)"}};
inline constexpr Choice kNxCameraFollowChoices[] = {{"0", "Off"}, {"1", "On"}};
inline constexpr Choice kNxChatChoices[] = {{"1", "On"}, {"0", "Off"}};
inline constexpr Choice kNxTexHalfChoices[] = {{"1", "Optimized"}, {"0", "Original"}};
// PS4NX: which lobby to sign in to. The game's own crossplay option cannot be read on every game-data version, so the
// server is chosen here instead of guessed.
inline constexpr Choice kNxLobbyPickChoices[] = {{"official", "Official (with PC)"}, {"switch", "Switch only"}};
inline constexpr std::array<NxSetting, 22> kNxSettings{{
    {"LOBBY_PICK", "Online server",
     "Official: the PC port's server, with the PC and Android players. Switch only: our own server, where reported players can be blocked. Each server keeps its own friends and rooms.",
     Apply::Live, kNxLobbyPickChoices},
    {"TEX_HALF", "Big textures", "Optimized keeps the game's largest pictures (4096-pixel character and stage atlases) at half resolution: a quarter of the GPU memory, fewer freezes and missing pictures in long sessions. Original keeps them whole.",
     Apply::Restart, kNxTexHalfChoices},
    {"NX_SAFE", "Boot mode", "Performance enables faster ARM64/dynarec hooks. Safe disables them.",
     Apply::Restart, kNxSafeChoices},
    {"VSYNC", "V-Sync", "Paces OpenGL swap to display VSync. Off avoids frame-pacing sawtooth stalls.",
     Apply::Live, kOffOn},
    {"NX_BOOST", "CPU / GPU boost", "Overclocks CPU (1785 MHz), GPU and EMC for smoother framerate.",
     Apply::Live, kNxBoostChoices},
    {"NX_PROFILE", "Performance diagnostic", "Shows where each frame's time goes, under the frame counter.",
     Apply::Live, kOffOn},
    {"DRAW_FAST", "Fast drawing (test)", "Draws many small pictures in one go. Turn it off if pictures are missing or wrong.",
     Apply::Restart, kNxTouchAbsChoices},
    {"FRAME_AHEAD", "Build ahead (test)", "Prepares the next frame while this one is drawn. Turn it off if controls feel late or pictures flicker.",
     Apply::Restart, kNxTouchAbsChoices},
    {"PAD_MAP", "Face buttons", "Remaps Switch face buttons to PS4 Cross/Circle/Square/Triangle.",
     Apply::Live, kNxPadMapChoices},
    {"VOICE", "Voice chat", "Talk with the other Switch players of an online room through a USB-C or headset-jack microphone. PC players do not hear it.",
     Apply::Live, kNxVoiceChoices},
    {"CAMERA_FOLLOW", "Follow camera", "The camera keeps your own character in the middle, also online, instead of framing the whole party. Scripted scenes, boss introductions and one-screen places keep the game's camera.",
     Apply::Restart, kNxCameraFollowChoices},
    {"CHAT", "Chat", "Room chat with the other players of an online room. On, while voice chat is off: ZL once opens the keyboard to send a message, ZL twice quickly opens the chat window; messages pop up during play and over the sender. Off: no chat at all.",
     Apply::Live, kNxChatChoices},
    {"VOICE_PTT", "Chat & talk button", "Hold this button to talk while voice chat is on. The game does not see it then.",
     Apply::Live, kNxVoicePttChoices},
    {"TOUCH_ABS", "Touch pointer", "Touching the screen puts Rannie's pointer right under your finger. Off: dragging moves it like the PS4 touchpad.",
     Apply::Live, kNxTouchAbsChoices},
    {"GL_MODE", "OpenGL backend", "GLES 3.2 uses the lighter client/ES shader path for faster frames.",
     Apply::Restart, kNxGlModeChoices},
    {"AUDIO", "Audio output", "Disables Switch audio output for headless or silent testing.",
     Apply::Restart, kNxAudioChoices},
    {"NX_SCHED", "Thread scheduler", "Controls how emulated threads share Switch cores 0-2 and priorities.",
     Apply::Restart, kNxSchedChoices},
    {"NX_GPU_THREAD", "GPU thread", "Priority and core pinning for GpuCommandProcessor.",
     Apply::Restart, kNxGpuThreadChoices},
    {"NX_PERSISTENT_RING", "Persistent ring", "Keep vertex/uniform buffers mapped to skip CPU scans.",
     Apply::Restart, kNxRingChoices},
    {"FRAME_DUMP", "Frame dumps", "Saves BMP screenshots under logs/ at intervals.",
     Apply::Live, kNxFrameDumpChoices},
    {"STALL_DUMP", "Thread stall log", "Logs long HLE bridge stalls under logs/.",
     Apply::Restart, kOffOn},
    {"GL_DEBUG", "GL debug log", "Requests a synchronous OpenGL debug callback on init.",
     Apply::Restart, kOffOn},
}};
#endif

inline std::string Current(const DcpSettings::Values& v, Id id) {
    const auto flag = [](bool on) { return std::string(on ? "1" : "0"); };
    switch (id) {
    case Id::DisplayMode:
        return std::string(DcpGraphics::DisplayModeKeys[size_t(std::clamp(v.display_mode.load(), 0,
                                                                          int(DcpGraphics::DisplayModeCount) - 1))]);
    case Id::VSync: return flag(v.vsync);
    case Id::AspectRatio: return std::string(DcpGraphics::ParseAspectRatio(v.aspect_ratio).key);
    case Id::TrueUltrawide: return flag(v.true_ultrawide);
    case Id::Renderer:
        return std::string(DcpRenderer::ChoiceKeys[size_t(std::clamp(v.renderer.load(), 0, int(DcpRenderer::ChoiceCount) - 1))]);
    case Id::RenderResolution: return std::string(DcpGraphics::ParseRenderResolution(v.render_resolution));
    case Id::Presentation:
        return std::string(DcpGraphics::PresentationKeys[size_t(std::clamp(v.presentation.load(), 0,
                                                                           int(DcpGraphics::PresentationCount) - 1))]);
    case Id::Upscaling: return flag(v.fsr1);
    case Id::Sharpening: return flag(v.rcas);
    case Id::SharpeningStrength: return std::to_string(v.rcas_strength.load());
    case Id::AntiAliasing: return flag(v.smaa);
#ifndef DCP_SWITCH_OPENGL_ONLY
    case Id::TextureFiltering: return std::to_string(v.anisotropy.load());
#endif
#ifndef DCP_SWITCH_OPENGL_ONLY
    case Id::SkipIntro: return flag(v.skip_intro);
    case Id::JapaneseNpcVoices: return flag(v.japanese_npc_voices);
#endif
    case Id::JapaneseMenuButtons: return flag(v.japanese_menu_buttons);
    case Id::ControllerRumble: return flag(v.controller_rumble);
    case Id::MouseControls: return flag(v.mouse_controls);
    case Id::MouseSensitivity: return std::to_string(v.mouse_sensitivity.load());
    case Id::FrameRate: return std::to_string(v.frame_rate.load());
    case Id::FrameRateInTitle: return flag(v.show_fps_title);
    case Id::ResolutionInTitle: return flag(v.show_resolution_title);
    case Id::FrameCounter: return flag(v.show_fps);
    case Id::StorySkipOffer: return flag(v.story_skip_offer);
    case Id::TutorialSkipOffer: return flag(v.tutorial_skip_offer);
    case Id::UnlockGallery: return flag(v.unlock_gallery);
    case Id::EnableBossBattle: return flag(v.enable_boss_battle);
    case Id::UnlockLabyrinth: return flag(v.unlock_labyrinth);
    case Id::UnlockUltimateTower: return flag(v.unlock_ultimate_tower);
    }
    return {};
}

// Whether the running game build supports the setting; the menu shows no row for one it does not.
inline bool Available(const Setting& setting, const DcpSettings::Values& v) {
    return setting.feature == 0 || (v.features.load() & setting.feature) != 0;
}

// What the video core and the window read each frame. Only called for Live settings.
inline void ApplyLive(DcpSettings::Values& v, Id id, std::string_view value) {
    const bool on = value == "1";
    switch (id) {
    case Id::DisplayMode: v.display_mode = DcpGraphics::ParseDisplayMode(value); break;
    case Id::VSync: v.vsync = on; break;
    case Id::Presentation: v.presentation = DcpGraphics::ParsePresentation(value); break;
    case Id::Upscaling: v.fsr1 = on; break;
    case Id::Sharpening: v.rcas = on; break;
    case Id::SharpeningStrength: v.rcas_strength = DcpGraphics::ParseRcasStrength(std::atoi(std::string(value).c_str())); break;
    case Id::AntiAliasing: v.smaa = on; break;
    case Id::FrameRateInTitle: v.show_fps_title = on; break;
    case Id::ResolutionInTitle: v.show_resolution_title = on; break;
    case Id::FrameCounter: v.show_fps = on; break;
    case Id::ControllerRumble: v.controller_rumble = on; break;
    case Id::MouseControls: v.mouse_controls = on; break;
    case Id::MouseSensitivity: v.mouse_sensitivity = dcp_pointer_sensitivity_normalize(std::atoi(std::string(value).c_str())); break;
    case Id::EnableBossBattle: v.enable_boss_battle = on; break;
    case Id::AspectRatio:
    case Id::TrueUltrawide:
    case Id::Renderer:
    case Id::RenderResolution:
#ifndef DCP_SWITCH_OPENGL_ONLY
    case Id::TextureFiltering:
#endif
#ifndef DCP_SWITCH_OPENGL_ONLY
    case Id::SkipIntro:
    case Id::JapaneseNpcVoices:
#endif
    case Id::JapaneseMenuButtons:
    case Id::FrameRate:
    case Id::StorySkipOffer:
    case Id::TutorialSkipOffer:
    case Id::UnlockGallery:
    case Id::UnlockLabyrinth:
    case Id::UnlockUltimateTower: break;
    }
}

struct Outcome {
    bool changed = false;
    bool saved = true;
};

// The menu's settings over the running session: a Live choice changes the values the game reads and a Restart choice
// waits in pending_, shown as chosen but not applied. Both save to dcp.ini at once.
class Options {
public:
    explicit Options(DcpSettings::Values& values) : values_(values) {}

    std::string Shown(Id id) const {
        const std::string& pending = pending_[size_t(id)];
        return pending.empty() ? Current(values_, id) : pending;
    }

    bool Pending(Id id) const { return !pending_[size_t(id)].empty(); }

    bool RestartPending() const {
        for (const std::string& pending : pending_) {
            if (!pending.empty()) {
                return true;
            }
        }
        return false;
    }

    Outcome Choose(Id id, std::string_view value) {
        const Setting& setting = SettingOf(id);
        if (ChoiceIndex(setting, value) < 0 || Shown(id) == value) {
            return {};
        }
        if (setting.apply == Apply::Live) {
            ApplyLive(values_, id, value);
        } else {
            pending_[size_t(id)] = value == Current(values_, id) ? std::string() : std::string(value);
        }
        return {true, DcpSettings::SaveEntries(EntriesFor(setting, value))};
    }

    Outcome Step(Id id, int step) {
        const Setting& setting = SettingOf(id);
        const int next = dcp::menu::StepChoice(ChoiceIndex(setting, Shown(id)), int(setting.choices.size()), step);
        return next < 0 ? Outcome{} : Choose(id, setting.choices[size_t(next)].value);
    }

    Outcome Cycle(Id id) {
        const Setting& setting = SettingOf(id);
        const int next = dcp::menu::NextChoiceWrapping(ChoiceIndex(setting, Shown(id)), int(setting.choices.size()));
        return next < 0 ? Outcome{} : Choose(id, setting.choices[size_t(next)].value);
    }

private:
    // An aspect ratio also saves the window width that keeps the window the same height, as the launcher does.
    DcpSettings::Entries EntriesFor(const Setting& setting, std::string_view value) const {
        DcpSettings::Entries entries{{setting.key, std::string(value)}};
        if (setting.id == Id::AspectRatio) {
            const int height = values_.requested_height > 0 ? values_.requested_height.load() : kDefaultWindowHeight;
            entries.emplace_back("window_width",
                                 std::to_string(DcpGraphics::WindowWidthFor(height, DcpGraphics::ParseAspectRatio(value))));
        }
        return entries;
    }

    DcpSettings::Values& values_;
    std::array<std::string, std::size(kSettings)> pending_;
};

} // namespace DcpOptions
