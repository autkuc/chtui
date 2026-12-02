#pragma once

#include <string>
#include <sys/types.h>
#include <vector>

namespace chtui {

struct IdEntry {
  unsigned long id = 0;
  std::string name;
  std::string label;
};

std::vector<IdEntry> list_users(uid_t ensure_uid);
std::vector<IdEntry> list_groups(gid_t ensure_gid);
std::string uid_to_name(uid_t uid);
std::string gid_to_name(gid_t gid);
bool parse_ownership_command(const std::string& cmd,
                             uid_t& out_uid,
                             gid_t& out_gid,
                             std::string& out_path,
                             std::string& err);
bool apply_owner(const std::string& path, uid_t uid, gid_t gid, std::string& err);

}
