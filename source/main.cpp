#include <whb/proc.h>
#include <whb/log.h>
#include <whb/log_console.h>
#include <whb/sdcard.h>
#include <vpad/input.h>
#include <sysapp/launch.h>
#include <coreinit/mcp.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <dirent.h>
#include <sys/stat.h>
#include <vector>
#include <string>
#include <cstdio>
#include <cstring>
#include <algorithm>

#define DEFAULT_NINTENDONT_TID 0x0005000010102000ULL

struct IsoEntry {
    std::string displayName;
    std::string nintendontPath;
    std::string formatTag;
};

struct NIN_CFG {
    uint32_t Magicbytes;
    uint32_t Version;
    uint32_t Config;
    uint32_t VideoMode;
    uint32_t Language;
    char GamePath[256];
    char CheatPath[256];
    uint32_t MaxPads;
    uint32_t GameID;
    uint8_t MemCardBlocks;
    int8_t VideoScale;
    int8_t VideoOffset;
    uint8_t NetworkProfile;
    uint32_t WiimoteStore[4];
    uint32_t Reserved[3];
} __attribute__((packed));

#define NIN_CFG_AUTO_BOOT   (1 << 0)
#define NIN_CFG_HID         (1 << 1)
#define NIN_CFG_MEMCARDEMU  (1 << 5)
#define NIN_CFG_WIIU_WIDE   (1 << 11)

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
    if (lower.size() >= 5 && lower.substr(lower.size() - 5) == ".ciso") {
        return "CISO";
    }
    if (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".iso") {
        return "ISO";
    }
    if (lower.size() >= 4 && lower.substr(lower.size() - 4) == ".gcm") {
        return "GCM";
    }
    return "";
}

uint64_t FindNintendontForwarderTID() {
    int32_t mcpHandle = MCP_Open();
    if (mcpHandle < 0) return DEFAULT_NINTENDONT_TID;

    uint64_t foundTid = 0;
    uint32_t count = 0;
    MCP_TitleListByAppType(mcpHandle, MCP_APP_TYPE_GAME, &count, nullptr, 0);

    if (count > 0) {
        std::vector<MCPTitleListType> titles(count);
        uint32_t outCount = 0;
        if (MCP_TitleListByAppType(mcpHandle, MCP_APP_TYPE_GAME, &outCount, titles.data(), count * sizeof(MCPTitleListType)) >= 0) {
            for (uint32_t i = 0; i < outCount; i++) {
                char metaPath[512];
                snprintf(metaPath, sizeof(metaPath), "%s/meta/meta.xml", titles[i].path);
                FILE* f = fopen(metaPath, "rb");
                if (f) {
                    char buf[2048] = {0};
                    fread(buf, 1, sizeof(buf) - 1, f);
                    fclose(f);
                    std::string xml(buf);
                    if (xml.find("Nintendont") != std::string::npos || xml.find("nintendont") != std::string::npos) {
                        foundTid = titles[i].titleId;
                        break;
                    }
                }
            }
        }
    }
    MCP_Close(mcpHandle);
    return (foundTid != 0) ? foundTid : DEFAULT_NINTENDONT_TID;
}
void ScanDirectoryForGames(const std::string& fullDir, const std::string& relDir, std::vector<IsoEntry>& list) {
    if (relDir != "/games" && FileExists(fullDir + "/sys/boot.bin")) {
        size_t lastSlash = relDir.find_last_of('/');
        std::string label = (lastSlash != std::string::npos) ? relDir.substr(lastSlash + 1) : relDir;
        list.push_back({label, relDir + "/", "FST"});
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
            ScanDirectoryForGames(fullPath, relPath, list);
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
                list.push_back({label, relPath, tag});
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

bool WriteNintendontConfigs(const std::string& sdRoot, const std::string& gameRelPath, bool& wroteUsb) {
    NIN_CFG cfg;
    memset(&cfg, 0, sizeof(NIN_CFG));

    cfg.Magicbytes = 0x01070CF6;
    cfg.Version = 0x0000000A;
    cfg.Config = NIN_CFG_AUTO_BOOT | NIN_CFG_HID | NIN_CFG_MEMCARDEMU | NIN_CFG_WIIU_WIDE;
    cfg.VideoMode = 0;
    cfg.Language = 0xFFFFFFFF;
    cfg.MaxPads = 4;
    cfg.MemCardBlocks = 2;

    strncpy(cfg.GamePath, gameRelPath.c_str(), sizeof(cfg.GamePath) - 1);

    bool wroteSd = WriteConfigFile(sdRoot + "/nincfg.bin", cfg);
    wroteUsb = WriteConfigFile("/vol/external02/nincfg.bin", cfg) || WriteConfigFile("usb:/nincfg.bin", cfg);

    return (wroteSd || wroteUsb);
}

void LaunchSelectedGame(const IsoEntry& game, const std::string& sdRoot, uint64_t forwarderTid) {
    WHBLogPrintf("\nSelected [%s]: %s", game.formatTag.c_str(), game.displayName.c_str());
    WHBLogConsoleDraw();

    bool wroteUsb = false;
    if (WriteNintendontConfigs(sdRoot, game.nintendontPath, wroteUsb)) {
        WHBLogPrintf("Saved nincfg.bin (SD: OK | FAT32 USB: %s)", wroteUsb ? "OK" : "Not Found");
        WHBLogPrintf("Booting Nintendont forwarder (%016llX)...", forwarderTid);
        WHBLogConsoleDraw();
        SYSLaunchTitle(forwarderTid);
    } else {
        WHBLogPrintf("ERROR: Could not write nincfg.bin to SD or USB!");
        WHBLogConsoleDraw();
    }
}
int main(int argc, char **argv) {
    WHBProcInit();
    WHBLogConsoleInit();

    WHBLogConsoleSetColor(0x181030FF);
    WHBLogPrintf("IsoU - Scanning SD (/games) for ISO, GCM, CISO & FST...");
    WHBLogConsoleDraw();

    std::vector<IsoEntry> games;
    std::string sdRoot;

    if (WHBMountSdCard()) {
        sdRoot = WHBGetSdCardMountPath();
        ScanDirectoryForGames(sdRoot + "/games", "/games", games);
    }

    uint64_t forwarderTid = FindNintendontForwarderTID();

    std::sort(games.begin(), games.end(), [](const IsoEntry& a, const IsoEntry& b) {
        return ToLower(a.displayName) < ToLower(b.displayName);
    });

    int selected = 0;
    int scrollOffset = 0;
    const int maxVisible = 14;
    bool needsRedraw = true;
    bool wasTouching = false;

    VPADStatus vpadStatus;
    VPADReadError vpadError;
    VPADTouchData tpCalibrated;

    while (WHBProcIsRunning()) {
        VPADRead(VPAD_CHAN_0, &vpadStatus, 1, &vpadError);

        if (vpadError == VPAD_READ_SUCCESS && !games.empty()) {
            uint32_t pressed = vpadStatus.trigger;

            if (pressed & (VPAD_BUTTON_DOWN | VPAD_STICK_L_EMULATION_DOWN)) {
                selected = (selected + 1) % games.size();
                needsRedraw = true;
            }
            if (pressed & (VPAD_BUTTON_UP | VPAD_STICK_L_EMULATION_UP)) {
                selected = (selected - 1 + games.size()) % games.size();
                needsRedraw = true;
            }
            if (pressed & VPAD_BUTTON_R) {
                selected = std::min((int)games.size() - 1, selected + maxVisible);
                needsRedraw = true;
            }
            if (pressed & VPAD_BUTTON_L) {
                selected = std::max(0, selected - maxVisible);
                needsRedraw = true;
            }

            VPADGetTPCalibratedPoint(VPAD_CHAN_0, &tpCalibrated, &vpadStatus.tpNormal);
            if (tpCalibrated.touched && tpCalibrated.validity == VPAD_VALID) {
                if (!wasTouching) {
                    wasTouching = true;
                    int touchedRow = (tpCalibrated.y - 110) / 22;
                    int targetIdx = scrollOffset + touchedRow;
                    if (touchedRow >= 0 && touchedRow < maxVisible && targetIdx < (int)games.size()) {
                        if (targetIdx == selected) {
                            LaunchSelectedGame(games[selected], sdRoot, forwarderTid);
                            break;
                        } else {
                            selected = targetIdx;
                            needsRedraw = true;
                        }
                    }
                }
            } else {
                wasTouching = false;
            }

            if (pressed & VPAD_BUTTON_A) {
                LaunchSelectedGame(games[selected], sdRoot, forwarderTid);
                break;
            }
        }

        if (needsRedraw) {
            if (!games.empty()) {
                if (selected < scrollOffset) {
                    scrollOffset = selected;
                } else if (selected >= scrollOffset + maxVisible) {
                    scrollOffset = selected - maxVisible + 1;
                }
            }

            for (int i = 0; i < 24; i++) {
                WHBLogPrintf("");
            }

            WHBLogPrintf("--------------------------------------------------");
            WHBLogPrintf("    IsoU v1.5  |  ISO / GCM / CISO / FST Loader   ");
            WHBLogPrintf("--------------------------------------------------");
            WHBLogPrintf("D-Pad/Touch: Select | A/Tap Again: Boot | HOME: Exit\n");

            if (games.empty()) {
                WHBLogPrintf("No .iso, .gcm, .ciso, or FST games in sd:/games/!");
                WHBLogPrintf("Example: sd:/games/GameName/game.iso");
            } else {
                int endIdx = std::min((int)games.size(), scrollOffset + maxVisible);
                for (int i = scrollOffset; i < endIdx; i++) {
                    if (i == selected) {
                        WHBLogPrintf(" >> [%s] %s", games[i].formatTag.c_str(), games[i].displayName.c_str());
                    } else {
                        WHBLogPrintf("    [%s] %s", games[i].formatTag.c_str(), games[i].displayName.c_str());
                    }
                }
                WHBLogPrintf("\nGame %d of %d | Path: %s", selected + 1, (int)games.size(), games[selected].nintendontPath.c_str());
            }

            WHBLogConsoleDraw();
            needsRedraw = false;
        }

        OSSleepTicks(OSMillisecondsToTicks(16));
    }

    WHBUnmountSdCard();
    WHBLogConsoleFree();
    WHBProcShutdown();
    return 0;
}
