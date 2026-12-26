#pragma once
#include <cstdint>
#include <wayfire/render-manager.hpp>
#include "deco-button.hpp"
#include "deco-effects.hpp"

#define MIN_RESIZE_HANDLE_SIZE 5
#define LARGE_ICON_THRESHOLD 20
#define MIN_BAR_HEIGHT 20
/* Logical pixels left above and below an auto-sized button image in the titlebar. */
#define AUTO_BUTTON_VERTICAL_INSET 0

namespace wf
{
namespace pixdecor
{
/**
 * A  class which manages the outlook of decorations.
 * It is responsible for determining the background colors, sizes, etc.
 */
class pixdecor_theme_t
{
  public:
    wf::option_wrapper_t<std::string> title_font{"pixdecor/title_font"};
    wf::option_wrapper_t<std::string> overlay_engine{"pixdecor/overlay_engine"};
    wf::option_wrapper_t<std::string> effect_type{"pixdecor/effect_type"};
    wf::option_wrapper_t<bool> maximized_borders{"pixdecor/maximized_borders"};
    wf::option_wrapper_t<bool> maximized_shadows{"pixdecor/maximized_shadows"};
    wf::option_wrapper_t<int> title_text_align{"pixdecor/title_text_align"};

    /** Create a new theme with the default parameters */
    pixdecor_theme_t();
    ~pixdecor_theme_t();

    /** @return The height of the system font in pixels */
    int get_font_height_px();
    /** @return The available height for displaying the title */
    int get_title_height();
    int get_title_height(uint32_t tiled_edges);
    /** @return The available border for rendering */
    int get_border_size() const;
    int get_border_size(uint32_t tiled_edges) const;
    /** @return The available border for resizing */
    int get_input_size() const;
    /** @return The decoration color */
    wf::color_t get_decor_color(bool active) const;
    /** @return The shadow color (for rounded corners overlay) */
    wf::color_t get_shadow_color(bool active) const;
    std::unique_ptr<PangoFontDescription, decltype(& pango_font_description_free)> get_font_description();

    void update_colors(void);

    /**
     * Fill the given rectangle with the background color(s).
     *
     * @param fb The target framebuffer, must have been bound already.
     * @param rectangle The rectangle to redraw.
     * @param scissor The GL scissor rectangle to use.
     * @param active Whether to use active or inactive colors
     */
    void render_background(const wf::scene::render_instruction_t& data,
        wf::geometry_t rectangle, bool active, wf::pointf_t p);

    /**
     * Render the given text on a cairo_surface_t with the given size.
     * The caller is responsible for freeing the memory afterwards.
     */
    cairo_surface_t *render_text(std::string text, double width, double height, int t_width, int border,
        int right_buttons_width, int left_buttons_width, bool active, double output_scale);

    struct button_state_t
    {
        /** Button width; generated buttons and fallback size */
        double width;
        /** Button height; generated buttons and fallback size */
        double height;
        /** Button outline size */
        double border;
        /** Fit the image to target_height (auto) or scale it by scale (manual) */
        bool auto_size;
        /** Logical height the button image is fitted to in auto mode; <= 0 keeps the natural height */
        double target_height;
        /** Scale applied to the image's natural size in manual mode */
        double scale;
        /** Whether the view is focused; selects the active/inactive layer of a state sheet */
        bool active;
    };

    /** background effects */
    smoke_t smoke;

    /**
     * Get the icon for the given button.
     * The caller is responsible for freeing the memory afterwards.
     *
     * @param button The button type.
     * @param state The button state.
     */
    std::unique_ptr<button_surfaces_t> get_button_surface(button_type_t button,
        const button_state_t& state, double output_scale) const;

    void set_tiled_edges(uint32_t edges);

  private:

    wf::color_t fg;
    wf::color_t bg;
    wf::color_t fg_text;
    wf::color_t bg_text;
    uint32_t tiled_edges = 0;
    std::unique_ptr<PangoFontDescription, decltype(&pango_font_description_free)> font_description;
};
}
}
