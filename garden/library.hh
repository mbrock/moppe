#pragma once

#include "levels.hh"
#include "outline_editor.hh"
#include "panel.hh"
#include "projects.hh"

#include <moppe/platform/platform.hh>

#include <array>

namespace moppe::garden {
  struct Library {
    struct Field {
      std::string_view title;
      std::string PlotForm::* value;
    };
    static constexpr std::array fields {
      Field { "Garden name", &PlotForm::name },
      Field { "Width   /   m", &PlotForm::width },
      Field { "Depth   /   m", &PlotForm::depth },
      Field { "Gate width   /   m", &PlotForm::opening },
      Field { "Latitude", &PlotForm::latitude },
      Field { "Longitude", &PlotForm::longitude },
      Field { "Local time", &PlotForm::clock },
      Field { "Grid bearing   /   °", &PlotForm::north },
      Field { "East slope   /   %", &PlotForm::slope_x },
      Field { "South slope   /   %", &PlotForm::slope_z }
    };
    static constexpr int page_size = 7;
    bool surveyed () const {
      return revising && !draft.revision.empty ();
    }
    bool can_switch () const {
      return revising && revisions.size () > (surveyed () ? 1u : 0u);
    }
    bool enabled (int index) const {
      auto member = fields[index].value;
      if (surveyed () &&
          (member == &PlotForm::slope_x || member == &PlotForm::slope_z))
        return false;
      return draft.fenced || member != &PlotForm::opening;
    }

    explicit Library (fs::path directory);
    void browse (const fs::path& current = {});
    void act (Action, int arg = 0);
    void key (platform::Key key, bool down);
    void text (std::string_view input);
    enum class Pointer { press, move, release };
    void pointer (Pointer, int width, int height, points_t x, points_t y);
    std::optional<Survey> open ();

    fs::path root;
    std::vector<Project> list;
    std::optional<Survey> preview;
    std::vector<Contour> relief;
    Plan layout;
    std::string error;
    PlotForm draft;
    std::vector<std::string> revisions;
    std::optional<LocalProject> source;
    int design = 0;
    bool revising = false;
    bool copying () const {
      return source.has_value () && !revising;
    }
    std::optional<OutlineEditor> editor;
    int selected = -1;
    int field = -1;
    bool replace = false;
    bool in_form () const {
      return field >= 0;
    }
    int first () const {
      return selected / page_size * page_size;
    }

  private:
    void select (int row);
    void show (Survey);
    void suggest_name (std::string base);
    void choose_design (int step);
    void focus (int index);
    void update ();
    void draw_key (platform::Key);
    void command (OutlineCommand);
    bool m_shift = false;
    bool m_opening = false;
  };
}
