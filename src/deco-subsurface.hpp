#ifndef DECO_SUBSURFACE_HPP
#define DECO_SUBSURFACE_HPP

#include "wayfire/object.hpp"
#include "wayfire/toplevel.hpp"
#include <wayfire/signal-definitions.hpp>
#include <wayfire/toplevel-view.hpp>
#include <wayfire/scene-render.hpp>

static std::string custom_data_name = "wf-decoration-shadow-margin";

class wf_shadow_margin_t : public wf::custom_data_t
{
  public:
    wf::decoration_margins_t get_margins()
    {
        return margins;
    }

    void set_margins(wf::decoration_margins_t margins)
    {
        this->margins = margins;
    }

  private:
    wf::decoration_margins_t margins = {0, 0, 0, 0};
};

namespace wf
{
namespace pixdecor
{
class simple_decoration_node_t;
/**
 * A decorator object attached as custom data to a toplevel object.
 */
class simple_decorator_t : public wf::custom_data_t
{
    wayfire_toplevel_view view;
    std::shared_ptr<simple_decoration_node_t> deco;
    std::shared_ptr<class client_clip_t> clip;
    void remove_clip();
    wf::wl_idle_call after_map;
    wf::signal::connection_t<wf::view_mapped_signal> on_mapped;

    wf::signal::connection_t<wf::view_activated_state_signal> on_view_activated;

  public:
    void update_colors();
    void effect_updated();
    void recreate_frame();
    void update_decoration_size();
    void update_shadow_margins();
    simple_decorator_t(wayfire_toplevel_view view);
    ~simple_decorator_t();
    wf::decoration_margins_t get_margins(const wf::toplevel_state_t& state);
    int get_titlebar_height();
    int get_shadow_thickness() const;
    void update_animation();
};
}
}

#endif /* end of include guard: DECO_SUBSURFACE_HPP */
