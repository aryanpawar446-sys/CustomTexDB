#include <mod/amlmod.h>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <unistd.h>
#include <dlfcn.h>
#include <android/log.h>

MYMOD(net.custom.texdbloader, CustomTexDB, 1.0, Custom)
BEGIN_DEPLIST()
    ADD_DEPENDENCY_VER(net.rusjj.aml, 1.0)
END_DEPLIST()

typedef void* (*LoadTexDB_t)(const char* name, bool fullyLoad, int forcedFormat);
typedef void  (*RegisterTexDB_t)(void* db);

static LoadTexDB_t     orig_LoadTexDB = nullptr;
static RegisterTexDB_t fn_RegisterTexDB = nullptr;
static bool            g_CustomLoaded = false;
static char            g_LogPath[512] = {0};

static void WriteLog(const char* fmt, ...)
{
    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    __android_log_print(ANDROID_LOG_INFO, "CustomTexDB", "%s", buf);

    if (g_LogPath[0] != '\0')
    {
        FILE* lf = fopen(g_LogPath, "a");
        if (lf)
        {
            fprintf(lf, "%s\n", buf);
            fclose(lf);
        }
    }
}

static bool TexDBExists(const char* name)
{
    char path[512];
    const char* dataPath = aml->GetAndroidDataPath();

    snprintf(path, sizeof(path), "%s/texdb/%s/%s.txt", dataPath, name, name);
    if (access(path, F_OK) == 0) return true;

    snprintf(path, sizeof(path), "%s/files/texdb/%s/%s.txt", dataPath, name, name);
    if (access(path, F_OK) == 0) return true;

    return false;
}

static void LoadCustomDatabases(bool fullyLoad, int forcedFormat)
{
    char cfgPath[512];
    snprintf(cfgPath, sizeof(cfgPath), "%s/custom_texdb.txt", aml->GetConfigPath());

    FILE* f = fopen(cfgPath, "r");
    if (!f)
    {
        f = fopen(cfgPath, "w");
        if (f)
        {
            fprintf(f, "# Ek line me ek TexDB folder ka naam likhein\ncustom\n");
            fclose(f);
            WriteLog("Created default config: %s", cfgPath);
        }
        f = fopen(cfgPath, "r");
        if (!f)
        {
            WriteLog("ERROR: Cannot open config: %s", cfgPath);
            return;
        }
    }

    char line[128];
    while (fgets(line, sizeof(line), f))
    {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r' ||
                           line[len - 1] == ' '  || line[len - 1] == '\t'))
        {
            line[--len] = '\0';
        }
        if (len == 0 || line[0] == '#' || line[0] == ';') continue;

        if (!TexDBExists(line))
        {
            WriteLog("SKIPPED (not found): texdb/%s/%s.txt", line, line);
            continue;
        }

        void* db = orig_LoadTexDB(line, fullyLoad, forcedFormat);
        if (db)
        {
            fn_RegisterTexDB(db);
            WriteLog("LOADED & REGISTERED: %s (fmt=%d)", line, forcedFormat);
        }
        else
        {
            WriteLog("ERROR: Load returned null for %s", line);
        }
    }
    fclose(f);
}

static void* Hook_LoadTexDB(const char* name, bool fullyLoad, int forcedFormat)
{
    void* ret = orig_LoadTexDB(name, fullyLoad, forcedFormat);

    if (!g_CustomLoaded && name && (strcmp(name, "gta3") == 0 || strcmp(name, "txd") == 0))
    {
        g_CustomLoaded = true;
        LoadCustomDatabases(fullyLoad, forcedFormat);
    }

    return ret;
}

extern "C" void OnModLoad()
{
    snprintf(g_LogPath, sizeof(g_LogPath), "%s/custom_texdb.log", aml->GetConfigPath());
    FILE* lf = fopen(g_LogPath, "w");
    if (lf) fclose(lf);

    WriteLog("CustomTexDB plugin started.");

    void* hGTASA = aml->GetLibHandle("libGTASA.so");
    if (!hGTASA) hGTASA = dlopen("libGTASA.so", RTLD_LAZY);
    if (!hGTASA)
    {
        WriteLog("ERROR: libGTASA.so handle not found!");
        return;
    }

    auto pLoad = aml->GetSym(hGTASA, "_ZN22TextureDatabaseRuntime4LoadEPKcb21TextureDatabaseFormat");
    auto pReg  = aml->GetSym(hGTASA, "_ZN22TextureDatabaseRuntime8RegisterEPS_");

    if (!pLoad || !pReg)
    {
        WriteLog("ERROR: Symbols missing! Load=%p Reg=%p", (void*)pLoad, (void*)pReg);
        return;
    }

    fn_RegisterTexDB = (RegisterTexDB_t)pReg;
    aml->Hook((void*)pLoad, (void*)Hook_LoadTexDB, (void**)&orig_LoadTexDB);
    WriteLog("Hooked TextureDatabaseRuntime::Load successfully.");
}
