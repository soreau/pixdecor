#pragma once

#include <algorithm>
#include <string>

#include <wayfire/core.hpp>
#include <wayfire/opengl.hpp>
#include <wayfire/output.hpp>
#include <wayfire/scene-render.hpp>
#include <wayfire/toplevel-view.hpp>
#include <wayfire/view-transform.hpp>

#include "deco-subsurface.hpp"

namespace wf
{
namespace pixdecor
{
const std::string rounded_border_transformer_name = "pixdecor_rounded_border";

static const char *rounded_border_vert = R"(
#version 100
attribute mediump vec2 position;
attribute mediump vec2 uvPosition;

uniform mat4 MVP;
uniform mediump vec2 boxOrigin;

varying mediump vec2 uvpos;
varying mediump vec2 fragPos;

void main() {
    gl_Position = MVP * vec4(position, 0.0, 1.0);
    uvpos = uvPosition;
    fragPos = position - boxOrigin;
}
)";

static const char *rounded_border_frag = R"(
#version 100
precision highp float;

uniform sampler2D smp;
uniform vec2 winOrigin;
uniform vec2 winSize;
uniform float radius;
uniform float borderSize;
uniform vec4 borderColor;
uniform vec4 shadowColor;
uniform float shadowRadius;
uniform float hasShadow;

varying mediump vec2 uvpos;
varying mediump vec2 fragPos;

void main() {
    vec4 tex = (uvpos.x >= 0.0 && uvpos.x <= 1.0 && uvpos.y >= 0.0 && uvpos.y <= 1.0)
        ? texture2D(smp, uvpos)
        : vec4(0.0);
    vec2 p = fragPos - winOrigin;

    vec2 halfSize = winSize * 0.5;
    float r = min(radius, min(halfSize.x, halfSize.y));
    vec2 q = abs(p - halfSize) - (halfSize - vec2(r));
    float sdf = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;

    // Fast path: deep inside the window interior
    if (sdf < -borderSize - 1.0) {
        gl_FragColor = tex;
        return;
    }

    float inside = 1.0 - smoothstep(-0.5, 0.5, sdf);

    vec4 col = tex;
    if (borderSize > 0.0) {
        float borderMask = smoothstep(-borderSize - 0.5, -borderSize + 0.5, sdf) * inside;
        vec4 bCol = vec4(borderColor.rgb * borderColor.a, borderColor.a);
        vec4 over = bCol + tex * (1.0 - bCol.a);
        col = mix(tex, over, borderMask);
    }

    vec4 outerCol = vec4(0.0);
    if (hasShadow > 0.5 && shadowRadius > 0.0) {
        float diffuse = 1.0 / max(shadowRadius, 1.0);
        float d = max(sdf, 0.0);
        float sf = exp(-pow(d * diffuse, 2.0));
        outerCol = vec4(shadowColor.rgb * shadowColor.a, shadowColor.a) * sf;
    }

    gl_FragColor = mix(outerCol, col, inside);
}
)";

class pixdecor_rounded_border : public wf::scene::view_2d_transformer_t
{
    wayfire_view view;

    wf::option_wrapper_t<std::string> overlay_engine{"pixdecor/overlay_engine"};
    wf::option_wrapper_t<int> rounded_corner_radius{"pixdecor/rounded_corner_radius"};
    wf::option_wrapper_t<int> border_size{"pixdecor/border_size"};
    wf::option_wrapper_t<int> shadow_radius{"pixdecor/shadow_radius"};
    wf::option_wrapper_t<bool> maximized_borders{"pixdecor/maximized_borders"};
    wf::option_wrapper_t<bool> maximized_shadows{"pixdecor/maximized_shadows"};
    wf::option_wrapper_t<wf::color_t> fg_color{"pixdecor/fg_color"};
    wf::option_wrapper_t<wf::color_t> bg_color{"pixdecor/bg_color"};
    wf::option_wrapper_t<wf::color_t> shadow_color{"pixdecor/shadow_color"};
    wf::option_wrapper_t<wf::color_t> inactive_shadow_color{"pixdecor/inactive_shadow_color"};

    static GLuint get_program()
    {
        static GLuint prog = 0;
        if (prog == 0)
        {
            prog = OpenGL::compile_program(rounded_border_vert, rounded_border_frag);
        }
        return prog;
    }

    bool compute_boxes(wf::geometry_t& src_box, wf::geometry_t& draw_box,
        wf::geometry_t& win_box, int& sh_rad, bool& active_rounded)
    {
        src_box = get_children_bounding_box();
        draw_box = src_box;
        win_box = src_box;
        sh_rad = 0;
        active_rounded = false;

        if (src_box.width <= 0 || src_box.height <= 0)
        {
            return false;
        }

        auto toplevel = wf::toplevel_cast(view);
        bool has_deco   = toplevel && toplevel->toplevel()->get_data<simple_decorator_t>();
        bool fullscreen = toplevel && toplevel->pending_fullscreen();
        bool maximized  = toplevel && (toplevel->pending_tiled_edges() != 0);
        int radius = int(rounded_corner_radius);
        active_rounded = has_deco &&
            (std::string(overlay_engine) == "rounded_corners") &&
            (radius > 0) && !fullscreen && (!maximized || bool(maximized_borders));

        if (!active_rounded)
        {
            return true;
        }

        sh_rad = (!maximized || bool(maximized_shadows)) ? int(shadow_radius) : 0;
        auto vg = toplevel->get_geometry();
        double sm = double(sh_rad * 2);
        win_box.x = vg.x + sm;
        win_box.y = vg.y + sm;
        win_box.width  = std::max(1.0, vg.width - 2.0 * sm);
        win_box.height = std::max(1.0, vg.height - 2.0 * sm);

        // Expand draw_box so all 4 sides of win_box have full shadow_radius * 2 room
        double x1 = std::min(double(src_box.x), win_box.x - sm);
        double y1 = std::min(double(src_box.y), win_box.y - sm);
        double x2 = std::max(double(src_box.x + src_box.width), win_box.x + win_box.width + sm);
        double y2 = std::max(double(src_box.y + src_box.height), win_box.y + win_box.height + sm);
        draw_box = {x1, y1, x2 - x1, y2 - y1};
        return true;
    }

  public:
    wf::geometry_t get_bounding_box() override
    {
        wf::geometry_t src_box, draw_box, win_box;
        int sh_rad = 0;
        bool active_rounded = false;
        compute_boxes(src_box, draw_box, win_box, sh_rad, active_rounded);
        return draw_box;
    }

    class render_instance_t : public wf::scene::transformer_render_instance_t<transformer_base_node_t>
    {
        wf::signal::connection_t<wf::scene::node_damage_signal> on_node_damaged =
            [=] (wf::scene::node_damage_signal *ev)
        {
            push_to_parent(ev->region);
        };

        pixdecor_rounded_border *self;
        wayfire_view view;
        wf::scene::damage_callback push_to_parent;

      public:
        render_instance_t(pixdecor_rounded_border *self, wf::scene::damage_callback push_damage,
            wayfire_view view) :
            wf::scene::transformer_render_instance_t<transformer_base_node_t>(
                self, push_damage, view->get_output()),
            self(self), view(view), push_to_parent(push_damage)
        {
            self->connect(&on_node_damaged);
        }

        void schedule_instructions(
            std::vector<wf::scene::render_instruction_t>& instructions,
            const wf::render_target_t& target, wf::regionf_t& damage) override
        {
            instructions.push_back(wf::scene::render_instruction_t{
                .instance = this,
                .target   = target,
                .damage   = damage & self->get_bounding_box(),
            });
        }

        void render(const wf::scene::render_instruction_t& data) override
        {
            wf::geometry_t src_box, draw_box, win_box;
            int sh_rad = 0;
            bool active_rounded = false;
            if (!self->compute_boxes(src_box, draw_box, win_box, sh_rad, active_rounded))
            {
                return;
            }

            auto src_tex = wf::scene::transformer_render_instance_t<transformer_base_node_t>::get_texture(
                data.target.scale);
            auto toplevel = wf::toplevel_cast(view);

            wf::gles::run_in_context([&]
            {
                wf::gles::bind_render_buffer(data.target);

                if (!active_rounded)
                {
                    gl_geometry src_geometry = {
                        float(src_box.x), float(src_box.y),
                        float(src_box.x + src_box.width), float(src_box.y + src_box.height)
                    };
                    data.pass->custom_gles_subpass(data.target, [&]
                    {
                        wf::gles::for_each_scissor_rect(data.target, data.damage, [&]
                        {
                            OpenGL::render_transformed_texture(wf::gles_texture_t{src_tex},
                                src_geometry, {},
                                wf::gles::render_target_orthographic_projection(data.target),
                                glm::vec4(1.0), 0);
                        });
                    });
                    return;
                }

                float dx1 = float(draw_box.x);
                float dy1 = float(draw_box.y);
                float dx2 = float(draw_box.x + draw_box.width);
                float dy2 = float(draw_box.y + draw_box.height);

                // Map draw_box corners into src_box UV space (0..1 covers src_box)
                float u1 = (dx1 - float(src_box.x)) / float(src_box.width);
                float v1 = (dy1 - float(src_box.y)) / float(src_box.height);
                float u2 = (dx2 - float(src_box.x)) / float(src_box.width);
                float v2 = (dy2 - float(src_box.y)) / float(src_box.height);

                const float uv[] = {
                    u1, v1,
                    u2, v1,
                    u2, v2,
                    u1, v2,
                };
                const float verts[] = {
                    dx1, dy1,
                    dx2, dy1,
                    dx2, dy2,
                    dx1, dy2,
                };

                float win_x = float(win_box.x - draw_box.x);
                float win_y = float(win_box.y - draw_box.y);
                float win_w = float(win_box.width);
                float win_h = float(win_box.height);

                wf::color_t bcol = (toplevel && toplevel->activated) ? wf::color_t(self->fg_color) : wf::color_t(self->bg_color);
                wf::color_t scol = (toplevel && toplevel->activated) ? wf::color_t(self->shadow_color) : wf::color_t(self->inactive_shadow_color);
                float bsize = float(std::max(0, int(self->border_size)));

                GLuint prog = get_program();
                auto ortho = wf::gles::render_target_orthographic_projection(data.target);
                wf::gles_texture_t gtex{src_tex};

                data.pass->custom_gles_subpass(data.target, [&]
                {
                    GL_CALL(glUseProgram(prog));
                    GL_CALL(glActiveTexture(GL_TEXTURE0));
                    GL_CALL(glBindTexture(GL_TEXTURE_2D, gtex.tex_id));
                    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR));
                    GL_CALL(glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR));

                    GL_CALL(glUniform1i(glGetUniformLocation(prog, "smp"), 0));
                    GL_CALL(glUniformMatrix4fv(glGetUniformLocation(prog, "MVP"), 1, GL_FALSE, &ortho[0][0]));
                    GL_CALL(glUniform2f(glGetUniformLocation(prog, "boxOrigin"), dx1, dy1));
                    GL_CALL(glUniform2f(glGetUniformLocation(prog, "winOrigin"), win_x, win_y));
                    GL_CALL(glUniform2f(glGetUniformLocation(prog, "winSize"), win_w, win_h));
                    GL_CALL(glUniform1f(glGetUniformLocation(prog, "radius"), float(int(self->rounded_corner_radius))));
                    GL_CALL(glUniform1f(glGetUniformLocation(prog, "borderSize"), bsize));
                    GL_CALL(glUniform4f(glGetUniformLocation(prog, "borderColor"),
                        float(bcol.r), float(bcol.g), float(bcol.b), float(bcol.a)));
                    GL_CALL(glUniform4f(glGetUniformLocation(prog, "shadowColor"),
                        float(scol.r), float(scol.g), float(scol.b), float(scol.a)));
                    GL_CALL(glUniform1f(glGetUniformLocation(prog, "shadowRadius"), float(sh_rad)));
                    GL_CALL(glUniform1f(glGetUniformLocation(prog, "hasShadow"), (sh_rad > 0) ? 1.0f : 0.0f));

                    GLint pos_loc = glGetAttribLocation(prog, "position");
                    GLint uv_loc  = glGetAttribLocation(prog, "uvPosition");
                    GL_CALL(glEnableVertexAttribArray(pos_loc));
                    GL_CALL(glVertexAttribPointer(pos_loc, 2, GL_FLOAT, GL_FALSE, 0, verts));
                    GL_CALL(glEnableVertexAttribArray(uv_loc));
                    GL_CALL(glVertexAttribPointer(uv_loc, 2, GL_FLOAT, GL_FALSE, 0, uv));

                    GL_CALL(glEnable(GL_BLEND));
                    GL_CALL(glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA));

                    wf::gles::for_each_scissor_rect(data.target, data.damage, [&]
                    {
                        GL_CALL(glDrawArrays(GL_TRIANGLE_FAN, 0, 4));
                    });

                    GL_CALL(glDisableVertexAttribArray(pos_loc));
                    GL_CALL(glDisableVertexAttribArray(uv_loc));
                    GL_CALL(glBindTexture(GL_TEXTURE_2D, 0));
                    GL_CALL(glUseProgram(0));
                });
            });
        }
    };

    pixdecor_rounded_border(wayfire_view view) :
        wf::scene::view_2d_transformer_t(view), view(view)
    {}

    void gen_render_instances(std::vector<wf::scene::render_instance_uptr>& instances,
        wf::scene::damage_callback push_damage, wf::output_t *shown_on) override
    {
        instances.push_back(std::make_unique<render_instance_t>(this, push_damage, view));
    }
};
}
}
