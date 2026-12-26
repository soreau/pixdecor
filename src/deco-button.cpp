#include "deco-button.hpp"
#include "deco-theme.hpp"
#include <wayfire/opengl.hpp>
#include <wayfire/plugins/common/cairo-util.hpp>
#include <stdlib.h>
#include <algorithm>
#include <string>

#define NORMAL   1.0
#define HOVERED  0.0

namespace wf
{
namespace pixdecor
{
button_t::button_t(pixdecor_theme_t& t, std::function<void()> damage) :
    theme(t), damage_callback(damage)
{}

wf::dimensions_t button_t::set_button_type(button_type_t type, double output_scale)
{
    this->type = type;
    this->last_output_scale = output_scale;
    this->hover.animate(NORMAL, NORMAL);
    auto size = update_texture(output_scale);
    add_idle_damage();

    return size;
}

button_type_t button_t::get_button_type() const
{
    return this->type;
}

void button_t::set_hover(bool is_hovered)
{
    this->is_hovered = is_hovered;
    if (!this->is_pressed)
    {
        if (is_hovered)
        {
            this->hover.animate(HOVERED);
        } else
        {
            this->hover.animate(NORMAL);
        }
    }

    add_idle_damage();
}

/**
 * Set whether the button is pressed or not.
 * Affects appearance.
 */
void button_t::set_pressed(bool is_pressed)
{
    this->is_pressed = is_pressed;
    if (is_pressed)
    {
        this->hover.animate(NORMAL);
    } else
    {
        this->hover.animate(is_hovered ? HOVERED : NORMAL);
    }

    add_idle_damage();
}

void button_t::set_active(bool is_active)
{
    if (this->active == is_active)
    {
        return;
    }

    this->active = is_active;
    update_texture(this->last_output_scale);
    add_idle_damage();
}

void button_t::render(const wf::scene::render_instruction_t& data, wf::geometry_t geometry)
{
    if (this->hover.running())
    {
        add_idle_damage();
    }

    float hover = this->hover;

    data.pass->add_texture(
        button_texture.get_texture(),
        data.target,
        geometry,
        data.damage,
        hover);

    data.pass->add_texture(
        button_texture_hovered.get_texture(),
        data.target,
        geometry,
        data.damage,
        1.0f - hover);
}

wf::dimensions_t button_t::update_texture(double output_scale)
{
    wf::option_wrapper_t<std::string> button_size_mode{"pixdecor/button_size_mode"};
    wf::option_wrapper_t<double> button_image_scale{"pixdecor/button_image_scale"};

    const int base_size = (theme.get_font_height_px() >= LARGE_ICON_THRESHOLD) ? 26 : 18;
    const int title_height = theme.get_title_height();

    /* Auto mode: fit the image inside the titlebar, leaving a small margin
     * above and below. Manual mode: the image's natural size times the scale. */
    double target_height = 0.0;
    if ((title_height > 0) && (std::string(button_size_mode) == "auto"))
    {
        target_height = std::max(1, title_height - 2 * AUTO_BUTTON_VERTICAL_INSET);
    }

    pixdecor_theme_t::button_state_t state = {
        .width  = 1.0 * base_size,
        .height = 1.0 * base_size,
        .border = 1.0,
        .auto_size = std::string(button_size_mode) == "auto",
        .target_height = target_height,
        .scale = std::max(0.05, double(button_image_scale)),
        .active = this->active,
    };

    auto surfaces = theme.get_button_surface(type, state, output_scale);
    const auto size_normal = surfaces->logical_size;

    wf::gles::run_in_context([&]
    {
        this->button_texture = owned_texture_t{surfaces->normal};
        this->button_texture_hovered = owned_texture_t{surfaces->hovered};
    });

    cairo_surface_destroy(surfaces->normal);
    cairo_surface_destroy(surfaces->hovered);
    surfaces.reset();

    return size_normal;
}

void button_t::add_idle_damage()
{
    this->idle_damage.run_once([=] ()
    {
        this->damage_callback();
    });
}
}
}
