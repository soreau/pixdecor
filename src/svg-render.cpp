#include "svg-render.hpp"

#include <glib.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace wf
{
namespace pixdecor
{
namespace svg
{
namespace
{
using std::string;
using std::vector;

/* ---------------------------------------------------------------- helpers */

static string trim(const string& s)
{
    size_t a = 0, b = s.size();
    while ((a < b) && std::isspace(static_cast<unsigned char>(s[a])))
    {
        a++;
    }

    while ((b > a) && std::isspace(static_cast<unsigned char>(s[b - 1])))
    {
        b--;
    }

    return s.substr(a, b - a);
}

static string to_lower(string s)
{
    for (char& c : s)
    {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }

    return s;
}

static int hex_digit(char c)
{
    if ((c >= '0') && (c <= '9'))
    {
        return c - '0';
    }

    if ((c >= 'a') && (c <= 'f'))
    {
        return c - 'a' + 10;
    }

    if ((c >= 'A') && (c <= 'F'))
    {
        return c - 'A' + 10;
    }

    return -1;
}

struct rgba_t
{
    double r = 0.0, g = 0.0, b = 0.0, a = 1.0;
};

/* Parse an SVG color: #rgb/#rgba/#rrggbb/#rrggbbaa, rgb()/rgba(), named. */
static bool parse_color(const string& raw, rgba_t& out)
{
    const string v = to_lower(trim(raw));
    if (v.empty() || (v == "none") || (v == "transparent"))
    {
        return false;
    }

    if (v[0] == '#')
    {
        const string h = v.substr(1);
        if ((h.size() == 3) || (h.size() == 4))
        {
            int d[4] = {0, 0, 0, 15};
            for (size_t i = 0; i < h.size(); ++i)
            {
                const int x = hex_digit(h[i]);
                if (x < 0)
                {
                    return false;
                }

                d[i] = x * 17;
            }

            out = {d[0] / 255.0, d[1] / 255.0, d[2] / 255.0, d[3] / 255.0};
            return true;
        }

        if ((h.size() == 6) || (h.size() == 8))
        {
            int d[8];
            for (size_t i = 0; i < h.size(); ++i)
            {
                d[i] = hex_digit(h[i]);
                if (d[i] < 0)
                {
                    return false;
                }
            }

            out.r = (d[0] * 16 + d[1]) / 255.0;
            out.g = (d[2] * 16 + d[3]) / 255.0;
            out.b = (d[4] * 16 + d[5]) / 255.0;
            out.a = (h.size() == 8) ? (d[6] * 16 + d[7]) / 255.0 : 1.0;
            return true;
        }

        return false;
    }

    if ((v.compare(0, 4, "rgb(") == 0) || (v.compare(0, 5, "rgba(") == 0))
    {
        const size_t open  = v.find('(');
        const size_t close = v.find(')');
        if ((open == string::npos) || (close == string::npos))
        {
            return false;
        }

        string inner = v.substr(open + 1, close - open - 1);
        for (char& c : inner)
        {
            if (c == '/')
            {
                c = ',';
            }
        }

        vector<double> nums;
        size_t p = 0;
        while (p < inner.size())
        {
            while ((p < inner.size()) &&
                   ((inner[p] == ',') || std::isspace(static_cast<unsigned char>(inner[p]))))
            {
                p++;
            }

            if (p >= inner.size())
            {
                break;
            }

            size_t q = p;
            while ((q < inner.size()) && (inner[q] != ','))
            {
                q++;
            }

            const string tok = trim(inner.substr(p, q - p));
            if (!tok.empty())
            {
                if (tok.back() == '%')
                {
                    nums.push_back(std::atof(tok.c_str()) * 2.55);
                } else
                {
                    nums.push_back(std::atof(tok.c_str()));
                }
            }

            p = q + 1;
        }

        if (nums.size() < 3)
        {
            return false;
        }

        out.r = std::clamp(nums[0] / 255.0, 0.0, 1.0);
        out.g = std::clamp(nums[1] / 255.0, 0.0, 1.0);
        out.b = std::clamp(nums[2] / 255.0, 0.0, 1.0);
        out.a = (nums.size() >= 4) ? std::clamp(nums[3], 0.0, 1.0) : 1.0;
        return true;
    }

    static const std::pair<const char*, unsigned> named[] = {
        {"black", 0x000000}, {"white", 0xffffff}, {"red", 0xff0000}, {"lime", 0x00ff00},
        {"blue", 0x0000ff}, {"yellow", 0xffff00}, {"cyan", 0x00ffff}, {"aqua", 0x00ffff},
        {"magenta", 0xff00ff}, {"fuchsia", 0xff00ff}, {"gray", 0x808080}, {"grey", 0x808080},
        {"silver", 0xc0c0c0}, {"maroon", 0x800000}, {"olive", 0x808000}, {"green", 0x008000},
        {"purple", 0x800080}, {"teal", 0x008080}, {"navy", 0x000080}, {"orange", 0xffa500},
        {"darkgray", 0xa9a9a9}, {"darkgrey", 0xa9a9a9}, {"lightgray", 0xd3d3d3},
        {"lightgrey", 0xd3d3d3}, {"dimgray", 0x696969}, {"dimgrey", 0x696969},
        {"darkblue", 0x00008b}, {"darkred", 0x8b0000}, {"darkgreen", 0x006400},
    };
    for (const auto& e : named)
    {
        if (v == e.first)
        {
            out = {(e.second >> 16 & 0xff) / 255.0, (e.second >> 8 & 0xff) / 255.0,
                (e.second & 0xff) / 255.0, 1.0};
            return true;
        }
    }

    return false;
}

/* Parse a length: unitless or px are user units, % is relative to base. */
static bool parse_length(const string& raw, double base, double& out)
{
    const string v = trim(raw);
    if (v.empty())
    {
        return false;
    }

    char *end = nullptr;
    const double num = std::strtod(v.c_str(), &end);
    if (end == v.c_str())
    {
        return false;
    }

    const string unit = trim(string(end));
    if (unit.empty() || (unit == "px"))
    {
        out = num;
        return true;
    }

    if (unit == "%")
    {
        out = num / 100.0 * base;
        return true;
    }

    return false;
}

static double number_or(const string& raw, double fallback)
{
    double v = fallback;
    if (!parse_length(raw, 0.0, v))
    {
        return fallback;
    }

    return v;
}

/* --------------------------------------------------------- document tree */

struct attr_t
{
    string name;
    string value;
};

struct node_t
{
    string name;
    vector<attr_t> attrs;
    vector<std::unique_ptr<node_t>> children;
    string text;
    node_t *parent = nullptr;
};

static string local_name(const char *name)
{
    const string n = name ? name : "";
    const size_t colon = n.rfind(':');
    return (colon == string::npos) ? n : n.substr(colon + 1);
}

static const string *node_attr(const node_t& n, const char *key)
{
    for (const auto& a : n.attrs)
    {
        if (a.name == key)
        {
            return &a.value;
        }
    }

    return nullptr;
}

static string attr_or(const node_t& n, const char *key, const char *fallback = "")
{
    const string *v = node_attr(n, key);
    return v ? *v : string(fallback);
}

struct parse_ctx_t
{
    std::unique_ptr<node_t> root;
    node_t *cur = nullptr;
};

static void xml_start(GMarkupParseContext*, const gchar *element, const gchar **attr_names,
    const gchar **attr_values, gpointer data, GError**)
{
    auto *ctx = static_cast<parse_ctx_t*>(data);
    auto node = std::make_unique<node_t>();
    node->name = local_name(element);
    for (int i = 0; attr_names && attr_names[i]; ++i)
    {
        node->attrs.push_back(attr_t{local_name(attr_names[i]),
            attr_values[i] ? attr_values[i] : ""});
    }

    node->parent = ctx->cur;
    node_t *raw = node.get();
    if (ctx->cur)
    {
        ctx->cur->children.push_back(std::move(node));
    } else if (!ctx->root)
    {
        ctx->root = std::move(node);
    }

    ctx->cur = raw;
}

static void xml_end(GMarkupParseContext*, const gchar*, gpointer data, GError**)
{
    auto *ctx = static_cast<parse_ctx_t*>(data);
    if (ctx->cur)
    {
        ctx->cur = ctx->cur->parent;
    }
}

static void xml_text(GMarkupParseContext*, const gchar *text, gsize len, gpointer data,
    GError**)
{
    auto *ctx = static_cast<parse_ctx_t*>(data);
    if (ctx->cur)
    {
        ctx->cur->text.append(text, len);
    }
}

static void xml_passthrough(GMarkupParseContext*, const gchar*, gsize, gpointer, GError**)
{}

static bool parse_document(const string& path, std::unique_ptr<node_t>& root)
{
    gchar *data = nullptr;
    gsize len   = 0;
    GError *err = nullptr;
    if (!g_file_get_contents(path.c_str(), &data, &len, &err))
    {
        if (err)
        {
            g_error_free(err);
        }

        return false;
    }

    const string xml(data, len);
    g_free(data);

    parse_ctx_t pc;
    GMarkupParser parser;
    std::memset(&parser, 0, sizeof(parser));
    parser.start_element = xml_start;
    parser.end_element   = xml_end;
    parser.text          = xml_text;
    parser.passthrough   = xml_passthrough;

    GMarkupParseContext *gpc = g_markup_parse_context_new(&parser, GMarkupParseFlags(0),
        &pc, nullptr);
    bool ok = g_markup_parse_context_parse(gpc, xml.c_str(), gssize(xml.size()), nullptr);
    if (ok)
    {
        ok = g_markup_parse_context_end_parse(gpc, nullptr);
    }

    g_markup_parse_context_free(gpc);

    if (!ok || !pc.root || (pc.root->name != "svg"))
    {
        return false;
    }

    root = std::move(pc.root);
    return true;
}

/* ---------------------------------------------------------------- CSS */

struct css_decl_t
{
    string name;
    string value;
};

struct css_rule_t
{
    string selector;
    int specificity = 0;
    vector<css_decl_t> decls;
};

static vector<css_decl_t> parse_decls(const string& body)
{
    vector<css_decl_t> out;
    size_t p = 0;
    while (p < body.size())
    {
        size_t q = body.find(';', p);
        if (q == string::npos)
        {
            q = body.size();
        }

        const string decl = body.substr(p, q - p);
        p = q + 1;
        const size_t colon = decl.find(':');
        if (colon == string::npos)
        {
            continue;
        }

        css_decl_t d;
        d.name  = to_lower(trim(decl.substr(0, colon)));
        d.value = trim(decl.substr(colon + 1));
        const size_t bang = d.value.find("!important");
        if (bang != string::npos)
        {
            d.value = trim(d.value.substr(0, bang));
        }

        if (!d.name.empty() && !d.value.empty())
        {
            out.push_back(d);
        }
    }

    return out;
}

static int selector_specificity(const string& sel)
{
    int spec = 0;
    bool has_tag = false;
    size_t i = 0;
    while (i < sel.size())
    {
        const char c = sel[i];
        if (c == '#')
        {
            spec += 100;
            i++;
            while ((i < sel.size()) && (sel[i] != '.') && (sel[i] != '#'))
            {
                i++;
            }
        } else if (c == '.')
        {
            spec += 10;
            i++;
            while ((i < sel.size()) && (sel[i] != '.') && (sel[i] != '#'))
            {
                i++;
            }
        } else
        {
            has_tag = true;
            while ((i < sel.size()) && (sel[i] != '.') && (sel[i] != '#'))
            {
                i++;
            }
        }
    }

    if (has_tag)
    {
        spec += 1;
    }

    return spec;
}

static vector<css_rule_t> parse_stylesheet(const string& text)
{
    vector<css_rule_t> rules;
    size_t i = 0;
    const size_t n = text.size();
    while (i < n)
    {
        if ((text[i] == '/') && (i + 1 < n) && (text[i + 1] == '*'))
        {
            const size_t e = text.find("*/", i + 2);
            i = (e == string::npos) ? n : e + 2;
            continue;
        }

        if (std::isspace(static_cast<unsigned char>(text[i])) || (text[i] == ';'))
        {
            i++;
            continue;
        }

        const size_t open = text.find('{', i);
        if (open == string::npos)
        {
            break;
        }

        const size_t close = text.find('}', open);
        if (close == string::npos)
        {
            break;
        }

        const string sel  = trim(text.substr(i, open - i));
        const string body = text.substr(open + 1, close - open - 1);
        i = close + 1;
        if (sel.empty() || (sel[0] == '@'))
        {
            continue;
        }

        const vector<css_decl_t> decls = parse_decls(body);
        size_t p = 0;
        while (p <= sel.size())
        {
            size_t q = sel.find(',', p);
            if (q == string::npos)
            {
                q = sel.size();
            }

            const string one = trim(sel.substr(p, q - p));
            p = q + 1;
            if (one.empty())
            {
                continue;
            }

            if ((one.find(' ') != string::npos) || (one.find('>') != string::npos) ||
                (one.find('+') != string::npos) || (one.find('~') != string::npos) ||
                (one.find(':') != string::npos) || (one.find('[') != string::npos))
            {
                continue; /* combinators and pseudo-classes are not supported */
            }

            css_rule_t r;
            r.selector = one;
            r.specificity = selector_specificity(one);
            r.decls = decls;
            rules.push_back(r);
        }
    }

    return rules;
}

static bool class_contains(const string& classes, const string& want)
{
    size_t a = 0;
    while (a < classes.size())
    {
        while ((a < classes.size()) && std::isspace(static_cast<unsigned char>(classes[a])))
        {
            a++;
        }

        size_t b = a;
        while ((b < classes.size()) && !std::isspace(static_cast<unsigned char>(classes[b])))
        {
            b++;
        }

        if (classes.substr(a, b - a) == want)
        {
            return true;
        }

        a = b;
    }

    return false;
}

/* Simple selectors only: tag, #id, .class, and combinations of those. */
static bool match_simple(const string& sel, const node_t& n)
{
    size_t i = 0;
    string tag;
    while ((i < sel.size()) && (sel[i] != '.') && (sel[i] != '#'))
    {
        tag += sel[i++];
    }

    if (!tag.empty() && (tag != "*") && (to_lower(tag) != n.name))
    {
        return false;
    }

    while (i < sel.size())
    {
        const char kind = sel[i++];
        size_t j = i;
        while ((j < sel.size()) && (sel[j] != '.') && (sel[j] != '#'))
        {
            j++;
        }

        const string part = sel.substr(i, j - i);
        i = j;
        if (kind == '#')
        {
            const string *id = node_attr(n, "id");
            if (!id || (*id != part))
            {
                return false;
            }
        } else if (kind == '.')
        {
            if (!class_contains(attr_or(n, "class"), part))
            {
                return false;
            }
        }
    }

    return true;
}

/* ------------------------------------------------------------ style model */

struct style_t
{
    string fill = "black";
    double fill_opacity = 1.0;
    bool even_odd = false;
    string stroke = "none";
    double stroke_width = 1.0;
    double stroke_opacity = 1.0;
    string linecap = "butt";
    string linejoin = "miter";
    double opacity = 1.0;
    string color = "black";
    bool display = true;
    bool visible = true;
};

static void apply_decl(const string& name, const string& value, style_t& st)
{
    const string v = trim(value);
    if (v.empty())
    {
        return;
    }

    const string lv = to_lower(v);
    if (name == "fill")
    {
        st.fill = v;
    } else if (name == "fill-opacity")
    {
        st.fill_opacity = std::clamp(std::atof(v.c_str()), 0.0, 1.0);
    } else if (name == "fill-rule")
    {
        st.even_odd = (lv == "evenodd");
    } else if (name == "stroke")
    {
        st.stroke = v;
    } else if (name == "stroke-width")
    {
        double w = 0.0;
        if (parse_length(v, 100.0, w))
        {
            st.stroke_width = w;
        }
    } else if (name == "stroke-opacity")
    {
        st.stroke_opacity = std::clamp(std::atof(v.c_str()), 0.0, 1.0);
    } else if (name == "stroke-linecap")
    {
        st.linecap = lv;
    } else if (name == "stroke-linejoin")
    {
        st.linejoin = lv;
    } else if (name == "opacity")
    {
        st.opacity = std::clamp(std::atof(v.c_str()), 0.0, 1.0);
    } else if (name == "display")
    {
        st.display = (lv != "none");
    } else if (name == "visibility")
    {
        st.visible = !((lv == "hidden") || (lv == "collapse"));
    } else if (name == "color")
    {
        if ((lv != "currentcolor") && (lv != "inherit"))
        {
            st.color = v;
        }
    }
}

/* ------------------------------------------------------------- transforms */

static cairo_matrix_t parse_transform(const string& text)
{
    cairo_matrix_t m;
    cairo_matrix_init_identity(&m);
    size_t i = 0;
    while (i < text.size())
    {
        while ((i < text.size()) && !std::isalpha(static_cast<unsigned char>(text[i])))
        {
            i++;
        }

        if (i >= text.size())
        {
            break;
        }

        const size_t start = i;
        while ((i < text.size()) && std::isalpha(static_cast<unsigned char>(text[i])))
        {
            i++;
        }

        const string name = text.substr(start, i - start);
        const size_t open = text.find('(', i);
        if (open == string::npos)
        {
            break;
        }

        const size_t close = text.find(')', open);
        if (close == string::npos)
        {
            break;
        }

        const string args = text.substr(open + 1, close - open - 1);
        i = close + 1;

        vector<double> v;
        size_t p = 0;
        while (p < args.size())
        {
            while ((p < args.size()) &&
                   !(std::isdigit(static_cast<unsigned char>(args[p])) || (args[p] == '-') ||
                     (args[p] == '+') || (args[p] == '.')))
            {
                p++;
            }

            if (p >= args.size())
            {
                break;
            }

            char *end = nullptr;
            const double num = std::strtod(args.c_str() + p, &end);
            if (end == args.c_str() + p)
            {
                p++;
                continue;
            }

            v.push_back(num);
            p = size_t(end - args.c_str());
        }

        cairo_matrix_t t;
        cairo_matrix_init_identity(&t);
        if ((name == "matrix") && (v.size() >= 6))
        {
            cairo_matrix_init(&t, v[0], v[1], v[2], v[3], v[4], v[5]);
        } else if ((name == "translate") && (v.size() >= 1))
        {
            cairo_matrix_init_translate(&t, v[0], (v.size() > 1) ? v[1] : 0.0);
        } else if ((name == "scale") && (v.size() >= 1))
        {
            cairo_matrix_init_scale(&t, v[0], (v.size() > 1) ? v[1] : v[0]);
        } else if ((name == "rotate") && (v.size() >= 1))
        {
            const double a = v[0] * M_PI / 180.0;
            if (v.size() >= 3)
            {
                cairo_matrix_translate(&t, v[1], v[2]);
                cairo_matrix_rotate(&t, a);
                cairo_matrix_translate(&t, -v[1], -v[2]);
            } else
            {
                cairo_matrix_init_rotate(&t, a);
            }
        } else if ((name == "skewX") && (v.size() >= 1))
        {
            cairo_matrix_init(&t, 1.0, 0.0, std::tan(v[0] * M_PI / 180.0), 1.0, 0.0, 0.0);
        } else if ((name == "skewY") && (v.size() >= 1))
        {
            cairo_matrix_init(&t, 1.0, std::tan(v[0] * M_PI / 180.0), 0.0, 1.0, 0.0, 0.0);
        }

        cairo_matrix_multiply(&m, &t, &m);
    }

    return m;
}

/* ------------------------------------------------------------ path data */

struct pd_t
{
    const string& s;
    size_t i = 0;
    explicit pd_t(const string& src) : s(src) {}

    void skip_sep()
    {
        while ((i < s.size()) &&
               (std::isspace(static_cast<unsigned char>(s[i])) || (s[i] == ',')))
        {
            i++;
        }
    }
    bool has_command()
    {
        skip_sep();
        return (i < s.size()) && std::isalpha(static_cast<unsigned char>(s[i]));
    }
    char command()
    {
        skip_sep();
        return (i < s.size()) ? s[i++] : 0;
    }
    bool has_number()
    {
        skip_sep();
        if (i >= s.size())
        {
            return false;
        }

        const char c = s[i];
        return (c == '-') || (c == '+') || (c == '.') ||
               (std::isdigit(static_cast<unsigned char>(c)));
    }
    double number()
    {
        skip_sep();
        if (i >= s.size())
        {
            return 0.0;
        }

        char *end = nullptr;
        const double v = std::strtod(s.c_str() + i, &end);
        if (end == s.c_str() + i)
        {
            i++;
            return 0.0;
        }

        i = size_t(end - s.c_str());
        return v;
    }
    bool flag()
    {
        skip_sep();
        if (i >= s.size())
        {
            return false;
        }

        if ((s[i] == '0') || (s[i] == '1'))
        {
            const bool v = (s[i] == '1');
            i++;
            return v;
        }

        return number() != 0.0;
    }
};

static void arc_to_cairo(cairo_t *cr, double x1, double y1, double rx, double ry, double angle,
    bool large_arc, bool sweep, double x2, double y2)
{
    if ((rx <= 0.0) || (ry <= 0.0) || ((x1 == x2) && (y1 == y2)))
    {
        cairo_line_to(cr, x2, y2);
        return;
    }

    const double phi = angle * M_PI / 180.0;
    const double cosp = std::cos(phi), sinp = std::sin(phi);
    const double dx = (x1 - x2) / 2.0, dy = (y1 - y2) / 2.0;
    const double x1p =  cosp * dx + sinp * dy;
    const double y1p = -sinp * dx + cosp * dy;
    double rxs = rx * rx, rys = ry * ry;
    const double x1sq = x1p * x1p, y1sq = y1p * y1p;
    const double lambda = x1sq / rxs + y1sq / rys;
    if (lambda > 1.0)
    {
        const double f = std::sqrt(lambda);
        rx *= f;
        ry *= f;
        rxs = rx * rx;
        rys = ry * ry;
    }

    const double num = rxs * rys - rxs * y1sq - rys * x1sq;
    const double den = rxs * y1sq + rys * x1sq;
    double factor = (den > 0.0) ? std::sqrt(std::max(0.0, num / den)) : 0.0;
    if (large_arc == sweep)
    {
        factor = -factor;
    }

    const double cxp =  factor * rx * y1p / ry;
    const double cyp = -factor * ry * x1p / rx;
    const double ccx = cosp * cxp - sinp * cyp + (x1 + x2) / 2.0;
    const double ccy = sinp * cxp + cosp * cyp + (y1 + y2) / 2.0;

    auto vec_angle = [](double ux, double uy, double vx, double vy)
    {
        const double dot = ux * vx + uy * vy;
        const double len = std::sqrt((ux * ux + uy * uy) * (vx * vx + vy * vy));
        if (len <= 0.0)
        {
            return 0.0;
        }

        double a = std::acos(std::clamp(dot / len, -1.0, 1.0));
        if (ux * vy - uy * vx < 0.0)
        {
            a = -a;
        }

        return a;
    };
    const double theta1 = vec_angle(1.0, 0.0, (x1p - cxp) / rx, (y1p - cyp) / ry);
    double dtheta = vec_angle((x1p - cxp) / rx, (y1p - cyp) / ry,
        (-x1p - cxp) / rx, (-y1p - cyp) / ry);
    if (!sweep && (dtheta > 0.0))
    {
        dtheta -= 2.0 * M_PI;
    } else if (sweep && (dtheta < 0.0))
    {
        dtheta += 2.0 * M_PI;
    }

    const int segments = std::max(1, int(std::ceil(std::fabs(dtheta) / (M_PI / 2.0))));
    const double delta = dtheta / segments;
    const double t = 4.0 / 3.0 * std::tan(delta / 4.0);

    auto point = [&](double th, double& px, double& py)
    {
        const double ex = rx * std::cos(th), ey = ry * std::sin(th);
        px = ccx + cosp * ex - sinp * ey;
        py = ccy + sinp * ex + cosp * ey;
    };
    auto deriv = [&](double th, double& px, double& py)
    {
        const double ex = -rx * std::sin(th), ey = ry * std::cos(th);
        px =  cosp * ex - sinp * ey;
        py =  sinp * ex + cosp * ey;
    };

    double th = theta1;
    for (int k = 0; k < segments; ++k)
    {
        double qx, qy, d1x, d1y, ex, ey, d2x, d2y;
        point(th, qx, qy);
        deriv(th, d1x, d1y);
        point(th + delta, ex, ey);
        deriv(th + delta, d2x, d2y);
        cairo_curve_to(cr, qx + t * d1x, qy + t * d1y, ex - t * d2x, ey - t * d2y, ex, ey);
        th += delta;
    }
}

static void parse_path_data(cairo_t *cr, const string& d)
{
    pd_t p(d);
    double cx = 0.0, cy = 0.0, sx = 0.0, sy = 0.0;
    double lcx = 0.0, lcy = 0.0;
    char last = 0;

    while (p.has_command())
    {
        const char cmd = p.command();
        if (!cmd)
        {
            break;
        }

        const char up  = char(std::toupper(static_cast<unsigned char>(cmd)));
        const bool rel = std::islower(static_cast<unsigned char>(cmd));

        if (up == 'Z')
        {
            cairo_close_path(cr);
            cx = sx;
            cy = sy;
            last = 'Z';
            continue;
        }

        char cur = up;
        bool first = true;
        while (p.has_number())
        {
            const double bx = rel ? cx : 0.0;
            const double by = rel ? cy : 0.0;

            if (cur == 'M')
            {
                const double x = p.number() + bx;
                const double y = p.number() + by;
                if (first)
                {
                    cairo_move_to(cr, x, y);
                    sx = x;
                    sy = y;
                } else
                {
                    cairo_line_to(cr, x, y);
                }

                cx = x;
                cy = y;
                first = false;
                cur = 'L';
                last = 'L';
                continue;
            }

            if (cur == 'L')
            {
                const double x = p.number() + bx;
                const double y = p.number() + by;
                cairo_line_to(cr, x, y);
                cx = x;
                cy = y;
                last = 'L';
            } else if (cur == 'H')
            {
                const double x = p.number() + (rel ? cx : 0.0);
                cairo_line_to(cr, x, cy);
                cx = x;
                last = 'H';
            } else if (cur == 'V')
            {
                const double y = p.number() + (rel ? cy : 0.0);
                cairo_line_to(cr, cx, y);
                cy = y;
                last = 'V';
            } else if (cur == 'C')
            {
                const double x1 = p.number() + bx, y1 = p.number() + by;
                const double x2 = p.number() + bx, y2 = p.number() + by;
                const double x  = p.number() + bx, y  = p.number() + by;
                cairo_curve_to(cr, x1, y1, x2, y2, x, y);
                lcx = x2;
                lcy = y2;
                cx = x;
                cy = y;
                last = 'C';
            } else if (cur == 'S')
            {
                double x1 = cx, y1 = cy;
                if ((last == 'C') || (last == 'S'))
                {
                    x1 = 2.0 * cx - lcx;
                    y1 = 2.0 * cy - lcy;
                }

                const double x2 = p.number() + bx, y2 = p.number() + by;
                const double x  = p.number() + bx, y  = p.number() + by;
                cairo_curve_to(cr, x1, y1, x2, y2, x, y);
                lcx = x2;
                lcy = y2;
                cx = x;
                cy = y;
                last = 'S';
            } else if (cur == 'Q')
            {
                const double qx = p.number() + bx, qy = p.number() + by;
                const double x  = p.number() + bx, y  = p.number() + by;
                const double x1 = cx + 2.0 / 3.0 * (qx - cx);
                const double y1 = cy + 2.0 / 3.0 * (qy - cy);
                const double x2 = x + 2.0 / 3.0 * (qx - x);
                const double y2 = y + 2.0 / 3.0 * (qy - y);
                cairo_curve_to(cr, x1, y1, x2, y2, x, y);
                lcx = qx;
                lcy = qy;
                cx = x;
                cy = y;
                last = 'Q';
            } else if (cur == 'T')
            {
                double qx = cx, qy = cy;
                if ((last == 'Q') || (last == 'T'))
                {
                    qx = 2.0 * cx - lcx;
                    qy = 2.0 * cy - lcy;
                }

                const double x = p.number() + bx, y = p.number() + by;
                const double x1 = cx + 2.0 / 3.0 * (qx - cx);
                const double y1 = cy + 2.0 / 3.0 * (qy - cy);
                const double x2 = x + 2.0 / 3.0 * (qx - x);
                const double y2 = y + 2.0 / 3.0 * (qy - y);
                cairo_curve_to(cr, x1, y1, x2, y2, x, y);
                lcx = qx;
                lcy = qy;
                cx = x;
                cy = y;
                last = 'T';
            } else if (cur == 'A')
            {
                const double rx = std::fabs(p.number());
                const double ry = std::fabs(p.number());
                const double rot = p.number();
                const bool large = p.flag();
                const bool sweep = p.flag();
                const double x = p.number() + bx;
                const double y = p.number() + by;
                arc_to_cairo(cr, cx, cy, rx, ry, rot, large, sweep, x, y);
                cx = x;
                cy = y;
                last = 'A';
            } else
            {
                break;
            }

            first = false;
        }
    }
}

/* --------------------------------------------------------------- shapes */

static void rounded_rect(cairo_t *cr, double x, double y, double w, double h, double rx, double ry)
{
    rx = std::min(rx, w / 2.0);
    ry = std::min(ry, h / 2.0);
    if ((rx <= 0.0) || (ry <= 0.0))
    {
        cairo_rectangle(cr, x, y, w, h);
        return;
    }

    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, rx, ry);
    const double W = w / rx, H = h / ry;
    cairo_new_sub_path(cr);
    cairo_arc(cr, W - 1.0, 1.0, 1.0, -M_PI / 2.0, 0.0);
    cairo_arc(cr, W - 1.0, H - 1.0, 1.0, 0.0, M_PI / 2.0);
    cairo_arc(cr, 1.0, H - 1.0, 1.0, M_PI / 2.0, M_PI);
    cairo_arc(cr, 1.0, 1.0, 1.0, M_PI, 1.5 * M_PI);
    cairo_close_path(cr);
    cairo_restore(cr);
}

static vector<double> number_list(const string& text)
{
    vector<double> v;
    size_t i = 0;
    while (i < text.size())
    {
        while ((i < text.size()) &&
               !(std::isdigit(static_cast<unsigned char>(text[i])) || (text[i] == '-') ||
                 (text[i] == '+') || (text[i] == '.')))
        {
            i++;
        }

        if (i >= text.size())
        {
            break;
        }

        char *end = nullptr;
        const double num = std::strtod(text.c_str() + i, &end);
        if (end == text.c_str() + i)
        {
            i++;
            continue;
        }

        v.push_back(num);
        i = size_t(end - text.c_str());
    }

    return v;
}

static double num_attr(const node_t& n, const char *key, double fallback = 0.0)
{
    const string *v = node_attr(n, key);
    if (!v)
    {
        return fallback;
    }

    return number_or(*v, fallback);
}

static void shape_path(cairo_t *cr, const node_t& n)
{
    if (n.name == "path")
    {
        if (const string *d = node_attr(n, "d"))
        {
            parse_path_data(cr, *d);
        }

        return;
    }

    if (n.name == "rect")
    {
        const double x = num_attr(n, "x"), y = num_attr(n, "y");
        const double w = num_attr(n, "width"), h = num_attr(n, "height");
        if ((w <= 0.0) || (h <= 0.0))
        {
            return;
        }

        double rx = num_attr(n, "rx", -1.0), ry = num_attr(n, "ry", -1.0);
        if (rx < 0.0)
        {
            rx = ry;
        }

        if (ry < 0.0)
        {
            ry = rx;
        }

        if ((rx <= 0.0) || (ry <= 0.0))
        {
            cairo_rectangle(cr, x, y, w, h);
        } else
        {
            rounded_rect(cr, x, y, w, h, rx, ry);
        }

        return;
    }

    if ((n.name == "circle") || (n.name == "ellipse"))
    {
        const double cx = num_attr(n, "cx"), cy = num_attr(n, "cy");
        double rx, ry;
        if (n.name == "circle")
        {
            rx = ry = num_attr(n, "r");
        } else
        {
            rx = num_attr(n, "rx");
            ry = num_attr(n, "ry");
        }

        if ((rx <= 0.0) || (ry <= 0.0))
        {
            return;
        }

        cairo_save(cr);
        cairo_translate(cr, cx, cy);
        cairo_scale(cr, rx, ry);
        cairo_new_sub_path(cr);
        cairo_arc(cr, 0.0, 0.0, 1.0, 0.0, 2.0 * M_PI);
        cairo_close_path(cr);
        cairo_restore(cr);
        return;
    }

    if (n.name == "line")
    {
        cairo_move_to(cr, num_attr(n, "x1"), num_attr(n, "y1"));
        cairo_line_to(cr, num_attr(n, "x2"), num_attr(n, "y2"));
        return;
    }

    if ((n.name == "polyline") || (n.name == "polygon"))
    {
        const vector<double> v = number_list(attr_or(n, "points"));
        for (size_t k = 0; k + 1 < v.size(); k += 2)
        {
            if (k == 0)
            {
                cairo_move_to(cr, v[k], v[k + 1]);
            } else
            {
                cairo_line_to(cr, v[k], v[k + 1]);
            }
        }

        if ((n.name == "polygon") && (v.size() >= 4))
        {
            cairo_close_path(cr);
        }
    }
}

/* ----------------------------------------------------------- render state */

struct stop_t
{
    double offset = 0.0;
    rgba_t color;
};

struct gradient_t
{
    bool radial = false;
    bool user_space = false;
    double x1 = 0.0, y1 = 0.0, x2 = 1.0, y2 = 0.0;
    double cx = 0.5, cy = 0.5, r = 0.5, fx = 0.5, fy = 0.5;
    cairo_matrix_t transform = {1.0, 0.0, 0.0, 1.0, 0.0, 0.0};
    vector<stop_t> stops;
};

struct draw_op_t
{
    cairo_path_t *path = nullptr;
    bool do_fill = false;
    bool do_stroke = false;
    rgba_t fill_color;
    rgba_t stroke_color;
    int fill_gradient = -1;
    int stroke_gradient = -1;
    double fill_alpha = 1.0;
    double stroke_alpha = 1.0;
    bool even_odd = false;
    double stroke_width = 1.0;
    cairo_line_cap_t cap = CAIRO_LINE_CAP_BUTT;
    cairo_line_join_t join = CAIRO_LINE_JOIN_MITER;
    double bbox[4] = {0.0, 0.0, 0.0, 0.0};
    cairo_matrix_t matrix = {1.0, 0.0, 0.0, 1.0, 0.0, 0.0};
};

struct render_ctx_t
{
    vector<css_rule_t> rules;
    std::unordered_map<const node_t*, style_t> styles;
    std::unordered_map<string, const node_t*> by_id;
    vector<gradient_t> gradients;
    vector<draw_op_t> ops;
    double doc_w = 1.0, doc_h = 1.0, unit_scale = 1.0;
    cairo_t *scratch = nullptr;
    double bbox[4] = {1e30, 1e30, -1e30, -1e30};
};

static void collect_ids(render_ctx_t& ctx, const node_t& n)
{
    if (const string *id = node_attr(n, "id"))
    {
        if (!id->empty())
        {
            ctx.by_id.emplace(*id, &n);
        }
    }

    for (const auto& c : n.children)
    {
        collect_ids(ctx, *c);
    }
}

static void collect_style_text(const node_t& n, string& out)
{
    if (n.name == "style")
    {
        out += n.text;
        out += "\n";
        return;
    }

    for (const auto& c : n.children)
    {
        collect_style_text(*c, out);
    }
}

static bool parse_gradient_node(const render_ctx_t& ctx, const node_t& n, gradient_t& out,
    int depth)
{
    if (depth > 8)
    {
        return false;
    }

    if (const string *href = node_attr(n, "href"))
    {
        const string ref = trim(*href);
        if (!ref.empty() && (ref[0] == '#'))
        {
            auto it = ctx.by_id.find(ref.substr(1));
            if (it != ctx.by_id.end())
            {
                gradient_t base;
                if (parse_gradient_node(ctx, *it->second, base, depth + 1))
                {
                    out = base;
                }
            }
        }
    }

    out.radial = (n.name == "radialGradient");
    if (const string *u = node_attr(n, "gradientUnits"))
    {
        out.user_space = (trim(*u) == "userSpaceOnUse");
    }

    if (const string *t = node_attr(n, "gradientTransform"))
    {
        cairo_matrix_t m = parse_transform(*t);
        cairo_matrix_multiply(&out.transform, &out.transform, &m);
    }

    const double pw = (ctx.doc_w > 0.0) ? ctx.doc_w : 100.0;
    const double ph = (ctx.doc_h > 0.0) ? ctx.doc_h : 100.0;
    auto read = [&](const char *key, bool horizontal, double& dst)
    {
        const string *v = node_attr(n, key);
        if (!v)
        {
            return;
        }

        double val = 0.0;
        const double base = out.user_space ? (horizontal ? pw : ph) : 1.0;
        if (parse_length(*v, base, val))
        {
            dst = val;
        }
    };

    if (!out.radial)
    {
        read("x1", true, out.x1);
        read("y1", false, out.y1);
        read("x2", true, out.x2);
        read("y2", false, out.y2);
    } else
    {
        read("cx", true, out.cx);
        read("cy", false, out.cy);
        read("r", true, out.r);
        read("fx", true, out.fx);
        read("fy", false, out.fy);
    }

    vector<stop_t> stops;
    for (const auto& c : n.children)
    {
        if (c->name != "stop")
        {
            continue;
        }

        stop_t s;
        if (const string *o = node_attr(*c, "offset"))
        {
            double v = 0.0;
            if (parse_length(*o, 1.0, v))
            {
                s.offset = std::clamp(v, 0.0, 1.0);
            }
        }

        s.color = {0.0, 0.0, 0.0, 1.0};
        if (const string *sc = node_attr(*c, "stop-color"))
        {
            rgba_t col;
            if (parse_color(*sc, col))
            {
                s.color = col;
            }
        }

        if (const string *so = node_attr(*c, "stop-opacity"))
        {
            s.color.a = std::clamp(std::atof(so->c_str()), 0.0, 1.0);
        }

        if (const string *style = node_attr(*c, "style"))
        {
            for (const auto& d : parse_decls(*style))
            {
                if (d.name == "stop-color")
                {
                    rgba_t col;
                    if (parse_color(d.value, col))
                    {
                        s.color = col;
                    }
                } else if (d.name == "stop-opacity")
                {
                    s.color.a = std::clamp(std::atof(d.value.c_str()), 0.0, 1.0);
                }
            }
        }

        stops.push_back(s);
    }

    if (!stops.empty())
    {
        out.stops = stops;
    }

    return !out.stops.empty();
}

static void compute_styles(render_ctx_t& ctx, const node_t& n, const style_t *parent)
{
    style_t st = parent ? *parent : style_t{};
    st.opacity = 1.0;
    st.display = true;

    static const char *attrs[] = {"fill", "fill-opacity", "fill-rule", "stroke", "stroke-width",
        "stroke-opacity", "stroke-linecap", "stroke-linejoin", "opacity", "display",
        "visibility", "color"};
    for (const char *key : attrs)
    {
        if (const string *v = node_attr(n, key))
        {
            apply_decl(key, *v, st);
        }
    }

    for (const auto& r : ctx.rules)
    {
        if (!match_simple(r.selector, n))
        {
            continue;
        }

        for (const auto& d : r.decls)
        {
            apply_decl(d.name, d.value, st);
        }
    }

    if (const string *inline_style = node_attr(n, "style"))
    {
        for (const auto& d : parse_decls(*inline_style))
        {
            apply_decl(d.name, d.value, st);
        }
    }

    ctx.styles[&n] = st;
    for (const auto& c : n.children)
    {
        compute_styles(ctx, *c, &st);
    }
}

static void transform_path(cairo_path_t *path, const cairo_matrix_t& m)
{
    int i = 0;
    while (i < path->num_data)
    {
        cairo_path_data_t *d = &path->data[i];
        if (d->header.type == CAIRO_PATH_MOVE_TO)
        {
            cairo_matrix_transform_point(&m, &d[1].point.x, &d[1].point.y);
            i += 2;
        } else if (d->header.type == CAIRO_PATH_LINE_TO)
        {
            cairo_matrix_transform_point(&m, &d[1].point.x, &d[1].point.y);
            i += 2;
        } else if (d->header.type == CAIRO_PATH_CURVE_TO)
        {
            for (int k = 1; k <= 3; ++k)
            {
                cairo_matrix_transform_point(&m, &d[k].point.x, &d[k].point.y);
            }

            i += 4;
        } else
        {
            i += 1;
        }
    }
}

/* Resolve a paint spec: "none" -> false, color -> color, url(#id) -> gradient. */
static bool lookup_paint(render_ctx_t& ctx, const string& spec, const style_t& st,
    rgba_t& color, int& grad_index)
{
    grad_index = -1;
    const string v = trim(spec);
    if (v.empty())
    {
        return false;
    }

    const string lv = to_lower(v);
    if (lv == "none")
    {
        return false;
    }

    if (lv == "currentcolor")
    {
        color = {0.0, 0.0, 0.0, 1.0};
        rgba_t c;
        if (parse_color(st.color, c))
        {
            color = c;
        }

        return true;
    }

    if (lv.compare(0, 4, "url(") == 0)
    {
        const size_t hash  = v.find('#');
        const size_t close = (hash == string::npos) ? string::npos : v.find(')', hash);
        if ((hash == string::npos) || (close == string::npos))
        {
            return false;
        }

        const string id = trim(v.substr(hash + 1, close - hash - 1));
        auto it = ctx.by_id.find(id);
        if (it == ctx.by_id.end())
        {
            return false;
        }

        gradient_t g;
        if (!parse_gradient_node(ctx, *it->second, g, 0))
        {
            return false;
        }

        grad_index = int(ctx.gradients.size());
        ctx.gradients.push_back(g);
        return true;
    }

    return parse_color(v, color);
}

static void build_shape_op(render_ctx_t& ctx, const node_t& n, const style_t& st,
    const cairo_matrix_t& m, double group_opacity)
{
    cairo_t *cr = ctx.scratch;
    cairo_identity_matrix(cr);
    cairo_new_path(cr);
    shape_path(cr, n);

    cairo_path_t *local = cairo_copy_path(cr);
    cairo_new_path(cr);
    if (!local || (local->num_data == 0))
    {
        if (local)
        {
            cairo_path_destroy(local);
        }

        return;
    }

    transform_path(local, m);

    cairo_append_path(cr, local);
    double x0, y0, x1, y1;
    cairo_path_extents(cr, &x0, &y0, &x1, &y1);
    cairo_new_path(cr);

    draw_op_t op;
    op.path = local;
    op.even_odd = st.even_odd;
    op.do_fill = lookup_paint(ctx, st.fill, st, op.fill_color, op.fill_gradient);
    op.fill_alpha = st.fill_opacity * group_opacity;
    op.do_stroke = lookup_paint(ctx, st.stroke, st, op.stroke_color, op.stroke_gradient);
    op.stroke_alpha = st.stroke_opacity * group_opacity;

    const double det = m.xx * m.yy - m.xy * m.yx;
    const double scale = (std::fabs(det) > 1e-12) ? std::sqrt(std::fabs(det)) : 1.0;
    op.stroke_width = st.stroke_width * scale;
    if (st.linecap == "round")
    {
        op.cap = CAIRO_LINE_CAP_ROUND;
    } else if (st.linecap == "square")
    {
        op.cap = CAIRO_LINE_CAP_SQUARE;
    }

    if (st.linejoin == "round")
    {
        op.join = CAIRO_LINE_JOIN_ROUND;
    } else if (st.linejoin == "bevel")
    {
        op.join = CAIRO_LINE_JOIN_BEVEL;
    }

    op.bbox[0] = x0;
    op.bbox[1] = y0;
    op.bbox[2] = x1;
    op.bbox[3] = y1;
    op.matrix = m;

    if (!op.do_fill && !op.do_stroke)
    {
        cairo_path_destroy(local);
        return;
    }

    double ex0 = x0, ey0 = y0, ex1 = x1, ey1 = y1;
    if (op.do_stroke)
    {
        const double sw = std::max(op.stroke_width, 1.0);
        ex0 -= sw;
        ey0 -= sw;
        ex1 += sw;
        ey1 += sw;
    }

    ctx.bbox[0] = std::min(ctx.bbox[0], ex0);
    ctx.bbox[1] = std::min(ctx.bbox[1], ey0);
    ctx.bbox[2] = std::max(ctx.bbox[2], ex1);
    ctx.bbox[3] = std::max(ctx.bbox[3], ey1);
    ctx.ops.push_back(op);
}

static void render_node(render_ctx_t& ctx, const node_t& n, const cairo_matrix_t& ctm,
    double opacity, int depth = 0)
{
    if (depth > 16)
    {
        return;
    }

    auto it = ctx.styles.find(&n);
    if (it == ctx.styles.end())
    {
        return;
    }

    const style_t& st = it->second;
    if (!st.display || !st.visible)
    {
        return;
    }

    opacity *= st.opacity;
    if (opacity <= 0.0)
    {
        return;
    }

    cairo_matrix_t m = ctm;
    if (const string *tr = node_attr(n, "transform"))
    {
        cairo_matrix_t t = parse_transform(*tr);
        cairo_matrix_multiply(&m, &t, &m);
    }

    const string& name = n.name;

    /* <use> instantiates the element with the given id, offset by x/y. */
    if (name == "use")
    {
        const string *hr = node_attr(n, "href");
        if (!hr)
        {
            return;
        }

        const string ref = trim(*hr);
        if (ref.empty() || (ref[0] != '#'))
        {
            return;
        }

        auto target = ctx.by_id.find(ref.substr(1));
        if ((target == ctx.by_id.end()) || (target->second == &n))
        {
            return;
        }

        double dx = 0.0, dy = 0.0;
        if (const string *xv = node_attr(n, "x"))
        {
            parse_length(*xv, 0.0, dx);
        }

        if (const string *yv = node_attr(n, "y"))
        {
            parse_length(*yv, 0.0, dy);
        }

        cairo_matrix_t shift, um;
        cairo_matrix_init_translate(&shift, dx, dy);
        cairo_matrix_multiply(&um, &m, &shift);
        render_node(ctx, *target->second, um, opacity, depth + 1);
        return;
    }

    if ((name == "g") || (name == "svg") || (name == "a") || (name == "switch"))
    {
        for (const auto& c : n.children)
        {
            render_node(ctx, *c, m, opacity, depth + 1);
        }

        return;
    }

    if ((name == "path") || (name == "rect") || (name == "circle") || (name == "ellipse") ||
        (name == "line") || (name == "polyline") || (name == "polygon"))
    {
        build_shape_op(ctx, n, st, m, opacity);
    }
}


static void set_source(cairo_t *cr, const rgba_t& color, int gradient, double alpha,
    const double bbox[4], const cairo_matrix_t& elem, const render_ctx_t& ctx)
{
    if ((gradient >= 0) && (gradient < int(ctx.gradients.size())))
    {
        const gradient_t& g = ctx.gradients[gradient];
        const bool degenerate = !(bbox[2] > bbox[0]) || !(bbox[3] > bbox[1]);
        if (!g.user_space && degenerate)
        {
            cairo_set_source_rgba(cr, g.stops.front().color.r, g.stops.front().color.g,
                g.stops.front().color.b, g.stops.front().color.a * alpha);
            return;
        }

        cairo_pattern_t *pat = g.radial ?
            cairo_pattern_create_radial(g.fx, g.fy, 0.0, g.cx, g.cy, g.r) :
            cairo_pattern_create_linear(g.x1, g.y1, g.x2, g.y2);
        for (const auto& s : g.stops)
        {
            cairo_pattern_add_color_stop_rgba(pat, s.offset, s.color.r, s.color.g, s.color.b,
                s.color.a * alpha);
        }

        cairo_matrix_t m = g.transform;
        if (!g.user_space)
        {
            cairo_matrix_t b;
            cairo_matrix_init(&b, bbox[2] - bbox[0], 0.0, 0.0, bbox[3] - bbox[1], bbox[0],
                bbox[1]);
            cairo_matrix_multiply(&m, &b, &m);
        }

        cairo_matrix_multiply(&m, &m, &elem);
        if (cairo_matrix_invert(&m) != CAIRO_STATUS_SUCCESS)
        {
            cairo_set_source_rgba(cr, g.stops.front().color.r, g.stops.front().color.g,
                g.stops.front().color.b, g.stops.front().color.a * alpha);
            cairo_pattern_destroy(pat);
            return;
        }

        cairo_pattern_set_matrix(pat, &m);
        cairo_pattern_set_extend(pat, CAIRO_EXTEND_PAD);
        cairo_set_source(cr, pat);
        cairo_pattern_destroy(pat);
        return;
    }

    cairo_set_source_rgba(cr, color.r, color.g, color.b, color.a * alpha);
}

static void cleanup_ops(render_ctx_t& ctx)
{
    for (auto& op : ctx.ops)
    {
        if (op.path)
        {
            cairo_path_destroy(op.path);
            op.path = nullptr;
        }
    }

    ctx.ops.clear();
}

/* Build the display list of the chosen layer and report its ink box. */
static bool build(const string& path, const string& layer, render_ctx_t& ctx,
    std::unique_ptr<node_t>& root, double& ink_w, double& ink_h)
{
    if (!parse_document(path, root))
    {
        return false;
    }

    /* Viewport: viewBox size in user units, scaled to the width/height attrs. */
    double vb_x = 0.0, vb_y = 0.0, vb_w = 0.0, vb_h = 0.0;
    bool have_vb = false;
    if (const string *vb = node_attr(*root, "viewBox"))
    {
        const vector<double> v = number_list(*vb);
        if (v.size() >= 4)
        {
            vb_x = v[0];
            vb_y = v[1];
            vb_w = v[2];
            vb_h = v[3];
            have_vb = (vb_w > 0.0) && (vb_h > 0.0);
        }
    }

    (void)vb_x;
    (void)vb_y;
    double wa = 0.0, wh = 0.0;
    if (const string *w = node_attr(*root, "width"))
    {
        wa = number_or(*w, 0.0);
    }

    if (const string *h = node_attr(*root, "height"))
    {
        wh = number_or(*h, 0.0);
    }

    if (have_vb)
    {
        ctx.doc_w = vb_w;
        ctx.doc_h = vb_h;
        if ((wa > 0.0) && (wh > 0.0))
        {
            ctx.unit_scale = std::min(wa / vb_w, wh / vb_h);
        } else if (wa > 0.0)
        {
            ctx.unit_scale = wa / vb_w;
        } else if (wh > 0.0)
        {
            ctx.unit_scale = wh / vb_h;
        } else
        {
            ctx.unit_scale = 1.0;
        }
    } else
    {
        ctx.doc_w = (wa > 0.0) ? wa : 1.0;
        ctx.doc_h = (wh > 0.0) ? wh : 1.0;
        ctx.unit_scale = 1.0;
    }

    collect_ids(ctx, *root);
    string css;
    collect_style_text(*root, css);
    ctx.rules = parse_stylesheet(css);
    std::stable_sort(ctx.rules.begin(), ctx.rules.end(),
        [](const css_rule_t& a, const css_rule_t& b) { return a.specificity < b.specificity; });

    compute_styles(ctx, *root, nullptr);

    cairo_surface_t *tmp = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    ctx.scratch = cairo_create(tmp);

    const node_t *start = &*root;
    if (!layer.empty())
    {
        auto it = ctx.by_id.find(layer);
        if (it == ctx.by_id.end())
        {
            cairo_destroy(ctx.scratch);
            ctx.scratch = nullptr;
            cairo_surface_destroy(tmp);
            return false;
        }

        start = it->second;
            static const char *renderable[] = {"g", "svg", "use", "path", "rect", "circle", "ellipse",
            "line", "polyline", "polygon"};
        bool ok = false;
        for (const char *r : renderable)
        {
            if (start->name == r)
            {
                ok = true;
                break;
            }
        }

        if (!ok)
        {
            cairo_destroy(ctx.scratch);
            ctx.scratch = nullptr;
            cairo_surface_destroy(tmp);
            return false;
        }
    }

    cairo_matrix_t identity;
    cairo_matrix_init_identity(&identity);
    render_node(ctx, *start, identity, 1.0);

    cairo_destroy(ctx.scratch);
    ctx.scratch = nullptr;
    cairo_surface_destroy(tmp);

    if (ctx.ops.empty())
    {
        cleanup_ops(ctx);
        return false;
    }

    if (ctx.bbox[2] <= ctx.bbox[0])
    {
        ctx.bbox[2] = ctx.bbox[0] + 1e-3;
    }

    if (ctx.bbox[3] <= ctx.bbox[1])
    {
        ctx.bbox[3] = ctx.bbox[1] + 1e-3;
    }

    ink_w = ctx.bbox[2] - ctx.bbox[0];
    ink_h = ctx.bbox[3] - ctx.bbox[1];
    return true;
}
}
/* ------------------------------------------------------------------ API */

bool natural_size(const std::string& path, const std::string& layer,
    double& width, double& height)
{
    render_ctx_t ctx;
    std::unique_ptr<node_t> root;
    double iw = 0.0, ih = 0.0;
    if (!build(path, layer, ctx, root, iw, ih))
    {
        return false;
    }

    width  = iw * ctx.unit_scale;
    height = ih * ctx.unit_scale;
    cleanup_ops(ctx);
    return (width > 0.0) && (height > 0.0);
}

cairo_surface_t *render(const std::string& path, const std::string& layer,
    int pixel_width, int pixel_height)
{
    if ((pixel_width <= 0) || (pixel_height <= 0))
    {
        return nullptr;
    }

    render_ctx_t ctx;
    std::unique_ptr<node_t> root;
    double iw = 0.0, ih = 0.0;
    if (!build(path, layer, ctx, root, iw, ih))
    {
        return nullptr;
    }

    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32,
        pixel_width, pixel_height);
    if (cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS)
    {
        cairo_surface_destroy(surface);
        cleanup_ops(ctx);
        return nullptr;
    }

    cairo_t *cr = cairo_create(surface);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_BEST);
    const double x0 = ctx.bbox[0], y0 = ctx.bbox[1];
    const double sx = pixel_width / (ctx.bbox[2] - ctx.bbox[0]);
    const double sy = pixel_height / (ctx.bbox[3] - ctx.bbox[1]);
    cairo_scale(cr, sx, sy);
    cairo_translate(cr, -x0, -y0);

    for (const auto& op : ctx.ops)
    {
        cairo_save(cr);
        cairo_new_path(cr);
        cairo_append_path(cr, op.path);
        if (op.do_fill)
        {
            set_source(cr, op.fill_color, op.fill_gradient, op.fill_alpha, op.bbox, op.matrix, ctx);
            cairo_set_fill_rule(cr, op.even_odd ? CAIRO_FILL_RULE_EVEN_ODD :
                CAIRO_FILL_RULE_WINDING);
            if (op.do_stroke)
            {
                cairo_fill_preserve(cr);
            } else
            {
                cairo_fill(cr);
            }
        }

        if (op.do_stroke)
        {
            set_source(cr, op.stroke_color, op.stroke_gradient, op.stroke_alpha, op.bbox, op.matrix, ctx);
            cairo_set_line_width(cr, op.stroke_width);
            cairo_set_line_cap(cr, op.cap);
            cairo_set_line_join(cr, op.join);
            cairo_stroke(cr);
        }

        cairo_restore(cr);
    }

    cairo_destroy(cr);
    cairo_surface_mark_dirty(surface);
    cleanup_ops(ctx);
    return surface;
}
}
}
}
