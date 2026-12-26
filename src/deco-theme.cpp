#include "deco-theme.hpp"
#include <wayfire/core.hpp>
#include <wayfire/opengl.hpp>
#include <wayfire/toplevel-view.hpp>
#include "svg-render.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace wf
{
namespace pixdecor
{
wf::option_wrapper_t<int> border_size{"pixdecor/border_size"};
wf::option_wrapper_t<std::string> titlebar{"pixdecor/titlebar"};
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
    int height = get_font_height_px();
    height *= 3;
    height /= 2;
    height += 8;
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

    auto font_desc = get_font_description();

    layout = pango_cairo_create_layout(cr);
    pango_layout_set_font_description(layout, font_desc.get());
    pango_layout_set_text(layout, text.c_str(), -1);
    cairo_set_source_rgba(cr, active ? fg_text.r : bg_text.r, active ? fg_text.g : bg_text.g,
        active ? fg_text.b : bg_text.b, 1);
    pango_layout_get_pixel_size(layout, &w, &h);
    int padding = 10;
    int left = left_buttons_width + border;
    int right   = right_buttons_width + border + padding;

    switch (int(title_text_align))
    {
      case 0:
        x = left;
        break;

      case 2:
        x = std::max(left, t_width - (w + right));
        break;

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
        cairo_move_to(cr, 1.0 * w / 4.0, 1.0 * h / 4.0);
        cairo_line_to(cr, 3.0 * w / 4.0, 3.0 * h / 4.0);
        cairo_move_to(cr, 3.0 * w / 4.0, 1.0 * h / 4.0);
        cairo_line_to(cr, 1.0 * w / 4.0, 3.0 * h / 4.0);
        cairo_stroke(cr);
        break;

      case BUTTON_TOGGLE_MAXIMIZE:
        cairo_set_line_width(cr, line_width * border);
        cairo_rectangle(cr, w / 4.0, h / 4.0, w / 2.0, h / 2.0);
        cairo_stroke(cr);
        break;

      case BUTTON_MINIMIZE:
        cairo_set_line_width(cr, line_width * border);
        cairo_move_to(cr, 1.0 * w / 4.0, 3.0 * h / 4.0);
        cairo_line_to(cr, 3.0 * w / 4.0, 3.0 * h / 4.0);
        cairo_stroke(cr);
        break;

      default:
        assert(false);
    }

    cairo_destroy(cr);

    return surface;
}

/* Copy a surface, keeping the logical size and output scale. */
static cairo_surface_t *copy_button_surface(cairo_surface_t *source, double logical_width,
    double logical_height, double output_scale)
{
    auto surface = create_scaled_surface(logical_width, logical_height, output_scale);
    auto cr = cairo_create(surface);
    cairo_set_source_surface(cr, source, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_destroy(cr);
    return surface;
}

/* True when the path has a .svg extension (case-insensitive). */
static bool is_svg_path(const std::string& path)
{
    if (path.size() < 4)
    {
        return false;
    }

    std::string tail = path.substr(path.size() - 4);
    for (char& c : tail)
    {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }

    return tail == ".svg";
}


/* --- KWin/Aurorae style SVG state sheets ---
 * One document holds every state of a button as separate elements whose ids are
 * "<state>-<position>" (active-center, hover-center, inactive-center, ...).
 * The renderer draws only the subtree of the chosen id. */

static std::string read_whole_file(const std::string& path)
{
    gchar *data  = nullptr;
    gsize length = 0;
    if (!g_file_get_contents(path.c_str(), &data, &length, nullptr))
    {
        return {};
    }

    std::string out(data, length);
    g_free(data);
    return out;
}

static std::vector<std::string> find_state_layers(const std::string& xml, const std::string& state)
{
    std::vector<std::string> ids;
    const std::string key    = "id=\"";
    const std::string prefix = state + "-";
    size_t pos = 0;
    while ((pos = xml.find(key, pos)) != std::string::npos)
    {
        pos += key.size();
        const size_t end = xml.find('"', pos);
        if (end == std::string::npos)
        {
            break;
        }

        std::string id = xml.substr(pos, end - pos);
        if (id.compare(0, prefix.size(), prefix) == 0)
        {
            ids.push_back(id);
        }

        pos = end;
    }

    return ids;
}

static bool is_state_sheet(const std::string& xml)
{
    return (xml.find("id=\"active-") != std::string::npos) ||
           (xml.find("id=\"hover-") != std::string::npos);
}

static std::string pick_state_layer(const std::string& xml, const std::vector<std::string>& states)
{
    for (const auto& state : states)
    {
        auto ids = find_state_layers(xml, state);
        if (ids.empty())
        {
            continue;
        }

        for (const auto& id : ids)
        {
            if (id == state + "-center")
            {
                return id;
            }
        }

        return ids.front();
    }

    return {};
}

static bool get_image_natural_size(const std::string& path, double& width, double& height)
{
    if (path.empty())
    {
        return false;
    }

    if (is_svg_path(path))
    {
        return svg::natural_size(path, "", width, height);
    }

    cairo_surface_t *png = cairo_image_surface_create_from_png(path.c_str());
    if (!png || (cairo_surface_status(png) != CAIRO_STATUS_SUCCESS))
    {
        if (png)
        {
            cairo_surface_destroy(png);
        }

        return false;
    }

    const int png_w = cairo_image_surface_get_width(png);
    const int png_h = cairo_image_surface_get_height(png);
    cairo_surface_flush(png);
    const unsigned char *data = cairo_image_surface_get_data(png);
    const int stride = cairo_image_surface_get_stride(png);
    int bx0 = png_w, by0 = png_h, bx1 = -1, by1 = -1;
    if (data)
    {
        for (int y = 0; y < png_h; y++)
        {
            const unsigned int *row = reinterpret_cast<const unsigned int *>(data + y * stride);
            for (int x = 0; x < png_w; x++)
            {
                if ((row[x] >> 24) != 0)
                {
                    bx0 = std::min(bx0, x);
                    by0 = std::min(by0, y);
                    bx1 = std::max(bx1, x);
                    by1 = std::max(by1, y);
                }
            }
        }
    }
    if (bx1 < bx0)
    {
        bx0 = 0;
        by0 = 0;
        bx1 = png_w - 1;
        by1 = png_h - 1;
    }
    width  = double(bx1 - bx0 + 1);
    height = double(by1 - by0 + 1);
    cairo_surface_destroy(png);
    return (width > 0.0) && (height > 0.0);
}
static cairo_surface_t *load_sheet_layer_surface(const std::string& path,
    const std::string& layer, double logical_width, double logical_height, double output_scale)
{
    const int pixel_width  = std::max(1, int(std::ceil(logical_width * output_scale)));
    const int pixel_height = std::max(1, int(std::ceil(logical_height * output_scale)));
    cairo_surface_t *surface = svg::render(path, layer, pixel_width, pixel_height);
    if (!surface)
    {
        return nullptr;
    }

    cairo_surface_set_device_scale(surface,
        double(pixel_width) / logical_width, double(pixel_height) / logical_height);
    return surface;
}

static cairo_surface_t *load_button_surface(const std::string& path,
    double logical_width, double logical_height, double output_scale)
{
    if (path.empty() || (logical_width <= 0.0) || (logical_height <= 0.0))
    {
        return nullptr;
    }

    const int pixel_width  = std::max(1, int(std::ceil(logical_width * output_scale)));
    const int pixel_height = std::max(1, int(std::ceil(logical_height * output_scale)));

    if (is_svg_path(path))
    {
        cairo_surface_t *surface = svg::render(path, "", pixel_width, pixel_height);
        if (!surface)
        {
            return nullptr;
        }

        cairo_surface_set_device_scale(surface,
            double(pixel_width) / logical_width, double(pixel_height) / logical_height);
        return surface;
    }


    auto png = cairo_image_surface_create_from_png(path.c_str());
    if (!png || (cairo_surface_status(png) != CAIRO_STATUS_SUCCESS))
    {
        if (png)
        {
            cairo_surface_destroy(png);
        }

        return nullptr;
    }

    /* Frame the opaque content, not the canvas, so a PNG and an SVG of the
     * same glyph occupy the same slot area. */
    const int png_w = cairo_image_surface_get_width(png);
    const int png_h = cairo_image_surface_get_height(png);
    cairo_surface_flush(png);
    const unsigned char *data = cairo_image_surface_get_data(png);
    const int stride = cairo_image_surface_get_stride(png);
    int bx0 = png_w, by0 = png_h, bx1 = -1, by1 = -1;
    if (data)
    {
        for (int y = 0; y < png_h; y++)
        {
            const unsigned int *row = reinterpret_cast<const unsigned int *>(data + y * stride);
            for (int x = 0; x < png_w; x++)
            {
                if ((row[x] >> 24) != 0)
                {
                    bx0 = std::min(bx0, x);
                    by0 = std::min(by0, y);
                    bx1 = std::max(bx1, x);
                    by1 = std::max(by1, y);
                }
            }
        }
    }
    if (bx1 < bx0)
    {
        bx0 = 0;
        by0 = 0;
        bx1 = png_w - 1;
        by1 = png_h - 1;
    }
    const double crop_w = double(bx1 - bx0 + 1);
    const double crop_h = double(by1 - by0 + 1);

    auto surface = create_scaled_surface(logical_width, logical_height, output_scale);
    auto cr = cairo_create(surface);
    cairo_scale(cr, logical_width / crop_w, logical_height / crop_h);
    cairo_set_source_surface(cr, png, -bx0, -by0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(png);
    return surface;
}
std::unique_ptr<button_surfaces_t> pixdecor_theme_t::get_button_surface(button_type_t button,
    const button_state_t& state, double output_scale) const
{
    std::string normal_path, hover_path;

    switch (button)
    {
      case BUTTON_CLOSE:
        normal_path = std::string(button_close_image);
        hover_path  = std::string(button_close_hover_image);
        break;

      case BUTTON_TOGGLE_MAXIMIZE:
        if (tiled_edges != 0)
        {
            normal_path = std::string(button_restore_image);
            hover_path  = std::string(button_restore_hover_image);
        } else
        {
            normal_path = std::string(button_maximize_image);
            hover_path  = std::string(button_maximize_hover_image);
        }

        break;

      case BUTTON_MINIMIZE:
        normal_path = std::string(button_minimize_image);
        hover_path  = std::string(button_minimize_hover_image);
        break;

      default:
        break;
    }

    /* A single image serves both states: fill the missing path from the other. */
    if (normal_path.empty())
    {
        normal_path = hover_path;
    }

    if (hover_path.empty())
    {
        hover_path = normal_path;
    }

    /* A KWin/Aurorae state sheet carries every state of a button in one file. */
    const bool same_path = !normal_path.empty() && (normal_path == hover_path);
    const std::string normal_xml = is_svg_path(normal_path) ?
        read_whole_file(normal_path) : std::string();
    const std::string hover_xml = same_path ? normal_xml :
        (is_svg_path(hover_path) ? read_whole_file(hover_path) : std::string());
    const bool normal_sheet = is_state_sheet(normal_xml);
    const bool hover_sheet  = is_state_sheet(hover_xml);
    const bool share_sheet  = normal_sheet && same_path;

    std::string normal_layer, hover_layer;
    if (normal_sheet)
    {
        const std::vector<std::string> states = state.active ?
            std::vector<std::string>{"active", "inactive", "deactivated"} :
            std::vector<std::string>{"inactive", "deactivated", "active"};
        normal_layer = pick_state_layer(normal_xml, states);
    }

    if (share_sheet)
    {
        hover_layer = pick_state_layer(normal_xml, {"hover", "active", "inactive"});
    } else if (hover_sheet)
    {
        hover_layer = pick_state_layer(hover_xml, {"hover", "active", "inactive"});
    }

    /* The image's natural size defines the aspect ratio. */
    double natural_width = 0.0, natural_height = 0.0;
    bool have_image = false;
    if (normal_sheet && !normal_layer.empty())
    {
        have_image = svg::natural_size(normal_path, normal_layer, natural_width, natural_height);
    } else
    {
        have_image = get_image_natural_size(normal_path, natural_width, natural_height);
    }

    if (!have_image)
    {
        if (hover_sheet && !hover_layer.empty())
        {
            have_image = svg::natural_size(hover_path, hover_layer, natural_width,
                natural_height);
        } else
        {
            have_image = get_image_natural_size(hover_path, natural_width, natural_height);
        }
    }

    /* Logical size: fitted to the titlebar in auto mode, natural size times
     * the scale in manual mode, generated-button size when there is no image. */
    double logical_width  = state.width;
    double logical_height = state.height;
    if (have_image)
    {
        if (state.auto_size)
        {
            logical_height = (state.target_height > 0.0) ? state.target_height : natural_height;
        } else
        {
            logical_height = 24.0 * std::max(0.01, state.scale);
        }

        logical_height = std::max(1.0, logical_height);
        logical_height = std::round(logical_height);
        logical_width  = std::max(1.0, std::round(logical_height * natural_width / natural_height));
    }

    std::unique_ptr<button_surfaces_t> button_surfaces = std::make_unique<button_surfaces_t>();
    button_surfaces->normal  = nullptr;
    button_surfaces->hovered = nullptr;
    button_surfaces->logical_size = {
        int(std::lround(logical_width)), int(std::lround(logical_height))
    };

    if (!normal_path.empty())
    {
        if (normal_sheet && !normal_layer.empty())
        {
            button_surfaces->normal = load_sheet_layer_surface(normal_path, normal_layer,
                logical_width, logical_height, output_scale);
        } else
        {
            button_surfaces->normal = load_button_surface(normal_path,
                logical_width, logical_height, output_scale);
        }
    }

    if (share_sheet)
    {
        if (!hover_layer.empty())
        {
            button_surfaces->hovered = load_sheet_layer_surface(normal_path, hover_layer,
                logical_width, logical_height, output_scale);
        }
    } else if (hover_sheet)
    {
        if (!hover_layer.empty())
        {
            button_surfaces->hovered = load_sheet_layer_surface(hover_path, hover_layer,
                logical_width, logical_height, output_scale);
        }
    } else if (!same_path && !hover_path.empty())
    {
        button_surfaces->hovered = load_button_surface(hover_path,
            logical_width, logical_height, output_scale);
    }

    if (!button_surfaces->normal)
    {
        button_surfaces->logical_size = {int(state.width), int(state.height)};
        button_surfaces->normal = get_cairo_surface(button, state.width, state.height,
            state.border, 1.0, output_scale);
    }

    if (!button_surfaces->hovered)
    {
        if (same_path)
        {
            button_surfaces->hovered = copy_button_surface(button_surfaces->normal,
                button_surfaces->logical_size.width, button_surfaces->logical_size.height,
                output_scale);
        } else
        {
            button_surfaces->hovered = get_cairo_surface(button, state.width, state.height,
                state.border, 0.25, output_scale);
        }
    }

    return button_surfaces;
}
}
}
