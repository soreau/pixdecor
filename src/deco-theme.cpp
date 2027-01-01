#include "deco-theme.hpp"
#include <wayfire/core.hpp>
#include <wayfire/opengl.hpp>
#include <wayfire/toplevel-view.hpp>
#include <map>
#include <mutex>
#include <stdlib.h>
#include <cmath>

namespace wf
{
namespace pixdecor
{
wf::option_wrapper_t<int> border_size{"pixdecor/border_size"};
wf::option_wrapper_t<std::string> titlebar{"pixdecor/titlebar"};
wf::option_wrapper_t<int> titlebar_height{"pixdecor/titlebar_height"};
wf::option_wrapper_t<wf::color_t> fg_color{"pixdecor/fg_color"};
wf::option_wrapper_t<wf::color_t> bg_color{"pixdecor/bg_color"};
wf::option_wrapper_t<wf::color_t> fg_text_color{"pixdecor/fg_text_color"};
wf::option_wrapper_t<wf::color_t> bg_text_color{"pixdecor/bg_text_color"};
wf::option_wrapper_t<wf::color_t> shadow_color{"pixdecor/shadow_color"};
wf::option_wrapper_t<wf::color_t> inactive_shadow_color{"pixdecor/inactive_shadow_color"};
wf::option_wrapper_t<std::string> button_minimize_image{"pixdecor/button_minimize_image"};
wf::option_wrapper_t<std::string> button_maximize_image{"pixdecor/button_maximize_image"};
wf::option_wrapper_t<std::string> button_restore_image{"pixdecor/button_restore_image"};
wf::option_wrapper_t<std::string> button_close_image{"pixdecor/button_close_image"};
wf::option_wrapper_t<std::string> button_minimize_hover_image{"pixdecor/button_minimize_hover_image"};
wf::option_wrapper_t<std::string> button_maximize_hover_image{"pixdecor/button_maximize_hover_image"};
wf::option_wrapper_t<std::string> button_restore_hover_image{"pixdecor/button_restore_hover_image"};
wf::option_wrapper_t<std::string> button_close_hover_image{"pixdecor/button_close_hover_image"};
wf::option_wrapper_t<wf::color_t> button_color{"pixdecor/button_color"};
wf::option_wrapper_t<double> button_line_thickness{"pixdecor/button_line_thickness"};
/** Create a new theme with the default parameters */
pixdecor_theme_t::pixdecor_theme_t() : font_description(nullptr, pango_font_description_free)
{
    update_colors();
}

pixdecor_theme_t::~pixdecor_theme_t()
{}


void pixdecor_theme_t::update_colors(void)
{
    fg = wf::color_t(fg_color);
    bg = wf::color_t(bg_color);
    fg_text = wf::color_t(fg_text_color);
    bg_text = wf::color_t(bg_text_color);
}

std::unique_ptr<PangoFontDescription,
    decltype(& pango_font_description_free)> pixdecor_theme_t::get_font_description()
{
    font_description.reset(pango_font_description_from_string(title_font.value().c_str()));
    return std::move(font_description);
}

/** @return The available height for displaying the title */
int pixdecor_theme_t::get_font_height_px()
{
    auto font_desc  = get_font_description();
    int font_height = pango_font_description_get_size(font_desc.get());

    if (!pango_font_description_get_size_is_absolute(font_desc.get()))
    {
        font_height *= 4;
        font_height /= 3;
    }

    return font_height / PANGO_SCALE;
}

int pixdecor_theme_t::get_title_height()
{
    return get_title_height(tiled_edges);
}

int pixdecor_theme_t::get_title_height(uint32_t tiled_edges)
{
    int height = int(titlebar_height);
    if (height <= 0)
    {
        height = get_font_height_px();
        height *= 3;
        height /= 2;
        height += 8;
    }
    
    if (height < MIN_BAR_HEIGHT)
    {
        height = MIN_BAR_HEIGHT;
    }

    const bool maximized   = tiled_edges != 0;
    const bool fully_tiled =
        tiled_edges == wf::TILED_EDGES_ALL;

    return ((std::string(titlebar) == "always" ||
        (std::string(titlebar) == "windowed" && !maximized) ||
        (std::string(titlebar) == "maximized" && maximized)) &&
        (std::string(titlebar) != "never")) ?
           height + ((fully_tiled && !maximized_borders) ? border_size : 0) : 0;
}

/** @return The available border for resizing */
int pixdecor_theme_t::get_border_size() const
{
    return get_border_size(tiled_edges);
}

int pixdecor_theme_t::get_border_size(uint32_t tiled_edges) const
{
    return (!maximized_borders && (tiled_edges == wf::TILED_EDGES_ALL)) ? 0 : border_size;
}

/** @return The input area for resizing */
int pixdecor_theme_t::get_input_size() const
{
    return std::max(get_border_size(), MIN_RESIZE_HANDLE_SIZE);
}

wf::color_t pixdecor_theme_t::get_decor_color(bool active) const
{
    return active ? fg : bg;
}

wf::color_t pixdecor_theme_t::get_shadow_color(bool active) const
{
    return active ? shadow_color : inactive_shadow_color;
}

void pixdecor_theme_t::set_tiled_edges(uint32_t edges)
{
    tiled_edges = edges;
}

/**
 * Fill the given rectangle with the background color(s).
 *
 * @param fb The target framebuffer, must have been bound already
 * @param rectangle The rectangle to redraw.
 * @param scissor The GL scissor rectangle to use.
 * @param active Whether to use active or inactive colors
 */
void pixdecor_theme_t::render_background(const wf::scene::render_instruction_t& data,
    wf::geometry_t rectangle, bool active, wf::pointf_t p)
{
    if ((std::string(effect_type) == "none") && (std::string(overlay_engine) == "none"))
    {
        data.pass->custom_gles_subpass(data.target, [&]
        {
            wf::gles::for_each_scissor_rect(data.target, data.damage, [=] ()
            {
                OpenGL::render_rectangle(rectangle, get_decor_color(active),
                    wf::gles::render_target_orthographic_projection(data.target));
            });
        });
    } else
    {
        smoke.render_effect(data, rectangle);
    }
}

/* Keep drawing in logical coordinates while allocating enough output pixels. */
static cairo_surface_t *create_scaled_surface(double logical_width, double logical_height,
    double output_scale)
{
    const int pixel_width  = std::ceil(logical_width * output_scale);
    const int pixel_height = std::ceil(logical_height * output_scale);
    auto surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, pixel_width, pixel_height);
    if ((logical_width > 0) && (logical_height > 0))
    {
        cairo_surface_set_device_scale(surface,
            double(pixel_width) / logical_width, double(pixel_height) / logical_height);
    }

    return surface;
}

/**
 * Render the given text on a cairo_surface_t with the given size.
 * The caller is responsible for freeing the memory afterwards.
 */
cairo_surface_t*pixdecor_theme_t::render_text(std::string text,
    double width, double height, int t_width, int border, int right_buttons_width, int left_buttons_width,
    bool active, double output_scale)
{
    auto surface = create_scaled_surface(width, height, output_scale);

    if (height == 0)
    {
        return surface;
    }

    auto cr = cairo_create(surface);

    PangoLayout *layout;
    int x, w, h;

    // render text
    auto font_desc = get_font_description();

    layout = pango_cairo_create_layout(cr);
    pango_layout_set_font_description(layout, font_desc.get());
    pango_layout_set_text(layout, text.c_str(), -1);
    cairo_set_source_rgba(cr, active ? fg_text.r : bg_text.r, active ? fg_text.g : bg_text.g,
        active ? fg_text.b : bg_text.b, 1);
    pango_layout_get_pixel_size(layout, &w, &h);
    int padding = 10;
    int left    = left_buttons_width + border;
    int right   = right_buttons_width + border + padding;

    switch (int(title_text_align))
    {
      // left
      case 0:
        x = left;
        break;

      // right
      case 2:
        x = std::max(left, t_width - (w + right));
        break;

      // center
      case 1:
      default:
        x = std::max(left, (t_width - w) / 2);
        break;
    }

    auto text_width = std::max(0, t_width - (x + right));
    pango_layout_set_width(layout, text_width * PANGO_SCALE);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    cairo_rectangle(cr, x, 0, text_width, height);
    cairo_clip(cr);
    const double text_scale_y = cairo_image_surface_get_height(surface) / height;
    const double text_y = std::floor((height - h) * text_scale_y / 2) / text_scale_y;
    cairo_translate(cr, x, text_y);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
    cairo_destroy(cr);

    return surface;
}

static cairo_surface_t *get_cairo_surface(button_type_t button, int w, int h, int border,
    float alpha, double output_scale)
{
    auto surface = create_scaled_surface(w, h, output_scale);

    auto cr = cairo_create(surface);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_DEFAULT);

    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_rectangle(cr, 0, 0, w, h);
    cairo_fill(cr);

    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    /** Draw the button  */
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_source_rgba(cr,
        wf::color_t(button_color).r,
        wf::color_t(button_color).g,
        wf::color_t(button_color).b,
        wf::color_t(button_color).a * alpha);
    double line_width = button_line_thickness;
    switch (button)
    {
      case BUTTON_CLOSE:
        cairo_set_line_width(cr, line_width * border);
        cairo_move_to(cr, 1.0 * w / 4.0,
            1.0 * h / 4.0);
        cairo_line_to(cr, 3.0 * w / 4.0,
            3.0 * h / 4.0);
        cairo_move_to(cr, 3.0 * w / 4.0,
            1.0 * h / 4.0);
        cairo_line_to(cr, 1.0 * w / 4.0,
            3.0 * h / 4.0);
        cairo_stroke(cr);
        break;

      case BUTTON_TOGGLE_MAXIMIZE:
        cairo_set_line_width(cr, line_width * border);
        cairo_rectangle(cr, w / 4.0, h / 4.0, w / 2.0, h / 2.0);
        cairo_stroke(cr);
        break;

      case BUTTON_MINIMIZE:
        cairo_set_line_width(cr, line_width * border);
        cairo_move_to(cr, 1.0 * w / 4.0,
            3.0 * h / 4.0);
        cairo_line_to(cr, 3.0 * w / 4.0,
            3.0 * h / 4.0);
        cairo_stroke(cr);
        break;

      default:
        assert(false);
    }

    cairo_destroy(cr);

    return surface;
}

static bool create_button_surfaces(std::unique_ptr<button_surfaces_t>& button_surfaces,
    std::string button_normal_image, std::string button_hover_image)
{
    bool normal_same_as_hover = false;
    if (!button_normal_image.empty())
    {
        button_surfaces->normal = cairo_image_surface_create_from_png(button_normal_image.c_str());
    }

    if (!button_normal_image.empty() && (button_normal_image == button_hover_image) &&
        button_surfaces->normal && (cairo_surface_status(button_surfaces->normal) == CAIRO_STATUS_SUCCESS))
    {
        normal_same_as_hover = true;
    }

    if (button_hover_image.empty())
    {
        normal_same_as_hover = true;
    } else
    {
        button_surfaces->hovered = cairo_image_surface_create_from_png(button_hover_image.c_str());
    }

    return normal_same_as_hover;
}

std::unique_ptr<button_surfaces_t> pixdecor_theme_t::get_button_surface(button_type_t button,
    const button_state_t& state, double output_scale) const
{
    std::unique_ptr<button_surfaces_t> button_surfaces = std::make_unique<button_surfaces_t>();
    bool normal_same_as_hover = false;

    switch (button)
    {
      case BUTTON_CLOSE:
        normal_same_as_hover = create_button_surfaces(button_surfaces, std::string(
            button_close_image), std::string(button_close_hover_image));
        break;

      case BUTTON_TOGGLE_MAXIMIZE:
        if (tiled_edges != 0)
        {
            normal_same_as_hover = create_button_surfaces(button_surfaces, std::string(
                button_restore_image), std::string(button_restore_hover_image));
        } else
        {
            normal_same_as_hover = create_button_surfaces(button_surfaces, std::string(
                button_maximize_image), std::string(button_maximize_hover_image));
        }

        break;

      case BUTTON_MINIMIZE:
        normal_same_as_hover = create_button_surfaces(button_surfaces, std::string(
            button_minimize_image), std::string(button_minimize_hover_image));
        break;

      default:
        break;
    }

    // PNG dimensions are logical sizes; generated buttons use the requested size.
    const bool loaded_normal = button_surfaces->normal &&
        (cairo_surface_status(button_surfaces->normal) == CAIRO_STATUS_SUCCESS);
    button_surfaces->logical_size = loaded_normal ?
        wf::dimensions_t{cairo_image_surface_get_width(button_surfaces->normal),
        cairo_image_surface_get_height(button_surfaces->normal)} :
    wf::dimensions_t{int(state.width), int(state.height)};

    if (button_surfaces->normal && (cairo_surface_status(button_surfaces->normal) == CAIRO_STATUS_SUCCESS) &&
        button_surfaces->hovered &&
        (cairo_surface_status(button_surfaces->hovered) == CAIRO_STATUS_SUCCESS) &&
        !normal_same_as_hover)
    {
        return button_surfaces;
    }

    if (!button_surfaces->normal || (cairo_surface_status(button_surfaces->normal) != CAIRO_STATUS_SUCCESS))
    {
        button_surfaces->normal = get_cairo_surface(button, state.width, state.height,
            state.border, 1.0, output_scale);
    }

    if (normal_same_as_hover)
    {
        button_surfaces->hovered = create_scaled_surface(button_surfaces->logical_size.width,
            button_surfaces->logical_size.height, output_scale);
        auto cr = cairo_create(button_surfaces->hovered);
        cairo_set_source_surface(cr, button_surfaces->normal, 0, 0);
        cairo_paint_with_alpha(cr, 0.25);
        cairo_destroy(cr);
    } else if (!button_surfaces->hovered ||
               (cairo_surface_status(button_surfaces->hovered) != CAIRO_STATUS_SUCCESS))
    {
        button_surfaces->hovered = get_cairo_surface(button, state.width, state.height,
            state.border, 0.25, output_scale);
    }

    return button_surfaces;
}
}
}
