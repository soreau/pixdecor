#include "app-icon.hpp"
#include <gio/gdesktopappinfo.h>
#include <gtk/gtk.h>
#include <cmath>

namespace wf
{
namespace pixdecor
{
/* Return an owned icon reference, including desktop-file and WM-class fallbacks. */
static GIcon *get_application_icon(const std::string& app_id)
{
    if (app_id.empty())
    {
        return nullptr;
    }

    std::string desktop_id = app_id;
    if ((desktop_id.size() < 8) ||
        (desktop_id.compare(desktop_id.size() - 8, 8, ".desktop") != 0))
    {
        desktop_id += ".desktop";
    }

    GIcon *icon = nullptr;
    if (auto info = g_desktop_app_info_new(desktop_id.c_str()))
    {
        if (auto candidate = g_app_info_get_icon(G_APP_INFO(info)))
        {
            icon = G_ICON(g_object_ref(candidate));
        }

        g_object_unref(info);
    }

    if (!icon)
    {
        auto applications = g_app_info_get_all();
        for (auto item = applications; item; item = item->next)
        {
            auto info = G_APP_INFO(item->data);
            if (!G_IS_DESKTOP_APP_INFO(info))
            {
                continue;
            }

            const char *wm_class = g_desktop_app_info_get_startup_wm_class(G_DESKTOP_APP_INFO(info));
            const char *id = g_app_info_get_id(info);
            if ((wm_class && (g_ascii_strcasecmp(wm_class, app_id.c_str()) == 0)) ||
                (id && (g_ascii_strcasecmp(id, desktop_id.c_str()) == 0)))
            {
                if (auto candidate = g_app_info_get_icon(info))
                {
                    icon = G_ICON(g_object_ref(candidate));
                    break;
                }
            }
        }

        g_list_free_full(applications, g_object_unref);
    }

    return icon;
}

std::string get_desktop_icon_theme()
{
    // Check the schema first so a minimal desktop can run without GNOME schemas.
    auto source = g_settings_schema_source_get_default();
    auto schema = source ? g_settings_schema_source_lookup(source,
        "org.gnome.desktop.interface", true) : nullptr;
    if (!schema)
    {
        return "hicolor";
    }

    std::string theme_name = "hicolor";
    if (g_settings_schema_has_key(schema, "icon-theme"))
    {
        auto settings = g_settings_new_full(schema, nullptr, nullptr);
        auto name     = g_settings_get_string(settings, "icon-theme");
        if (name && *name)
        {
            theme_name = name;
        }

        g_free(name);
        g_object_unref(settings);
    }

    g_settings_schema_unref(schema);
    return theme_name;
}

cairo_surface_t *load_application_icon(const std::string& app_id,
    const std::string& theme_name, double output_scale)
{
    cairo_surface_t *surface = nullptr;
    /* A standalone theme avoids opening a display connection in the compositor. */
    auto theme = gtk_icon_theme_new();
    gtk_icon_theme_set_theme_name(theme, theme_name.c_str());
    const int icon_scale = std::ceil(output_scale);
    const int icon_pixel_size = std::ceil(APP_ICON_SIZE * output_scale);

    auto load_icon = [&] (GIcon *icon) -> GdkPixbuf*
    {
        GInputStream *stream = nullptr;
        if (G_IS_LOADABLE_ICON(icon))
        {
            stream = g_loadable_icon_load(G_LOADABLE_ICON(icon), icon_pixel_size,
                nullptr, nullptr, nullptr);
        } else if (gtk_icon_theme_has_gicon(theme, icon))
        {
            auto paintable = gtk_icon_theme_lookup_by_gicon(theme, icon, APP_ICON_SIZE, icon_scale,
                GTK_TEXT_DIR_NONE, GtkIconLookupFlags(0));
            if (paintable)
            {
                if (auto file = gtk_icon_paintable_get_file(paintable))
                {
                    stream = G_INPUT_STREAM(g_file_read(file, nullptr, nullptr));
                    g_object_unref(file);
                }

                g_object_unref(paintable);
            }
        }

        if (!stream)
        {
            return nullptr;
        }

        auto pixbuf = gdk_pixbuf_new_from_stream_at_scale(stream,
            icon_pixel_size, icon_pixel_size, true, nullptr, nullptr);
        g_object_unref(stream);
        return pixbuf;
    };

    GdkPixbuf *pixbuf = nullptr;
    if (auto icon = get_application_icon(app_id))
    {
        pixbuf = load_icon(icon);
        g_object_unref(icon);
    }

    if (!pixbuf && !app_id.empty())
    {
        auto icon = g_themed_icon_new(app_id.c_str());
        pixbuf = load_icon(icon);
        g_object_unref(icon);
    }

    if (!pixbuf)
    {
        auto icon = g_themed_icon_new("application-x-executable");
        pixbuf = load_icon(icon);
        g_object_unref(icon);
    }

    if (pixbuf)
    {
        const int width   = gdk_pixbuf_get_width(pixbuf);
        const int height  = gdk_pixbuf_get_height(pixbuf);
        const auto format = gdk_pixbuf_get_has_alpha(pixbuf) ? GDK_MEMORY_R8G8B8A8 : GDK_MEMORY_R8G8B8;
        auto bytes   = gdk_pixbuf_read_pixel_bytes(pixbuf);
        auto texture = gdk_memory_texture_new(width, height, format, bytes,
            gdk_pixbuf_get_rowstride(pixbuf));
        g_bytes_unref(bytes);
        g_object_unref(pixbuf);

        surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
        if (cairo_surface_status(surface) == CAIRO_STATUS_SUCCESS)
        {
            cairo_surface_flush(surface);
            gdk_texture_download(texture, cairo_image_surface_get_data(surface),
                cairo_image_surface_get_stride(surface));
            cairo_surface_mark_dirty(surface);
        } else
        {
            cairo_surface_destroy(surface);
            surface = nullptr;
        }

        g_object_unref(texture);
    }

    g_object_unref(theme);
    return surface;
}
}
}
