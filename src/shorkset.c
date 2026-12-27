/*
    ######################################################
    ##             SHORK UTILITY - SHORKSET             ##
    ######################################################
    ## Main program logic                               ##
    ######################################################
    ## Licence: GNU GENERAL PUBLIC LICENSE Version 3    ##
    ######################################################
    ## Kali (links.sharktastica.co.uk)                  ##
    ######################################################
*/



#include "colours.h"
#include "general.h"
#include "shorkmenu.h"
#include "shorkset.h"

#include <fcntl.h>
#include <net/if.h>
#include <ifaddrs.h>
#include <sys/ioctl.h>
#include <libgen.h>
#include <linux/limits.h>
#include <math.h>
#include <linux/soundcard.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <sys/utsname.h>



Config CONFIG = {
    3840,
    1,
    "white",
    "0;37",
    "default",
    "/dev/input/mice",
    0,
    10,
    "imps2",
    "qwerty_en_us",
    "",
    0,
    "",
    SPLASH_PROG,
    40
};

int ANY_PBR_LOADED = 0;
char CONFONTS[MAX_FONTS][PATH_MAX] = {0};
int CONFONTS_COUNT = 0;
int EXIT_NO = 0;
char KERNEL_VER[KERNEL_VER_LEN] = {0};
char KEYMAPS[MAX_KEYMAPS][PATH_MAX] = {0};
int KEYMAPS_COUNT = 0;
int IS_FS_MODULES = 0;
int IS_INP_MODULES = 0;
int IS_NET_MODULES = 0;
int IS_PBR_MODULES = 0;
int IS_SND_MODULES = 0;
int IS_STR_MODULES = 0;
int IS_VESAFB = 0;
int IS_VGA16FB = 0;
ModuleDevice MODULE_DEVS[MAX_MODULE_DEVS_ENTRIES] = {0};
ModuleEntry MODULES[MAX_MODULES_ENTRIES] = {0};
int MODULE_DEVS_NO = 0;
int MODULES_NO = 0;
NetIfEntry NET_IFS[MAX_NET_IFS_ENTRIES] = {0};
int NET_IFS_NO = 0;



#ifdef FB
/**
 * Appends a heading and list of VBE modes of a given type to the given
 * menu. Adds nothing if no modes found.
 * @param menu Menu to append to
 * @param menuSize Menu's current size
 * @param heading Text for the static menu item above the appended section
 * @param type What type of VBE mode to get
 * @return Menu's updated size
 */
int appendVBESection(MenuItem *menu, int menuSize, const char *heading,
    VBE_MODE_TYPE type)
{
    int count = 0;
    VBEMode *modes = getVBEModes(type, &count);
    if (!modes || count <= 0)
        return menuSize;

    MenuItem head = { "", "", NULL, NULL, 1, 1 };
    snprintf(head.name, MENU_ITEM_NAME_LEN, "%s", heading);
    menu[menuSize++] = head;

    for (int i = 0; i < count; i++)
    {
        MenuItem item = { "", "", NULL, NULL, 1, 0 };
        snprintf(item.id, MENU_ITEM_ID_LEN, "%d", modes[i].vga);

        // VBE text mode
        if (type == VMT_TEXT)
            snprintf(item.name, MENU_ITEM_NAME_LEN, "%dx%d (%d)",
                modes[i].x, modes[i].y, modes[i].vga);
        // VBE2+ resolution
        else
            snprintf(item.name, MENU_ITEM_NAME_LEN, "%dx%d@%d (%d)",
                modes[i].x, modes[i].y, modes[i].bpp, modes[i].vga);

        menu[menuSize++] = item;
    }

    free(modes);
    return menuSize;
}
#endif



/**
 * Applies the selected colour to core system files
 * @param ascii Selected colour's ANSI escape code value
 */
void applyFontColFiles(char *ansi)
{
    char cmd[256];

    // Write to /etc/profile
    snprintf(cmd, 256, "sed -i 's|\\\\033\\[[0-9;]*m|\\\\033[%sm|g' /etc/profile", ansi);
    system(cmd);

    // Write to etc/init.d/rc
    snprintf(cmd, 256, "sed -i 's|\\\\033\\[[0-9;]*m|\\\\033[%sm|g' /etc/init.d/rc", ansi);
    system(cmd);

    // Write to terminfo.src
    //snprintf(cmd, 256, "sed -i 's|\\\\E\\[[0-9;]*m|\\\\E[%sm|g' /usr/share/terminfo/src/terminfo.src", ascii);
    //system(cmd);

    // Rebuild terminfo
    //system("tic -x -1 -o /usr/share/terminfo /usr/share/terminfo/src/terminfo.src");
}

/**
 * Applies the selected colour to all virtual terminals
 * @param ascii Selected colour's ANSI escape code value
 */
void applyFontColTtys(char *ansi)
{
    // TODO: dynamically get number of TTYs
    // SHORK 486 always has 3 at least...
    for (int t = 1; t <= 3; t++)
    {
        char ttyPath[32];
        snprintf(ttyPath, sizeof(ttyPath), "/dev/tty%d", t);

        int tty = open(ttyPath, O_WRONLY | O_NOCTTY);
        if (tty < 0)
            continue;

        dprintf(tty, "\033[%sm", ansi);
        close(tty);
    }
}

/**
 * Applies the select volume level to /dev/mixer
 * @param level 
 */
void applyVolume(int level)
{
    level = getHWVolume(level);
    int mixerFD = open("/dev/mixer", O_WRONLY);
    if (mixerFD >= 0)
    {
        int vol = (level << 8) | level;
        if (ioctl(mixerFD, SOUND_MIXER_WRITE_VOLUME, &vol) < 0)
        {
            EXIT_MSG = strdup("ERROR: I/O error with SOUND_MIXER_WRITE_VOLUME when trying to apply new volume level");
            exit(1);
        }
        if (ioctl(mixerFD, SOUND_MIXER_WRITE_PCM, &vol) < 0)
        {
            EXIT_MSG = strdup("ERROR: I/O error with SOUND_MIXER_WRITE_PCM when trying to apply new volume level");
            exit(1);
        }
        close(mixerFD);
    }
    else
    {
        EXIT_MSG = strdup("ERROR: could not open /dev/mixer when trying to apply new volume level");
        exit(1);
    }
}

/** 
 * Gets the current resolution in SHORK's bootloader configuration file.
 */
void getCurrRes(void)
{
    CONFIG.dispRes = -1;

    // Find and select a bootloader cfg file
    const char *cfg = NULL;
    for (int i = 0; i < CFG_PATHS_LEN; i++)
    {
        if (access(CFG_PATHS[i], F_OK) == 0)
        {
            cfg = CFG_PATHS[i];
            break;
        }
    }

    // If no cfg found, time to exit...
    if (!cfg)
    {
        EXIT_MSG = strdup("ERROR: no valid bootloader configuration file "
            "was found");
        exit(1);
    }

    // Open stream to cfg
    FILE *stream = fopen(cfg, "r");
    if (!stream)
    {
        EXIT_MSG = strdup("ERROR: failed to open bootloader configuration "
            "file");
        exit(1);
    }

    // Find and extract the "vga=" parameter's values
    char *line = NULL;
    size_t cap = 0;
    while (getline(&line, &cap, stream) != -1)
    {
        char *needle = strstr(line, "vga=");
        if (!needle)
            continue;

        char *val = needle + 4;
        if (strncmp(val, "ask", 3) == 0 || strncmp(val, "normal", 6) == 0)
            CONFIG.dispRes = 3840;
        else
            CONFIG.dispRes = (int)strtol(val, NULL, 10);
        break;
    }
    free(line);
    fclose(stream);

    // Catch if unsuccessful
    if (CONFIG.dispRes == -1)
    {
        EXIT_MSG = strdup("ERROR: unable to determine the current "
            "resolution from bootloader configuration file");
        exit(1);
    }
}

/**
 * Looks for framebuffer drivers to set IS_VESAFB and IS_VGA16FB.
 * @return 1 if either IS_VESAFB or IS_VGA16FB =1; 0 if both =0
 */
int getFBDrivers(void)
{
    struct stat st;

    IS_VESAFB = (
        stat("/sys/bus/platform/drivers/vesa-framebuffer", &st) == 0 &&
        S_ISDIR(st.st_mode)) ? 1 : 0;

    IS_VGA16FB = (
        stat("/sys/bus/platform/drivers/vga16fb", &st) == 0 &&
        S_ISDIR(st.st_mode)) ? 1 : 0;

    return IS_VESAFB || IS_VGA16FB;
}

/**
 * Converts a human-readible volume percent (0-100%) to a value the OSS API
 * expects. 
 * @param pct Human-readible volume percentage (0-100)
 * @return Logarithmic volume level for OSS API
 */
int getHWVolume(int pct)
{
    if (pct <= 0)
        return 0;
    if (pct > 100)
        return 100;

    double hw = 100.0 + 12.5 * log2(pct / 100.0);
    if (hw < 50)
        hw = 50;
    return (int)(hw + 0.5);
}

/**
 * Loads the Linux kernel version into KERNEL_VER.
 */
void getKernelVer(void)
{
    struct utsname un;
    if (uname(&un) != 0)
    {
        EXIT_MSG = strdup("ERROR: could not get Linux kernel version");
        exit(1);
    }

    strncpy(KERNEL_VER, un.release, KERNEL_VER_LEN - 1);
    KERNEL_VER[KERNEL_VER_LEN - 1] = '\0';
}

/**
 * Returns a list of loaded Linux modules.
 * @return Initialised LoadedModules struct containing an array of module
 *         names and how many were found.
 */
LoadedModules getLoadedModules(void)
{
    LoadedModules result;
    result.count = 0;

    FILE *stream = fopen("/proc/modules", "r");
    if (!stream)
    {
        EXIT_MSG = strdup("ERROR: could not access /proc/modules");
        exit(1);
    }

    char buffer[PATH_MAX];
    while (fgets(buffer, PATH_MAX, stream))
    {
        if (result.count >= MAX_MODULES_ENTRIES)
            break;

        char name[128];
        if (sscanf(buffer, "%127s", name) != 1)
            continue;

        size_t len = strlen(name);
        if (len >= MODULE_NAME_LEN)
            continue;

        strcpy(result.modules[result.count], name);
        result.count++;
    }

    return result;
}

/**
 * Get the ModuleEntry that corresponds to the given module name.
 * @param name Module name to find
 * @return Pointer to the correct ModuleEntry; NULL if not found
 */
ModuleEntry *getModuleFromName(const char *name)
{
    for (int i = 0; i < MODULES_NO; i++)
        if (strcmp(name, MODULES[i].name) == 0)
            return &MODULES[i];
    return NULL;
}

/**
 * Gets if the "vga16fb.force" is used in the bootloader config file.
 * @return 1 if found; 0 if not
 */
int getVGAFB16ForcePresent(void)
{
    // Find and select a bootloader cfg file
    const char *cfg = NULL;
    for (int i = 0; i < CFG_PATHS_LEN; i++)
    {
        if (access(CFG_PATHS[i], F_OK) == 0)
        {
            cfg = CFG_PATHS[i];
            break;
        }
    }

    // If no cfg found, time to exit...
    if (!cfg)
    {
        EXIT_MSG = strdup("ERROR: no valid bootloader configuration file "
            "was found");
        exit(1);
    }

    // Open stream to cfg
    FILE *stream = fopen(cfg, "r");
    if (!stream)
    {
        EXIT_MSG = strdup("ERROR: failed to open bootloader configuration "
            "file");
        exit(1);
    }


    // Finds the "vga16fb.force" parameter
    int forcePresent = 0;
    char *line = NULL;
    size_t cap = 0;
    while (getline(&line, &cap, stream) != -1)
    {
        if (strstr(line, "vga16fb.force") != NULL)
        {
            forcePresent = 1;
            break;
        }
    }
    free(line);
    fclose(stream);

    return forcePresent;
}

/**
 * Loads shorkset.conf's values into CONFIG.
 */
void loadConf(void)
{
    FILE *stream = fopen(DOT_CONF, "r");
    if (stream)
    {
        // Buffer size has to be PATH_MAX for FONT_PSF and KEYMAP, and +15 to
        // take into account the variable and null terminator
        char buffer[PATH_MAX + 15];
        while (fgets(buffer, sizeof(buffer), stream))
        {
            buffer[strcspn(buffer, "\r\n")] = '\0';

            char *value = strchr(buffer, '=');
            if (!value)
                continue;

            value++;
            if (*value == '"')
            {
                value++;
                char *end = strrchr(value, '"');
                if (end) *end = '\0';
            }
   
            if (strncmp(buffer, "DISP_RES=", 9) == 0)
                CONFIG.dispRes = atoi(value);
            else if (strncmp(buffer, "DYN_SWAP_ENABLED=", 17) == 0)
                CONFIG.dynSwapEnabled = atoi(value);
            else if (strncmp(buffer, "FONT_COL_NAME=", 14) == 0)
                snprintf(CONFIG.fontColName, CONFIG_FONT_COL_NAME_LEN, "%s", value);
            else if (strncmp(buffer, "FONT_COL_ANSI=", 14) == 0)
                snprintf(CONFIG.fontColANSI, CONFIG_FONT_COL_ANSI_LEN, "%s", value);
            else if (strncmp(buffer, "FONT_PSF=", 9) == 0)
                snprintf(CONFIG.fontPSF, PATH_MAX, "%s", value);
            else if (strncmp(buffer, "GPM_DEV=", 8) == 0)
                snprintf(CONFIG.gpmDev, PATH_MAX, "%s", value);
            else if (strncmp(buffer, "GPM_ENABLED=", 12) == 0)
                CONFIG.gpmEnabled = atoi(value);
            else if (strncmp(buffer, "GPM_RESP=", 9) == 0)
                CONFIG.gpmResp = atoi(value);
            else if (strncmp(buffer, "GPM_TYPE=", 9) == 0)
                snprintf(CONFIG.gpmType, CONFIG_GPM_TYPE_LEN, "%s", value);
            else if (strncmp(buffer, "KEYMAP=", 7) == 0)
                snprintf(CONFIG.keymap, PATH_MAX, "%s", value);
            else if (strncmp(buffer, "MODULES=", 7) == 0)
                snprintf(CONFIG.modules, CONFIG_MODULES_LEN, "%s", value);
            else if (strncmp(buffer, "NET_ENABLED=", 12) == 0)
                CONFIG.netEnabled = atoi(value);
            else if (strncmp(buffer, "NET_IFS=", 8) == 0)
                snprintf(CONFIG.netIfs, CONFIG_NET_IFS_LEN, "%s", value);
            else if (strncmp(buffer, "SPLASH_TYPE=", 12) == 0)
                CONFIG.splashType = atoi(value);
            else if (strncmp(buffer, "VOLUME=", 7) == 0)
                CONFIG.volume = atoi(value);
        }
        fclose(stream);

        // Validate integer values and reset to default if needed
        if (CONFIG.dispRes < 0)
            CONFIG.dispRes = 3840;
        if (CONFIG.netEnabled != 0 && CONFIG.netEnabled != 1)
            CONFIG.netEnabled = 0;
        if (CONFIG.volume < 0 || CONFIG.volume > 100)
            CONFIG.volume = 40;

        // Check for any PCMCIA bridge driver so ANY_PBR_LOADED can be
        // updated if needed
        char modulesCopy[CONFIG_MODULES_LEN];
        snprintf(modulesCopy, CONFIG_MODULES_LEN, "%s", CONFIG.modules);
        char *tok = strtok(modulesCopy, ",");
        while (tok)
        {
            for (int i = 0; i < PCMCIA_BRIDGES_LEN; i++)
                if (strcmp(tok, PCMCIA_BRIDGES[i]) == 0)
                    ANY_PBR_LOADED = 1;
            tok = strtok(NULL, ",");
        }
    }
    else
    {
        size_t extMsgLen = 48 + strlen(DOT_CONF);
        EXIT_MSG = malloc(extMsgLen);
        snprintf(EXIT_MSG, extMsgLen, "ERROR: failed to load %s", DOT_CONF);
        exit(1);
    }
}

/**
 * Loads the contents of the CONFONTS_DIR directory.
 * @return 1 if CONFONTS_DIR exists and not empty; 0 if doesn't exist or is
 *         empty
 */
int loadConFonts(void)
{
    struct stat st;
    if (stat(CONFONTS_DIR, &st) != 0 || !S_ISDIR(st.st_mode))
        return 0;

    DIR *dir = opendir(CONFONTS_DIR);
    if (!dir)
    {
        size_t extMsgLen = 48 + strlen(CONFONTS_DIR);
        EXIT_MSG = malloc(extMsgLen);
        snprintf(EXIT_MSG, extMsgLen, "ERROR: could not access %s", CONFONTS_DIR);
        exit(1);
    }

    CONFONTS_COUNT = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL)
    {
        if (entry->d_name[0] == '.')
            continue;
        if (CONFONTS_COUNT >= MAX_FONTS)
            break;
            
        snprintf(CONFONTS[CONFONTS_COUNT], PATH_MAX, "%s/%s", CONFONTS_DIR, entry->d_name);
        CONFONTS_COUNT++;
    }
    closedir(dir);

    qsort(CONFONTS, CONFONTS_COUNT, PATH_MAX, natCmp);
    return CONFONTS_COUNT > 0;
}

/**
 * Loads the contents of the KEYMAPS_DIR directory.
 * @return 1 if KEYMAPS_DIR exists and not empty; 0 if doesn't exist or is
 *         empty
 */
int loadKeymaps(void)
{
    struct stat st;
    if (stat(KEYMAPS_DIR, &st) != 0 || !S_ISDIR(st.st_mode))
        return 0;

    DIR *dir = opendir(KEYMAPS_DIR);
    if (!dir)
    {
        size_t extMsgLen = 48 + strlen(KEYMAPS_DIR);
        EXIT_MSG = malloc(extMsgLen);
        snprintf(EXIT_MSG, extMsgLen, "ERROR: could not access %s", KEYMAPS_DIR);
        exit(1);
    }

    KEYMAPS_COUNT = 0;
    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL)
    {
        if (entry->d_name[0] == '.')
            continue;
        if (KEYMAPS_COUNT >= MAX_KEYMAPS)
            break;
            
        snprintf(KEYMAPS[KEYMAPS_COUNT], PATH_MAX, "%s/%s", KEYMAPS_DIR, entry->d_name);
        KEYMAPS_COUNT++;
    }
    closedir(dir);

    qsort(KEYMAPS, KEYMAPS_COUNT, PATH_MAX, natCmp);
    return KEYMAPS_COUNT > 0;
}

/**
 * Loads the contents of module-devices.csv into MODULE_DEVS.
 * @returns 1 if successful; 0 if not
 */
int loadModuleDevices(void)
{
    // If no modules are found, no point loading this...
    if (MODULES_NO == 0)
        return 0;

    // Load csv file
    FILE *stream;
    if (fileExists(MODULE_DEVS_CSV_PATH))
        stream = fopen(MODULE_DEVS_CSV_PATH, "r");
    else
        return 0;

    // Load csv into buffer
    static char buffer[CSV_BUFFER];
    size_t n = fread(buffer, 1, sizeof(buffer) - 1, stream);
    fclose(stream);
    buffer[n] = '\0';

    char *p = buffer;

    // Skip header line
    while (*p && *p != '\n')
        p++;
    if (*p == '\n')
        p++;

    MODULE_DEVS_NO = 0;
    while (*p && MODULE_DEVS_NO < MAX_MODULE_DEVS_ENTRIES)
    {
        char *line = p;

        // Find end of line
        while (*p && *p != '\n')
            p++;
        if (*p == '\n')
        {
            *p = '\0';
            p++;
        }

        if (*line == '\0')
            continue;

        // Load line
        char *fields[2];
        int fieldCount = loadCSVLine(line, fields, 2);

        // Check if malformed line/parsing
        if (fieldCount < 2)
            continue;

        int fieldExists = 0;
        for (int i = 0; i < MODULES_NO; i++)
        {
            if (strcmp(fields[0], MODULES[i].name) == 0)
            {
                fieldExists = 1;
                break;
            }
        }

        if (fieldExists)
        {
            // Input line into entries
            snprintf(MODULE_DEVS[MODULE_DEVS_NO].mod, MODULE_NAME_LEN, "%s",
                fields[0]);
            snprintf(MODULE_DEVS[MODULE_DEVS_NO].dev, MODULE_DESC_LEN, "%s",
                fields[1]);
            MODULE_DEVS_NO++;
        }
    }

    return 1;
}

/**
 * Loads the contents of modules.csv into MODULES.
 * @returns 1 if successful; 0 if not
 */
int loadModules(void)
{
    // Load csv file
    FILE *stream;
    if (fileExists(MODULES_CSV_PATH))
        stream = fopen(MODULES_CSV_PATH, "r");
    else
        return 0;

    // Load csv into buffer
    static char buffer[CSV_BUFFER];
    size_t n = fread(buffer, 1, sizeof(buffer) - 1, stream);
    fclose(stream);
    buffer[n] = '\0';

    char *p = buffer;

    // Skip header line
    while (*p && *p != '\n')
        p++;
    if (*p == '\n')
        p++;

    MODULES_NO = 0;
    while (*p && MODULES_NO < MAX_MODULES_ENTRIES)
    {
        char *line = p;

        // Find end of line
        while (*p && *p != '\n')
            p++;
        if (*p == '\n')
        {
            *p = '\0';
            p++;
        }

        if (*line == '\0')
            continue;

        // Load line
        char *fields[5];
        int fieldCount = loadCSVLine(line, fields, 5);

        // Check if malformed line/parsing
        if (fieldCount < 5)
            continue;

        char modulePath[PATH_MAX];
        snprintf(modulePath, PATH_MAX, "%s/%s/%s", MODULES_DIR, KERNEL_VER,
            fields[1]);

        if (fileExists(modulePath))
        {
            // Input line into entries
            MODULES[MODULES_NO].name = fields[0];
            MODULES[MODULES_NO].category = fields[2];
            MODULES[MODULES_NO].bus = fields[3];
            MODULES[MODULES_NO].description = fields[4];

            // Flag which driver categories were sound
            if (!IS_FS_MODULES && strcmp(fields[2], "fs") == 0)
                IS_FS_MODULES = 1;
            else if (!IS_INP_MODULES && strcmp(fields[2], "inp") == 0)
                IS_INP_MODULES = 1;
            else if (!IS_NET_MODULES && strcmp(fields[2], "net") == 0)
                IS_NET_MODULES = 1;
            else if (!IS_PBR_MODULES && strcmp(fields[2], "pbr") == 0)
                IS_PBR_MODULES = 1;
            else if (!IS_SND_MODULES && strcmp(fields[2], "snd") == 0)
                IS_SND_MODULES = 1;
            else if (!IS_STR_MODULES && strcmp(fields[2], "str") == 0)
                IS_STR_MODULES = 1;
            MODULES_NO++;
        }

    }

    return 1;
}

/**
 * Loads a list of network interfaces and their up/down status in NET_IFS.
 * @returns 1 if successful; 0 if not
 */
int loadNetIfs(void)
{
    struct ifaddrs *ifs;
    struct ifaddrs *currIF;

    // Make sure NET_IFS is empty if refreshing
    if (NET_IFS_NO > 0)
    {
        memset(NET_IFS, 0, sizeof(NET_IFS));
        NET_IFS_NO = 0;
    }

    if (getifaddrs(&ifs) == -1)
        return 0;

    for (currIF = ifs; currIF && NET_IFS_NO < MAX_NET_IFS_ENTRIES;
        currIF = currIF->ifa_next)
    {
        if (!currIF->ifa_name)
            continue;

        // Skip loopback
        if (strcmp(currIF->ifa_name, "lo") == 0)
            continue;

        // Duplicate check
        int isDup = 0;
        for (int i = 0; i < NET_IFS_NO; i++)
        {
            if (strncmp(NET_IFS[i].name, currIF->ifa_name,
                NET_IF_NAME_LEN) == 0)
            {
                isDup = 1;
                break;
            }
        }
        if (isDup)
            continue;

        // Copy if name
        strncpy(NET_IFS[NET_IFS_NO].name, currIF->ifa_name,
            NET_IF_NAME_LEN - 1);
        NET_IFS[NET_IFS_NO].name[NET_IF_NAME_LEN - 1] = '\0';

        // Set up/down status
        int adminUp = (currIF->ifa_flags & IFF_UP) ? 1 : 0;
        int carrierUp = 0;
        if (adminUp)
        {
            char carrierPath[PATH_MAX];
            snprintf(carrierPath, PATH_MAX, "/sys/class/net/%s/carrier",
                currIF->ifa_name);

            FILE *stream = fopen(carrierPath, "r");
            if (stream)
            {
                int carrierStatus = fgetc(stream);
                fclose(stream);
                carrierUp = (carrierStatus == '1');
            }
        }
        NET_IFS[NET_IFS_NO].up = adminUp && carrierUp;

        NET_IFS_NO++;
    }
    freeifaddrs(ifs);

    return 1;
}

/**
 * Saves the selected resolution to SHORK's bootloader configuration file.
 * @param itm Selected resolution's menu item
 * @param skipMsg Flags if the end message screen should be skipped
 */
void saveDispRes(MenuItem itm, int skipMsg)
{
    if (!skipMsg && strcmp(CONFIG.fontPSF, "default") != 0 &&
        CONFIG.dispRes >= 3840 && !printYesNoScreen(
            itm.name,
            "You have previously selected a PSF font, which has its own "
                "text mode. If you continue selecting this text mode "
                "resolution, it will override your chosen font. Do you "
                "wish to continue?"))
        return;
    
    // Find and select a bootloader cfg file
    const char *cfg = NULL;
    for (int i = 0; i < CFG_PATHS_LEN; i++)
    {
        if (access(CFG_PATHS[i], F_OK) == 0)
        {
            cfg = CFG_PATHS[i];
            break;
        }
    }

    // If no cfg found, time to exit...
    if (!cfg)
    {
        EXIT_MSG = strdup("ERROR: no valid bootloader configuration file"
            "was found");
        exit(1);
    }

    // Open stream to cfg
    FILE *stream = fopen(cfg, "r");
    if (!stream)
    {
        EXIT_MSG = strdup("ERROR: failed to open bootloader configuration "
            "file");
        exit(1);
    }

    // Get cfg's contents length
    fseek(stream, 0, SEEK_END);
    size_t size = ftell(stream);
    rewind(stream);

    // Read cfg into buffer
    char *buffer = malloc(size + 1);
    fread(buffer, 1, size, stream);
    buffer[size] = '\0';
    fclose(stream);

    // Ensure vga param is in the buffer
    char *vgaNeedle = strstr(buffer, "vga=");
    if (!vgaNeedle)
    {
        EXIT_MSG = strdup("ERROR: bootloader configuration missing the \"vga\" kernel parameter");
        free(buffer);
        exit(1);
    }

    // Get end of where we need to patch
    char *end = vgaNeedle + 4;
    while (*end && *end != ' ' && *end != '\n')
        end++;

    // Assemble the patch and result string
    char mode[5];
    int modeLen = snprintf(mode, 5, "%s", itm.id);
    size_t patchedSize = size - (end - (vgaNeedle + 4)) + modeLen;
    char *result = malloc(patchedSize + 1);
    size_t prefix = vgaNeedle + 4 - buffer;

    // Make the patch
    memcpy(result, buffer, prefix);
    memcpy(result + prefix, mode, modeLen);
    strcpy(result + prefix + modeLen, end);
    free(buffer);

    // Save the new cfg
    stream = fopen(cfg, "w");
    if (!stream)
    {
        EXIT_MSG = strdup("ERROR: failed to write bootloader configuration "
            "file");
        free(result);
        exit(1);
    }
    fwrite(result, 1, patchedSize, stream);

    fclose(stream);
    free(result);
    CONFIG.dispRes = atoi(itm.id);
    // If a text mode was selected, we also have to reset the PSF font to
    // "default" since they normally dictate their own mode
    if (!skipMsg && CONFIG.dispRes >= 3840)
        snprintf(CONFIG.fontPSF, sizeof(CONFIG.fontPSF), "default");
    writeConf();

    if (!skipMsg)
    {
        char msgBody[160] = "The selected display resolution has been "
            "saved. A system restart is required before the changes will "
            "take effect.";

        WORD_WRAPPED *wrapped = wordWrap(msgBody, TERM_SIZE.ws_col, NULL,
            NULL, 0, 0);
        printTextScreen(itm.name, wrapped->str, wrapped->lines, 1);
        free(wrapped->str);
        free(wrapped);
    }
}

/**
 * Saves the selected font colour to shorkset.conf and applies it.
 * @param itm Selected font colour's menu item
 */
void saveFontCol(MenuItem itm)
{
    applyFontColFiles(itm.id);
    applyFontColTtys(itm.id);

    snprintf(CONFIG.fontColName, sizeof(CONFIG.fontColName), "%s", itm.payload);
    snprintf(CONFIG.fontColANSI, sizeof(CONFIG.fontColANSI), "%s", itm.id);
    writeConf();

    char msgTitle[MENU_ITEM_NAME_LEN];
    snprintf(msgTitle, MENU_ITEM_NAME_LEN, "%s", itm.payload);
    char msgBody[320] = "The selected font colour has been saved and will be applied once you exit SHORKSET. If there are any other active virtual terminals (ttyX), you may need to enter \"exit\" when convenient, or restart your computer before this change will take complete effect.";

    WORD_WRAPPED *wrapped = wordWrap(msgBody, TERM_SIZE.ws_col, NULL, NULL,
        0, 0);
    printTextScreen(msgTitle, wrapped->str, wrapped->lines, 1);
    free(wrapped->str);
    free(wrapped);
    EXIT_NO = 3;
}

/**
 * Saves the selected PSF font to shorkset.conf and applies it.
 * @param itm Selected PSF font's menu item
 */
void saveFontPSF(MenuItem itm)
{   
    if (strcmp(itm.id, "default") == 0)
    {
        snprintf(CONFIG.fontPSF, sizeof(CONFIG.fontPSF), "default");
        writeConf();
        
        char msgTitle[MENU_ITEM_NAME_LEN] = "default";
        char msgBody[320] = "The PSF font will be reset to default. If a "
            "PSF font other than \"default\" was previously selected, you "
            "must restart your computer before this change will take "
            "effect.";

        WORD_WRAPPED *wrapped = wordWrap(msgBody, TERM_SIZE.ws_col, NULL,
            NULL, 0, 0);
        printTextScreen(msgTitle, wrapped->str, wrapped->lines, 1);
        free(wrapped->str);
        free(wrapped);
    }
    else
    {
        char cmd[PATH_MAX + 9];
        snprintf(cmd, sizeof(cmd), "setfont %s", itm.payload);
        system(cmd);
        setupViewport();

        snprintf(CONFIG.fontPSF, sizeof(CONFIG.fontPSF), "%s", itm.payload);
        // If currently a text mode resolution, we need to reset to default
        // since PSF fonts override text modes
        if (CONFIG.dispRes >= 3840)
            saveDispRes((MenuItem){ "3840", "", "", NULL, 1 }, 1);
        // saveDispRes will call writeConf anyway, only needed if not
        // resetting display resolution
        else
            writeConf();
    }
}

/**
 * Saves the keyboard layout to shorkset.conf and applies it.
 * @param itm Selected keyboard layout's menu item
 */
void saveKeymap(MenuItem itm)
{   
    char cmd[PATH_MAX + 12];
    snprintf(cmd, sizeof(cmd), "loadkmap < %s", itm.payload);
    system(cmd);

    snprintf(CONFIG.keymap, sizeof(CONFIG.keymap), "%s", itm.id);
    writeConf();

    char msgTitle[MENU_ITEM_NAME_LEN];
    snprintf(msgTitle, MENU_ITEM_NAME_LEN, "%s", itm.name);
    char msgBody[320] = "The selected keyboard layout has been applied.";

    WORD_WRAPPED *wrapped = wordWrap(msgBody, TERM_SIZE.ws_col, NULL, NULL,
        0, 0);
    printTextScreen(msgTitle, wrapped->str, wrapped->lines, 1);
    free(wrapped->str);
    free(wrapped);
}

/**
 * Saves the selected volume level to shorkset.conf and applies it.
 * @param itm Selected volume level's menu item
 */
void saveVolume(MenuItem itm)
{
    CONFIG.volume = atoi(itm.name);
    applyVolume(CONFIG.volume);
    writeConf();
}

/**
 * Seeds I/O and physical memory resource ranges for any 16-bit PCMCIA
 * sockets found. This is to be run after loading a PCMCIA bridge driver
 * module so that any PCMCIA devices can immediately be used. This is
 * basically a C implementation of the pcmcia_sock_seed() function in
 * SHORK 486's typical /etc/init.d/rc script.
 */
void seedPCMCIASockets(void)
{
    const char *pcmciaSocket = "/sys/class/pcmcia_socket";
    struct stat st;

    // Wait until PCMCIA socket(s) appears in sysfs
    for (int i = 0; stat(pcmciaSocket, &st) != 0 && i < 5; i++)
        sleep(1);
    // If nothing after 5 seconds, quit...
    if (stat(pcmciaSocket, &st) != 0 || !S_ISDIR(st.st_mode))
        return;

    DIR *dir = opendir(pcmciaSocket);
    if (!dir)
        return;

    struct dirent *entry;
    while ((entry = readdir(dir)) != NULL)
    {
        if (strncmp(entry->d_name, "pcmcia_socket", 13) != 0)
            continue;

        char ioPath[PATH_MAX], memPath[PATH_MAX], donePath[PATH_MAX];
        snprintf(ioPath, PATH_MAX, "%s/%s/available_resources_io",
            pcmciaSocket, entry->d_name);
        snprintf(memPath, PATH_MAX, "%s/%s/available_resources_mem",
            pcmciaSocket, entry->d_name);
        snprintf(donePath, PATH_MAX, "%s/%s/available_resources_setup_done",
            pcmciaSocket, entry->d_name);

        // 32-bit PCMCIA probably don't expose the following nor need
        // seeding
        if (access(ioPath, F_OK) != 0)
            continue;

        FILE *stream;
        // Host I/O port range this socket can hand out
        if ((stream = fopen(ioPath, "w")))
        {
            fputs("0x0100 - 0x04ff", stream);
            fclose(stream);
        }
        // Host memory this socket can hand out
        if ((stream = fopen(memPath, "w")))
        {
            fputs("0x000d0000 - 0x000dffff", stream);
            fclose(stream);
        }
        // Confirm setup is complete
        if ((stream = fopen(donePath, "w")))
        {
            fputs("1", stream);
            fclose(stream);
        }
    }
    closedir(dir);
}

/**
 * Displays display resolution selection menu
 */
void showDispResMenu(void)
{
    if (getVGAFB16ForcePresent())
    {
        char msgTitle[32] = "Select display resolution";
        char msgBody[250] = "The force vga16fb mode is currently enabled, "
            "which overrides any text or resolution mode you may select. "
            "Please disable that mode in \"Drivers & modules\" -> "
            "\"Framebuffers\" before continuing.";

        WORD_WRAPPED *wrapped = wordWrap(msgBody, TERM_SIZE.ws_col,
            NULL, NULL, 0, 0);
        printTextScreen(msgTitle, wrapped->str, wrapped->lines, 1);
        free(wrapped->str);
        free(wrapped);
        return;
    }

    MenuItem menu[DISP_MENU_MAX] = {
        { "",       "VGA text modes (col x row)", NULL, NULL, 1, 1 },
        { "3840",   "80x25 (3840)", NULL, NULL, 1, 0 },
        { "3843",   "80x28 (3843)", NULL, NULL, 1, 0 },
        { "3846",   "80x34 (3846)", NULL, NULL, 1, 0 },
        { "3842",   "80x43 (3842)", NULL, NULL, 1, 0 },
        { "3841",   "80x50 (3841)", NULL, NULL, 1, 0 },
        { "3847",   "80x60 (3847)", NULL, NULL, 1, 0 }
    };
    int menuSize = 7;

#ifdef FB
    if (vbeInit() == 0)
    {
        showDialog("Detecting available resolutions - please wait.", 50);
        menuSize = appendVBESection(menu, menuSize,
            "VBE text modes (col x row)", VMT_TEXT);
        menuSize = appendVBESection(menu, menuSize,
            "VBE2+ resolutions (width x height @ bits)",
            VMT_LFB);
        vbeShutdown();
    }
#endif

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    // Mark the current resolution
    for (int i = 0; i < menuSize; i++)
    {
        if (atoi(menu[i].id) == CONFIG.dispRes)
        {
            markEntry(menu[i].name, COL_FOR_GREEN, 0);
            cursorY = i + 1;
            break;
        }
    }

    while (running)
    {
        if (fullRedraw)
        {
            clearScreen();
            printHeader("Select display resolution");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                saveDispRes(menu[cursorY - 1], 0);
                // Update marked item
                for (int i = 0; i < menuSize; i++)
                {
                    if (atoi(menu[i].id) == CONFIG.dispRes)
                        markEntry(menu[i].name, COL_FOR_GREEN, 0);
                    else
                        unmarkEntry(menu[i].name);
                }
                fullRedraw = 1;
                break;
        
            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }

    clearScreen();
}

/**
 * Displays driver category selection menu
 */
void showDriverCatsMenu(void)
{
    MenuItem rawMenu[] = {
        {
            "fb", "Framebuffer", NULL, showFBDriversMenu,
            IS_VESAFB && IS_VGA16FB
        },
        {
            "fs", "Filesystem", NULL, showFSDriversMenu,
            IS_FS_MODULES, 0
        },
        {
            "inp", "Input device", NULL, showInpDriversMenu,
            IS_INP_MODULES, 0
        },
        {
            "net", "Network interface", NULL, showNetDriversMenu,
            IS_NET_MODULES, 0
        },
        {
            "pbr", "PCMCIA bridge", NULL, showPBrDriversMenu,
            IS_PBR_MODULES, 0
        },
        {
            "snd", "Sound card", NULL, showSndDriversMenu,
            IS_SND_MODULES, 0
        },
        {
            "str", "Storage device", NULL, showStrDriversMenu,
            IS_STR_MODULES, 0
        }
    };
    int rawMenuSize = sizeof(rawMenu) / sizeof(rawMenu[0]);

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    // Filter menu to just what should actually be visible
    MenuItem menu[rawMenuSize];
    int menuSize = 0;
    for (int i = 0; i < rawMenuSize; i++)
        if (rawMenu[i].isVisible)
            menu[menuSize++] = rawMenu[i];
    freeMenu(rawMenu, rawMenuSize);

    while (running)
    {
        if (fullRedraw)
        {
            clearScreen();
            printHeader("Select driver category");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                menu[cursorY - 1].action();
                break;
        
            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }

    clearScreen();
}

/**
 * Displays drivers list selection menu
 * @param cat Driver category to filter the given list to
 */
void showDriversListMenu(const char *cat)
{
    // Create a menu containing modules for the given cat
    MenuItem menu[MODULES_NO];
    int menuSize = 0;
    for (int i = 0; i < MODULES_NO; i++)
    {
        if (strcmp(MODULES[i].category, cat) == 0)
        {
            snprintf(menu[menuSize].id, sizeof(menu[i].id), "%s",
                MODULES[i].name);
            if (strcmp(MODULES[i].bus, "N/A") != 0)
                snprintf(menu[menuSize].name, sizeof(menu[i].name),
                    "%s (%s)", MODULES[i].description, MODULES[i].bus);
            else
                snprintf(menu[menuSize].name, sizeof(menu[menuSize].name),
                    "%s", MODULES[i].description);
            menu[menuSize].payload = NULL;
            menu[menuSize].action = NULL;
            menu[menuSize].isVisible = 1;
            menu[menuSize].isStatic = 0;
            menuSize++;
        }
    }

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    char title[32] = {0};
    char msg[300] = {0};
    if (strcmp(cat, "fs") == 0)
    {
        snprintf(title, 32, "Filesystem drivers & modules");
        snprintf(msg, 300, "Select one or more items to load or unload "
            "their Linux modules.");
    }
    else if (strcmp(cat, "inp") == 0)
    {
        snprintf(title, 32, "Input device drivers & modules");
        snprintf(msg, 300, "Select one or more items to load or unload "
            "their Linux modules. Note: AT and PS/2 keyboards, and serial "
            "and PS/2 mice, should already be covered by the kernel's "
            "built-in drivers.");
    }
    else if (strcmp(cat, "net") == 0)
    {
        snprintf(title, 32, "Network interface drivers & modules");
        snprintf(msg, 300, "Select one or more items to load or unload "
            "their Linux modules. PCMCIA devices require a PCMCIA bridge "
            "driver to be loaded first.");
    }
    else if (strcmp(cat, "pbr") == 0)
    {
        snprintf(title, 32, "PCMCIA bridge drivers & modules");
        snprintf(msg, 300, "Select an item to load or unload its Linux "
            "module. You should only need one at a time.");
    }
    else if (strcmp(cat, "snd") == 0)
    {
        snprintf(title, 32, "Sound card drivers & modules");
        snprintf(msg, 300, "Select an item to load or unload its Linux "
            "module. You should only need one at a time.");
    }
    else if (strcmp(cat, "str") == 0)
    {
        snprintf(title, 32, "Storage device drivers & modules");
        snprintf(msg, 300, "Select one or more items to load or unload "
            "their Linux modules.");
    }

    while (running)
    {
        if (fullRedraw)
        {
            // Mark/unmark the loaded modules
            LoadedModules loaded = getLoadedModules();
            for (int i = 0; i < menuSize; i++)
            {
                int marked = 0;
                for (int j = 0; j < loaded.count; j++)
                {
                    if (strcmp(menu[i].id, loaded.modules[j]) == 0)
                    {
                        markEntry(menu[i].name, COL_FOR_GREEN, 0);
                        marked = 1;
                        break;
                    }
                }

                if (!marked)
                    unmarkEntry(menu[i].name);
            }

            clearScreen();
            printHeader(title);
            printMenu(menu, menuSize, msg, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[jk] Navigate [i] Get compatibility [Enter] "
                "Toggle [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, msg, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                toggleDriver(getModuleFromName(menu[cursorY - 1].id));
                // If toggling a networking driver, update NET_IFS
                if (strcmp(cat, "net") == 0)
                    loadNetIfs();
                break;

            case INSPECT:
                showModuleDevices(menu[cursorY - 1].id,
                    menu[cursorY - 1].name);
                break;

            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
                fullRedraw = 0;
                break;
        }
    }

    freeMenu(menu, menuSize);
    clearScreen();
}

void showDynamicSwapMenu(void)
{
    MenuItem menu[] = {
        { "enb", "Enable", NULL, NULL, 1, 0 }
    };
    int menuSize = sizeof(menu) / sizeof(menu[0]);

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    char msg[150] = "Dynamic swap creates swap files on the fly as known "
        "memory-intensive programs are run, then deletes them after said "
        "programs exit.";

    while (running)
    {
        if (fullRedraw)
        {
            if (CONFIG.dynSwapEnabled)
            {
                snprintf(menu[0].name, MENU_ITEM_NAME_LEN, "Disable");
                markEntry(menu[0].name, COL_FOR_RED, 1);
            }
            else
            {
                snprintf(menu[0].name, MENU_ITEM_NAME_LEN, "Enable");
                markEntry(menu[0].name, COL_FOR_GREEN, 1);
            }

            clearScreen();
            printHeader("Dynamic swap");
            printMenu(menu, menuSize, msg, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Toggle [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, msg, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY,  &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                CONFIG.dynSwapEnabled = !CONFIG.dynSwapEnabled;
                writeConf();
                fullRedraw = 1;
                break;

            case QUIT:
                running = 0;
                break;

            default:
                fullRedraw = 0;
                break;
        }
    }
}

void showFBDriversMenu(void)
{
    MenuItem menu[] = {
        { "", "Force vga16fb mode", NULL, NULL, 1, 1 },
        { "", "Enable", NULL, NULL, 1, 0 }
    };
    int menuSize = sizeof(menu) / sizeof(menu[0]);

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    char msg[100] = "This system's kernel has the vesafb and vga16fb "
        "framebuffer drivers built in.";

    while (running)
    {
        if (fullRedraw)
        {
            if (getVGAFB16ForcePresent())
            {
                snprintf(menu[1].name, MENU_ITEM_NAME_LEN, "Disable");
                markEntry(menu[1].name, COL_FOR_RED, 1);
            }
            else
            {
                snprintf(menu[1].name, MENU_ITEM_NAME_LEN, "Enable");
                markEntry(menu[1].name, COL_FOR_GREEN, 1);
            }

            clearScreen();
            printHeader("Framebuffers");
            printMenu(menu, menuSize, msg, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Toggle [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, msg, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY,  &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                toggleVGAFB16Force();
                fullRedraw = 1;
                break;

            case QUIT:
                running = 0;
                break;

            default:
                fullRedraw = 0;
                break;
        }
    }
}

void showFSDriversMenu(void)
{
    showDriversListMenu("fs");
}

/**
 * Displays font colour selection menu
 */
void showFontColMenu(void)
{
    MenuItem menu[] = {
        { "0;34",   "\033[0;34mBlue\033[0m",                "blue",             NULL,   1 },
        { "0;1;34", "\033[0;1;34mBright blue\033[0m",       "blue_bright",      NULL,   1 },
        { "0;36",   "\033[0;36mCyan\033[0m",                "cyan",             NULL,   1 },
        { "0;1;36", "\033[0;1;36mBright cyan\033[0m",       "cyan_bright",      NULL,   1 },
        { "0;32",   "\033[0;32mGreen\033[0m",               "green",            NULL,   1 },
        { "0;1;32", "\033[0;1;32mBright green\033[0m",      "green_bright",     NULL,   1 },
        { "0;1;30", "\033[0;1;30mGrey\033[0m",              "grey",             NULL,   1 },
        { "0;35",   "\033[0;35mMagenta\033[0m",             "magenta",          NULL,   1 },
        { "0;1;35", "\033[0;1;35mBright magenta\033[0m",    "magneta_bright",   NULL,   1 },
        { "0;31",   "\033[0;31mRed\033[0m",                 "red",              NULL,   1 },
        { "0;1;31", "\033[0;1;31mBright red\033[0m",        "red_bright",       NULL,   1 },
        { "0;37",   "\033[0;37mWhite\033[0m",               "white",            NULL,   1 },
        { "0;1;37", "\033[0;1;37mBright white\033[0m",      "white_bright",     NULL,   1 },
        { "0;33",   "\033[0;33mYellow\033[0m",              "yellow",           NULL,   1 },
        { "0;1;33", "\033[0;1;33mBright yellow\033[0m",     "yellow_bright",    NULL,   1 },
    };
    int menuSize = sizeof(menu) / sizeof(menu[0]);

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    // Mark the current colour
    for (int i = 0; i < menuSize; i++)
    {
        if (strcmp(menu[i].payload, CONFIG.fontColName) == 0)
        {
            strcat(menu[i].name, "*");
            cursorY = i + 1;
            break;
        }
    }

    while (running)
    {
        if (fullRedraw)
        {
            clearScreen();
            printHeader("Select font colour");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6, menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6, menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                saveFontCol(menu[cursorY - 1]);
                // Update marked item
                for (int i = 0; i < menuSize; i++)
                {
                    size_t len = strlen(menu[i].name);
                    if (strcmp(menu[i].payload, CONFIG.fontColName) == 0)
                    {
                        // Add "*" only if not already present
                        if (len == 0 || menu[i].name[len - 1] != '*')
                        {
                            strcat(menu[i].name, "*");
                            cursorY = i + 1;
                        }
                    }
                    else
                    {
                        // Remove trailing "*" if present
                        if (len > 0 && menu[i].name[len - 1] == '*')
                            menu[i].name[len - 1] = '\0';
                    }
                }
                fullRedraw = 1;
                break;
        
            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }

    clearScreen();
}

void showFontMenu(void)
{
    MenuItem rawMenu[] = {
        {
            "col",
            "Colour",
            NULL,
            showFontColMenu,
            1
        },
        {
            "psf",
            "Style (PSF)",
            NULL,
            showFontPSFMenu,
            loadConFonts()
        }
    };
    int rawMenuSize = sizeof(rawMenu) / sizeof(rawMenu[0]);

    // Filter menu to just what should actually be visible
    MenuItem menu[rawMenuSize];
    int menuSize = 0;
    for (int i = 0; i < rawMenuSize; i++)
        if (rawMenu[i].isVisible)
            menu[menuSize++] = rawMenu[i];
    freeMenu(rawMenu, rawMenuSize);

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    while (running)
    {
        if (fullRedraw)
        {
            clearScreen();
            printHeader("Font");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev,
                &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev,
                &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                menu[cursorY - 1].action();
                fullRedraw = 1;
                break;

            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }

    clearScreen();
}

/**
 * Displays PSF font selection menu
 */
void showFontPSFMenu(void)
{
    if (CONFIG.dispRes > 3840 && !printYesNoScreen(
        "Select font style (PSF)",
        "You have previously selected a text mode resolution, yet PSF "
            "fonts set their own text mode. If you continue and select a "
            "font here, it will override your chosen mode. Do you wish to "
            "continue?"))
        return;

    MenuItem menu[MAX_FONTS + 1];
    menu[0] = (MenuItem){ "default", "Default", "default", NULL, 1 };
    int menuSize = 1;
    
    for(int i = 0; i < CONFONTS_COUNT; i++)
    {
        char *base = basename(CONFONTS[i]);

        // Strip extension
        char nameStr[129];
        strncpy(nameStr, base, 128);
        nameStr[128] = '\0';
        char *dot = strrchr(nameStr, '.');
        if (dot)
            *dot = '\0';

        // Trim to 100 chars and add "..." if needed
        if (strlen(nameStr) > 100)
        {
            nameStr[100] = '\0';
            strcat(nameStr, "...");
        }

        // Add font
        snprintf(menu[menuSize].id, sizeof(menu[menuSize].id), "%s",
            nameStr);
        snprintf(menu[menuSize].name, sizeof(menu[menuSize].name), "%s",
            nameStr);
        menu[menuSize].payload = strdup(CONFONTS[i]);
        menu[menuSize].action = NULL;
        menu[menuSize].isVisible = 1;
        menu[menuSize].isStatic = 0;
        menuSize++;
    }

    // Prepare for multi-column menu
    int colWidth = 34;
    int cols = TERM_SIZE.ws_col / (colWidth + 3);
    if (cols < 1) cols = 1;
    if (cols > menuSize) cols = menuSize;
    int rows = (menuSize + cols - 1) / cols;

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 0;
    int cursorYPrev = 0;
    int maxY = 0;
    int fullRedraw = 1;

    // Mark the current font
    for (int i = 0; i < menuSize; i++)
    {
        if (strcmp(menu[i].payload, CONFIG.fontPSF) == 0)
        {
            markEntry(menu[i].name, NULL, 0);
            cursorX = i / rows + 1;
            cursorY = i % rows + 1;
            break;
        }
    }

    while (running)
    {
        if (fullRedraw)
        {
            clearScreen();
            printHeader("Select font style (PSF)");
            printMenu(menu, menuSize, NULL, cols, colWidth, rows, &cursorX,
                &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[hjkl] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, NULL, cols, colWidth, rows, &cursorX,
                &cursorY, &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorXPrev = cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_LEFT:
                cursorXPrev = cursorX;
                cursorYPrev = cursorY;
                cursorX--;

                if (cursorX < 1) cursorX = cols;
                while ((maxY = rowsInCol(menuSize, rows, cursorX)) == 0)
                {
                    cursorX--;
                    if (cursorX < 1) cursorX = cols;
                }
                if (cursorY > maxY) cursorY = maxY;
                if (cursorY < 1) cursorY = maxY;

                fullRedraw = 0;
                break;

            case CURSOR_RIGHT:
                cursorXPrev = cursorX;
                cursorYPrev = cursorY;
                cursorX++;

                if (cursorX > cols) cursorX = 1;
                while ((maxY = rowsInCol(menuSize, rows, cursorX)) == 0)
                {
                    cursorX++;
                    if (cursorX > cols) cursorX = 1;
                }
                if (cursorY > maxY) cursorY = maxY;
                if (cursorY < 1) cursorY = maxY;

                fullRedraw = 0;
                break;

            case CURSOR_UP:
                cursorXPrev = cursorX;
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1)
                    cursorY = rowsInCol(menuSize, rows, cursorX);
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorXPrev = cursorX;
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > rowsInCol(menuSize, rows, cursorX))
                    cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                saveFontPSF(menu[(cursorY - 1) + (cursorX - 1) * rows]);
                // Update marked item
                for (int i = 0; i < menuSize; i++)
                {
                    if (strcmp(menu[i].payload, CONFIG.fontPSF) == 0)
                        markEntry(menu[i].name, NULL, 0);
                    else
                        unmarkEntry(menu[i].name);
                }
                fullRedraw = 1;
                break;
        
            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }

    clearScreen();
}

/**
 * Displays gpm mouse device selection menu
 */
void showGpmDevMenu(void)
{
    const int menuSize = 5;
    MenuItem menu[menuSize];
    int menuCount = 0;

    for (int i = -1; i <= 3 && menuCount < menuSize; i++)
    {
        char path[MENU_ITEM_ID_LEN];
        if (i < 0)
            snprintf(path, sizeof(path), "/dev/input/mice");
        else
            snprintf(path, sizeof(path), "/dev/ttyS%d", i);
        if (access(path, F_OK) != 0)
            continue;

        snprintf(menu[menuCount].id, MENU_ITEM_ID_LEN, "%s", path);
        if (i < 0)
            snprintf(menu[menuCount].name, MENU_ITEM_NAME_LEN, "%s (PS/2 aggregate)", path);
        else
            snprintf(menu[menuCount].name, MENU_ITEM_NAME_LEN, "%s (serial port)", path);
        menu[menuCount].payload = NULL;
        menu[menuCount].action = NULL;
        menu[menuCount].isVisible = 1;
        menu[menuCount].isStatic = 0;
        menuCount++;
    }

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    // Mark the current device
    for (int i = 0; i < menuSize; i++)
    {
        if (strcmp(menu[i].id, CONFIG.gpmDev) == 0)
        {
            markEntry(menu[i].name, COL_FOR_GREEN, 0);
            cursorY = i + 1;
            break;
        }
    }

    while (running)
    {
        if (fullRedraw)
        {
            clearScreen();
            printHeader("Select mouse device");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                snprintf(CONFIG.gpmDev, PATH_MAX, "%s",
                    menu[cursorY - 1].id);
                writeConf();
                // Apply new gpm settings immediately
                killProc("gpm");
                char respStr[12];
                snprintf(respStr, 12, "%d", CONFIG.gpmResp);
                runCmd("gpm", "-m", CONFIG.gpmDev, "-r", respStr, "-t",
                    CONFIG.gpmType, NULL);
                // Update marked item
                for (int i = 0; i < menuSize; i++)
                {
                    if (strcmp(menu[i].id, CONFIG.gpmDev) == 0)
                        markEntry(menu[i].name, COL_FOR_GREEN, 0);
                    else
                        unmarkEntry(menu[i].name);
                }
                fullRedraw = 1;
                break;

            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }
}

void showGpmMenu(void)
{
    MenuItem rawMenu[] = {
        {
            "eng",
            "Enable",
            NULL,
            NULL,
            1
        },
        {
            "dev",
            "Mouse device",
            NULL,
            showGpmDevMenu,
            CONFIG.gpmEnabled
        },
        {
            "type",
            "Mouse type",
            NULL,
            showGpmTypeMenu,
            CONFIG.gpmEnabled
        },
        {
            "resp",
            "Responsiveness",
            NULL,
            showGpmRespMenu,
            CONFIG.gpmEnabled
        }
    };
    int rawMenuSize = sizeof(rawMenu) / sizeof(rawMenu[0]);

    // Filter menu to just what should actually be visible
    MenuItem menu[rawMenuSize];
    int menuSize = 0;
    for (int i = 0; i < rawMenuSize; i++)
        if (rawMenu[i].isVisible)
            menu[menuSize++] = rawMenu[i];
    freeMenu(rawMenu, rawMenuSize);

    // Set enable/disable gpm item's default value
    if (CONFIG.gpmEnabled)
    {
        snprintf(menu[0].name, MENU_ITEM_NAME_LEN, "Disable");
        markEntry(menu[0].name, COL_FOR_RED, 1);
    }
    else
    {
        snprintf(menu[0].name, MENU_ITEM_NAME_LEN, "Enable");
        markEntry(menu[0].name, COL_FOR_GREEN, 1);
    }

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    while (running)
    {
        if (fullRedraw)
        {
            clearScreen();
            printHeader("General purpose mouse (gpm)");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev,
                &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev,
                &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                if (cursorY == 1)
                {
                    CONFIG.gpmEnabled = !CONFIG.gpmEnabled;
                    if (!CONFIG.gpmEnabled)
                        killProc("gpm");
                    else
                    {
                        char respStr[12];
                        snprintf(respStr, 12, "%d", CONFIG.gpmResp);
                        runCmd("gpm", "-m", CONFIG.gpmDev, "-r", respStr,
                            "-t", CONFIG.gpmType, NULL);
                    }
                    writeConf();
                    running = 0;
                    showGpmMenu();
                }
                else
                    menu[cursorY - 1].action();
                fullRedraw = 1;
                break;

            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }
}

/**
 * Displays gpm responsiveness selection menu
 */
void showGpmRespMenu(void)
{
    const int menuSize = 20;
    MenuItem menu[menuSize];
    for (int i = 0; i < menuSize; i++)
    {
        int val = (i + 1) * 5;
        snprintf(menu[i].id, MENU_ITEM_ID_LEN, "%d", val);
        snprintf(menu[i].name, MENU_ITEM_NAME_LEN, "%d", val);
        menu[i].payload = NULL;
        menu[i].action = NULL;
        menu[i].isVisible = 1;
        menu[i].isStatic = 0;
    }

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    // Mark the current responsiveness
    char resp[12];
    snprintf(resp, 12, "%d", CONFIG.gpmResp);
    for (int i = 0; i < menuSize; i++)
    {
        if (strcmp(menu[i].id, resp) == 0)
        {
            markEntry(menu[i].name, COL_FOR_GREEN, 0);
            cursorY = i + 1;
            break;
        }
    }

    while (running)
    {
        if (fullRedraw)
        {
            clearScreen();
            printHeader("Select gpm responsiveness");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6, menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6, menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                CONFIG.gpmResp = atoi(menu[cursorY - 1].name);
                writeConf();
                // Apply new gpm settings immediately
                killProc("gpm");
                char respStr[12];
                snprintf(respStr, 12, "%d", CONFIG.gpmResp);
                runCmd("gpm", "-m", CONFIG.gpmDev, "-r", respStr, "-t",
                    CONFIG.gpmType, NULL);
                // Update marked item
                snprintf(resp, 12, "%d", CONFIG.gpmResp);
                for (int i = 0; i < menuSize; i++)
                {
                    if (strcmp(menu[i].id, resp) == 0)
                        markEntry(menu[i].name, COL_FOR_GREEN, 0);
                    else
                        unmarkEntry(menu[i].name);
                }
                fullRedraw = 1;
                break;

            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }
}

/**
 * Displays gpm mouse type selection menu
 */
void showGpmTypeMenu(void)
{
    MenuItem menu[] = {
        {
            "logi", "Serial - Logitech (logi)", NULL, NULL, 1
        },
        {
            "mman", "Serial - Logitech MouseMan (mman)", NULL, NULL, 1
        },
        {
            "bare", "Serial - Microsoft 2-button (bare)", NULL, NULL, 1
        },
        {
            "ms", "Serial - Microsoft 3-button (ms)", NULL, NULL, 1
        },
        {
            "ms+", "Serial - Microsoft 3-button w/ drag (ms+)", NULL, NULL, 1
        },
        {
            "ms+lr", "Serial - Microsoft 3-button w/ recovery (ms+lr)", NULL, NULL, 1
        },
        {
            "ms3", "Serial - Microsoft IntelliMouse (ms3)", NULL, NULL, 1
        },
        {
            "msc", "Serial - MouseSystems (msc)", NULL, NULL, 1
        },
        {
            "ps2", "PS/2 - General/TrackPoint (ps2)", NULL, NULL, 1
        },
        {
            "imps2", "PS/2 - Microsoft IntelliMouse (imps2)", NULL, NULL, 1
        },
    };
    int menuSize = sizeof(menu) / sizeof(menu[0]);

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    // Mark the current type
    for (int i = 0; i < menuSize; i++)
    {
        if (strcmp(menu[i].id, CONFIG.gpmType) == 0)
        {
            markEntry(menu[i].name, COL_FOR_GREEN, 0);
            cursorY = i + 1;
            break;
        }
    }

    while (running)
    {
        if (fullRedraw)
        {
            clearScreen();
            printHeader("Select gpm mouse type");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6, menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6, menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                snprintf(CONFIG.gpmType, CONFIG_GPM_TYPE_LEN, "%s",
                    menu[cursorY - 1].id);
                writeConf();
                // Apply new gpm settings immediately
                killProc("gpm");
                char respStr[12];
                snprintf(respStr, 12, "%d", CONFIG.gpmResp);
                runCmd("gpm", "-m", CONFIG.gpmDev, "-r", respStr, "-t",
                    CONFIG.gpmType, NULL);
                // Update marked item
                for (int i = 0; i < menuSize; i++)
                {
                    if (strcmp(menu[i].id, CONFIG.gpmType) == 0)
                        markEntry(menu[i].name, COL_FOR_GREEN, 0);
                    else
                        unmarkEntry(menu[i].name);
                }
                fullRedraw = 1;
                break;

            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }
}

void showHelp(void)
{
    TERM_SIZE = getTerminalSize();

    char desc[160] = "A settings program for changing the display resolution, keyboard layout (keymap), system sound volume, terminal PSF font, and terminal font colour.\n";
    formatNewLines(desc, TERM_SIZE.ws_col, NULL, 0);
    printf("%s\n", desc);

    char usage[50] = "Usage: shorkset [OPTIONS]\n\n";
    formatNewLines(usage, TERM_SIZE.ws_col, NULL, 0);
    printf("%s", usage);

    char help[70] = "-h, --help     Displays help information and exits\n";
    formatNewLines(help, TERM_SIZE.ws_col, "               ", 0);
    printf("%s", help);

    char version[100] = "-v, --version  Displays version number and exits\n";
    formatNewLines(version, TERM_SIZE.ws_col, "               ", 0);
    printf("%s", version);

    if (access("/dev/dsp", F_OK) == 0)
    {
        char volume[110] = "-vl, --volume  Set a volume level between 0 and 100; no assignment returns the current level\n";
        formatNewLines(volume, TERM_SIZE.ws_col, "               ", 0);
        printf("%s", volume);
    }
}

void showInpDriversMenu(void)
{
    showDriversListMenu("inp");
}

/**
 * Displays keyboard layout selection menu
 */
void showKeymapMenu(void)
{
    MenuItem menu[MAX_KEYMAPS + 1];
    int menuSize = 0;
    for(int i = 0; i < KEYMAPS_COUNT; i++)
    {
        char *base = basename(KEYMAPS[i]);

        // Strip extension
        char nameStr[129];
        strncpy(nameStr, base, 128);
        nameStr[128] = '\0';
        char *dot = strrchr(nameStr, '.');
        if (dot)
        {
            *dot = '\0';
            dot = strrchr(nameStr, '.');
            if (dot && (strcmp(dot, ".kmap") == 0 || strcmp(dot, ".bin") == 0))
                *dot = '\0';
        }

        // Trim to 100 chars and add "..." if needed
        if (strlen(nameStr) > 100)
        {
            nameStr[100] = '\0';
            strcat(nameStr, "...");
        }

        // Add keymap
        snprintf(menu[menuSize].id, sizeof(menu[menuSize].id), "%s",
            nameStr);
        snprintf(menu[menuSize].name, sizeof(menu[menuSize].name), "%s",
            nameStr);
        menu[menuSize].payload = strdup(KEYMAPS[i]);
        menu[menuSize].action = NULL;
        menu[menuSize].isVisible = 1;
        menu[menuSize].isStatic = 0;
        menuSize++;
    }

    // Prepare for multi-column menu
    int colWidth = 23;
    int cols = TERM_SIZE.ws_col / (colWidth + 3);
    if (cols < 1) cols = 1;
    if (cols > menuSize) cols = menuSize;
    int rows = (menuSize + cols - 1) / cols;

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 0;
    int cursorYPrev = 0;
    int maxY = 0;
    int fullRedraw = 1;

    // Mark the current keymap
    for (int i = 0; i < menuSize; i++)
    {
        if (strcmp(menu[i].id, CONFIG.keymap) == 0)
        {
            markEntry(menu[i].name, NULL, 0);
            cursorX = i / rows + 1;
            cursorY = i % rows + 1;
            break;
        }
    }

    while (running)
    {
        if (fullRedraw)
        {
            clearScreen();
            printHeader("Select keyboard layout");
            printMenu(menu, menuSize, NULL, cols, colWidth, rows, &cursorX,
                &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[hjkl] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, NULL, cols, colWidth, rows, &cursorX,
                &cursorY, &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_LEFT:
                cursorXPrev = cursorX;
                cursorYPrev = cursorY;
                cursorX--;

                if (cursorX < 1) cursorX = cols;
                while ((maxY = rowsInCol(menuSize, rows, cursorX)) == 0)
                {
                    cursorX--;
                    if (cursorX < 1) cursorX = cols;
                }
                if (cursorY > maxY) cursorY = maxY;
                if (cursorY < 1) cursorY = maxY;

                fullRedraw = 0;
                break;

            case CURSOR_RIGHT:
                cursorXPrev = cursorX;
                cursorYPrev = cursorY;
                cursorX++;

                if (cursorX > cols) cursorX = 1;
                while ((maxY = rowsInCol(menuSize, rows, cursorX)) == 0)
                {
                    cursorX++;
                    if (cursorX > cols) cursorX = 1;
                }
                if (cursorY > maxY) cursorY = maxY;
                if (cursorY < 1) cursorY = maxY;

                fullRedraw = 0;
                break;

            case CURSOR_UP:
                cursorXPrev = cursorX;
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1)
                    cursorY = rowsInCol(menuSize, rows, cursorX);
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorXPrev = cursorX;
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > rowsInCol(menuSize, rows, cursorX))
                    cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                saveKeymap(menu[(cursorY - 1) + (cursorX - 1) * rows]);
                // Update marked item
                for (int i = 0; i < menuSize; i++)
                {
                    if (strcmp(menu[i].id, CONFIG.keymap) == 0)
                        markEntry(menu[i].name, NULL, 0);
                    else
                        unmarkEntry(menu[i].name);
                }
                fullRedraw = 1;
                break;
        
            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }

    clearScreen();
}

/**
 * Displays SHORKSET' main menu
 * @returns 0 if exits normally; 3 if font colour changed
 */
int showMainMenu(void)
{
    setupMenuSys();

    loadConf();
    // Whilst loadConf should provide the current resolution, we will still
    // check the bootloader conf in case of a manual edit
    getCurrRes();
    getKernelVer();
    loadModules();
    loadModuleDevices();
    loadNetIfs();

    MenuItem rawMenu[] = {
        { 
            "res",
            "Display resolution",
            "",
            showDispResMenu,
            1
        },
        {
            "drv",
            "Drivers & modules",
            "",
            showDriverCatsMenu,
            getFBDrivers() || IS_FS_MODULES || IS_INP_MODULES ||
                IS_NET_MODULES || IS_PBR_MODULES || IS_SND_MODULES ||
                IS_STR_MODULES
        },
        { 
            "swp",
            "Dynamic swap",
            "",
            showDynamicSwapMenu,
            1
        },
        {
            "lay", 
            "Keyboard layout",
            "",
            showKeymapMenu,
            loadKeymaps()
        },
        {
            "fnt",
            "Font",
            "",
            showFontMenu,
            1
        },
        {
            "crsr",
            "Mouse",
            "",
            showMouseMenu,
            isProgramInstalled("gpm", 1)
        },
        {
            "net",
            "Network",
            "",
            showNetManMenu,
            isProgramInstalled("ifconfig", 1)
        },
        {
            "splash",
            "Splash screen",
            "",
            showSplashScreenMenu,
            fileExists(BANNER_PATH)
        },
        {
            "vol",
            "Volume",
            "",
            showVolumeMenu,
            access("/dev/dsp", F_OK) == 0
        }
    };
    int rawMenuSize = sizeof(rawMenu) / sizeof(rawMenu[0]);

    // Filter menu to just what should actually be visible
    MenuItem menu[rawMenuSize];
    int menuSize = 0;
    for (int i = 0; i < rawMenuSize; i++)
        if (rawMenu[i].isVisible)
            menu[menuSize++] = rawMenu[i];

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    while (running)
    {
        if (fullRedraw)
        {
            clearScreen();
            printHeader("SHORKSET");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Quit");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                menu[cursorY - 1].action();
                fullRedraw = 1;
                break;

            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }

    clearScreen();
    return EXIT_NO;
}

/**
 * Displays a list of devices the given module is suitable for. If none are
 * found, it will simply advise the module may be compatible with clones of
 * the devices in the module's name.
 * @param id Module's id
 * @param name Module's name
 */
void showModuleDevices(const char *id, const char *name)
{
    int foundDevs = 0;
    char devList[4096] = "It is possible that there are other devices this "
        "driver/module may support. If you find such a device not on this "
        "list, please report compatibility via the SHORK 486 or SHORKSET "
        "GitHub repositories.\n\n";
    for (int i = 0; i < MODULE_DEVS_NO; i++)
    {
        if (strcmp(id, MODULE_DEVS[i].mod) == 0)
        {
            foundDevs = 1;
            int len = strlen(devList);
            snprintf(devList + len, sizeof(devList) - len, " * %s\n",
                MODULE_DEVS[i].dev);
        }
    }

    char *nameClean = strdup(name);
    unmarkEntry(nameClean);
    char msgTitle[MENU_ITEM_NAME_LEN];
    snprintf(msgTitle, MENU_ITEM_NAME_LEN, "Devices compatible with %s",
        nameClean);
    free(nameClean);

    if (foundDevs)
    {
        WORD_WRAPPED *wrapped = wordWrap(devList, TERM_SIZE.ws_col, NULL,
            NULL, 0, 0);
        printTextScreen(msgTitle, wrapped->str, wrapped->lines, 1);
        free(wrapped->str);
        free(wrapped);
    }
    else
    {
        char msgBody[400] = "No compatible device list for this driver/"
            "module is available (yet). Besides any devices referred to in "
            "the given driver/module name, there may be other devices that "
            "this driver/module may support. If you find a device "
            "compatible with this driver/module that is not referred to "
            "anywhere, please report compatibility via the SHORK 486 or "
            "SHORKSET GitHub repositories.";

        WORD_WRAPPED *wrapped = wordWrap(msgBody, TERM_SIZE.ws_col,
            NULL, NULL, 0, 0);
        printTextScreen(msgTitle, wrapped->str, wrapped->lines, 1);
        free(wrapped->str);
        free(wrapped);
    }
}

/**
 * Shows the mouse menu.
 */
void showMouseMenu(void)
{
    MenuItem rawMenu[] = {
        {
            "gpm",
            "General purpose mouse (gpm)",
            NULL,
            showGpmMenu,
            isProgramInstalled("gpm", 1)
        }
    };
    int rawMenuSize = sizeof(rawMenu) / sizeof(rawMenu[0]);

    // Filter menu to just what should actually be visible
    MenuItem menu[rawMenuSize];
    int realMenuSize = 0;
    for (int i = 0; i < rawMenuSize; i++)
        if (rawMenu[i].isVisible)
            menu[realMenuSize++] = rawMenu[i];
    freeMenu(rawMenu, rawMenuSize);

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    while (running)
    {
        if (fullRedraw)
        {
            clearScreen();
            printHeader("Mouse");
            printMenu(menu, rawMenuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                rawMenuSize, &cursorX, &cursorY, &cursorXPrev,
                &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, rawMenuSize, NULL, 1, TERM_SIZE.ws_col - 6,
                rawMenuSize, &cursorX, &cursorY, &cursorXPrev,
                &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = rawMenuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > rawMenuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                menu[cursorY - 1].action();
                fullRedraw = 1;
                break;

            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }

    clearScreen();
}

void showNetDriversMenu(void)
{
    showDriversListMenu("net");
}

/**
 * Shows the network (manager) menu.
 */
void showNetManMenu(void)
{
    MenuItem rawMenu[] = {
        {
            "enb", "Enable", NULL, NULL, 1
        },
        {
            "aif", "Interfaces", NULL, showNetSelectIfs,
            NET_IFS_NO > 0
        }
    };
    int rawMenuSize = sizeof(rawMenu) / sizeof(rawMenu[0]);

    // Filter menu to just what should actually be visible
    MenuItem menu[rawMenuSize];
    int realMenuSize = 0;
    for (int i = 0; i < rawMenuSize; i++)
        if (rawMenu[i].isVisible)
            menu[realMenuSize++] = rawMenu[i];
    freeMenu(rawMenu, rawMenuSize);

    // The menu size used in the menu loop that can be =1 if networking is
    // disabled
    int currMenuSize = realMenuSize;
    if (!CONFIG.netEnabled)
        currMenuSize = 1;

    char msg[200] = {0};
    if (NET_IFS_NO == 0)
    {
        snprintf(msg, 200, "No network interfaces were found. Please "
            "ensure your network controllers are properly installed and "
            "that you have selected the correct drivers in the \"Drivers & "
            "modules\" menu.");
    }

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    while (running)
    {
        if (fullRedraw)
        {
            // Show/hide full menu depending on CONFIG.netEnabled
            if (CONFIG.netEnabled)
            {
                snprintf(menu[0].name, MENU_ITEM_NAME_LEN, "Disable");
                markEntry(menu[0].name, COL_FOR_RED, 1);
                currMenuSize = realMenuSize;
            }
            else
            {
                snprintf(menu[0].name, MENU_ITEM_NAME_LEN, "Enable");
                markEntry(menu[0].name, COL_FOR_GREEN, 1);
                currMenuSize = 1;
            }

            clearScreen();
            printHeader("Network");
            printMenu(menu, currMenuSize, msg, 1, TERM_SIZE.ws_col - 6,
                currMenuSize, &cursorX, &cursorY, &cursorXPrev,
                &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, currMenuSize, msg, 1, TERM_SIZE.ws_col - 6,
                currMenuSize, &cursorX, &cursorY, &cursorXPrev,
                &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = currMenuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > currMenuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                if (cursorY == 1)
                {
                    CONFIG.netEnabled = !CONFIG.netEnabled;
                    writeConf();
                }
                else
                    menu[cursorY - 1].action();
                fullRedraw = 1;
                break;

            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }
}

/**
 * Shows the select network interfaces menu.
 */
void showNetSelectIfs(void)
{
    // Create a menu containing modules for the given cat
    MenuItem menu[NET_IFS_NO];
    int menuSize = 0;
    for (int i = 0; i < NET_IFS_NO; i++)
    {
        snprintf(menu[menuSize].id, sizeof(menu[menuSize].id), "%s",
            NET_IFS[i].name);

        if (strncmp(NET_IFS[i].name, "eth", 3) == 0 ||
            strncmp(NET_IFS[i].name, "enp", 3) == 0 ||
            strncmp(NET_IFS[i].name, "ens", 3) == 0 ||
            strncmp(NET_IFS[i].name, "eno", 3) == 0)
            snprintf(menu[menuSize].name, sizeof(menu[menuSize].name),
                "Ethernet (%s)", NET_IFS[i].name);
        else if (strncmp(NET_IFS[i].name, "wlan", 4) == 0 ||
            strncmp(NET_IFS[i].name, "wlx", 3) == 0)
            snprintf(menu[menuSize].name, sizeof(menu[menuSize].name),
                "Wireless (%s)", NET_IFS[i].name);
        else
            snprintf(menu[menuSize].name, sizeof(menu[menuSize].name), "%s",
                NET_IFS[i].name);

        menu[menuSize].payload = NULL;
        menu[menuSize].action = NULL;
        menu[menuSize].isVisible = 1;
        menu[menuSize].isStatic = 0;
        menuSize++;
    }

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    char msg[200] = "Select which network interfaces you want activated.";

    while (running)
    {
        if (fullRedraw)
        {
            loadNetIfs();

            // Mark/unmark the active interfaces
            for (int i = 0; i < menuSize; i++)
            {
                if (NET_IFS[i].up)
                    markEntry(menu[i].name, COL_FOR_GREEN, 0);
                else
                    unmarkEntry(menu[i].name);
            }

            clearScreen();
            printHeader("Select network interfaces");
            printMenu(menu, menuSize, msg, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, msg, 1, TERM_SIZE.ws_col - 6,
                menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                toggleNetIf(menu[cursorY - 1].id);
                fullRedraw = 1;
                break;

            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }

    clearScreen();
}

void showPBrDriversMenu(void)
{
    showDriversListMenu("pbr");
}

void showSndDriversMenu(void)
{
    showDriversListMenu("snd");
}

void showStrDriversMenu(void)
{
    showDriversListMenu("str");
}

void showSplashScreenMenu(void)
{
    MenuItem rawMenu[] = {
        {
            "enb", "Enable", NULL, NULL, 1
        },
        {
            "off", "Splash only", NULL, NULL, CONFIG.splashType > 0
        },
        {
            "log", "Splash with log messages", NULL, NULL,
            CONFIG.splashType > 0
        },
        {
            "prog", "Splash with progress bar", NULL, NULL,
            CONFIG.splashType > 0
        }
    };
    int rawMenuSize = sizeof(rawMenu) / sizeof(rawMenu[0]);

    // Filter menu to just what should actually be visible
    MenuItem menu[rawMenuSize];
    int realMenuSize = 0;
    for (int i = 0; i < rawMenuSize; i++)
        if (rawMenu[i].isVisible)
            menu[realMenuSize++] = rawMenu[i];
    freeMenu(rawMenu, rawMenuSize);

    char msg[200] = "The splash screen consists of the SHORK logo, the OS "
        "name, the author, and optionally some progress tracking. When "
        "enabled, it is shown during SHORK's init stage.";

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    // The menu size used in the menu loop that can be =1 if splash is
    // disabled
    int currMenuSize = realMenuSize;
    if (CONFIG.splashType == 0)
        currMenuSize = 1;
    else
        cursorY = CONFIG.splashType + 1;

    while (running)
    {
        if (fullRedraw)
        {
            // Show/hide full menu depending on CONFIG.splashType
            if (CONFIG.splashType > 0)
            {
                snprintf(menu[0].name, MENU_ITEM_NAME_LEN, "Disable");
                markEntry(menu[0].name, COL_FOR_RED, 1);
                currMenuSize = realMenuSize;

                // Mark/unmark the options
                for (int i = 0; i < currMenuSize; i++)
                {
                    if (i == CONFIG.splashType)
                        markEntry(menu[i].name, COL_FOR_GREEN, 0);
                    else
                        unmarkEntry(menu[i].name);
                }
            }
            else
            {
                snprintf(menu[0].name, MENU_ITEM_NAME_LEN, "Enable");
                markEntry(menu[0].name, COL_FOR_GREEN, 1);
                currMenuSize = 1;
            }

            clearScreen();
            printHeader("Splash screen");
            printMenu(menu, currMenuSize, msg, 1, TERM_SIZE.ws_col - 6,
                currMenuSize, &cursorX, &cursorY, &cursorXPrev,
                &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, currMenuSize, msg, 1, TERM_SIZE.ws_col - 6,
                currMenuSize, &cursorX, &cursorY, &cursorXPrev,
                &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = currMenuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > currMenuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                if (cursorY == 1 && CONFIG.splashType > 0)
                    CONFIG.splashType = SPLASH_OFF;
                else if (cursorY == 1 && CONFIG.splashType == 0)
                    CONFIG.splashType = SPLASH_ONLY;
                else
                    CONFIG.splashType = cursorY - 1;
                writeConf();
                fullRedraw = 1;
                break;

            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }
}

/**
 * Displays System volume selection menu
 */
void showVolumeMenu(void)
{
    const int menuSize = 21;
    MenuItem menu[menuSize];
    for (int i = 0; i < menuSize; i++)
    {
        int val = i * 5;
        snprintf(menu[i].id, MENU_ITEM_ID_LEN, "%d", val);
        snprintf(menu[i].name, MENU_ITEM_NAME_LEN, "%d", val);
        menu[i].payload = NULL;
        menu[i].action = NULL;
        menu[i].isVisible = 1;
        menu[i].isStatic = 0;
    }

    int running = 1;
    int cursorX = 1;
    int cursorY = 1;
    int cursorXPrev = 1;
    int cursorYPrev = 0;
    int fullRedraw = 1;

    // Mark the current volume
    char vol[12];
    snprintf(vol, 12, "%d", CONFIG.volume);
    for (int i = 0; i < menuSize; i++)
    {
        if (strcmp(menu[i].id, vol) == 0)
        {
            markEntry(menu[i].name, COL_FOR_GREEN, 0);
            cursorY = i + 1;
            break;
        }
    }

    while (running)
    {
        if (fullRedraw)
        {
            clearScreen();
            printHeader("Select volume");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6, menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
            printFooter("[jk] Navigate [Enter] Select [q] Back");
        }
        else
        {
            if (COL_ENABLED)
                printf("\x1b[2;1H");
            else
                printf("\x1b[3;1H");
            printMenu(menu, menuSize, NULL, 1, TERM_SIZE.ws_col - 6, menuSize, &cursorX, &cursorY, &cursorXPrev, &cursorYPrev);
        }

        NavInput input = getNavInput();

        fullRedraw = 1;
        cursorYPrev = 0;
        switch (input)
        {
            case CURSOR_UP:
                cursorYPrev = cursorY;
                cursorY--;
                if (cursorY < 1) cursorY = menuSize;
                fullRedraw = 0;
                break;

            case CURSOR_DOWN:
                cursorYPrev = cursorY;
                cursorY++;
                if (cursorY > menuSize) cursorY = 1;
                fullRedraw = 0;
                break;

            case ENTER:
                saveVolume(menu[cursorY - 1]);
                // Update marked item
                snprintf(vol, 12, "%d", CONFIG.volume);
                for (int i = 0; i < menuSize; i++)
                {
                    if (strcmp(menu[i].id, vol) == 0)
                        markEntry(menu[i].name, COL_FOR_GREEN, 0);
                    else
                        unmarkEntry(menu[i].name);
                }
                fullRedraw = 1;
                break;

            case QUIT:
                running = 0;
                break;

            case INVALID:
                fullRedraw = 0;
                break;

            case CURSOR_LEFT:
            case CURSOR_RIGHT:
            case INSPECT:
                fullRedraw = 0;
                break;
        }
    }
}

/**
 * Loads/unloads the given driver's Linux module id depending on if its
 * unloaded/loaded.
 * @param mod Module to toggle
 */
void toggleDriver(const ModuleEntry *mod)
{
    // Check if module is loaded
    LoadedModules modules = getLoadedModules();
    int loaded = 0;
    for (int i = 0; i < modules.count; i++)
    {
        if (strcmp(mod->name, modules.modules[i]) == 0)
        {
            loaded = 1;
            break;
        }
    }

    tcflush(STDIN_FILENO, TCIFLUSH);

    if (!loaded)
    {
        // Refuse to load module if its for a PCMCIA device when no PCMCIA
        // bridge module is also loaded
        if (strcmp(mod->bus, "PCMCIA") == 0 && !ANY_PBR_LOADED)
        {
            tcflush(STDIN_FILENO, TCIFLUSH);

            char msgTitle[MENU_ITEM_NAME_LEN];
            snprintf(msgTitle, MENU_ITEM_NAME_LEN,
                "PCMCIA bridge driver required");
            char msgBody[350] = "A PCMCIA bridge driver is needed before a "
                "PCMCIA device driver can be loaded. Without it, there is "
                "no way to detect or communicate with an inserted PCMCIA "
                "card. Please return to the \"Drivers & modules\" menu and "
                "select a PCMCIA bridge before returning here.";

            WORD_WRAPPED *wrapped = wordWrap(msgBody, TERM_SIZE.ws_col,
                NULL, NULL, 0, 0);
            printTextScreen(msgTitle, wrapped->str, wrapped->lines, 1);
            free(wrapped->str);
            free(wrapped);
            return;
        }
    
        char dlgMsg[256];
        snprintf(dlgMsg, 256, "The %s driver/module is being loaded. "
            "Please wait.", mod->description);
        showDialog(dlgMsg, 50);
        sleep(1);

        // Load driver's module via modprobe
        int result = runCmd("modprobe", mod->name, NULL);
        if (result != 0)
        {
            tcflush(STDIN_FILENO, TCIFLUSH);

            char msgTitle[MENU_ITEM_NAME_LEN];
            snprintf(msgTitle, MENU_ITEM_NAME_LEN,
                "Could not load driver/module");
            char msgBody[480] = "The selected driver/module could "
                "not be loaded. This likely means the hardware it targets "
                "is not present or addressable, and the module could not "
                "load without it. Please ensure the target hardware is "
                "properly connected when it is safe to do so, or that you "
                "are trying the correct driver.";

            WORD_WRAPPED *wrapped = wordWrap(msgBody, TERM_SIZE.ws_col,
                NULL, NULL, 0, 0);
            printTextScreen(msgTitle, wrapped->str, wrapped->lines, 1);
            free(wrapped->str);
            free(wrapped);

            return;
        }
        csvAppend(CONFIG.modules, CONFIG_MODULES_LEN, mod->name,
            strcmp(mod->category, "pbr") == 0);
        
        // If a PCMCIA bridge driver was just loaded, seed potential sockets
        if (strcmp(mod->category, "pbr") == 0)
        {
            seedPCMCIASockets();
            ANY_PBR_LOADED = 1;
        }
    }
    else
    {
        char dlgMsg[256];
        snprintf(dlgMsg, 256, "The %s driver/module is being unloaded. "
            "Please wait.", mod->description);
        showDialog(dlgMsg, 50);
        sleep(1);

        // Always remove module from CONFIG.modules so if it fails to unload
        // now, we know it won't be loaded next boot
        csvRemove(CONFIG.modules, mod->name);

        // Unload driver's module via rmmod
        int result = runCmd("rmmod", mod->name, NULL);
        if (result != 0)
        {
            tcflush(STDIN_FILENO, TCIFLUSH);
    
            char msgTitle[MENU_ITEM_NAME_LEN];
            snprintf(msgTitle, MENU_ITEM_NAME_LEN,
                "Could not unload driver/module");
            char msgBody[480] = "The selected driver/module could not be "
                "unloaded immediately. This could be due to it being "
                "currently in use. It has been removed from SHORKSET's "
                "saved configuration so that it will not be loaded upon "
                "reboot.";

            WORD_WRAPPED *wrapped = wordWrap(msgBody, TERM_SIZE.ws_col,
                NULL, NULL, 0, 0);
            printTextScreen(msgTitle, wrapped->str, wrapped->lines, 1);
            free(wrapped->str);
            free(wrapped);
        }
    }

    writeConf();
    tcflush(STDIN_FILENO, TCIFLUSH);
}

/**
 * Toggles the up (activated)/down (deactivated) status of the given network
 * interface to its opposite value.
 * @param id Network interface's menu item ID
 */
void toggleNetIf(const char *id)
{
    // Get pointer to the interface to operate on
    NetIfEntry *netIf = NULL;
    for(int i = 0; i < NET_IFS_NO; i++)
    {
        if(strcmp(NET_IFS[i].name, id) == 0)
        {
            netIf = &NET_IFS[i];
            break;
        }
    }
    if (!netIf)
    {
        EXIT_MSG = strdup("ERROR: could not find network interface");
        exit(1);
    }

    // Show notice dialog
    char dlgMsg[256];
    if (!netIf->up)
        snprintf(dlgMsg, 256, "Activating %s. Please wait.", id);
    else
        snprintf(dlgMsg, 256, "Deactivating %s. Please wait.", id);
    showDialog(dlgMsg, 50);
    sleep(1);

    // Get socket for operations
    int fdSocket = socket(AF_INET, SOCK_DGRAM, 0);
    if (fdSocket < 0)
    {
        EXIT_MSG = strdup("ERROR: could not create socket for network "
            "interface operations");
        exit(1);
    }

    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, netIf->name, IFNAMSIZ);

    // Read current flags
    if (ioctl(fdSocket, SIOCGIFFLAGS, &ifr) < 0)
    {
        close(fdSocket);
        EXIT_MSG = strdup("ERROR: could not read network interface flags "
            "from the system");
        exit(1);
    }

    // If netIf is currently down, set it up
    if (!netIf->up)
        ifr.ifr_flags |= IFF_UP;
    // ...and vice versa
    else
        ifr.ifr_flags &= ~IFF_UP;
    netIf->up = !netIf->up;

    // Write flags back
    if (ioctl(fdSocket, SIOCSIFFLAGS, &ifr) < 0)
    {
        close(fdSocket);
        EXIT_MSG = strdup("ERROR: could not write network interface flags "
            "back to the system");
        exit(1);
    }
    close(fdSocket);

    // If the interface is now "up", run DHCP so the connection can be
    // immediately available
    if (netIf->up)
    {
        char carrierPath[PATH_MAX];
        snprintf(carrierPath, PATH_MAX, "/sys/class/net/%s/carrier",
            netIf->name);

        int carrierReady = 0;
        // Make sure carrier is ready (and wait for up to 10 secs if not)
        for (int i = 0; i < 10; i++)
        {
            FILE *carrierFile = fopen(carrierPath, "r");
            if (carrierFile)
            {
                char carrierStatus = fgetc(carrierFile);
                fclose(carrierFile);
                if (carrierStatus == '1')
                {
                    carrierReady = 1;
                    break;
                }
            }
            sleep(1);
        }
        if (!carrierReady)
        {
            netIf->up = 0;

            char msgTitle[MENU_ITEM_NAME_LEN];
            snprintf(msgTitle, MENU_ITEM_NAME_LEN, "Could not establish a "
                "connection");
            char msgBody[350] = "The network interface carrier did not "
                "become ready after 10 seconds. Please ensure that your "
                "ethernet cable is plugged in and properly seated at both "
                "ends, that your ethernet cable or ports on both ends are "
                "not damaged, and that your router/switch works.";

            WORD_WRAPPED *wrapped = wordWrap(msgBody, TERM_SIZE.ws_col,
                NULL, NULL, 0, 0);
            printTextScreen(msgTitle, wrapped->str, wrapped->lines, 1);
            free(wrapped->str);
            free(wrapped);

            return;
        }

        pid_t pid = fork();
        if (pid < 0)
        {
            EXIT_MSG = strdup("ERROR: could not fork udhcpc process");
            exit(1);
        }

        if (pid == 0)
        {
            int ifNull = open("/dev/null", O_RDWR);
            if (ifNull < 0)
            {
                EXIT_MSG = strdup("ERROR: could not redirect udhcpc output "
                    "to /dev/null");
                exit(1);
            }

            dup2(ifNull, STDOUT_FILENO);
            dup2(ifNull, STDERR_FILENO);
            close(ifNull);

            execlp("udhcpc", "udhcpc", "-i", netIf->name, "-n", "-t", "3",
                "-T", "2", "-s", UDHCPC_DEFAULT_SCRIPT, (char *)NULL);

            _exit(1);
            EXIT_MSG = strdup("ERROR: could not run udhcpc");
            exit(1);
        }
    }

    // Now that we know the system changes worked, we can write the changes
    if (netIf->up)
        csvAppend(CONFIG.netIfs, CONFIG_NET_IFS_LEN, id, 0);
    else
        csvRemove(CONFIG.netIfs, id);
    writeConf();
}

/**
 * @brief 
 * 
 */
void toggleVGAFB16Force(void)
{
    int enabling = !getVGAFB16ForcePresent();

    if (enabling && !printYesNoScreen(
        "Force vga16fb mode",
        "By enabling this mode, the vga16fb driver will be forced to bind "
            "when a compatible display card is found. It should only be "
            "used if you know you have EGA- or VGA-compatible hardware. "
            "This will ignore your selected text mode or resolution, "
            "and the \"display resolution\" menu will be disabled until "
            "you disable this mode. Do you wish to continue?"))
        return;

    // Find and select a bootloader cfg file
    const char *cfg = NULL;
    for (int i = 0; i < CFG_PATHS_LEN; i++)
    {
        if (access(CFG_PATHS[i], F_OK) == 0)
        {
            cfg = CFG_PATHS[i];
            break;
        }
    }

    // If no cfg found, time to exit...
    if (!cfg)
    {
        EXIT_MSG = strdup("ERROR: no valid bootloader configuration file "
            "was found");
        exit(1);
    }

    // Open stream to cfg
    FILE *stream = fopen(cfg, "r");
    if (!stream)
    {
        EXIT_MSG = strdup("ERROR: failed to open bootloader configuration "
            "file");
        exit(1);
    }

    // Get cfg's contents length
    fseek(stream, 0, SEEK_END);
    size_t size = ftell(stream);
    rewind(stream);

    // Read cfg into buffer
    char *buffer = malloc(size + 1);
    fread(buffer, 1, size, stream);
    buffer[size] = '\0';
    fclose(stream);

    // Remove any existing vga16fb.force* and the space after it
    char *needle;
    while ((needle = strstr(buffer, "vga16fb.force")) != NULL)
    {
        char *end = needle;
        while (*end && *end != ' ' && *end != '\n')
            end++;
        if (*end == ' ')
            end++;
        memmove(needle, end, strlen(end) + 1);
    }
    size = strlen(buffer);

    // Ensure vga param is in the buffer
    char *vgaNeedle = strstr(buffer, "vga=");
    if (!vgaNeedle)
    {
        EXIT_MSG = strdup("ERROR: bootloader configuration missing the "
            "\"vga\" kernel parameter");
        free(buffer);
        exit(1);
    }

    char *result;
    size_t patchedSize;
    if (enabling)
    {
        // Ensure vga param is in the buffer
        char *vgaNeedle = strstr(buffer, "vga=");
        if (!vgaNeedle)
        {
            EXIT_MSG = strdup("ERROR: bootloader configuration missing the "
                "\"vga\" kernel parameter");
            free(buffer);
            exit(1);
        }

        // Assemble the patch and result string
        const char *forceArg = "vga16fb.force=1 ";
        int forceArgLen = strlen(forceArg);
        patchedSize = size + forceArgLen;
        result = malloc(patchedSize + 1);
        size_t prefix = vgaNeedle - buffer;

        // Make the patch
        memcpy(result, buffer, prefix);
        memcpy(result + prefix, forceArg, forceArgLen);
        strcpy(result + prefix + forceArgLen, vgaNeedle);
        free(buffer);
    }
    else
    {
        // Nothing to add...
        result = buffer;
        patchedSize = size;
    }

    // Save the new cfg
    stream = fopen(cfg, "w");
    if (!stream)
    {
        EXIT_MSG = strdup("ERROR: failed to write bootloader configuration "
            "file");
        free(result);
        exit(1);
    }
    fwrite(result, 1, patchedSize, stream);
    fclose(stream);
    free(result);
    sync();

    if (enabling)
    {
        char msgTitle[32] = "Force vga16fb mode";
        char msgBody[130] = "The force vga16fb mode has been enabled. A "
            "system restart is required before the changes will take "
            "effect.";

        WORD_WRAPPED *wrapped = wordWrap(msgBody, TERM_SIZE.ws_col, NULL,
            NULL, 0, 0);
        printTextScreen(msgTitle, wrapped->str, wrapped->lines, 1);
        free(wrapped->str);
        free(wrapped);

        saveDispRes((MenuItem){ "3840", "", "", NULL, 1 }, 1);
        writeConf();
    }
    else
    {
        char msgTitle[32] = "Force vga16fb mode";
        char msgBody[130] = "The force vga16fb mode has been disabled. A "
            "system restart is required before the changes will take "
            "effect.";

        WORD_WRAPPED *wrapped = wordWrap(msgBody, TERM_SIZE.ws_col, NULL,
            NULL, 0, 0);
        printTextScreen(msgTitle, wrapped->str, wrapped->lines, 1);
        free(wrapped->str);
        free(wrapped);
    }
}

/**
 * Writes CONFIG's current values into shorkset.conf.
 */
void writeConf(void)
{
    FILE *stream = fopen(DOT_CONF, "w");
    if (!stream)
    {
        size_t extMsgLen = 48 + strlen(DOT_CONF);
        EXIT_MSG = malloc(extMsgLen);
        snprintf(EXIT_MSG, extMsgLen, "ERROR: failed to write %s", DOT_CONF);
        exit(1);
    }

    fprintf(stream, "DISP_RES=%d\n", CONFIG.dispRes);
    fprintf(stream, "DYN_SWAP_ENABLED=%d\n", CONFIG.dynSwapEnabled);
    fprintf(stream, "FONT_COL_NAME=\"%s\"\n", CONFIG.fontColName);
    fprintf(stream, "FONT_COL_ANSI=\"%s\"\n", CONFIG.fontColANSI);
    fprintf(stream, "FONT_PSF=\"%s\"\n", CONFIG.fontPSF);
    fprintf(stream, "GPM_DEV=\"%s\"\n", CONFIG.gpmDev);
    fprintf(stream, "GPM_ENABLED=%d\n", CONFIG.gpmEnabled);
    fprintf(stream, "GPM_RESP=%d\n", CONFIG.gpmResp);
    fprintf(stream, "GPM_TYPE=\"%s\"\n", CONFIG.gpmType);
    fprintf(stream, "KEYMAP=\"%s\"\n", CONFIG.keymap);
    fprintf(stream, "MODULES=\"%s\"\n", CONFIG.modules);
    fprintf(stream, "NET_ENABLED=%d\n", CONFIG.netEnabled);
    fprintf(stream, "NET_IFS=\"%s\"\n", CONFIG.netIfs);
    fprintf(stream, "SPLASH_TYPE=%d\n", CONFIG.splashType);
    fprintf(stream, "VOLUME=%d\n", CONFIG.volume);
    fclose(stream);
    sync();
}
