#include "rgServer.h"

#include <string>
#include <vector>

int main(int argc, char* argv[])
{
  w2sdl::RguiServer server;

  std::vector<std::string> forwardedStrings;
  forwardedStrings.reserve(static_cast<size_t>(argc));
  if (argc > 0 && argv[0]) {
    forwardedStrings.emplace_back(argv[0]);
  }

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i] ? argv[i] : "";
    if ((arg == "--source" || arg == "-source") && i + 1 < argc && argv[i + 1]) {
      server.addCliSourceSpec(argv[++i]);
    } else if (arg.rfind("--source=", 0) == 0) {
      server.addCliSourceSpec(arg.substr(9));
    } else if (arg.rfind("-source=", 0) == 0) {
      server.addCliSourceSpec(arg.substr(8));
    } else if (arg == "-h") {
      forwardedStrings.emplace_back("--help");
    } else {
      forwardedStrings.push_back(arg);
    }
  }

  std::vector<char*> forwardedArgv;
  forwardedArgv.reserve(forwardedStrings.size());
  for (auto& s : forwardedStrings) {
    forwardedArgv.push_back(s.data());
  }

  server.executeFromArgs(static_cast<int>(forwardedArgv.size()), forwardedArgv.data());
  return 0;
}
