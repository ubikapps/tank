/*
 * Pure-C core implementation of the SPHIGS 3D graphics library
 * (Foley, van Dam, Feiner, Hughes - Computer Graphics: Principles and Practice).
 *
 * Platform-independent: used by both sphigs_win32.c (native Windows)
 * and sphigs_wasm.c (WebAssembly).
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "sphigslocal.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* -------------------------------------------------------------------------- */
/* Configuration limits                                                       */
/* -------------------------------------------------------------------------- */
#define MAX_STRUCTURES    256
#define MAX_VIEWS         16
#define MAX_POSTED_ROOTS  64
#define MAX_COLORS        256
#define MAX_CLIP_VERTS    64

/* Pixel packing & vertical orientation:
 * - Win32 DIBSection uses BGRA (0x00RRGGBB on little-endian) and bottom-up rows.
 * - HTML5 Canvas ImageData / Skiko RGBA8888 uses RGBA (0xFFBBGGRR on little-endian) and top-down rows.
 */
#ifdef SPHIGS_RGBA_TOPDOWN
static inline unsigned int pack_pixel(unsigned char r, unsigned char g, unsigned char b) {
    return 0xFF000000u | ((unsigned int)b << 16) | ((unsigned int)g << 8) | (unsigned int)r;
}
#else
static inline unsigned int pack_pixel(unsigned char r, unsigned char g, unsigned char b) {
    return ((unsigned int)r << 16) | ((unsigned int)g << 8) | (unsigned int)b;
}
#endif

/* Platform callbacks implemented by sphigs_win32.c / sphigs_wasm.c */
extern void sphigs_platform_begin(int width, int height);
extern void sphigs_platform_present(void);

/* -------------------------------------------------------------------------- */
/* Data structures                                                            */
/* -------------------------------------------------------------------------- */
typedef struct {
    unsigned char r, g, b;
} RGBColor;

typedef struct {
    int num_vertices;
    int num_facets;
    point *vertices;
    int *facet_starts;
    int *facet_counts;
    int *facet_indices;
} PolyhedronData;

typedef enum {
    ELEM_LABEL,
    ELEM_SET_EDGE_COLOR,
    ELEM_SET_INTERIOR_COLOR,
    ELEM_POLYHEDRON,
    ELEM_EXECUTE_STRUCTURE,
    ELEM_SET_MOD_XFORM
} ElementType;

typedef struct {
    ElementType type;
    union {
        int label_id;
        int color_index;
        int struct_id;
        PolyhedronData poly;
        struct {
            matrix m;
            int mode;
        } xform;
    } data;
} StructElement;

typedef struct {
    int exists;
    StructElement *elements;
    int count;
    int capacity;
} Structure;

typedef struct {
    int active;
    matrix vo_matrix;
    matrix vm_matrix;
    double vp_xmin, vp_xmax;
    double vp_ymin, vp_ymax;
    double vp_zmin, vp_zmax;
    int rendering_mode;
    double light_vrc[3];
    int light_set;
    double prp_vrc[3];
    int prp_set;
} ViewEntry;

typedef struct {
    int struct_id;
    int view_index;
} PostedRoot;

typedef struct {
    matrix gmt;
    matrix lmt;
    matrix cmt;
    int interior_color;
    int edge_color;
} TraversalState;

typedef struct {
    double x, y, z, w;
} Vec4;

/* -------------------------------------------------------------------------- */
/* Shared SPHIGS core state (accessed by platform backend)                    */
/* -------------------------------------------------------------------------- */
static Structure  g_structs[MAX_STRUCTURES];
static ViewEntry  g_views[MAX_VIEWS];
static PostedRoot g_posted[MAX_POSTED_ROOTS];
static int        g_num_posted = 0;
static RGBColor   g_colors[MAX_COLORS];

static int g_open_struct = -1;
static int g_elem_ptr    = 0;

int           g_sphigs_width  = 750;
int           g_sphigs_height = 500;
int           g_sphigs_double_buffer = TRUE;
int           g_sphigs_kbd_mode = RAW;
int           g_sphigs_kbd_input_mode = EVENT;
int           g_sphigs_scene_dirty = TRUE;
unsigned int *g_sphigs_pixels = NULL;
float        *g_sphigs_zbuf   = NULL;

/* -------------------------------------------------------------------------- */
/* Matrix & vector math helpers                                               */
/* -------------------------------------------------------------------------- */
static void mat_identity(matrix m) {
    int i, j;
    for (i = 0; i < 4; ++i)
        for (j = 0; j < 4; ++j)
            m[i][j] = (i == j) ? 1.0 : 0.0;
}

static void mat_copy(matrix dst, const matrix src) {
    memcpy(dst, src, sizeof(matrix));
}

static void mat_mul(matrix out, const matrix a, const matrix b) {
    matrix tmp;
    int i, j, k;
    for (i = 0; i < 4; ++i) {
        for (j = 0; j < 4; ++j) {
            double sum = 0.0;
            for (k = 0; k < 4; ++k)
                sum += a[i][k] * b[k][j];
            tmp[i][j] = sum;
        }
    }
    mat_copy(out, tmp);
}

static void mat_transform_point3(const matrix m, const double in[3], double out[3]) {
    double x = m[0][0]*in[0] + m[0][1]*in[1] + m[0][2]*in[2] + m[0][3];
    double y = m[1][0]*in[0] + m[1][1]*in[1] + m[1][2]*in[2] + m[1][3];
    double z = m[2][0]*in[0] + m[2][1]*in[1] + m[2][2]*in[2] + m[2][3];
    double w = m[3][0]*in[0] + m[3][1]*in[1] + m[3][2]*in[2] + m[3][3];
    if (fabs(w) > 1e-12 && fabs(w - 1.0) > 1e-12) {
        x /= w; y /= w; z /= w;
    }
    out[0] = x; out[1] = y; out[2] = z;
}

static Vec4 mat_transform_vec4(const matrix m, const double in[3]) {
    Vec4 v;
    v.x = m[0][0]*in[0] + m[0][1]*in[1] + m[0][2]*in[2] + m[0][3];
    v.y = m[1][0]*in[0] + m[1][1]*in[1] + m[1][2]*in[2] + m[1][3];
    v.z = m[2][0]*in[0] + m[2][1]*in[1] + m[2][2]*in[2] + m[2][3];
    v.w = m[3][0]*in[0] + m[3][1]*in[1] + m[3][2]*in[2] + m[3][3];
    return v;
}

static double vec3_dot(const double a[3], const double b[3]) {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}

static void vec3_cross(const double a[3], const double b[3], double out[3]) {
    out[0] = a[1]*b[2] - a[2]*b[1];
    out[1] = a[2]*b[0] - a[0]*b[2];
    out[2] = a[0]*b[1] - a[1]*b[0];
}

static int vec3_normalize(double v[3]) {
    double len = sqrt(v[0]*v[0] + v[1]*v[1] + v[2]*v[2]);
    if (len < 1e-12) return 0;
    v[0] /= len; v[1] /= len; v[2] /= len;
    return 1;
}

/* -------------------------------------------------------------------------- */
/* Color table & X11 color name lookup                                        */
/* -------------------------------------------------------------------------- */
static void init_default_colors(void) {
    int i;
    for (i = 0; i < MAX_COLORS; ++i) {
        g_colors[i].r = 200;
        g_colors[i].g = 200;
        g_colors[i].b = 200;
    }
    g_colors[0].r = 20;  g_colors[0].g = 24;  g_colors[0].b = 30;
    g_colors[1].r = 240; g_colors[1].g = 240; g_colors[1].b = 240;
    g_colors[2].r = 34;  g_colors[2].g = 139; g_colors[2].b = 34;
}

static int ascii_lower(int c) {
    return (c >= 'A' && c <= 'Z') ? (c + ('a' - 'A')) : c;
}

static int hex_val(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int stricmp_nospace(const char *a, const char *b) {
    while (*a || *b) {
        while (*a == ' ' || *a == '_' || *a == '-') ++a;
        while (*b == ' ' || *b == '_' || *b == '-') ++b;
        if (ascii_lower((unsigned char)*a) != ascii_lower((unsigned char)*b))
            return ascii_lower((unsigned char)*a) - ascii_lower((unsigned char)*b);
        if (*a) ++a;
        if (*b) ++b;
    }
    return 0;
}

void SPH_loadCommonColor(int index, const char *name) {
    static const struct { const char *name; unsigned char r, g, b; } table[] = {
        { "black",          0,   0,   0   },
        { "white",          255, 255, 255 },
        { "red",            255, 0,   0   },
        { "green",          0,   255, 0   },
        { "blue",           0,   0,   255 },
        { "yellow",         255, 255, 0   },
        { "cyan",           0,   255, 255 },
        { "magenta",        255, 0,   255 },
        { "forestgreen",    34,  139, 34  },
        { "darkgreen",      0,   100, 0   },
        { "darkolivegreen", 85,  107, 47  },
        { "olivedrab",      107, 142, 35  },
        { "limegreen",      50,  205, 50  },
        { "seagreen",       46,  139, 87  },
        { "gray",           128, 128, 128 },
        { "grey",           128, 128, 128 },
        { "lightgray",      211, 211, 211 },
        { "darkgray",       105, 105, 105 },
        { "orange",         255, 165, 0   },
        { "brown",          165, 42,  42  },
        { "tan",            210, 180, 140 },
        { "khaki",          189, 183, 107 },
        { "navy",           0,   0,   128 },
        { "skyblue",        135, 206, 235 },
        { "gold",           255, 215, 0   },
        { "silver",         192, 192, 192 }
    };
    size_t i;
    if (index < 0 || index >= MAX_COLORS || !name) return;

    if (name[0] == '#' && strlen(name) == 7) {
        int r1 = hex_val(name[1]), r0 = hex_val(name[2]);
        int g1 = hex_val(name[3]), g0 = hex_val(name[4]);
        int b1 = hex_val(name[5]), b0 = hex_val(name[6]);
        if (r1 >= 0 && r0 >= 0 && g1 >= 0 && g0 >= 0 && b1 >= 0 && b0 >= 0) {
            g_colors[index].r = (unsigned char)((r1 << 4) | r0);
            g_colors[index].g = (unsigned char)((g1 << 4) | g0);
            g_colors[index].b = (unsigned char)((b1 << 4) | b0);
            g_sphigs_scene_dirty = TRUE;
            return;
        }
    }

    for (i = 0; i < sizeof(table) / sizeof(table[0]); ++i) {
        if (stricmp_nospace(name, table[i].name) == 0) {
            g_colors[index].r = table[i].r;
            g_colors[index].g = table[i].g;
            g_colors[index].b = table[i].b;
            g_sphigs_scene_dirty = TRUE;
            return;
        }
    }
}

/* -------------------------------------------------------------------------- */
/* Clipping & Z-buffered Software Rasterizer                                  */
/* -------------------------------------------------------------------------- */
static int clip_polygon_plane(const Vec4 *in, int in_count, Vec4 *out,
                              double a, double b, double c, double d) {
    int out_count = 0;
    int i;
    if (in_count <= 0) return 0;

    for (i = 0; i < in_count; ++i) {
        Vec4 cur = in[i];
        Vec4 nxt = in[(i + 1) % in_count];
        double dc = a*cur.x + b*cur.y + c*cur.z + d*cur.w;
        double dn = a*nxt.x + b*nxt.y + c*nxt.z + d*nxt.w;
        int cur_in = (dc >= -1e-9);
        int nxt_in = (dn >= -1e-9);

        if (cur_in && nxt_in) {
            if (out_count < MAX_CLIP_VERTS) out[out_count++] = nxt;
        } else if (cur_in && !nxt_in) {
            double t = dc / (dc - dn);
            Vec4 p;
            p.x = cur.x + t * (nxt.x - cur.x);
            p.y = cur.y + t * (nxt.y - cur.y);
            p.z = cur.z + t * (nxt.z - cur.z);
            p.w = cur.w + t * (nxt.w - cur.w);
            if (out_count < MAX_CLIP_VERTS) out[out_count++] = p;
        } else if (!cur_in && nxt_in) {
            double t = dc / (dc - dn);
            Vec4 p;
            p.x = cur.x + t * (nxt.x - cur.x);
            p.y = cur.y + t * (nxt.y - cur.y);
            p.z = cur.z + t * (nxt.z - cur.z);
            p.w = cur.w + t * (nxt.w - cur.w);
            if (out_count < MAX_CLIP_VERTS) out[out_count++] = p;
            if (out_count < MAX_CLIP_VERTS) out[out_count++] = nxt;
        }
    }
    return out_count;
}

static int clip_polygon_w(const Vec4 *in, int in_count, Vec4 *out) {
    const double eps = 1e-5;
    int out_count = 0;
    int i;
    if (in_count <= 0) return 0;

    for (i = 0; i < in_count; ++i) {
        Vec4 cur = in[i];
        Vec4 nxt = in[(i + 1) % in_count];
        double dc = cur.w - eps;
        double dn = nxt.w - eps;
        int cur_in = (dc >= 0.0);
        int nxt_in = (dn >= 0.0);

        if (cur_in && nxt_in) {
            if (out_count < MAX_CLIP_VERTS) out[out_count++] = nxt;
        } else if (cur_in && !nxt_in) {
            double t = dc / (dc - dn);
            Vec4 p;
            p.x = cur.x + t * (nxt.x - cur.x);
            p.y = cur.y + t * (nxt.y - cur.y);
            p.z = cur.z + t * (nxt.z - cur.z);
            p.w = cur.w + t * (nxt.w - cur.w);
            if (out_count < MAX_CLIP_VERTS) out[out_count++] = p;
        } else if (!cur_in && nxt_in) {
            double t = dc / (dc - dn);
            Vec4 p;
            p.x = cur.x + t * (nxt.x - cur.x);
            p.y = cur.y + t * (nxt.y - cur.y);
            p.z = cur.z + t * (nxt.z - cur.z);
            p.w = cur.w + t * (nxt.w - cur.w);
            if (out_count < MAX_CLIP_VERTS) out[out_count++] = p;
            if (out_count < MAX_CLIP_VERTS) out[out_count++] = nxt;
        }
    }
    return out_count;
}

static void draw_line_2d(double x0, double y0, double z0,
                         double x1, double y1, double z1, unsigned int color) {
    double dx = x1 - x0;
    double dy = y1 - y0;
    double steps = fabs(dx) > fabs(dy) ? fabs(dx) : fabs(dy);
    int i, n = (int)ceil(steps);
    if (n <= 0) n = 1;
    for (i = 0; i <= n; ++i) {
        double t = (double)i / (double)n;
        int px = (int)floor(x0 + dx * t + 0.5);
        int py = (int)floor(y0 + dy * t + 0.5);
        float pz = (float)(z0 + (z1 - z0) * t) + 1e-4f;
        if (px >= 0 && px < g_sphigs_width && py >= 0 && py < g_sphigs_height) {
            int idx = py * g_sphigs_width + px;
            if (pz >= g_sphigs_zbuf[idx]) {
                g_sphigs_zbuf[idx] = pz;
                g_sphigs_pixels[idx] = color;
            }
        }
    }
}

static double edge_fn(double ax, double ay, double bx, double by, double px, double py) {
    return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
}

static double min3(double a, double b, double c) {
    double m = (a < b) ? a : b;
    return (m < c) ? m : c;
}

static double max3(double a, double b, double c) {
    double m = (a > b) ? a : b;
    return (m > c) ? m : c;
}

static void rasterize_triangle(
    double x0, double y0, double z0,
    double x1, double y1, double z1,
    double x2, double y2, double z2,
    unsigned int color)
{
    double area = edge_fn(x0, y0, x1, y1, x2, y2);
    int minx, maxx, miny, maxy, px, py;

    if (fabs(area) < 1e-6) return;

    if (area < 0.0) {
        double tx = x1, ty = y1, tz = z1;
        x1 = x2; y1 = y2; z1 = z2;
        x2 = tx; y2 = ty; z2 = tz;
        area = -area;
    }

    minx = (int)floor(min3(x0, x1, x2));
    maxx = (int)ceil (max3(x0, x1, x2));
    miny = (int)floor(min3(y0, y1, y2));
    maxy = (int)ceil (max3(y0, y1, y2));

    if (minx < 0) minx = 0;
    if (miny < 0) miny = 0;
    if (maxx >= g_sphigs_width)  maxx = g_sphigs_width - 1;
    if (maxy >= g_sphigs_height) maxy = g_sphigs_height - 1;

    for (py = miny; py <= maxy; ++py) {
        double cy = (double)py + 0.5;
        int row = py * g_sphigs_width;
        for (px = minx; px <= maxx; ++px) {
            double cx = (double)px + 0.5;
            double w0 = edge_fn(x1, y1, x2, y2, cx, cy);
            double w1 = edge_fn(x2, y2, x0, y0, cx, cy);
            double w2 = edge_fn(x0, y0, x1, y1, cx, cy);
            if (w0 >= -1e-6 && w1 >= -1e-6 && w2 >= -1e-6) {
                double inv_area = 1.0 / area;
                float z = (float)((w0 * z0 + w1 * z1 + w2 * z2) * inv_area);
                int idx = row + px;
                if (z >= g_sphigs_zbuf[idx]) {
                    g_sphigs_zbuf[idx] = z;
                    g_sphigs_pixels[idx] = color;
                }
            }
        }
    }
}

static void render_polyhedron(const PolyhedronData *poly,
                              const ViewEntry *view,
                              const TraversalState *state) {
    matrix mv;
    double (*vrc_verts)[3];
    int i, f;

    if (!poly || poly->num_vertices <= 0 || poly->num_facets <= 0) return;

    mat_mul(mv, view->vo_matrix, state->cmt);

    vrc_verts = (double (*)[3])malloc((size_t)poly->num_vertices * sizeof(double[3]));
    if (!vrc_verts) return;

    for (i = 0; i < poly->num_vertices; ++i) {
        mat_transform_point3(mv, poly->vertices[i], vrc_verts[i]);
    }

    for (f = 0; f < poly->num_facets; ++f) {
        int start = poly->facet_starts[f];
        int count = poly->facet_counts[f];
        Vec4 bufA[MAX_CLIP_VERTS], bufB[MAX_CLIP_VERTS];
        double normal[3] = { 0.0, 0.0, 0.0 };
        double centroid[3] = { 0.0, 0.0, 0.0 };
        double sx[MAX_CLIP_VERTS], sy[MAX_CLIP_VERTS], sz[MAX_CLIP_VERTS];
        RGBColor base;
        unsigned int fill_color;
        int n;

        if (count < 3 || count > MAX_CLIP_VERTS) continue;

        for (i = 0; i < count; ++i) {
            const double *curr = vrc_verts[poly->facet_indices[start + i]];
            const double *next = vrc_verts[poly->facet_indices[start + (i + 1) % count]];
            normal[0] += (curr[1] - next[1]) * (curr[2] + next[2]);
            normal[1] += (curr[2] - next[2]) * (curr[0] + next[0]);
            normal[2] += (curr[0] - next[0]) * (curr[1] + next[1]);
            centroid[0] += curr[0];
            centroid[1] += curr[1];
            centroid[2] += curr[2];
        }
        centroid[0] /= (double)count;
        centroid[1] /= (double)count;
        centroid[2] /= (double)count;
        vec3_normalize(normal);

        {
            double view_dir[3];
            if (view->prp_set) {
                view_dir[0] = view->prp_vrc[0] - centroid[0];
                view_dir[1] = view->prp_vrc[1] - centroid[1];
                view_dir[2] = view->prp_vrc[2] - centroid[2];
            } else {
                view_dir[0] = 0.0; view_dir[1] = 0.0; view_dir[2] = 1.0;
            }
            if (vec3_dot(normal, view_dir) < 0.0) {
                normal[0] = -normal[0];
                normal[1] = -normal[1];
                normal[2] = -normal[2];
            }
        }

        base = g_colors[(state->interior_color >= 0 && state->interior_color < MAX_COLORS)
                        ? state->interior_color : 1];

        if (view->rendering_mode == LIT_FLAT || view->rendering_mode == LIT_CTABLE) {
            double ldir[3];
            double ndotl, intensity;
            int r, g, b;

            if (view->light_set) {
                ldir[0] = view->light_vrc[0] - centroid[0];
                ldir[1] = view->light_vrc[1] - centroid[1];
                ldir[2] = view->light_vrc[2] - centroid[2];
            } else {
                ldir[0] = 0.3; ldir[1] = 0.7; ldir[2] = 0.65;
            }
            vec3_normalize(ldir);
            ndotl = vec3_dot(normal, ldir);
            if (ndotl < 0.0) ndotl = 0.0;

            intensity = 0.28 + 0.88 * ndotl;
            r = (int)(base.r * intensity);
            g = (int)(base.g * intensity);
            b = (int)(base.b * intensity);
            if (r > 255) r = 255;
            if (g > 255) g = 255;
            if (b > 255) b = 255;
            fill_color = pack_pixel((unsigned char)r, (unsigned char)g, (unsigned char)b);
        } else {
            fill_color = pack_pixel(base.r, base.g, base.b);
        }

        for (i = 0; i < count; ++i) {
            bufA[i] = mat_transform_vec4(view->vm_matrix, vrc_verts[poly->facet_indices[start + i]]);
        }
        n = count;

        n = clip_polygon_w(bufA, n, bufB);
        if (n < 3) continue;
        n = clip_polygon_plane(bufB, n, bufA,  1.0,  0.0,  0.0, -view->vp_xmin);
        if (n < 3) continue;
        n = clip_polygon_plane(bufA, n, bufB, -1.0,  0.0,  0.0,  view->vp_xmax);
        if (n < 3) continue;
        n = clip_polygon_plane(bufB, n, bufA,  0.0,  1.0,  0.0, -view->vp_ymin);
        if (n < 3) continue;
        n = clip_polygon_plane(bufA, n, bufB,  0.0, -1.0,  0.0,  view->vp_ymax);
        if (n < 3) continue;
        n = clip_polygon_plane(bufB, n, bufA,  0.0,  0.0,  1.0, -view->vp_zmin);
        if (n < 3) continue;
        n = clip_polygon_plane(bufA, n, bufB,  0.0,  0.0, -1.0,  view->vp_zmax);
        if (n < 3) continue;

        for (i = 0; i < n; ++i) {
            double invw = 1.0 / bufB[i].w;
            sx[i] = (bufB[i].x * invw) * (double)(g_sphigs_width - 1);
#ifdef SPHIGS_RGBA_TOPDOWN
            sy[i] = (1.0 - bufB[i].y * invw) * (double)(g_sphigs_height - 1);
#else
            sy[i] = (bufB[i].y * invw) * (double)(g_sphigs_height - 1);
#endif
            sz[i] = bufB[i].z * invw;
        }

        if (view->rendering_mode == WIREFRAME || view->rendering_mode == WIREFRAME_RAW) {
            RGBColor ec = g_colors[(state->edge_color >= 0 && state->edge_color < MAX_COLORS)
                                   ? state->edge_color : 1];
            unsigned int ecol = pack_pixel(ec.r, ec.g, ec.b);
            for (i = 0; i < n; ++i) {
                int j = (i + 1) % n;
                draw_line_2d(sx[i], sy[i], sz[i], sx[j], sy[j], sz[j], ecol);
            }
        } else {
            for (i = 1; i < n - 1; ++i) {
                rasterize_triangle(
                    sx[0], sy[0], sz[0],
                    sx[i], sy[i], sz[i],
                    sx[i + 1], sy[i + 1], sz[i + 1],
                    fill_color);
            }
        }
    }

    free(vrc_verts);
}

static void traverse_structure(int struct_id, const ViewEntry *view, TraversalState state, int depth) {
    int i;
    Structure *st;

    if (depth > 32 || struct_id < 0 || struct_id >= MAX_STRUCTURES) return;
    st = &g_structs[struct_id];
    if (!st->exists) return;

    for (i = 0; i < st->count; ++i) {
        const StructElement *el = &st->elements[i];
        switch (el->type) {
            case ELEM_LABEL:
                break;
            case ELEM_SET_EDGE_COLOR:
                state.edge_color = el->data.color_index;
                break;
            case ELEM_SET_INTERIOR_COLOR:
                state.interior_color = el->data.color_index;
                break;
            case ELEM_SET_MOD_XFORM:
                if (el->data.xform.mode == ASSIGN) {
                    mat_copy(state.lmt, el->data.xform.m);
                } else if (el->data.xform.mode == PRECONCATENATE) {
                    mat_mul(state.lmt, state.lmt, el->data.xform.m);
                } else if (el->data.xform.mode == POSTCONCATENATE) {
                    mat_mul(state.lmt, el->data.xform.m, state.lmt);
                }
                mat_mul(state.cmt, state.gmt, state.lmt);
                break;
            case ELEM_POLYHEDRON:
                render_polyhedron(&el->data.poly, view, &state);
                break;
            case ELEM_EXECUTE_STRUCTURE: {
                TraversalState child = state;
                mat_copy(child.gmt, state.cmt);
                mat_identity(child.lmt);
                mat_copy(child.cmt, child.gmt);
                traverse_structure(el->data.struct_id, view, child, depth + 1);
                break;
            }
        }
    }
}

void sphigs_render_scene(void) {
    int i, total = g_sphigs_width * g_sphigs_height;
    unsigned int bg;

    if (!g_sphigs_pixels || !g_sphigs_zbuf) return;

    bg = pack_pixel(g_colors[0].r, g_colors[0].g, g_colors[0].b);
    for (i = 0; i < total; ++i) {
        g_sphigs_pixels[i] = bg;
        g_sphigs_zbuf[i] = -1e9f;
    }

    for (i = 0; i < g_num_posted; ++i) {
        int vi = g_posted[i].view_index;
        int sid = g_posted[i].struct_id;
        TraversalState root_state;

        if (vi < 0 || vi >= MAX_VIEWS || !g_views[vi].active) continue;
        mat_identity(root_state.gmt);
        mat_identity(root_state.lmt);
        mat_identity(root_state.cmt);
        root_state.interior_color = 1;
        root_state.edge_color = 1;

        traverse_structure(sid, &g_views[vi], root_state, 0);
    }

    g_sphigs_scene_dirty = FALSE;
    sphigs_platform_present();
}

/* -------------------------------------------------------------------------- */
/* Public SPHIGS Core API                                                     */
/* -------------------------------------------------------------------------- */
void SPH_begin(int width, int height, int color_planes, int shades_per_hue) {
    int i;
    (void)color_planes;
    (void)shades_per_hue;

    g_sphigs_width  = (width  > 0) ? width  : 750;
    g_sphigs_height = (height > 0) ? height : 500;

    memset(g_structs, 0, sizeof(g_structs));
    memset(g_views, 0, sizeof(g_views));
    g_num_posted = 0;
    g_open_struct = -1;
    g_elem_ptr = 0;

    init_default_colors();

    for (i = 0; i < MAX_VIEWS; ++i) {
        mat_identity(g_views[i].vo_matrix);
        mat_identity(g_views[i].vm_matrix);
        g_views[i].vp_xmin = 0.0; g_views[i].vp_xmax = 1.0;
        g_views[i].vp_ymin = 0.0; g_views[i].vp_ymax = 1.0;
        g_views[i].vp_zmin = 0.0; g_views[i].vp_zmax = 1.0;
        g_views[i].rendering_mode = LIT_FLAT;
    }

    sphigs_platform_begin(g_sphigs_width, g_sphigs_height);
}

void SPH_setDoubleBufferingFlag(int flag) {
    g_sphigs_double_buffer = flag ? TRUE : FALSE;
}

void SPH_setRenderingMode(int viewIndex, int mode) {
    if (viewIndex < 0 || viewIndex >= MAX_VIEWS) return;
    g_views[viewIndex].rendering_mode = mode;
    g_sphigs_scene_dirty = TRUE;
}

void SPH_setViewPointLightSource(int viewIndex, double u, double v, double n) {
    if (viewIndex < 0 || viewIndex >= MAX_VIEWS) return;
    g_views[viewIndex].light_vrc[0] = u;
    g_views[viewIndex].light_vrc[1] = v;
    g_views[viewIndex].light_vrc[2] = n;
    g_views[viewIndex].light_set = TRUE;
    g_sphigs_scene_dirty = TRUE;
}

/* -------------------------------------------------------------------------- */
/* Viewing Matrices (Foley & van Dam Section 6.5)                             */
/* -------------------------------------------------------------------------- */
void SPH_evaluateViewOrientationMatrix(
    point vrp, vector vpn, vector vup, matrix vo_matrix)
{
    double n[3], u[3], v[3];
    matrix r, t;

    n[0] = vpn[0]; n[1] = vpn[1]; n[2] = vpn[2];
    if (!vec3_normalize(n)) { n[0] = 0; n[1] = 0; n[2] = 1; }

    vec3_cross(vup, n, u);
    if (!vec3_normalize(u)) { u[0] = 1; u[1] = 0; u[2] = 0; }

    vec3_cross(n, u, v);
    vec3_normalize(v);

    mat_identity(r);
    r[0][0] = u[0]; r[0][1] = u[1]; r[0][2] = u[2];
    r[1][0] = v[0]; r[1][1] = v[1]; r[1][2] = v[2];
    r[2][0] = n[0]; r[2][1] = n[1]; r[2][2] = n[2];

    mat_identity(t);
    t[0][3] = -vrp[0];
    t[1][3] = -vrp[1];
    t[2][3] = -vrp[2];

    mat_mul(vo_matrix, r, t);
}

static double g_last_prp[3] = { 0.0, 0.0, 400.0 };
static int    g_last_prp_valid = FALSE;

void SPH_evaluateViewMappingMatrix(
    double umin, double umax, double vmin, double vmax,
    int proj_type, point prp,
    double front_plane, double back_plane,
    double vp_xmin, double vp_xmax,
    double vp_ymin, double vp_ymax,
    double vp_zmin, double vp_zmax,
    matrix vm_matrix)
{
    double cw_u = 0.5 * (umin + umax);
    double cw_v = 0.5 * (vmin + vmax);
    double du = umax - umin;
    double dv = vmax - vmin;
    double vpx = vp_xmax - vp_xmin;
    double vpy = vp_ymax - vp_ymin;
    double vpz = vp_zmax - vp_zmin;
    double vpx_mid = 0.5 * (vp_xmin + vp_xmax);
    double vpy_mid = 0.5 * (vp_ymin + vp_ymax);

    g_last_prp[0] = prp[0];
    g_last_prp[1] = prp[1];
    g_last_prp[2] = prp[2];
    g_last_prp_valid = TRUE;

    mat_identity(vm_matrix);

    if (proj_type == PERSPECTIVE) {
        double sh_x = (cw_u - prp[0]) / prp[2];
        double sh_y = (cw_v - prp[1]) / prp[2];
        double sx = (vpx * prp[2]) / du;
        double sy = (vpy * prp[2]) / dv;
        double dF = prp[2] - front_plane;
        double dB = prp[2] - back_plane;
        double C, A;
        matrix t_prp, shear, proj;

        if (dF < 1e-4) dF = 1e-4;
        if (dB <= dF) dB = dF + 1000.0;

        C = vpz * (dF * dB) / (dB - dF);
        A = vp_zmax - C / dF;

        mat_identity(t_prp);
        t_prp[0][3] = -prp[0];
        t_prp[1][3] = -prp[1];
        t_prp[2][3] = -prp[2];

        mat_identity(shear);
        shear[0][2] = sh_x;
        shear[1][2] = sh_y;

        memset(proj, 0, sizeof(proj));
        proj[0][0] = sx;
        proj[0][2] = -vpx_mid;
        proj[1][1] = sy;
        proj[1][2] = -vpy_mid;
        proj[2][2] = -A;
        proj[2][3] = C;
        proj[3][2] = -1.0;

        mat_mul(vm_matrix, shear, t_prp);
        mat_mul(vm_matrix, proj, vm_matrix);
    } else {
        double dop_x = cw_u - prp[0];
        double dop_y = cw_v - prp[1];
        double dop_z = 0.0  - prp[2];
        double sh_x = (fabs(dop_z) > 1e-9) ? (-dop_x / dop_z) : 0.0;
        double sh_y = (fabs(dop_z) > 1e-9) ? (-dop_y / dop_z) : 0.0;
        double dz = front_plane - back_plane;
        matrix shear, map;

        if (fabs(dz) < 1e-9) dz = 1.0;

        mat_identity(shear);
        shear[0][2] = sh_x;
        shear[1][2] = sh_y;

        mat_identity(map);
        map[0][0] = vpx / du;
        map[0][3] = vp_xmin - umin * (vpx / du);
        map[1][1] = vpy / dv;
        map[1][3] = vp_ymin - vmin * (vpy / dv);
        map[2][2] = vpz / dz;
        map[2][3] = vp_zmin - back_plane * (vpz / dz);

        mat_mul(vm_matrix, map, shear);
    }
}

void SPH_setViewRepresentation(
    int viewIndex, matrix vo_matrix, matrix vm_matrix,
    double vp_xmin, double vp_xmax,
    double vp_ymin, double vp_ymax,
    double vp_zmin, double vp_zmax)
{
    ViewEntry *v;
    if (viewIndex < 0 || viewIndex >= MAX_VIEWS) return;
    v = &g_views[viewIndex];
    v->active = TRUE;
    mat_copy(v->vo_matrix, vo_matrix);
    mat_copy(v->vm_matrix, vm_matrix);
    v->vp_xmin = vp_xmin; v->vp_xmax = vp_xmax;
    v->vp_ymin = vp_ymin; v->vp_ymax = vp_ymax;
    v->vp_zmin = vp_zmin; v->vp_zmax = vp_zmax;
    if (g_last_prp_valid) {
        v->prp_vrc[0] = g_last_prp[0];
        v->prp_vrc[1] = g_last_prp[1];
        v->prp_vrc[2] = g_last_prp[2];
        v->prp_set = TRUE;
    }
    g_sphigs_scene_dirty = TRUE;
}

/* -------------------------------------------------------------------------- */
/* Structure Store & Element Editing                                          */
/* -------------------------------------------------------------------------- */
static void free_element(StructElement *el) {
    if (el->type == ELEM_POLYHEDRON) {
        free(el->data.poly.vertices);
        free(el->data.poly.facet_starts);
        free(el->data.poly.facet_counts);
        free(el->data.poly.facet_indices);
    }
}

static void insert_element(const StructElement *el) {
    Structure *st;
    int pos;

    if (g_open_struct < 0 || g_open_struct >= MAX_STRUCTURES) return;
    st = &g_structs[g_open_struct];

    if (st->count >= st->capacity) {
        int new_cap = (st->capacity == 0) ? 16 : st->capacity * 2;
        StructElement *new_arr = (StructElement *)realloc(
            st->elements, (size_t)new_cap * sizeof(StructElement));
        if (!new_arr) return;
        st->elements = new_arr;
        st->capacity = new_cap;
    }

    pos = g_elem_ptr;
    if (pos < 0) pos = 0;
    if (pos > st->count) pos = st->count;

    if (pos < st->count) {
        memmove(&st->elements[pos + 1], &st->elements[pos],
                (size_t)(st->count - pos) * sizeof(StructElement));
    }
    st->elements[pos] = *el;
    st->count++;
    g_elem_ptr = pos + 1;
    g_sphigs_scene_dirty = TRUE;
}

void SPH_openStructure(int struct_id) {
    if (struct_id < 0 || struct_id >= MAX_STRUCTURES) return;
    if (!g_structs[struct_id].exists) {
        g_structs[struct_id].exists = TRUE;
        g_structs[struct_id].elements = NULL;
        g_structs[struct_id].count = 0;
        g_structs[struct_id].capacity = 0;
    }
    g_open_struct = struct_id;
    g_elem_ptr = g_structs[struct_id].count;
}

void SPH_closeStructure(void) {
    g_open_struct = -1;
    if (g_sphigs_scene_dirty && g_num_posted > 0) {
        sphigs_render_scene();
    }
}

void SPH_label(int label_id) {
    StructElement el;
    el.type = ELEM_LABEL;
    el.data.label_id = label_id;
    insert_element(&el);
}

void SPH_setEdgeColor(int color) {
    StructElement el;
    el.type = ELEM_SET_EDGE_COLOR;
    el.data.color_index = color;
    insert_element(&el);
}

void SPH_setInteriorColor(int color) {
    StructElement el;
    el.type = ELEM_SET_INTERIOR_COLOR;
    el.data.color_index = color;
    insert_element(&el);
}

void SPH_executeStructure(int struct_id) {
    StructElement el;
    el.type = ELEM_EXECUTE_STRUCTURE;
    el.data.struct_id = struct_id;
    insert_element(&el);
}

void SPH_polyhedron(int num_vertices, int num_facets,
                    point *vertices, vertex_index *facets)
{
    StructElement el;
    PolyhedronData pd;
    int f, idx = 0, total_indices = 0, cur = 0;

    if (num_vertices <= 0 || num_facets <= 0 || !vertices || !facets) return;

    for (f = 0; f < num_facets; ++f) {
        while (facets[idx] != -1) {
            total_indices++;
            idx++;
        }
        idx++;
    }

    pd.num_vertices = num_vertices;
    pd.num_facets   = num_facets;
    pd.vertices     = (point *)malloc((size_t)num_vertices * sizeof(point));
    pd.facet_starts = (int *)malloc((size_t)num_facets * sizeof(int));
    pd.facet_counts = (int *)malloc((size_t)num_facets * sizeof(int));
    pd.facet_indices = (int *)malloc((size_t)(total_indices > 0 ? total_indices : 1) * sizeof(int));

    memcpy(pd.vertices, vertices, (size_t)num_vertices * sizeof(point));

    idx = 0;
    for (f = 0; f < num_facets; ++f) {
        int cnt = 0;
        pd.facet_starts[f] = cur;
        while (facets[idx] != -1) {
            pd.facet_indices[cur++] = facets[idx++];
            cnt++;
        }
        pd.facet_counts[f] = cnt;
        idx++;
    }

    el.type = ELEM_POLYHEDRON;
    el.data.poly = pd;
    insert_element(&el);
}

void SPH_setElementPointer(int pos) {
    Structure *st;
    if (g_open_struct < 0 || g_open_struct >= MAX_STRUCTURES) return;
    st = &g_structs[g_open_struct];
    if (pos < 0) pos = 0;
    if (pos > st->count) pos = st->count;
    g_elem_ptr = pos;
}

void SPH_moveElementPointerToLabel(int label_id) {
    Structure *st;
    int i;
    if (g_open_struct < 0 || g_open_struct >= MAX_STRUCTURES) return;
    st = &g_structs[g_open_struct];
    for (i = g_elem_ptr; i < st->count; ++i) {
        if (st->elements[i].type == ELEM_LABEL &&
            st->elements[i].data.label_id == label_id) {
            g_elem_ptr = i + 1;
            return;
        }
    }
}

void SPH_offsetElementPointer(int offset) {
    SPH_setElementPointer(g_elem_ptr + offset);
}

void SPH_deleteElement(void) {
    Structure *st;
    int idx;
    if (g_open_struct < 0 || g_open_struct >= MAX_STRUCTURES) return;
    st = &g_structs[g_open_struct];
    if (g_elem_ptr < 1 || g_elem_ptr > st->count) return;

    idx = g_elem_ptr - 1;
    free_element(&st->elements[idx]);
    if (idx + 1 < st->count) {
        memmove(&st->elements[idx], &st->elements[idx + 1],
                (size_t)(st->count - idx - 1) * sizeof(StructElement));
    }
    st->count--;
    g_elem_ptr = idx;
    g_sphigs_scene_dirty = TRUE;
}

void SPH_setModXform(matrix m, int mode) {
    StructElement el;
    el.type = ELEM_SET_MOD_XFORM;
    mat_copy(el.data.xform.m, m);
    el.data.xform.mode = mode;
    insert_element(&el);
}

void SPH_postRoot(int struct_id, int viewIndex) {
    int i;
    for (i = 0; i < g_num_posted; ++i) {
        if (g_posted[i].struct_id == struct_id && g_posted[i].view_index == viewIndex)
            return;
    }
    if (g_num_posted < MAX_POSTED_ROOTS) {
        g_posted[g_num_posted].struct_id = struct_id;
        g_posted[g_num_posted].view_index = viewIndex;
        g_num_posted++;
        g_sphigs_scene_dirty = TRUE;
        sphigs_render_scene();
    }
}

void SPH_unpostRoot(int struct_id, int viewIndex) {
    int i;
    for (i = 0; i < g_num_posted; ++i) {
        if (g_posted[i].struct_id == struct_id && g_posted[i].view_index == viewIndex) {
            memmove(&g_posted[i], &g_posted[i + 1],
                    (size_t)(g_num_posted - i - 1) * sizeof(PostedRoot));
            g_num_posted--;
            g_sphigs_scene_dirty = TRUE;
            sphigs_render_scene();
            return;
        }
    }
}

/* -------------------------------------------------------------------------- */
/* Transformation Matrix Utilities (Right-handed CCW, degrees)                */
/* -------------------------------------------------------------------------- */
double (*SPH_rotateX(double degrees, matrix m))[4] {
    double rad = degrees * (M_PI / 180.0);
    double c = cos(rad), s = sin(rad);
    mat_identity(m);
    m[1][1] = c;  m[1][2] = -s;
    m[2][1] = s;  m[2][2] =  c;
    return m;
}

double (*SPH_rotateY(double degrees, matrix m))[4] {
    double rad = degrees * (M_PI / 180.0);
    double c = cos(rad), s = sin(rad);
    mat_identity(m);
    m[0][0] =  c; m[0][2] = s;
    m[2][0] = -s; m[2][2] = c;
    return m;
}

double (*SPH_rotateZ(double degrees, matrix m))[4] {
    double rad = degrees * (M_PI / 180.0);
    double c = cos(rad), s = sin(rad);
    mat_identity(m);
    m[0][0] = c; m[0][1] = -s;
    m[1][0] = s; m[1][1] =  c;
    return m;
}

double (*SPH_translate(double dx, double dy, double dz, matrix m))[4] {
    mat_identity(m);
    m[0][3] = dx;
    m[1][3] = dy;
    m[2][3] = dz;
    return m;
}

double (*SPH_scale(double sx, double sy, double sz, matrix m))[4] {
    mat_identity(m);
    m[0][0] = sx;
    m[1][1] = sy;
    m[2][2] = sz;
    return m;
}

void SPH_setKeyboardProcessingMode(int mode) {
    g_sphigs_kbd_mode = mode;
}

void SPH_setInputMode(int device, int mode) {
    if (device == KEYBOARD) {
        g_sphigs_kbd_input_mode = mode;
    }
}
