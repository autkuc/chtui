#pragma once

#include <string>
#include <sys/types.h>
#include <vector>

namespace chtui {

struct Trio {
  bool r = false;
  bool w = false;
  bool x = false;
};

struct PermBits {
  Trio owner;
  Trio group;
  Trio other;
  bool suid = false;
  bool sgid = false;
  bool sticky = false;
};

struct TargetInfo {
  std::string path;
  char type_char = '-';
  mode_t initial_mode = 0;
  uid_t initial_uid = 0;
  gid_t initial_gid = 0;
};

std::vector<std::string> split_tokens(const std::string& s);
bool read_target(const std::string& path, TargetInfo& out, std::string& err);
PermBits mode_to_bits(mode_t mode);
mode_t bits_to_mode(const PermBits& bits);
std::string format_octal(mode_t mode);
std::string format_symbolic(char type_char, mode_t mode);
bool parse_chmod_command(const std::string& cmd,
                         mode_t current_mode,
                         bool is_dir,
                         mode_t& out_mode,
                         std::string& out_path,
                         std::string& err);
bool apply_mode(const std::string& path, mode_t mode, std::string& err);

}
