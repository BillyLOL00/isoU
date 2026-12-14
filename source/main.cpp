#include <whb/proc.h>
#include <vpad/input.h>
#include <sysapp/launch.h>
#include <coreinit/screen.h>
#include <coreinit/cache.h>
#include <coreinit/memdefaultheap.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <dirent.h>
#include <sys/stat.h>
#include <vector>
#include <string>
#include <cstdio>
#include <cstring>
#include <algorithm>

#define NINTENDONT_FORWARDER_TID 0x0005000010102000ULL
#define VWII_MENU_TID            0x0005001010004000ULL

struct IsoEntry {
    std::string displayName;
    std::string nintendontPath;
    std::string formatTag;
    bool useUsb;
};

struct NIN_CFG {
    uint32_t Magicbytes;
    uint32_t Version;
    uint32_t Config;
    uint32_t VideoMode;
    uint32_t Language;
    char GamePath[255];
    char CheatPath[255];
    uint32_t MaxPads;
    uint32_t GameID;
    uint8_t MemCardBlocks;
    int8_t VideoScale;
    int8_t VideoOffset;
    uint8_t NetworkProfile;
    uint32_t WiiUGamepadSlot;
};
static_assert(sizeof(NIN_CFG) == 548, "Nintendont v11 config layout mismatch");

#define NIN_CFG_AUTO_BOOT   (1 << 7)
#define NIN_CFG_MEMCARDEMU  (1 << 3)
#define NIN_CFG_USB         (1 << 10)
#define NIN_CFG_WIIU_WIDE   (1 << 15)

void DrawTextBothScreens(uint32_t row, const char* text) {
    OSScreenPutFontEx(SCREEN_TV, 0, row, text);
    OSScreenPutFontEx(SCREEN_DRC, 0, row, text);
}

void FlipBuffers(void* tvBuf, size_t tvSize, void* drcBuf, size_t drcSize) {
    if (tvBuf) DCFlushRange(tvBuf, tvSize);
    if (drcBuf) DCFlushRange(drcBuf, drcSize);
    OSScreenFlipBuffersEx(SCREEN_TV);
    OSScreenFlipBuffersEx(SCREEN_DRC);
}

std::string ToLower(const std::string& str) {
    std::string out = str;
    std::transform(out.begin(), out.end(), out.begin(), ::tolower);
    return out;
}

bool FileExists(const std::string& path) {
    struct stat st;
    return (stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode));
}

std::string GetSupportedFormatTag(const std::string& filename) {
    std::string lower = ToLower(filename);
    if (lower.size() >= 5 && lower.substr(lower.size() - 5) == ".ciso") return "CISO";
    if (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".iso") return "ISO";
    if (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".gcm") return "GCM";
    return "";
}
void ScanDirectoryForGames(const std::string& fullDir, const std::string& relDir, bool useUsb, std::vector<IsoEntry>& list) {
    if (relDir != "/games" && FileExists(fullDir + "/sys/boot.bin")) {
        size_t lastSlash = relDir.find_last_of('/');
        std::string label = (lastSlash != std::string::npos) ? relDir.substr(lastSlash + 1) : relDir;
        list.push_back({label, relDir + "/", "FST", useUsb});
        return;
    }

    DIR* dir = opendir(fullDir.c_str());
    if (!dir) return;

    struct dirent* ent;
    while ((ent = readdir(dir)) != nullptr) {
        std::string name = ent->d_name;
        if (name == "." || name == "..") continue;

        std::string fullPath = fullDir + "/" + name;
        std::string relPath = relDir + "/" + name;

        struct stat st;
        if (stat(fullPath.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
            ScanDirectoryForGames(fullPath, relPath, useUsb, list);
        } else {
            std::string tag = GetSupportedFormatTag(name);
            if (!tag.empty()) {
                std::string lowerName = ToLower(name);
                if (lowerName == "disc2.iso" || lowerName == "disc2.gcm" || lowerName == "disc2.ciso") {
                    continue;
                }

                std::string label = name;
                if (lowerName == "game.iso" || lowerName == "game.gcm" || lowerName == "game.ciso") {
                    size_t lastSlash = relDir.find_last_of('/');
                    if (lastSlash != std::string::npos && lastSlash > 0) {
                        label = relDir.substr(lastSlash + 1);
                    }
                } else {
                    size_t dotPos = name.find_last_of('.');
                    if (dotPos != std::string::npos) {
                        label = name.substr(0, dotPos);
                    }
                }
                list.push_back({label, relPath, tag, useUsb});
            }
        }
    }
    closedir(dir);
}

bool WriteConfigFile(const std::string& path, const NIN_CFG& cfg) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    size_t written = fwrite(&cfg, 1, sizeof(NIN_CFG), f);
    fclose(f);
    return (written == sizeof(NIN_CFG));
}

bool WriteNintendontConfigs(const std::string& sdRoot, const std::string& usbRoot,
                            const IsoEntry& game) {
    NIN_CFG cfg;
    if (game.nintendontPath.size() >= sizeof(cfg.GamePath)) return false;

    memset(&cfg, 0, sizeof(NIN_CFG));

    cfg.Magicbytes = 0x01070CF6;
    cfg.Version = 0x0000000B;
    cfg.Config = NIN_CFG_AUTO_BOOT | NIN_CFG_MEMCARDEMU | NIN_CFG_WIIU_WIDE;
    if (game.useUsb) cfg.Config |= NIN_CFG_USB;
    cfg.VideoMode = 0;
    cfg.Language = 0xFFFFFFFF;
    cfg.MaxPads = 4;
    cfg.MemCardBlocks = 2;

    strncpy(cfg.GamePath, game.nintendontPath.c_str(), sizeof(cfg.GamePath) - 1);

    bool wroteSd = WriteConfigFile(sdRoot + "/nincfg.bin", cfg);
    bool wroteUsb = WriteConfigFile(usbRoot + "/nincfg.bin", cfg);

    return (wroteSd || wroteUsb);
}
int main(int argc, char **argv) {
    WHBProcInit();
    OSScreenInit();

    size_t tvBufferSize = OSScreenGetBufferSizeEx(SCREEN_TV);
    size_t drcBufferSize = OSScreenGetBufferSizeEx(SCREEN_DRC);

    void* tvBuffer = MEMAllocFromDefaultHeapEx(tvBufferSize, 0x100);
    void* drcBuffer = MEMAllocFromDefaultHeapEx(drcBufferSize, 0x100);

    OSScreenSetBufferEx(SCREEN_TV, tvBuffer);
    OSScreenSetBufferEx(SCREEN_DRC, drcBuffer);
    OSScreenEnableEx(SCREEN_TV, true);
    OSScreenEnableEx(SCREEN_DRC, true);

    std::vector<IsoEntry> games;
    std::string sdRoot = "fs:/vol/external01";
    std::string usbRoot = "fs:/vol/external02";
    ScanDirectoryForGames(sdRoot + "/games", "/games", false, games);
    ScanDirectoryForGames(usbRoot + "/games", "/games", true, games);

    std::sort(games.begin(), games.end(), [](const IsoEntry& a, const IsoEntry& b) {
        std::string aName = ToLower(a.displayName);
        std::string bName = ToLower(b.displayName);
        if (aName != bName) return aName < bName;
        return a.useUsb < b.useUsb;
    });

    int selected = 0;
    int scrollOffset = 0;
    const int maxVisible = 12;
    bool wasTouching = false;
    std::string statusMsg = "A: Boot Forwarder | X: Boot vWii Menu | HOME: Exit";

    VPADStatus vpadStatus;
    VPADReadError vpadError;
    VPADTouchData tpCalibrated;

    while (WHBProcIsRunning()) {
        VPADRead(VPAD_CHAN_0, &vpadStatus, 1, &vpadError);

        if (vpadError == VPAD_READ_SUCCESS && !games.empty()) {
            uint32_t pressed = vpadStatus.trigger;

            if (pressed & (VPAD_BUTTON_DOWN | VPAD_STICK_L_EMULATION_DOWN)) {
                selected = (selected + 1) % games.size();
            }
            if (pressed & (VPAD_BUTTON_UP | VPAD_STICK_L_EMULATION_UP)) {
                selected = (selected - 1 + games.size()) % games.size();
            }
            if (pressed & VPAD_BUTTON_R) {
                selected = std::min((int)games.size() - 1, selected + maxVisible);
            }
            if (pressed & VPAD_BUTTON_L) {
                selected = std::max(0, selected - maxVisible);
            }

            VPADGetTPCalibratedPoint(VPAD_CHAN_0, &tpCalibrated, &vpadStatus.tpNormal);
            if (tpCalibrated.touched && tpCalibrated.validity == VPAD_VALID) {
                if (!wasTouching) {
                    wasTouching = true;
                    int touchedRow = (tpCalibrated.y - 95) / 24;
                    int targetIdx = scrollOffset + touchedRow;
                    if (touchedRow >= 0 && touchedRow < maxVisible && targetIdx < (int)games.size()) {
                        selected = targetIdx;
                    }
                }
            } else {
                wasTouching = false;
            }

            if (pressed & (VPAD_BUTTON_A | VPAD_BUTTON_X)) {
                uint64_t tid = (pressed & VPAD_BUTTON_X) ? VWII_MENU_TID : NINTENDONT_FORWARDER_TID;
                if (WriteNintendontConfigs(sdRoot, usbRoot, games[selected])) {
                    statusMsg = "Booting " + games[selected].displayName + "...";
                    SYSLaunchTitle(tid);
                    break;
                } else {
                    statusMsg = "ERROR: Could not write nincfg.bin to SD or USB!";
                }
            }
        }

        if (!games.empty()) {
            if (selected < scrollOffset) scrollOffset = selected;
            else if (selected >= scrollOffset + maxVisible) scrollOffset = selected - maxVisible + 1;
        }

        OSScreenClearBufferEx(SCREEN_TV, 0x18103000);
        OSScreenClearBufferEx(SCREEN_DRC, 0x18103000);

        DrawTextBothScreens(0, "----------------------------------------------------");
        DrawTextBothScreens(1, "   IsoU v1.8  |  ISO / GCM / CISO / FST Loader      ");
        DrawTextBothScreens(2, "----------------------------------------------------");

        if (games.empty()) {
            DrawTextBothScreens(4, "No .iso, .gcm, .ciso, or FST games found in /games/!");
            DrawTextBothScreens(5, "Put games in sd:/games/ or usb:/games/");
        } else {
            int endIdx = std::min((int)games.size(), scrollOffset + maxVisible);
            for (int i = scrollOffset; i < endIdx; i++) {
                char line[128];
                snprintf(line, sizeof(line), "%s [%s %s] %s",
                         (i == selected) ? " >>" : "   ",
                         games[i].useUsb ? "USB" : "SD",
                         games[i].formatTag.c_str(),
                         games[i].displayName.c_str());
                DrawTextBothScreens(4 + (i - scrollOffset), line);
            }
            char footer[128];
            snprintf(footer, sizeof(footer), "Game %d/%d: %s:%s", selected + 1, (int)games.size(),
                     games[selected].useUsb ? "USB" : "SD", games[selected].nintendontPath.c_str());
            DrawTextBothScreens(17, footer);
        }

        DrawTextBothScreens(18, statusMsg.c_str());
        FlipBuffers(tvBuffer, tvBufferSize, drcBuffer, drcBufferSize);

        OSSleepTicks(OSMillisecondsToTicks(16));
    }

    if (tvBuffer) MEMFreeToDefaultHeap(tvBuffer);
    if (drcBuffer) MEMFreeToDefaultHeap(drcBuffer);
    OSScreenShutdown();
    WHBProcShutdown();
    return 0;
}
