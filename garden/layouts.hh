#pragma once

#include "plan.hh"

#include <map>

namespace moppe::garden {
  struct LayoutFile {
    fs::path file;
    std::string title;
    bool example;
    std::optional<Plan> preview;
  };

  // Portable groups share one shelf across the project's library. A
  // standalone site keeps its shelf beside the design instead.
  struct Groups {
    fs::path directory;
    std::vector<LayoutFile> list () const;
    std::vector<LayoutFile> available (const Survey&, bool editing_site) const;
    std::string suggest () const;
    void save (const Plan&, const std::string& title) const;
  };

  // Each layout is an ordinary .garden file. A named layout is always local
  // to this project, never a path typed by the player.
  class Layouts {
  public:
    explicit Layouts (fs::path initial, bool remember = false);
    Plan start (const Survey&);
    std::optional<Plan> comparison (const Survey&);
    std::vector<LayoutFile> list (const Survey&) const;
    void save (const Survey&, const Plan&);
    void create (const Survey&, const Plan&, std::string title);
    Plan open (const Survey&, const LayoutFile&);
    Plan swap (const Survey&);
    std::string suggest (std::string base) const;
    fs::path print_folder () const {
      return m_root / "Plans" / "Layouts";
    }

    const fs::path& active () const {
      return m_active;
    }
    const fs::path& previous () const {
      return m_previous;
    }
    bool unsaved () const {
      return m_unsaved;
    }
    std::string title () const {
      return title (m_active);
    }
    std::string other_title () const {
      return title (m_previous);
    }
    void discard_if (const auto& invalid) {
      for (auto& [file, history] : m_history)
        history.discard_if (invalid);
    }
    History& history () {
      return m_history[m_active];
    }

  private:
    fs::path m_home, m_root, m_active, m_previous;
    bool m_remember, m_unsaved = false;
    std::map<fs::path, History> m_history;

    std::string title (const fs::path&) const;
    fs::path named (const std::string&) const;
    Plan read (const Survey&, const fs::path&) const;
    void activate (const fs::path&);
    void remember () const;
  };

  struct LayoutMenu {
    enum class Page { closed, list, copy, blank, groups, save_group };
    Page page = Page::closed;
    std::vector<LayoutFile> choices;
    std::string input, suggestion, error, notice;
    bool printing = false, projects = false;
    int first = 0;
    static constexpr int page_size = 6;
    bool visible () const {
      return page != Page::closed;
    }
    bool groups () const {
      return page == Page::groups || page == Page::save_group;
    }
    bool typing () const {
      return page == Page::copy || page == Page::blank ||
             page == Page::save_group;
    }
  };
}
