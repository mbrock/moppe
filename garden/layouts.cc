#include "layouts.hh"

#include <algorithm>
#include <fstream>
#include <iostream>

namespace moppe::garden {
  namespace {
    bool valid_title (const std::string& value) {
      return !value.empty () && value.size () <= 48 && value.front () != '.' &&
             value.front () != ' ' && value.back () != ' ' &&
             value.back () != '.' &&
             value.find_first_of ("/\\:<>\"|?*") == std::string::npos &&
             std::ranges::none_of (
               value, [] (unsigned char c) { return c < 32 || c == 127; });
    }
  }

  Layouts::Layouts (fs::path initial, bool remember)
      : m_home (std::move (initial)), m_root (m_home.parent_path ()),
        m_active (m_home), m_remember (remember) {
    if (m_root.filename () == "Layouts" || m_root.filename () == "Examples")
      m_root = m_root.parent_path ();
  }

  std::string Layouts::title (const fs::path& file) const {
    if (file == m_home && file.filename () == "design.garden")
      return "My garden";
    return file.stem ().string ();
  }

  fs::path Layouts::named (const std::string& name) const {
    if (!valid_title (name))
      throw std::runtime_error (
        "Choose a short name without paths or dots at the ends.");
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
      std::ofstream out (m_root / "last-layout.txt.tmp");
      out.exceptions (std::ios::failbit | std::ios::badbit);
      if (m_active != m_home)
        out << title ();
      out << '\n';
      if (!m_previous.empty () && m_previous != m_home)
        out << other_title ();
      out << '\n';
      out.close ();
      fs::rename (m_root / "last-layout.txt.tmp", m_root / "last-layout.txt");
    } catch (const std::exception& e) {
      // The design itself is already safe. Losing the reopening preference
      // must not turn a successful file change into a failed one.
      std::cerr << "Dārzs: cannot remember the open layout. " << e.what ()
                << '\n';
    }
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
      if (!fs::is_directory (path))
        return;
      std::vector<fs::path> files;
      for (const auto& entry : fs::directory_iterator (path)) {
        const auto& file = entry.path ();
        if (file != m_home && file.extension () == ".garden" &&
            !entry.is_symlink () && entry.is_regular_file ())
          files.push_back (file);
      }
      std::ranges::sort (files);
      for (const auto& file : files)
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
