#pragma once

#include <cairo.h>
#include <string>

namespace wf
{
namespace pixdecor
{
namespace svg
{
/* Natural (ink) size of the subtree with the given element id, or of the whole
 * document when layer is empty, in document pixels. Returns false when the
 * document cannot be parsed or the id is not present. */
bool natural_size(const std::string& path, const std::string& layer,
    double& width, double& height);

/* Render the subtree with the given element id (empty = whole document) into a
 * new ARGB32 image surface of pixel_width x pixel_height. The ink box of the
 * subtree is scaled to fill the surface. Caller owns the returned surface.
 * Returns nullptr when nothing could be painted. */
cairo_surface_t *render(const std::string& path, const std::string& layer,
    int pixel_width, int pixel_height);
}
}
}
