#include "owner.hpp"
#include "perms.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <ftxui/ftxui.hpp>
#include <functional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace chtui {

namespace {

struct IdList {
  std::vector<IdEntry> entries;
  std::vector<std::string> labels;
  int sel = 0;
  bool enabled = true;
  std::string (*lookup)(unsigned long) = nullptr;
};

void sync_labels(IdList& list) {
  list.labels.clear();
  list.labels.reserve(list.entries.size());
  for (const auto& e : list.entries) list.labels.push_back(e.label);
}

void select_id(IdList& list, unsigned long id) {
  auto it = std::lower_bound(
      list.entries.begin(), list.entries.end(), id,
      [](const IdEntry& e, unsigned long v) { return e.id < v; });
  if (it == list.entries.end() || it->id != id) {
    std::string name = list.lookup(id);
    std::string label = name + " (" + std::to_string(id) + ")";
    it = list.entries.insert(it, {id, std::move(name), std::move(label)});
    sync_labels(list);
  }
  list.sel = static_cast<int>(it - list.entries.begin());
}

IdList make_id_list(std::vector<IdEntry> entries,
                    unsigned long init_id,
                    std::string (*lookup)(unsigned long)) {
  IdList list{std::move(entries), {}, 0, true, lookup};
  sync_labels(list);
  select_id(list, init_id);
  return list;
}

std::string name_for_id(const IdList& list, unsigned long id) {
  auto it = std::lower_bound(
      list.entries.begin(), list.entries.end(), id,
      [](const IdEntry& e, unsigned long v) { return e.id < v; });
  if (it != list.entries.end() && it->id == id) return it->name;
  return std::to_string(id);
}

ftxui::Element label_row(std::string_view label, ftxui::Element content) {
  using namespace ftxui;
  return hbox({
             text(label) | bold | size(WIDTH, EQUAL, 8),
             separator(),
             std::move(content) | xflex,
         }) |
         xflex;
}

ftxui::Component trio_column(Trio& trio) {
  return ftxui::Container::Vertical({
      ftxui::Checkbox("Read", &trio.r),
      ftxui::Checkbox("Write", &trio.w),
      ftxui::Checkbox("Execute", &trio.x),
  });
}

ftxui::Element render_col(std::string_view title,
                          bool focused,
                          ftxui::Element body,
                          bool toggleable = false,
                          bool enabled = true) {
  using namespace ftxui;
  Element header = toggleable
                       ? hbox({text(enabled ? "▣ " : "☐ "), text(title) | bold})
                       : (text(title) | bold);
  if (!enabled) {
    header |= dim;
    body |= dim;
  } else if (focused) {
    header |= color(Color::Cyan);
  }
  return vbox({header, std::move(body)}) | xflex;
}

ftxui::Component make_input(std::string& buf,
                            int& cursor,
                            const char* placeholder,
                            const bool* visible,
                            std::function<void()> on_change = {}) {
  auto opt = ftxui::InputOption::Default();
  opt.content = &buf;
  opt.placeholder = placeholder;
  opt.multiline = false;
  opt.cursor_position = &cursor;
  if (on_change) opt.on_change = std::move(on_change);
  return ftxui::Maybe(ftxui::Input(opt), visible);
}

int find_match(const std::vector<IdEntry>& entries,
               const std::string& query,
               int start,
               int step) {
  if (entries.empty() || query.empty()) return -1;
  auto contains_ci = [&](const std::string& hay) {
    return std::search(
               hay.begin(), hay.end(), query.begin(), query.end(),
               [](char a, char b) {
                 return std::tolower(static_cast<unsigned char>(a)) ==
                        std::tolower(static_cast<unsigned char>(b));
               }) != hay.end();
  };
  int n = static_cast<int>(entries.size());
  for (int k = 0; k < n; ++k) {
    int idx = ((start + k * step) % n + n) % n;
    if (contains_ci(entries[idx].label)) return idx;
  }
  return -1;
}

std::string full_path(const std::string& p) {
  std::error_code ec;
  auto abs = std::filesystem::absolute(p, ec);
  return ec ? p : abs.lexically_normal().string();
}

std::string trim_ws(const std::string& s) {
  std::size_t b = 0;
  while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
  std::size_t e = s.size();
  while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
  return s.substr(b, e - b);
}

std::string quote_path(const std::string& p) {
  bool need = false;
  for (char c : p) {
    if (std::isspace(static_cast<unsigned char>(c)) || c == '\'' || c == '"') {
      need = true;
      break;
    }
  }
  if (!need) return p;
  if (p.find('\'') == std::string::npos) return "'" + p + "'";
  if (p.find('"') == std::string::npos) return "\"" + p + "\"";
  std::string out;
  for (char c : p) {
    if (c == '\'') out += "\"'\"";
    else {
      out.push_back('\'');
      out.push_back(c);
      out.push_back('\'');
    }
  }
  return out;
}

}

void run_ui(const TargetInfo& initial_target) {
  using namespace ftxui;

  TargetInfo target = initial_target;
  PermBits bits = mode_to_bits(target.initial_mode);
  std::string error_msg;
  auto app = App::FitComponent();
  const int term_w = Terminal::Size().dimx;
  const int box_w = term_w > 0 ? std::min(term_w, 84) : 84;

  std::vector<std::string> tab_names = {"Permission", "Ownership"};
  int tab_idx = 0;
  auto tab_toggle = Toggle(&tab_names, &tab_idx);

  IdList users = make_id_list(
      list_users(target.initial_uid), static_cast<unsigned long>(target.initial_uid),
      +[](unsigned long id) { return uid_to_name(static_cast<uid_t>(id)); });
  IdList groups = make_id_list(
      list_groups(target.initial_gid), static_cast<unsigned long>(target.initial_gid),
      +[](unsigned long id) { return gid_to_name(static_cast<gid_t>(id)); });

  bool editing = false;
  std::string target_buf;
  std::string preview_buf;
  std::string edit_orig_target;
  std::string edit_orig_cmd;
  int target_cursor = 0;
  int preview_cursor = 0;

  bool searching = false;
  bool search_group = false;
  std::string search_buf;
  int search_cursor = 0;

  auto cur_user = [&]() -> const IdEntry& { return users.entries[users.sel]; };
  auto cur_group = [&]() -> const IdEntry& { return groups.entries[groups.sel]; };
  auto cur_uid = [&] { return static_cast<uid_t>(cur_user().id); };
  auto cur_gid = [&] { return static_cast<gid_t>(cur_group().id); };

  auto ownership_cmd = [&](const std::string& path) -> std::string {
    if (!users.enabled && !groups.enabled) return {};
    bool u_chg = cur_uid() != target.initial_uid;
    bool g_chg = cur_gid() != target.initial_gid;
    bool u_on = users.enabled && (!groups.enabled || u_chg || !g_chg);
    bool g_on = groups.enabled && (!users.enabled || g_chg || !u_chg);
    if (!u_on) return "chgrp " + cur_group().name + " " + path;
    if (!g_on) return "chown " + cur_user().name + " " + path;
    return "chown " + cur_user().name + ":" + cur_group().name + " " + path;
  };

  auto do_apply = [&] {
    mode_t mode = bits_to_mode(bits);
    uid_t uid = cur_uid();
    gid_t gid = cur_gid();
    bool mode_chg = mode != target.initial_mode;
    bool owner_chg = users.enabled && uid != target.initial_uid;
    bool group_chg = groups.enabled && gid != target.initial_gid;

    if (owner_chg || group_chg) {
      if (!apply_owner(target.path,
                       owner_chg ? uid : static_cast<uid_t>(-1),
                       group_chg ? gid : static_cast<gid_t>(-1), error_msg)) {
        return;
      }
      if (owner_chg) target.initial_uid = uid;
      if (group_chg) target.initial_gid = gid;
    }
    if (mode_chg) {
      if (!apply_mode(target.path, mode, error_msg)) return;
      target.initial_mode = mode;
    }
    app.Exit();
  };

  auto do_reset = [&] {
    bits = mode_to_bits(target.initial_mode);
    users.enabled = true;
    groups.enabled = true;
    select_id(users, static_cast<unsigned long>(target.initial_uid));
    select_id(groups, static_cast<unsigned long>(target.initial_gid));
    error_msg.clear();
  };

  auto owner_col = trio_column(bits.owner);
  auto group_col = trio_column(bits.group);
  auto other_col = trio_column(bits.other);
  auto perms_view =
      Renderer(Container::Horizontal({owner_col, group_col, other_col}), [&] {
        return hbox({
            render_col("Owner", owner_col->Focused(), owner_col->Render()),
            separator(),
            render_col("Group", group_col->Focused(), group_col->Render()),
            separator(),
            render_col("Other", other_col->Focused(), other_col->Render()),
        });
      });

  auto cb_suid = Checkbox("SetUID", &bits.suid);
  auto cb_sgid = Checkbox("SetGID", &bits.sgid);
  auto cb_sticky = Checkbox("Sticky", &bits.sticky);
  auto special_view =
      Renderer(Container::Horizontal({cb_suid, cb_sgid, cb_sticky}), [&] {
        return hbox({cb_suid->Render(), text("  "), cb_sgid->Render(),
                     text("  "), cb_sticky->Render()});
      });

  auto perm_tab =
      Renderer(Container::Vertical({perms_view, special_view}), [&] {
        return vbox({
                   label_row("Perms", perms_view->Render()),
                   separator(),
                   label_row("Special", special_view->Render()),
               }) |
               size(HEIGHT, EQUAL, 6);
      });

  auto run_search = [&](int offset, int step) {
    IdList& list = search_group ? groups : users;
    int hit = find_match(list.entries, search_buf, list.sel + offset, step);
    if (hit >= 0) list.sel = hit;
  };

  auto target_slot =
      make_input(target_buf, target_cursor, "target path", &editing);
  auto preview_slot =
      make_input(preview_buf, preview_cursor, "chmod / chown / chgrp", &editing);
  auto search_slot = make_input(
      search_buf, search_cursor, "name or id...", &searching,
      [&] { run_search(0, 1); });

  auto owner_menu = Menu(&users.labels, &users.sel);
  auto group_menu = Menu(&groups.labels, &groups.sel);
  auto menu_box = [&](const Component& m, bool show_search) {
    if (show_search) {
      return vbox({
          m->Render() | vscroll_indicator | frame | size(HEIGHT, EQUAL, 4),
          hbox({text("/ "), search_slot->Render() | xflex}),
      });
    }
    return m->Render() | vscroll_indicator | frame | size(HEIGHT, EQUAL, 5);
  };
  auto ownership_view =
      Renderer(Container::Horizontal({owner_menu, group_menu}), [&] {
        return hbox({
            render_col("Owner", owner_menu->Focused(),
                       menu_box(owner_menu, searching && !search_group), true,
                       users.enabled),
            separator(),
            render_col("Group", group_menu->Focused(),
                       menu_box(group_menu, searching && search_group), true,
                       groups.enabled),
        });
      });
  auto owner_tab =
      Renderer(Container::Vertical({ownership_view, search_slot}), [&] {
        return label_row("Owner", ownership_view->Render()) |
               size(HEIGHT, EQUAL, 6);
      });

  auto tab_body = Container::Tab({perm_tab, owner_tab}, &tab_idx);

  auto apply_btn = Button("Apply", do_apply);
  auto reset_btn = Button("Reset", do_reset);
  auto cancel_btn = Button("Cancel", [&] { app.Exit(); });
  auto actions_view =
      Renderer(Container::Horizontal({apply_btn, reset_btn, cancel_btn}), [&] {
        return hbox({apply_btn->Render(), text(" "), reset_btn->Render(),
                     text(" "), cancel_btn->Render()});
      });

  int root_sel = 2;
  auto root = Container::Vertical(
      {tab_toggle, target_slot, tab_body, preview_slot, actions_view},
      &root_sel);

  auto enter_edit = [&] {
    edit_orig_target = full_path(target.path);
    target_buf = edit_orig_target;
    target_cursor = static_cast<int>(target_buf.size());
    std::string qpath = quote_path(target_buf);
    edit_orig_cmd =
        tab_idx == 0 ? ("chmod " + format_octal(bits_to_mode(bits)) + " " + qpath)
                     : ownership_cmd(qpath);
    if (edit_orig_cmd.empty()) {
      edit_orig_cmd =
          "chown " + cur_user().name + ":" + cur_group().name + " " + qpath;
    }
    preview_buf = edit_orig_cmd;
    preview_cursor = static_cast<int>(preview_buf.size());
    error_msg.clear();
    editing = true;
    target_slot->TakeFocus();
  };

  auto exit_edit = [&] {
    editing = false;
    error_msg.clear();
    tab_body->TakeFocus();
  };

  auto commit_edit = [&] {
    std::string next_path = trim_ws(target_buf);
    bool target_chg = next_path != edit_orig_target;
    bool preview_chg = preview_buf != edit_orig_cmd;
    if (!target_chg && !preview_chg) {
      exit_edit();
      return;
    }

    TargetInfo next_target = target;
    PermBits next_bits = bits;
    uid_t next_uid = cur_uid();
    gid_t next_gid = cur_gid();
    bool next_u_en = users.enabled;
    bool next_g_en = groups.enabled;

    auto load_target = [&](const std::string& path) {
      if (!read_target(path, next_target, error_msg)) return false;
      next_bits = mode_to_bits(next_target.initial_mode);
      next_uid = next_target.initial_uid;
      next_gid = next_target.initial_gid;
      next_u_en = true;
      next_g_en = true;
      return true;
    };
    auto is_new_cmd_path = [&](const std::string& p) {
      return !target_chg && !p.empty() && p != edit_orig_target &&
             p != next_target.path;
    };

    if (target_chg) {
      if (next_path.empty()) {
        error_msg = "empty target path";
        return;
      }
      if (!load_target(next_path)) return;
    }

    if (preview_chg) {
      std::string cmd_path;
      if (tab_idx == 0) {
        mode_t parsed_mode = 0;
        if (!parse_chmod_command(preview_buf, bits_to_mode(next_bits),
                                 next_target.type_char == 'd', parsed_mode,
                                 cmd_path, error_msg)) {
          return;
        }
        if (is_new_cmd_path(cmd_path) &&
            (!load_target(cmd_path) ||
             !parse_chmod_command(preview_buf, next_target.initial_mode,
                                  next_target.type_char == 'd', parsed_mode,
                                  cmd_path, error_msg))) {
          return;
        }
        next_bits = mode_to_bits(parsed_mode);
      } else {
        uid_t parsed_u = static_cast<uid_t>(-1);
        gid_t parsed_g = static_cast<gid_t>(-1);
        if (!parse_ownership_command(preview_buf, parsed_u, parsed_g, cmd_path,
                                     error_msg)) {
          return;
        }
        if (is_new_cmd_path(cmd_path) && !load_target(cmd_path)) return;
        next_u_en = parsed_u != static_cast<uid_t>(-1);
        next_g_en = parsed_g != static_cast<gid_t>(-1);
        if (next_u_en) next_uid = parsed_u;
        if (next_g_en) next_gid = parsed_g;
      }
    }

    target = std::move(next_target);
    bits = next_bits;
    users.enabled = next_u_en;
    groups.enabled = next_g_en;
    select_id(users, static_cast<unsigned long>(next_uid));
    select_id(groups, static_cast<unsigned long>(next_gid));
    exit_edit();
  };

  auto layout = Renderer(root, [&] {
    mode_t mode = bits_to_mode(bits);
    std::string oct = format_octal(mode);

    auto target_el =
        editing
            ? target_slot->Render()
            : text(target.path + " (" +
                   format_symbolic(target.type_char, target.initial_mode) +
                   " / " + format_octal(target.initial_mode) + "  " +
                   name_for_id(users, static_cast<unsigned long>(target.initial_uid)) +
                   ":" +
                   name_for_id(groups, static_cast<unsigned long>(target.initial_gid)) +
                   ")");

    Element preview_el;
    if (editing) {
      preview_el = preview_slot->Render();
    } else if (tab_idx == 0) {
      preview_el = text(format_symbolic(target.type_char, mode) + "  " + oct +
                        "  chmod " + oct + " " + target.path) |
                   (mode != target.initial_mode ? (color(Color::Green) | bold)
                                                : dim);
    } else {
      std::string cmd = ownership_cmd(target.path);
      std::string who =
          (users.enabled ? cur_user().name : "-") + ":" +
          (groups.enabled ? cur_group().name : "-");
      bool dirty = (users.enabled && cur_uid() != target.initial_uid) ||
                   (groups.enabled && cur_gid() != target.initial_gid);
      preview_el = text(who + "  " + (cmd.empty() ? "(no change)" : cmd)) |
                   (dirty ? (color(Color::Green) | bold) : dim);
    }

    Element footer =
        !error_msg.empty()
            ? label_row("Error", text(error_msg) | color(Color::Red) | bold)
            : label_row(
                  "Keys",
                  text(editing
                           ? "tab/arrows: switch field  enter: lock  esc: cancel edit"
                           : searching
                                 ? "type name/id  up/down: next/prev  enter/esc: done"
                                 : tab_idx == 1
                                       ? "hjkl: move  enter: next  spc: toggle  s: find  i: edit  a: apply  q: quit"
                                       : "arrows/hjkl: move  1/2: tab  i: edit  a: apply  r: reset  q: quit") |
                      dim);

    Elements rows = {
        label_row("Tab", tab_toggle->Render()),
        separator(),
        label_row("Target", std::move(target_el)),
        separator(),
        tab_body->Render(),
        separator(),
        label_row("Preview", std::move(preview_el)),
        separator(),
        label_row("Actions", actions_view->Render()),
        separator(),
        std::move(footer),
    };

    return vbox(std::move(rows)) | border | size(WIDTH, EQUAL, box_w) |
           size(HEIGHT, EQUAL, 20);
  });

  auto ui = layout | CatchEvent([&](Event event) {
              if (editing) {
                if (event.is_mouse()) return true;
                if (event == Event::Return) {
                  commit_edit();
                  return true;
                }
                if (event == Event::Escape) {
                  exit_edit();
                  return true;
                }
                if (event == Event::Tab || event == Event::TabReverse) {
                  (target_slot->Focused() ? preview_slot : target_slot)->TakeFocus();
                  return true;
                }
                if (event == Event::ArrowDown || event == Event::ArrowUp) {
                  (event == Event::ArrowDown ? preview_slot : target_slot)->TakeFocus();
                  return true;
                }
                return false;
              }
              if (searching) {
                if (event.is_mouse()) return true;
                if (event == Event::Return || event == Event::Escape) {
                  searching = false;
                  (search_group ? group_menu : owner_menu)->TakeFocus();
                  return true;
                }
                if (event == Event::ArrowDown || event == Event::Tab) {
                  run_search(1, 1);
                  return true;
                }
                if (event == Event::ArrowUp || event == Event::TabReverse) {
                  run_search(-1, -1);
                  return true;
                }
                return false;
              }
              if (tab_idx == 1 && event == Event::Character(' ')) {
                if (owner_menu->Focused()) {
                  users.enabled = !users.enabled;
                  error_msg.clear();
                  return true;
                }
                if (group_menu->Focused()) {
                  groups.enabled = !groups.enabled;
                  error_msg.clear();
                  return true;
                }
              }
              if (event == Event::Return) {
                if (tab_toggle->Focused()) {
                  tab_body->TakeFocus();
                  return true;
                }
                if (tab_idx == 1) {
                  if (owner_menu->Focused()) {
                    (groups.enabled ? group_menu : actions_view)->TakeFocus();
                    return true;
                  }
                  if (group_menu->Focused()) {
                    actions_view->TakeFocus();
                    return true;
                  }
                }
              }
              if (tab_idx == 1 && event == Event::Character('s')) {
                search_group = group_menu->Focused();
                search_buf.clear();
                search_cursor = 0;
                error_msg.clear();
                searching = true;
                search_slot->TakeFocus();
                return true;
              }
              if (event == Event::Character('1') || event == Event::Character('2')) {
                tab_idx = event == Event::Character('2') ? 1 : 0;
                error_msg.clear();
                tab_body->TakeFocus();
                return true;
              }
              if (event == Event::Character('i')) {
                enter_edit();
                return true;
              }
              if (event == Event::Character('q') || event == Event::Escape) {
                app.Exit();
                return true;
              }
              if (event == Event::Character('a')) {
                do_apply();
                return true;
              }
              if (event == Event::Character('r')) {
                do_reset();
                return true;
              }
              return false;
            });

  app.Loop(ui);
}

}
