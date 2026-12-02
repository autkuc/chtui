#include "perms.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace chtui {
void run_ui(const TargetInfo& target);
}

int main(int argc, char* argv[]) {
  if (argc != 2) {
    std::cerr << "usage: chtui <path>\n";
    return 2;
  }

  std::string_view arg(argv[1]);
  if (arg == "-h" || arg == "--help") {
    std::cout << "usage: chtui <path>\n"
                 "interactive tui for chmod, chown, and chgrp\n";
    return 0;
  }
  if (arg == "-v" || arg == "--version") {
    std::cout << "chtui 0.1.0\n"
                 "Copyright (C) 2026 Ali Utku Çakır\n"
                 "License GPLv3: GNU GPL version 3 <https://gnu.org/licenses/gpl.html>\n";
    return 0;
  }

  chtui::TargetInfo target;
  std::string err;
  if (!chtui::read_target(argv[1], target, err)) {
    std::cerr << "chtui: " << argv[1] << ": " << err << '\n';
    return 1;
  }

  chtui::run_ui(target);
  return 0;
}
