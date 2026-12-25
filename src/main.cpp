#include "perms.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace chtui {
void run_ui(const TargetInfo& target);
}

int main(int argc, char* argv[]) {
  const char* path = nullptr;
  if (argc == 2) {
    std::string_view arg(argv[1]);
    if (arg == "-h" || arg == "--help") {
      std::cout << "usage: chtui [--] <path>\n"
                   "interactive tui for chmod, chown, and chgrp\n"
                   "  -h, --help     show this help\n"
                   "  -v, --version  show version\n";
      return 0;
    }
    if (arg == "-v" || arg == "--version") {
      std::cout << "chtui " CHTUI_VERSION "\n"
                   "Copyright (C) 2026 Ali Utku Çakır\n"
                   "License GPLv3: GNU GPL version 3 <https://gnu.org/licenses/gpl.html>\n";
      return 0;
    }
    path = argv[1];
  } else if (argc == 3 && std::string_view(argv[1]) == "--") {
    path = argv[2];
  } else {
    std::cerr << "usage: chtui [--] <path>\n";
    return 2;
  }

  chtui::TargetInfo target;
  std::string err;
  if (!chtui::read_target(path, target, err)) {
    std::cerr << "chtui: " << path << ": " << err << '\n';
    return 1;
  }

  chtui::run_ui(target);
  return 0;
}
