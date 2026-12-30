#include "wayfire/geometry.hpp"
#include "wayfire/scene-input.hpp"
#include "wayfire/scene-operations.hpp"
#include "wayfire/scene-render.hpp"
#include "wayfire/scene.hpp"
#include "wayfire/signal-provider.hpp"
#include "wayfire/toplevel.hpp"
#include <memory>
#include <optional>
#include <cmath>
#define GLM_FORCE_RADIANS
#include <glm/gtc/matrix_transform.hpp>

#include <wayfire/nonstd/wlroots.hpp>
#include <wayfire/output.hpp>
#include <wayfire/output-layout.hpp>
#include <wayfire/nonstd/wlroots-full.hpp>
#include <wayfire/opengl.hpp>
#include <wayfire/core.hpp>
#include <wayfire/signal-definitions.hpp>
#include <wayfire/toplevel-view.hpp>
#include "deco-subsurface.hpp"
#include "deco-layout.hpp"
#include "deco-theme.hpp"
#include "app-icon.hpp"
#include <wayfire/window-manager.hpp>
#include <wayfire/view-transform.hpp>
#include <wayfire/txn/transaction-manager.hpp>
#include <wayfire/scene-render.hpp>

#include <wayfire/plugins/common/cairo-util.hpp>

#include <cairo.h>
#include "shade.hpp"


namespace wf
{
namespace pixdecor
{
wf::option_wrapper_t<wf::color_t> effect_color{"pixdecor/effect_color"};
wf::option_wrapper_t<int> inner_corner_radius{"pixdecor/inner_corner_radius"};
wf::option_wrapper_t<int> shadow_radius{"pixdecor/shadow_radius"};
wf::option_wrapper_t<std::string> titlebar_opt{"pixdecor/titlebar"};
wf::option_wrapper_t<int> csd_titlebar_height{"pixdecor/csd_titlebar_height"};
wf::option_wrapper_t<bool> enable_shade{"pixdecor/enable_shade"};
wf::option_wrapper_t<std::string> title_font{"pixdecor/title_font"};
wf::option_wrapper_t<std::string> overlay_engine{"pixdecor/overlay_engine"};
wf::option_wrapper_t<std::string> effect_type{"pixdecor/effect_type"};
wf::option_wrapper_t<bool> maximized_borders{"pixdecor/maximized_borders"};
wf::option_wrapper_t<bool> maximized_shadows{"pixdecor/maximized_shadows"};
wf::option_wrapper_t<int> title_text_align{"pixdecor/title_text_align"};

static int get_shadow_radius(const wf::toplevel_state_t& state)
{
    return !state.fullscreen && (std::string(overlay_engine) == "rounded_corners") &&
           (!state.tiled_edges || maximized_shadows) ? int(shadow_radius) : 0;
}

class simple_decoration_node_t : public wf::scene::node_t, public wf::pointer_interaction_t,
    public wf::touch_interaction_t
{
    std::weak_ptr<wf::toplevel_view_interface_t> _view;
    wf::signal::connection_t<wf::view_title_changed_signal> title_set =
        [=] (wf::view_title_changed_signal *ev)
    {
        if (auto view = _view.lock())
        {
            view->damage();
        }
    };

    wf::signal::connection_t<wf::view_app_id_changed_signal> app_id_set =
        [this] (wf::view_app_id_changed_signal*)
    {
        if (auto view = _view.lock())
        {
            view->damage();
        }
    };

    // Textures follow the view's assigned output. Detached views use scale 1.
    double compute_scale() const
    {
        if (auto view = _view.lock())
        {
            if (auto output = view->get_output())
            {
                return output->handle->scale;
            }
        }

        return 1.0;
    }

    wf::signal::connection_t<wf::output_configuration_changed_signal> output_config_changed =
        [this] (wf::output_configuration_changed_signal *ev)
    {
        if (ev->changed_fields & wf::OUTPUT_SCALE_CHANGE)
        {
            refresh_output_textures();
        }
    };

    wf::signal::connection_t<wf::view_set_output_signal> output_set =
        [this] (wf::view_set_output_signal *ev)
    {
        connect_output_configuration_signal(ev->view);
        refresh_output_textures();
    };

    void connect_output_configuration_signal(wayfire_view view)
    {
        output_config_changed.disconnect();
        if (auto output = view->get_output())
        {
            output->connect(&output_config_changed);
        }
    }

    void refresh_output_textures()
    {
        // Reload the icon at its new resolution on the next damaged frame.
        loaded_icon_app_id.reset();
        recreate_frame();
    }

    void update_title(double width, double height, int t_width, int border, int right_buttons_width,
        int left_buttons_width, double output_scale)
    {
        if (auto view = _view.lock())
        {
            const int title_pixel_width  = std::ceil(width * output_scale);
            const int title_pixel_height = std::ceil(height * output_scale);

            if ((t_width != title_texture.t_width) || (border != title_texture.border) ||
                (right_buttons_width != title_texture.right_buttons_width) ||
                (left_buttons_width != title_texture.left_buttons_width) ||
                (int(title_text_align) != title_texture.title_text_align) ||
                (view->get_title() != title_texture.current_text) ||
                (title_pixel_width != title_texture.tex.get_size().width) ||
                (std::string(title_font) != title_texture.title_font_string) ||
                (title_pixel_height != title_texture.tex.get_size().height) ||
                (view->activated != title_texture.rendered_for_activated_state))
            {
                auto surface = theme.render_text(
                    view->get_title(),
                    width, height, t_width, border, right_buttons_width, left_buttons_width,
                    view->activated, output_scale);
                title_texture.tex = owned_texture_t{surface};
                cairo_surface_destroy(surface);
                title_texture.t_width = t_width;
                title_texture.border  = border;
                title_texture.right_buttons_width = right_buttons_width;
                title_texture.left_buttons_width  = left_buttons_width;
                title_texture.title_font_string   = title_font;
                title_texture.current_text     = view->get_title();
                title_texture.title_text_align = int(title_text_align);
                title_texture.rendered_for_activated_state = view->activated;
            }
        }
    }

    struct
    {
        wf::owned_texture_t tex;
        std::string current_text = "";
        int t_width = 0;
        int border  = 0;
        int right_buttons_width = 0;
        int left_buttons_width  = 0;
        bool rendered_for_activated_state = false;
        int title_text_align = int(title_text_align);
        std::string title_font_string = title_font;
    } title_texture;

    wf::owned_texture_t icon_texture;
    std::optional<std::string> loaded_icon_app_id;

  public:
    pixdecor_theme_t theme;
    pixdecor_layout_t layout;
    wf::regionf_t cached_region;
    wf::regionf_t inner_corners;

    wf::dimensions_t size = {0, 0};

    int current_thickness = 0;
    int current_titlebar  = 0;
    int current_shadow_radius    = 0;
    uint32_t current_tiled_edges = 0;
    bool frame_dirty = true;
    wf::pointf_t current_cursor_position;

    simple_decoration_node_t(wayfire_toplevel_view view) :
        node_t(false),
        theme{},
        layout{theme, [=] (wf::geometry_t box)
        {
            wf::scene::damage_node(shared_from_this(), box + wf::pointf_t {get_offset()});
        }}
    {
        this->_view = view->weak_from_this();
        view->connect(&title_set);
        view->connect(&app_id_set);
        view->connect(&output_set);
        connect_output_configuration_signal(view);

        current_cursor_position.x = current_cursor_position.y = FLT_MIN;
    }

    ~simple_decoration_node_t()
    {
        remove_shade_transformers();
    }

    wf::point_t get_offset()
    {
        return {-current_thickness, -current_titlebar};
    }

    void render_title(const wf::scene::render_instruction_t& data,
        const wf::geometry_t& geometry, int t_width, int border, int right_buttons_width,
        int left_buttons_width)
    {
        update_title(geometry.width, geometry.height, t_width, border, right_buttons_width,
            left_buttons_width, compute_scale());

        if (title_texture.tex.get_texture() != NULL)
        {
            data.pass->add_texture(
                title_texture.tex.get_texture(),
                data.target,
                geometry,
                data.damage);
        }
    }

    void render_app_icon(const wf::scene::render_instruction_t& data, wf::geometry_t geometry)
    {
        if (auto view = _view.lock())
        {
            const std::string app_id = view->get_app_id();
            if (loaded_icon_app_id != app_id)
            {
                // An unset ID also triggers the first lookup for windows with an empty app ID.
                loaded_icon_app_id = app_id;
                std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)> surface{
                    load_application_icon(app_id, get_desktop_icon_theme(), compute_scale()),
                    cairo_surface_destroy};
                icon_texture = surface ? wf::owned_texture_t{surface.get()} : wf::owned_texture_t{};
            }

            if (auto texture = icon_texture.get_texture())
            {
                const auto icon_size = icon_texture.get_size();
                const double icon_fit_ratio = std::min(geometry.width / double(icon_size.width),
                    geometry.height / double(icon_size.height));
                const int width  = std::max(1, int(icon_size.width * icon_fit_ratio));
                const int height = std::max(1, int(icon_size.height * icon_fit_ratio));
                geometry.x    += (geometry.width - width) / 2;
                geometry.y    += (geometry.height - height) / 2;
                geometry.width = width;
                geometry.height = height;
                data.pass->add_texture(texture, data.target, geometry, data.damage);
            }
        }
    }

    void render_region(const wf::scene::render_instruction_t& data, wf::point_t origin)
    {
        int border = theme.get_border_size();
        wf::geometry_t geometry = wf::construct_box(wf::pointf_t{origin}, size);

        bool activated = false;
        bool maximized = false;
        if (auto view = _view.lock())
        {
            activated = view->activated;
            maximized = current_tiled_edges != 0;
        }

        auto renderables = layout.get_renderable_areas();
        auto offset =
            wf::point_t{origin.x,
            origin.y -
            ((maximized && (!maximized_shadows || !maximized_borders)) ? -border / 2 : border / 4)};

        wf::gles::run_in_context([&]
        {
            wf::gles::bind_render_buffer(data.target);

            theme.render_background(data, geometry, activated, current_cursor_position);

            if (((std::string(titlebar_opt) == "never") ||
                 ((std::string(titlebar_opt) == "maximized") && !maximized) ||
                 ((std::string(titlebar_opt) == "windowed") && maximized)) &&
                (std::string(titlebar_opt) != "always"))
            {
                return;
            }

            auto t_width = size.width - border * 2;
            int right_buttons_width = 0, left_buttons_width = 0;
            bool has_icon = false;
            for (auto item : renderables)
            {
                has_icon |= item->get_type() == DECORATION_AREA_ICON;
                if (item->get_type() == DECORATION_AREA_BUTTON)
                {
                    auto bg = item->get_geometry();
                    if (bg.x > t_width / 2)
                    {
                        right_buttons_width += bg.width;
                    } else
                    {
                        left_buttons_width += bg.width;
                    }
                }
            }

            /* Draw title & buttons */
            auto title_border = border + current_shadow_radius * 2;
            for (auto item : renderables)
            {
                if (item->get_type() == DECORATION_AREA_TITLE)
                {
                    const auto title = item->get_geometry();
                    if (has_icon)
                    {
                        // Convert the occupied bounds to coordinates within the title texture.
                        const int left  = std::max(0, layout.title_left_edge - int(title.x) + 5);
                        const int right = std::min(t_width, layout.title_right_edge - int(title.x));
                        render_title(data, title + wf::pointf_t{offset}, t_width, 0,
                            t_width - right, left);
                    } else
                    {
                        render_title(data, title + wf::pointf_t{offset}, t_width, title_border,
                            right_buttons_width, left_buttons_width);
                    }
                } else if (item->get_type() == DECORATION_AREA_ICON)
                {
                    if (layout.title_left_edge <= layout.title_right_edge)
                    {
                        render_app_icon(data, item->get_geometry() + wf::pointf_t{origin});
                    }
                } else if (item->get_type() == DECORATION_AREA_BUTTON)
                {
                    item->as_button().render(data,
                        item->get_geometry() + wf::pointf_t{origin});
                }
            }
        });
    }

    std::optional<wf::scene::input_node_t> find_node_at(const wf::pointf_t& at) override
    {
        if (auto view = _view.lock())
        {
            const auto& state = view->toplevel()->current();
            if (!state.mapped || state.fullscreen)
            {
                return {};
            }

            const int border = theme.get_border_size();
            const double r   = current_shadow_radius * 2 -
                (MIN_RESIZE_HANDLE_SIZE - std::min(border, MIN_RESIZE_HANDLE_SIZE));
            const auto local = at - wf::pointf_t{get_offset()};
            // The corner wedges are visual only. Keep input in the client.
            if ((theme.smoke.inner_radius > 0) && (local.x >= current_thickness) &&
                (local.y >= current_titlebar) && (local.x < size.width - current_thickness) &&
                (local.y < size.height - current_thickness))
            {
                return {};
            }

            auto g = state.geometry;
            g.x = g.y = 0;
            g   = wf::expand_geometry_by_margins(g, wf::decoration_margins_t{-r, -r, -r, -r});
            wf::regionf_t deco_region{g};

            if (deco_region.contains_pointf(local))
            {
                return wf::scene::input_node_t{
                    .node = this,
                    .local_coords = local,
                };
            }
        }

        return {};
    }

    pointer_interaction_t& pointer_interaction() override
    {
        return *this;
    }

    touch_interaction_t& touch_interaction() override
    {
        return *this;
    }

    class decoration_render_instance_t : public wf::scene::render_instance_t
    {
        simple_decoration_node_t *self;
        wf::scene::damage_callback push_damage;

        wf::signal::connection_t<wf::scene::node_damage_signal> on_surface_damage =
            [=] (wf::scene::node_damage_signal *data)
        {
            push_damage(data->region);
        };

      public:
        decoration_render_instance_t(simple_decoration_node_t *self, wf::scene::damage_callback push_damage)
        {
            this->self = self;
            this->push_damage = push_damage;
            self->connect(&on_surface_damage);
        }

        void schedule_instructions(std::vector<wf::scene::render_instruction_t>& instructions,
            const wf::render_target_t& target, wf::regionf_t& damage) override
        {
            if (auto view = self->_view.lock();!view || !view->toplevel()->current().mapped)
            {
                return;
            }

            auto our_region = self->cached_region + wf::pointf_t{self->get_offset()};
            wf::regionf_t our_damage = damage & our_region;
            if (!our_damage.empty())
            {
                instructions.push_back(wf::scene::render_instruction_t{
                            .instance = this,
                            .target   = target,
                            .damage   = std::move(our_damage),
                        });
            }
        }

        void render(const wf::scene::render_instruction_t& data) override
        {
            auto offset = self->get_offset();
            wf::geometry_t rectangle = wf::construct_box(wf::pointf_t{offset}, self->size);
            bool activated = false;
            if (auto view = self->_view.lock())
            {
                activated = view->activated;
            }

            if ((std::string(effect_type) != "none") || (std::string(overlay_engine) != "none"))
            {
                self->theme.smoke.step_effect(data, rectangle, std::string(effect_type) == "ink",
                    self->current_cursor_position, self->theme.get_decor_color(activated),
                    self->theme.get_shadow_color(activated), effect_color,
                    self->theme.get_title_height(), self->theme.get_border_size(),
                    self->current_shadow_radius);
            }

            self->render_region(data, offset);
        }
    };

    void gen_render_instances(std::vector<wf::scene::render_instance_uptr>& instances,
        wf::scene::damage_callback push_damage, wf::output_t *output = nullptr) override
    {
        instances.push_back(std::make_unique<decoration_render_instance_t>(this, push_damage));
    }

    wf::geometry_t get_bounding_box() override
    {
        return wf::construct_box(wf::pointf_t{get_offset()}, size);
    }

    /* wf::compositor_surface_t implementation */
    void handle_pointer_enter(wf::pointf_t point) override
    {
        point -= wf::pointf_t{get_offset()};
        layout.handle_motion(point.x, point.y);
    }

    void handle_pointer_leave() override
    {
        layout.handle_focus_lost();
        current_cursor_position.x = current_cursor_position.y = FLT_MIN;
    }

    void handle_pointer_motion(wf::pointf_t to, uint32_t) override
    {
        to -= wf::pointf_t{get_offset()};
        handle_action(layout.handle_motion(to.x, to.y));
        current_cursor_position = to;
    }

    void handle_pointer_button(const wlr_pointer_button_event& ev) override
    {
        if (auto view = _view.lock())
        {
            const bool defer_resize = view->toplevel()->current().tiled_edges != 0;
            handle_action(layout.handle_press_event(ev.button,
                ev.state == WL_POINTER_BUTTON_STATE_PRESSED, defer_resize));
        }
    }

    void handle_pointer_axis(const wlr_pointer_axis_event& ev) override
    {
        if (ev.orientation == WL_POINTER_AXIS_VERTICAL_SCROLL)
        {
            handle_action(layout.handle_axis_event(ev.delta));
        }
    }

    void pop_transformer(wayfire_view view)
    {
        if (view->get_transformed_node()->get_transformer(shade_transformer_name))
        {
            view->get_transformed_node()->rem_transformer(shade_transformer_name);
        }
    }

    void remove_shade_transformers()
    {
        for (auto& view : wf::get_core().get_all_views())
        {
            pop_transformer(view);
        }
    }

    std::shared_ptr<pixdecor_shade> ensure_transformer(wayfire_view view, int titlebar_height)
    {
        auto tmgr = view->get_transformed_node();
        if (auto tr = tmgr->get_transformer<pixdecor_shade>(shade_transformer_name))
        {
            return tr;
        }

        auto node = std::make_shared<pixdecor_shade>(view, titlebar_height);
        tmgr->add_transformer(node, wf::TRANSFORMER_2D, shade_transformer_name);
        auto tr = tmgr->get_transformer<pixdecor_shade>(shade_transformer_name);

        return tr;
    }

    void init_shade(wayfire_view view, bool shade, int titlebar_height)
    {
        if (!bool(enable_shade))
        {
            return;
        }

        if (shade)
        {
            if (view && view->is_mapped())
            {
                auto tr = ensure_transformer(view, titlebar_height);
                tr->set_titlebar_height(titlebar_height);
                tr->init_animation(shade);
            }
        } else
        {
            if (auto tr =
                    view->get_transformed_node()->get_transformer<pixdecor_shade>(
                        shade_transformer_name))
            {
                tr->set_titlebar_height(titlebar_height);
                tr->init_animation(shade);
            }
        }
    }

    void handle_action(pixdecor_layout_t::action_response_t action)
    {
        if (auto view = _view.lock())
        {
            switch (action.action)
            {
              case DECORATION_ACTION_MOVE:
                return wf::get_core().default_wm->move_request(view);

              case DECORATION_ACTION_RESIZE:
                return wf::get_core().default_wm->resize_request(view, action.edges);

              case DECORATION_ACTION_CLOSE:
                return view->close();

              case DECORATION_ACTION_TOGGLE_MAXIMIZE:
                if ((view->pending_tiled_edges() & wf::TILED_EDGES_ALL) ==
                    wf::TILED_EDGES_ALL)
                {
                    return wf::get_core().default_wm->tile_request(view, 0);
                } else
                {
                    return wf::get_core().default_wm->tile_request(view, wf::TILED_EDGES_ALL);
                }

                break;

              case DECORATION_ACTION_SHADE:
                init_shade(view, true, current_titlebar);
                break;

              case DECORATION_ACTION_UNSHADE:
                init_shade(view, false, current_titlebar);
                break;

              case DECORATION_ACTION_MINIMIZE:
                return wf::get_core().default_wm->minimize_request(view, true);
                break;

              default:
                break;
            }
        }
    }

    void handle_touch_down(uint32_t time_ms, int finger_id, wf::pointf_t position) override
    {
        handle_touch_motion(time_ms, finger_id, position);
        handle_action(layout.handle_press_event(BTN_LEFT, true));
    }

    void handle_touch_up(uint32_t time_ms, int finger_id, wf::pointf_t lift_off_position) override
    {
        handle_action(layout.handle_press_event(BTN_LEFT, false));
        layout.handle_focus_lost();
    }

    void handle_touch_motion(uint32_t time_ms, int finger_id, wf::pointf_t position) override
    {
        position -= wf::pointf_t{get_offset()};
        layout.handle_motion(position.x, position.y);
        current_cursor_position = position;
    }

    void recreate_frame()
    {
        frame_dirty = true;
        if (auto view = _view.lock())
        {
            wf::get_core().tx_manager->schedule_object(view->toplevel());
        }
    }

    void update_decoration_size()
    {
        if (auto view = _view.lock())
        {
            const auto& state = view->toplevel()->current();
            if (!state.mapped)
            {
                layout.handle_focus_lost();
                return;
            }

            const bool visible  = !state.fullscreen;
            const auto new_size = visible ? wf::dimensions(state.geometry) : wf::dimensions_t{0, 0};
            const int shadow    = get_shadow_radius(state);
            if (!frame_dirty && (size.width == new_size.width) && (size.height == new_size.height) &&
                (current_thickness == state.margins.left) && (current_titlebar == state.margins.top) &&
                (current_shadow_radius == shadow) && (current_tiled_edges == state.tiled_edges))
            {
                return;
            }

            view->damage();
            frame_dirty = false;
            size = new_size;
            current_thickness = int(state.margins.left);
            current_titlebar  = int(state.margins.top);
            current_shadow_radius = shadow;
            current_tiled_edges   = state.tiled_edges;

            if (visible)
            {
                theme.set_tiled_edges(state.tiled_edges);
                layout.set_maximize(state.tiled_edges && !maximized_shadows);
                const bool allow_resize = state.tiled_edges != wf::TILED_EDGES_ALL;
                layout.resize(size.width, size.height, compute_scale(), allow_resize);
                cached_region = layout.calculate_region();
                inner_corners.clear();
                theme.smoke.inner_radius = 0;
                if ((inner_corner_radius > 0) && (theme.get_border_size() > 0) &&
                    (std::string(overlay_engine) == "rounded_corners"))
                {
                    const int r = std::min({int(inner_corner_radius),
                        int(size.width / 2) - current_thickness,
                        int(size.height - current_titlebar - current_thickness) / 2});
                    if (r > 0)
                    {
                        theme.smoke.inner_radius = r;
                        for (double x : {double(current_thickness),
                             double(size.width - current_thickness - r)})
                        {
                            for (double y : {double(current_titlebar),
                                 double(size.height - current_thickness - r)})
                            {
                                inner_corners |= wf::geometry_t{x, y, double(r), double(r)};
                            }
                        }

                        cached_region |= inner_corners;
                    }
                }
            } else
            {
                cached_region.clear();
                layout.handle_focus_lost();
            }

            if (auto tr = view->get_transformed_node()->get_transformer<pixdecor_shade>(
                shade_transformer_name))
            {
                tr->set_titlebar_height(current_titlebar);
            }

            wf::scene::update(shared_from_this(), wf::scene::update_flag::GEOMETRY);
            view->damage();
        }
    }
};

// Keep the normal surface rendering path, but exclude the fully covered
// corner pixels. The frame shader blends the fractional edge over the client.
class client_clip_t : public wf::scene::transformer_base_node_t
{
  public:
    wf::regionf_t cutout;
    wf::dimensionsf_t size{};
    int radius = 0;
    client_clip_t() : transformer_base_node_t(false)
    {}

    class instance_t : public wf::scene::transformer_render_instance_t<client_clip_t>
    {
      public:
        using transformer_render_instance_t::transformer_render_instance_t;

        void schedule_instructions(std::vector<wf::scene::render_instruction_t>& instructions,
            const wf::render_target_t& target, wf::regionf_t& damage) override
        {
            auto excluded = damage & self->cutout;
            damage ^= excluded;
            for (auto& child : children)
            {
                child->schedule_instructions(instructions, target, damage);
            }

            damage |= excluded;
        }
    };

    void gen_render_instances(std::vector<wf::scene::render_instance_uptr>& instances,
        wf::scene::damage_callback push_damage, wf::output_t *output) override
    {
        instances.push_back(std::make_unique<instance_t>(this, push_damage, output));
    }
};

void simple_decorator_t::remove_clip()
{
    if (clip)
    {
        auto root     = view->get_surface_root_node();
        auto children = clip->get_children();
        clip->set_children_list({});
        wf::scene::remove_child(clip);
        for (auto it = children.rbegin(); it != children.rend(); ++it)
        {
            wf::scene::add_front(root, *it);
        }

        clip.reset();
    }
}

simple_decorator_t::simple_decorator_t(wayfire_toplevel_view view)
{
    this->view = view;
    deco = std::make_shared<simple_decoration_node_t>(view);
    wf::scene::add_back(view->get_surface_root_node(), deco);

    // The client surface can be attached after the first transaction.
    on_mapped = [this] (auto)
    {
        after_map.run_once([this] { update_decoration_size(); });
    };
    view->connect(&on_mapped);
    view->connect(&on_view_activated);

    on_view_activated = [=] (auto)
    {
        if (view->toplevel()->current().mapped)
        {
            wf::scene::damage_node(deco, deco->get_bounding_box());
        }
    };
}

simple_decorator_t::~simple_decorator_t()
{
    remove_clip();
    wf::scene::remove_child(deco);
    deco.reset();
}

int simple_decorator_t::get_titlebar_height()
{
    return deco->current_titlebar;
}

int simple_decorator_t::get_shadow_thickness() const
{
    return deco->current_shadow_radius * 2;
}

void simple_decorator_t::recreate_frame()
{
    deco->recreate_frame();
}

void simple_decorator_t::update_decoration_size()
{
    deco->update_decoration_size();
    const int r = deco->theme.smoke.inner_radius;
    if (!r || !view->is_mapped() || view->toplevel()->current().fullscreen)
    {
        remove_clip();
    } else
    {
        if (!clip)
        {
            auto root     = view->get_surface_root_node();
            auto children = root->get_children();
            children.erase(std::remove(children.begin(), children.end(), deco), children.end());
            if (children.empty())
            {
                update_shadow_margins();
                return;
            }

            for (auto& child : children)
            {
                wf::scene::remove_child(child);
            }

            clip = std::make_shared<client_clip_t>();
            clip->set_children_list(children);
            // Keep the decoration above opaque surfaces.
            wf::scene::add_back(root, clip);
        }

        const auto& m  = view->toplevel()->current().margins;
        const double w = deco->size.width - m.left - m.right;
        const double h = deco->size.height - m.top - m.bottom;
        if ((clip->radius == r) && (clip->size.width == w) && (clip->size.height == h))
        {
            update_shadow_margins();
            return;
        }

        clip->radius = r;
        clip->size   = {w, h};
        clip->cutout.clear();
        for (int y = 0; y < r; y++)
        {
            const double dy    = r - y - 0.5;
            const double inset = std::floor(r + 0.5 - std::sqrt((r + 0.5) * (r + 0.5) - dy * dy));
            if (inset <= 0)
            {
                break;
            }

            for (double x : {0.0, w - inset})
            {
                clip->cutout |= wf::geometry_t{x, double(y), inset, 1};
                clip->cutout |= wf::geometry_t{x, h - 1 - y, inset, 1};
            }
        }
    }

    update_shadow_margins();
}

void simple_decorator_t::update_colors()
{
    deco->theme.update_colors();
}

void simple_decorator_t::effect_updated()
{
    deco->theme.smoke.effect_updated();
}

wf::decoration_margins_t simple_decorator_t::get_margins(const wf::toplevel_state_t& state)
{
    if (state.fullscreen)
    {
        return {0, 0, 0, 0};
    }

    const bool maximized   = state.tiled_edges != 0;
    const bool fully_tiled =
        state.tiled_edges == wf::TILED_EDGES_ALL;

    const int shadow_thickness = get_shadow_radius(state) * 2;

    double thickness = deco->theme.get_border_size(state.tiled_edges) + shadow_thickness;
    double titlebar  = deco->theme.get_title_height(state.tiled_edges) +
        ((fully_tiled && ((std::string(titlebar_opt) == "never" ||
            (std::string(titlebar_opt) == "maximized" && !maximized) ||
            (std::string(titlebar_opt) == "windowed" && maximized)) &&
            (std::string(titlebar_opt) != "always")) && !maximized_borders &&
            !maximized_shadows) ? 0 : thickness);

    if (fully_tiled && !maximized_borders)
    {
        if (maximized_shadows)
        {
            if (((std::string(titlebar_opt) == "never") ||
                 ((std::string(titlebar_opt) == "maximized") && !maximized) ||
                 ((std::string(titlebar_opt) == "windowed") && maximized)) &&
                (std::string(titlebar_opt) != "always"))
            {
                titlebar = thickness;
            }
        } else
        {
            thickness = 0;
        }
    }

    return wf::decoration_margins_t{
        .left   = thickness,
        .right  = thickness,
        .bottom = thickness,
        .top    = titlebar,
    };
}

void simple_decorator_t::update_shadow_margins()
{
    const auto& state     = view->toplevel()->current();
    const double shadow   = get_shadow_thickness();
    double shade_progress = 0.0;
    if (auto tr = view->get_transformed_node()->get_transformer<pixdecor_shade>(
        shade_transformer_name))
    {
        shade_progress = tr->progression.shade;
    }

    if (!view->has_data(custom_data_name))
    {
        view->store_data(std::make_unique<wf_shadow_margin_t>(), custom_data_name);
    }

    view->get_data<wf_shadow_margin_t>(custom_data_name)->set_margins(
        {shadow, shadow, shadow, shadow +
            (state.geometry.height - shadow - deco->current_titlebar) * shade_progress});
}

void simple_decorator_t::update_animation()
{
    const auto& margins = view->toplevel()->current().margins;
    const auto bbox     = deco->get_bounding_box();

    wf::regionf_t region;
    region |= wf::geometry_t{bbox.x, bbox.y, bbox.width, margins.top};
    region |= wf::geometry_t{bbox.x, bbox.y, margins.left, bbox.height};
    region |= wf::geometry_t{bbox.x, bbox.y + bbox.height - margins.bottom, bbox.width, margins.bottom};
    region |= wf::geometry_t{bbox.x + bbox.width - margins.right, bbox.y, margins.right, bbox.height};
    region |= deco->inner_corners + wf::pointf_t{deco->get_offset()};
    wf::scene::damage_node(deco, region);
}
}
}
