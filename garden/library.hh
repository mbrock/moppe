#pragma once

#include "outline_editor.hh"
#include "panel.hh"
#include "projects.hh"

#include <moppe/platform/platform.hh>

#include <array>

namespace moppe::garden {
  struct Library {
    struct Field {
      std::string_view title;
      std::string NewPlot::* value;
    };
    static constexpr std::array fields {
      Field { "Garden name", &NewPlot::name },
      Field { "Width   /   m", &NewPlot::width },
      Field { "Depth   /   m", &NewPlot::depth },
      Field { "Gate width   /   m", &NewPlot::opening },
      Field { "Latitude", &NewPlot::latitude },
      Field { "Longitude", &NewPlot::longitude },
      Field { "UTC offset", &NewPlot::clock },
      Field { "Grid bearing   /   °", &NewPlot::north },
      Field { "East slope   /   %", &NewPlot::slope_x },
      Field { "South slope   /   %", &NewPlot::slope_z }
    };
    static constexpr int page_size = 7;
    bool enabled (int index) const {
      return draft.fenced || fields[index].value != &NewPlot::opening;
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
    Plan layout;
    std::string error;
    NewPlot draft;
    std::optional<LocalProject> source;
    int design = 0;
    std::optional<OutlineEditor> editor;
    int selected = -1;
    int field = -1;
    bool replace = false;
    bool creating () const {
      return field >= 0;
    }
    int first () const {
      return selected / page_size * page_size;
    }

  private:
    void select (int row);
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
