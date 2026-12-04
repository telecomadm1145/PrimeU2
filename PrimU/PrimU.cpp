// PrimU.cpp : Defines the entry point for the console application.
//

#ifdef _WIN32
#include "Win32SyncPrimitives.h"
#else
#include "StdSyncPrimitives.h"
#endif
#include "executable.h"
#include "executor.h"
#include "stdafx.h"
#include "svclogwin.h"

#ifdef __ANDROID__
// SDL_main.h renames main() to SDL_main(), which SDLActivity calls.
#include <SDL.h>
#include <cstdio>
#include <filesystem>
#include <unistd.h>

// Android has no working directory or console: run from the app's external
// files dir (/sdcard/Android/data/<package>/files), where the user puts the
// firmware files, and log there.
static bool AndroidPrepareDataDir() {
  const char *dir = SDL_AndroidGetExternalStoragePath();
  if (!dir || chdir(dir) != 0)
    return false;
  freopen("primu.log", "w", stdout);
  freopen("primu.log", "a", stderr);
  setvbuf(stdout, nullptr, _IOLBF, 0);
  // syscalls_sdk.json ships in the APK assets.
  if (!std::filesystem::exists("syscalls_sdk.json")) {
    if (SDL_RWops *in = SDL_RWFromFile("syscalls_sdk.json", "rb")) {
      Sint64 n = SDL_RWsize(in);
      std::string buf(n > 0 ? (size_t)n : 0, '\0');
      SDL_RWread(in, buf.data(), 1, buf.size());
      SDL_RWclose(in);
      if (FILE *out = fopen("syscalls_sdk.json", "wb")) {
        fwrite(buf.data(), 1, buf.size(), out);
        fclose(out);
      }
    }
  }
  const char *need[] = {"PRIME_OS.ROM", "PRIME_MASTER.DAT",
                        "prime_data/A/programs/misc/armfir.elf"};
  for (const char *f : need) {
    if (!std::filesystem::exists(f)) {
      std::string msg = std::string("Missing ") + f +
                        "\n\nCopy the firmware files into:\n" + dir;
      SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "PrimU", msg.c_str(),
                               nullptr);
      return false;
    }
  }
  return true;
}
#endif


#ifdef _WIN32
ISyncFactory *g_SyncFactory = new Win32SyncFactory();
#else
ISyncFactory *g_SyncFactory = new StdSyncFactory();
#endif

int main(int argc, char **argv) {
  // if (argc != 2)
  //{
  //     printf("Usage: %s armfir.elf\n", argv[0]);
  //     return 1;
  // }
#ifdef __ANDROID__
  if (!AndroidPrepareDataDir())
    return 1;
#endif
  SVCNameRegistry::Instance().LoadFromFile("syscalls_sdk.json");
  Executable exec((char *)"prime_data/A/programs/misc/armfir.elf");

  if (exec.get_state() == EXEC_LOAD_FAILED) {
    printf("Failed to load executable");
    return 1;
  }

  if (!sExecutor->Initialize(&exec)) {
    printf("Initializing VM failed. Returned:%i", sExecutor->GetLastError());
    return 1;
  }

  sExecutor->Execute();
  // Executor loops infinitely inside Execute() now.
  sExecutor->Cleanup();

  return 0;
}
