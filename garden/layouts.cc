#include "layouts.hh"
#include "names.hh"

#include <moppe/file_output.hh>
#include <moppe/platform/platform.hh>

#include <algorithm>
#include <fstream>
#include <iostream>

namespace moppe::garden {
  Layouts::Layouts (fs::path initial, bool remember)
      : m_home (std::move (initial)), m_root (m_home.parent_path ()),
        m_active (m_home), m_remember (remember) {
    if (m_home.filename () != "design.garden" &&
        (m_root.filename () == "Layouts" || m_root.filename () == "Examples"))
      m_root = m_root.parent_path ();
  }

  std::string Layouts::title (const fs::path& file) const {
    if (file == m_home && file.filename () == "design.garden")
      return "My garden";
    return file.stem ().string ();
  }

  fs::path Layouts::named (const std::string& name) const {
    check_name (name);
    return m_root / "Layouts" / (name + ".garden");
  }

  std::string Layouts::suggest (std::string base) const {
    if (!valid_title (base) || base.size () > 40)
      base = "Layout";
    auto value = base;
    int n = 1;
    while (value == title (m_home) || fs::exists (named (value)))
      value = base + " " + std::to_string (++n);
    return value;
  }

  Plan Layouts::read (const Survey& site, const fs::path& file) const {
    // The original design need not exist until the first planting.
    if (file != m_home && !fs::is_regular_file (fs::symlink_status (file)))
      throw std::runtime_error ("This layout is no longer available.");
    return Plan::read (site, file);
  }

  Plan Layouts::start (const Survey& site) {
    if (!m_remember)
      return read (site, m_active);
    std::ifstream last (m_root / "last-layout.txt");
    std::string name, other;
    if (!std::getline (last, name) || (!name.empty () && !valid_title (name)))
      return read (site, m_home);

    Plan plan;
    if (name.empty ())
      plan = read (site, m_home);
    else {
      try {
        auto file = named (name);
        plan = read (site, file);
        m_active = std::move (file);
      } catch (const std::exception& e) {
        std::cerr << "Dārzs: cannot resume " << name << ". " << e.what ()
                  << '\n';
        return read (site, m_home);
      }
    }
    // An empty line means My garden on either side. Older preferences
    // have only the active line and compared named layouts with My garden.
    if (!std::getline (last, other) || other.empty ()) {
      if (m_active != m_home)
        m_previous = m_home;
    } else if (valid_title (other) && other != name)
      m_previous = named (other);
    return plan;
  }

  std::optional<Plan> Layouts::comparison (const Survey& site) {
    if (m_previous.empty ())
      return {};
    try {
      return read (site, m_previous);
    } catch (const std::exception& e) {
      // Do not label an empty survey as a missing or invalid design.
      std::cerr << "Dārzs: cannot compare this layout. " << e.what () << '\n';
      m_previous.clear ();
      return {};
    }
  }

  void Layouts::remember () const {
    if (!m_remember)
      return;
    try {
      files::AtomicOutput output (m_root / "last-layout.txt");
      auto& out = output.stream ();
      if (m_active != m_home)
        out << title ();
      out << '\n';
      if (!m_previous.empty () && m_previous != m_home)
        out << other_title ();
      out << '\n';
      output.publish ();
    } catch (const std::exception& e) {
      // The design itself is already safe. Losing the reopening preference
      // must not turn a successful file change into a failed one.
      std::cerr << "Dārzs: cannot remember the open layout. " << e.what ()
                << '\n';
    }
  }

  namespace {
    std::vector<fs::path> named_files (const fs::path& path,
                                       std::string_view suffix) {
      std::vector<fs::path> files;
      if (!fs::is_directory (path))
        return files;
      for (const auto& entry : fs::directory_iterator (path))
        if (entry.path ().extension () == suffix && !entry.is_symlink () &&
            entry.is_regular_file ())
          files.push_back (entry.path ());
      std::ranges::sort (files);
      return files;
    }
  }

  std::vector<LayoutFile> Groups::list () const {
    std::vector<LayoutFile> result;
    for (const auto& file : named_files (directory, ".group")) {
      LayoutFile entry { file, file.stem ().string (), false, {} };
      try {
        entry.preview = Plan::read_group (file);
      } catch (const std::exception& e) {
        std::cerr << "Dārzs: " << file << ". " << e.what () << '\n';
      }
      result.push_back (std::move (entry));
    }
    return result;
  }

  std::vector<LayoutFile> Groups::available (const Survey& s,
                                             bool editing_site) const {
    auto entries = list ();
    Groups stock { platform::asset_path ("garden/examples/groups") };
    for (auto& sample : stock.list ()) {
      sample.example = true;
      entries.push_back (std::move (sample));
    }
    std::erase_if (entries, [&] (const LayoutFile& entry) {
      return entry.preview && std::ranges::any_of (
                                entry.preview->items, [&] (const Proposal& p) {
                                  return (editing_site && !p.site_feature ()) ||
                                         (!s.accepts_posts () && p.fixture ());
                                });
    });
    return entries;
  }

  std::string Groups::suggest () const {
    for (int i = 1;; ++i) {
      auto name = "Group " + std::to_string (i);
      if (!fs::exists (directory / (name + ".group")))
        return name;
    }
  }

  void Groups::save (const Plan& group, const std::string& title) const {
    check_name (title);
    fs::create_directories (directory);
    auto file = directory / (title + ".group");
    if (fs::exists (fs::symlink_status (file)))
      throw std::runtime_error ("There is already a group with this name.");
    group.save_group (file);
  }

  std::vector<LayoutFile> Layouts::list (const Survey& site) const {
    std::vector<LayoutFile> result;
    auto add = [&] (const fs::path& file, bool example) {
      LayoutFile entry { file, title (file), example, std::nullopt };
      try {
        entry.preview = read (site, file);
      } catch (const std::exception& e) {
        std::cerr << "Dārzs: " << file << ". " << e.what () << '\n';
      }
      result.push_back (std::move (entry));
    };
    add (m_home, m_home.parent_path () == m_root / "Examples");
    auto collect = [&] (const fs::path& path, bool example) {
      for (const auto& file : named_files (path, ".garden"))
        if (file != m_home)
          add (file, example);
    };
    collect (m_root / "Layouts", false);
    collect (m_root / "Examples", true);
    return result;
  }

  void Layouts::activate (const fs::path& file) {
    if (m_active != file) {
      m_previous = m_active;
      m_active = file;
      remember ();
    }
    m_unsaved = false;
  }

  void Layouts::save (const Survey& site, const Plan& plan) {
    m_unsaved = true;
    if (m_active.parent_path () == m_root / "Examples") {
      create (site, plan, suggest (title ()));
      return;
    }
    plan.save (site, m_active);
    m_unsaved = false;
  }

  void
  Layouts::create (const Survey& site, const Plan& plan, std::string name) {
    auto file = named (name);
    if (name == title (m_home) || fs::exists (file))
      throw std::runtime_error ("That name is taken. Please choose another.");
    plan.save (site, file);
    activate (file);
  }

  Plan Layouts::open (const Survey& site, const LayoutFile& entry) {
    if (m_unsaved)
      throw std::runtime_error ("Save a copy of your changes first.");
    auto loaded = read (site, entry.file);
    if (entry.example)
      create (site, loaded, suggest (entry.title));
    else
      activate (entry.file);
    return loaded;
  }

  Plan Layouts::swap (const Survey& site) {
    if (m_previous.empty ())
      throw std::runtime_error ("Open a second layout to compare.");
    auto other = m_previous;
    return open (site,
                 { other,
                   title (other),
                   other.parent_path () == m_root / "Examples",
                   {} });
  }
}
