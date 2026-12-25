#include "owner.hpp"

#include "perms.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <grp.h>
#include <limits>
#include <pwd.h>
#include <unistd.h>

namespace chtui {

namespace {

IdEntry make_entry(unsigned long id, std::string name) {
  std::string label = name + " (" + std::to_string(id) + ")";
  return {id, std::move(name), std::move(label)};
}

void finalize_entries(std::vector<IdEntry>& entries,
                      unsigned long ensure_id,
                      std::string (*fallback)(unsigned long)) {
  std::sort(entries.begin(), entries.end(),
            [](const IdEntry& a, const IdEntry& b) { return a.id < b.id; });
  entries.erase(
      std::unique(entries.begin(), entries.end(),
                  [](const IdEntry& a, const IdEntry& b) { return a.id == b.id; }),
      entries.end());
  auto it = std::lower_bound(
      entries.begin(), entries.end(), ensure_id,
      [](const IdEntry& a, unsigned long id) { return a.id < id; });
  if (it == entries.end() || it->id != ensure_id) {
    entries.insert(it, make_entry(ensure_id, fallback(ensure_id)));
  }
}

bool is_owner_flag(const std::string& tok) {
  return tok == "-v" || tok == "-c" || tok == "-f" ||
         tok == "--verbose" || tok == "--changes" ||
         tok == "--silent" || tok == "--quiet" || tok == "--dereference" ||
         tok == "--";
}

template <typename IdT>
bool parse_decimal_id(const std::string& s, IdT& out) {
  if (s.empty() || !std::isdigit(static_cast<unsigned char>(s[0]))) return false;
  errno = 0;
  char* end = nullptr;
  unsigned long val = std::strtoul(s.c_str(), &end, 10);
  if (errno == ERANGE || end == s.c_str() || *end != '\0') return false;
  if (val > static_cast<unsigned long>(std::numeric_limits<IdT>::max())) return false;
  IdT id = static_cast<IdT>(val);
  if (id == static_cast<IdT>(-1)) return false;
  out = id;
  return true;
}

bool resolve_group(const std::string& s, gid_t& out_gid, std::string& err) {
  if (!s.empty() && s[0] != '+') {
    if (struct group* grp = ::getgrnam(s.c_str())) {
      out_gid = grp->gr_gid;
      return true;
    }
  }
  std::string raw = (!s.empty() && s[0] == '+') ? s.substr(1) : s;
  if (parse_decimal_id(raw, out_gid)) return true;
  err = s.empty() ? "invalid group" : "invalid group: " + s;
  return false;
}

}

std::string uid_to_name(uid_t uid) {
  struct passwd* pw = ::getpwuid(uid);
  return pw ? pw->pw_name : std::to_string(uid);
}

std::string gid_to_name(gid_t gid) {
  struct group* gr = ::getgrgid(gid);
  return gr ? gr->gr_name : std::to_string(gid);
}

std::vector<IdEntry> list_users(uid_t ensure_uid) {
  std::vector<IdEntry> out;
  ::setpwent();
  while (struct passwd* pw = ::getpwent()) {
    out.push_back(make_entry(static_cast<unsigned long>(pw->pw_uid), pw->pw_name));
  }
  ::endpwent();
  finalize_entries(out, static_cast<unsigned long>(ensure_uid),
                   [](unsigned long id) { return uid_to_name(static_cast<uid_t>(id)); });
  return out;
}

std::vector<IdEntry> list_groups(gid_t ensure_gid) {
  std::vector<IdEntry> out;
  ::setgrent();
  while (struct group* gr = ::getgrent()) {
    out.push_back(make_entry(static_cast<unsigned long>(gr->gr_gid), gr->gr_name));
  }
  ::endgrent();
  finalize_entries(out, static_cast<unsigned long>(ensure_gid),
                   [](unsigned long id) { return gid_to_name(static_cast<gid_t>(id)); });
  return out;
}

bool parse_ownership_command(const std::string& cmd,
                             uid_t& out_uid,
                             gid_t& out_gid,
                             std::string& out_path,
                             std::string& err) {
  std::vector<std::string> tokens = split_tokens(cmd);
  if (tokens.empty()) {
    err = "empty ownership command";
    return false;
  }
  bool chgrp_mode = tokens[0] == "chgrp";
  std::size_t idx = (chgrp_mode || tokens[0] == "chown") ? 1 : 0;
  while (idx < tokens.size()) {
    if (tokens[idx] == "-R" || tokens[idx] == "--recursive") {
      err = "recursive (-R) is not supported";
      return false;
    }
    if (tokens[idx] == "-h" || tokens[idx] == "--no-dereference") {
      err = "no-dereference (-h) is not supported";
      return false;
    }
    if (!is_owner_flag(tokens[idx])) break;
    if (tokens[idx++] == "--") break;
  }
  if (idx >= tokens.size()) {
    err = "missing ownership spec";
    return false;
  }

  const std::string& spec = tokens[idx++];
  out_uid = static_cast<uid_t>(-1);
  out_gid = static_cast<gid_t>(-1);

  if (chgrp_mode) {
    if (!resolve_group(spec, out_gid, err)) return false;
  } else {
    std::size_t sep = spec.find(':');
    std::string u = sep == std::string::npos ? spec : spec.substr(0, sep);
    std::string g = sep == std::string::npos ? std::string() : spec.substr(sep + 1);
    if (u.empty() && g.empty()) {
      err = "invalid spec: " + spec;
      return false;
    }
    if (!u.empty()) {
      struct passwd* pw = u[0] == '+' ? nullptr : ::getpwnam(u.c_str());
      if (pw != nullptr) {
        out_uid = pw->pw_uid;
        if (sep != std::string::npos && g.empty()) out_gid = pw->pw_gid;
      } else {
        if (sep != std::string::npos && g.empty()) {
          err = "invalid spec: " + spec;
          return false;
        }
        std::string raw = u[0] == '+' ? u.substr(1) : u;
        if (!parse_decimal_id(raw, out_uid)) {
          err = "invalid user: " + u;
          return false;
        }
      }
    }
    if (!g.empty() && !resolve_group(g, out_gid, err)) return false;
  }

  out_path = idx < tokens.size() ? tokens[idx++] : std::string();
  if (idx < tokens.size()) {
    err = "unexpected argument: " + tokens[idx];
    return false;
  }
  err.clear();
  return true;
}

bool apply_owner(const std::string& path, uid_t uid, gid_t gid, std::string& err) {
  if (::chown(path.c_str(), uid, gid) != 0) {
    err = std::strerror(errno);
    return false;
  }
  err.clear();
  return true;
}

}
