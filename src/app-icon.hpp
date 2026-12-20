#pragma once

#include <cairo.h>
#include <string>

namespace wf
{
namespace pixdecor
{
/** Read the desktop icon theme, using hicolor when the setting is unavailable. */
std::string get_desktop_icon_theme();

/** Load an application icon. The caller owns the returned surface. */
cairo_surface_t *load_application_icon(const std::string& app_id,
    const std::string& theme_name);
}
}
