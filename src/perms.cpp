#include "perms.hpp"

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <vector>

namespace chtui {

namespace {

char mode_type_char(mode_t m) {
  if (S_ISDIR(m)) return 'd';
  if (S_ISCHR(m)) return 'c';
  if (S_ISBLK(m)) return 'b';
  if (S_ISFIFO(m)) return 'p';
  if (S_ISSOCK(m)) return 's';
  return '-';
}

char exec_char(bool x, bool special, char on, char off) {
  return special ? (x ? on : off) : (x ? 'x' : '-');
}

bool parse_octal_mode(const std::string& tok, mode_t& out) {
  if (tok.empty() || tok.size() > 4) return false;
  mode_t m = 0;
  for (char c : tok) {
    if (c < '0' || c > '7') return false;
    m = static_cast<mode_t>((m << 3) | (c - '0'));
  }
  out = m & 07777;
  return true;
}

bool parse_ls_mode(const std::string& tok, mode_t& out) {
  std::size_t off = 0;
  if (tok.size() == 10) {
    if (std::strchr("-dcbpsl", tok[0]) == nullptr) return false;
    off = 1;
  } else if (tok.size() != 9) {
    return false;
  }
  mode_t m = 0;
  auto rw = [&](std::size_t idx, char expect, mode_t bit) {
    if (tok[idx] == expect) {
      m |= bit;
      return true;
    }
    return tok[idx] == '-';
  };
  auto ex = [&](std::size_t idx, char lo, char hi, mode_t xbit, mode_t sbit) {
    char c = tok[idx];
    if (c == 'x') {
      m |= xbit;
      return true;
    }
    if (c == lo) {
      m |= xbit | sbit;
      return true;
    }
    if (c == hi) {
      m |= sbit;
      return true;
    }
    return c == '-';
  };
  if (!rw(off + 0, 'r', S_IRUSR) || !rw(off + 1, 'w', S_IWUSR) ||
      !ex(off + 2, 's', 'S', S_IXUSR, S_ISUID) ||
      !rw(off + 3, 'r', S_IRGRP) || !rw(off + 4, 'w', S_IWGRP) ||
      !ex(off + 5, 's', 'S', S_IXGRP, S_ISGID) ||
      !rw(off + 6, 'r', S_IROTH) || !rw(off + 7, 'w', S_IWOTH) ||
      !ex(off + 8, 't', 'T', S_IXOTH, S_ISVTX)) {
    return false;
  }
  out = m & 07777;
  return true;
}

bool parse_symbolic_mode(const std::string& tok,
                         mode_t current_mode,
                         bool is_dir,
                         mode_t& out) {
  mode_t m = current_mode & 07777;
  std::size_t i = 0;
  while (i < tok.size()) {
    mode_t who = 0;
    while (i < tok.size()) {
      if (tok[i] == 'u') who |= S_IRWXU | S_ISUID;
      else if (tok[i] == 'g') who |= S_IRWXG | S_ISGID;
      else if (tok[i] == 'o') who |= S_IRWXO | S_ISVTX;
      else if (tok[i] == 'a') who |= 07777;
      else break;
      ++i;
    }
    if (who == 0) who = 07777;
    if (i >= tok.size() || std::strchr("+-=", tok[i]) == nullptr) return false;
    while (i < tok.size() && std::strchr("+-=", tok[i]) != nullptr) {
      char op = tok[i++];
      mode_t bits = 0;
      bool any = false;
      while (i < tok.size() && std::strchr(",+-=", tok[i]) == nullptr) {
        any = true;
        switch (tok[i++]) {
          case 'r': bits |= who & (S_IRUSR | S_IRGRP | S_IROTH); break;
          case 'w': bits |= who & (S_IWUSR | S_IWGRP | S_IWOTH); break;
          case 'x': bits |= who & (S_IXUSR | S_IXGRP | S_IXOTH); break;
          case 'X':
            if (is_dir || (current_mode & (S_IXUSR | S_IXGRP | S_IXOTH)) != 0) {
              bits |= who & (S_IXUSR | S_IXGRP | S_IXOTH);
            }
            break;
          case 's': bits |= who & (S_ISUID | S_ISGID); break;
          case 't': bits |= who & S_ISVTX; break;
          default: return false;
        }
      }
      if (!any && op != '=') return false;
      if (op == '+') m |= bits;
      else if (op == '-') m &= ~bits;
      else m = (m & ~who) | bits;
    }
    if (i < tok.size()) {
      if (tok[i] != ',' || i + 1 >= tok.size()) return false;
      ++i;
    }
  }
  out = m & 07777;
  return true;
}

bool is_chmod_flag(const std::string& tok) {
  return tok == "-v" || tok == "-c" || tok == "-f" ||
         tok == "--verbose" || tok == "--changes" || tok == "--silent" ||
         tok == "--quiet" || tok == "--";
}

}

std::vector<std::string> split_tokens(const std::string& s) {
  std::vector<std::string> out;
  std::size_t i = 0;
  while (i < s.size()) {
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    if (i >= s.size()) break;
    std::string tok;
    char quote = 0;
    while (i < s.size()) {
      char c = s[i];
      if (quote != 0) {
        if (c == quote) {
          quote = 0;
        } else {
          tok.push_back(c);
        }
      } else if (c == '\'' || c == '"') {
        quote = c;
      } else if (std::isspace(static_cast<unsigned char>(c))) {
        break;
      } else {
        tok.push_back(c);
      }
      ++i;
    }
    out.push_back(std::move(tok));
  }
  return out;
}

bool read_target(const std::string& path, TargetInfo& out, std::string& err) {
  struct stat st{};
  if (::stat(path.c_str(), &st) != 0) {
    err = std::strerror(errno);
    return false;
  }
  out = {path, mode_type_char(st.st_mode), st.st_mode & 07777, st.st_uid,
         st.st_gid};
  err.clear();
  return true;
}

PermBits mode_to_bits(mode_t m) {
  return {
      {(m & S_IRUSR) != 0, (m & S_IWUSR) != 0, (m & S_IXUSR) != 0},
      {(m & S_IRGRP) != 0, (m & S_IWGRP) != 0, (m & S_IXGRP) != 0},
      {(m & S_IROTH) != 0, (m & S_IWOTH) != 0, (m & S_IXOTH) != 0},
      (m & S_ISUID) != 0,
      (m & S_ISGID) != 0,
      (m & S_ISVTX) != 0,
  };
}

mode_t bits_to_mode(const PermBits& b) {
  return static_cast<mode_t>(
      (b.owner.r ? S_IRUSR : 0) | (b.owner.w ? S_IWUSR : 0) |
      (b.owner.x ? S_IXUSR : 0) | (b.group.r ? S_IRGRP : 0) |
      (b.group.w ? S_IWGRP : 0) | (b.group.x ? S_IXGRP : 0) |
      (b.other.r ? S_IROTH : 0) | (b.other.w ? S_IWOTH : 0) |
      (b.other.x ? S_IXOTH : 0) | (b.suid ? S_ISUID : 0) |
      (b.sgid ? S_ISGID : 0) | (b.sticky ? S_ISVTX : 0));
}

std::string format_octal(mode_t mode) {
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%04o", static_cast<unsigned>(mode & 07777));
  return buf;
}

std::string format_symbolic(char type_char, mode_t mode) {
  PermBits b = mode_to_bits(mode);
  return {
      type_char,
      b.owner.r ? 'r' : '-',
      b.owner.w ? 'w' : '-',
      exec_char(b.owner.x, b.suid, 's', 'S'),
      b.group.r ? 'r' : '-',
      b.group.w ? 'w' : '-',
      exec_char(b.group.x, b.sgid, 's', 'S'),
      b.other.r ? 'r' : '-',
      b.other.w ? 'w' : '-',
      exec_char(b.other.x, b.sticky, 't', 'T'),
  };
}

bool parse_chmod_command(const std::string& cmd,
                         mode_t current_mode,
                         bool is_dir,
                         mode_t& out_mode,
                         std::string& out_path,
                         std::string& err) {
  std::vector<std::string> tokens = split_tokens(cmd);
  if (tokens.empty()) {
    err = "empty chmod command";
    return false;
  }
  std::size_t idx = (tokens[0] == "chmod") ? 1 : 0;
  while (idx < tokens.size()) {
    if (tokens[idx] == "-R" || tokens[idx] == "--recursive") {
      err = "recursive (-R) is not supported";
      return false;
    }
    if (!is_chmod_flag(tokens[idx])) break;
    if (tokens[idx++] == "--") break;
  }
  if (idx >= tokens.size()) {
    err = "missing mode in chmod command";
    return false;
  }
  const std::string& mode_tok = tokens[idx++];
  mode_t parsed = 0;
  if (!parse_octal_mode(mode_tok, parsed) &&
      !parse_ls_mode(mode_tok, parsed) &&
      !parse_symbolic_mode(mode_tok, current_mode, is_dir, parsed)) {
    err = "invalid mode: " + mode_tok;
    return false;
  }
  out_path = (idx < tokens.size()) ? tokens[idx++] : std::string();
  if (idx < tokens.size()) {
    err = "unexpected argument: " + tokens[idx];
    return false;
  }
  out_mode = parsed;
  err.clear();
  return true;
}

bool apply_mode(const std::string& path, mode_t mode, std::string& err) {
  if (::chmod(path.c_str(), mode & 07777) != 0) {
    err = std::strerror(errno);
    return false;
  }
  err.clear();
  return true;
}

}
