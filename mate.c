#define MATE_IMPLEMENTATION // Adds the implementation of functions for mate
#include "mate.h"

i32 main(void) {
  StartBuild();
  {
    {
      Executable executable = CreateExecutable((ExecutableOptions){
        .output = "http-uring",
        .std=FLAG_STD_C2X,
        .debug=0,
        .warnings=FLAG_WARNINGS,
        .error=FLAG_ERROR_MAX,
        .optimization=FLAG_OPTIMIZATION,
      });

      AddFile(executable, "./src/*.c");

      LinkSystemLibraries(executable, "uring");

      InstallExecutable(executable);
    }
    {
      Executable executable = CreateExecutable((ExecutableOptions){
        .output = "http-client",
        .std=FLAG_STD_C2X,
        .debug=0,
        .warnings=FLAG_WARNINGS,
        .error=FLAG_ERROR_MAX,
        .optimization=FLAG_OPTIMIZATION,
      });

      AddFile(executable, "./client/*.c");

      InstallExecutable(executable);

    }
  }
  EndBuild();
}
