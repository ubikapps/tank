#ifndef SPHIGSLOCAL_H
#define SPHIGSLOCAL_H

/*
 * Native Windows (Win32) compatibility header for SPHIGS
 * (Simple PHIGS, Foley/van Dam/Feiner/Hughes).
 */

#ifndef TRUE
#define TRUE 1
#endif
#ifndef FALSE
#define FALSE 0
#endif

/* Projection types */
#define PARALLEL    0
#define PERSPECTIVE 1

/* Rendering modes */
#define WIREFRAME_RAW 0
#define WIREFRAME     1
#define FLAT          2
#define LIT_FLAT      3
#define LIT_CTABLE    4

/* Modeling transformation composition modes */
#define ASSIGN          0
#define PRECONCATENATE  1
#define POSTCONCATENATE 2

/* Input devices, modes, and keyboard processing modes */
#define NO_DEVICE 0
#define LOCATOR   1
#define KEYBOARD  2

#define INACTIVE 0
#define SAMPLE   1
#define EVENT    2

#define EDIT 0
#define RAW  1

#define INDEFINITE (-1)

/* Core SPHIGS geometry types */
typedef double point[3];
typedef double vector[3];
typedef double matrix[4][4];
typedef int    vertex_index;

#ifdef __cplusplus
extern "C" {
#endif

/* Lifecycle & rendering configuration */
void SPH_begin(int width, int height, int color_planes, int shades_per_hue);
void SPH_end(void);
void SPH_setDoubleBufferingFlag(int flag);
void SPH_setRenderingMode(int viewIndex, int mode);
void SPH_loadCommonColor(int index, const char *name);
void SPH_setViewPointLightSource(int viewIndex, double u, double v, double n);

/* Viewing pipeline */
void SPH_evaluateViewOrientationMatrix(
    point vrp, vector vpn, vector vup, matrix vo_matrix);

void SPH_evaluateViewMappingMatrix(
    double umin, double umax, double vmin, double vmax,
    int proj_type, point prp,
    double front_plane, double back_plane,
    double vp_xmin, double vp_xmax,
    double vp_ymin, double vp_ymax,
    double vp_zmin, double vp_zmax,
    matrix vm_matrix);

void SPH_setViewRepresentation(
    int viewIndex, matrix vo_matrix, matrix vm_matrix,
    double vp_xmin, double vp_xmax,
    double vp_ymin, double vp_ymax,
    double vp_zmin, double vp_zmax);

/* Structure creation, editing, and posting */
void SPH_openStructure(int struct_id);
void SPH_closeStructure(void);
void SPH_label(int label_id);
void SPH_setEdgeColor(int color);
void SPH_setInteriorColor(int color);
void SPH_polyhedron(int num_vertices, int num_facets,
                    point *vertices, vertex_index *facets);
void SPH_executeStructure(int struct_id);
void SPH_postRoot(int struct_id, int viewIndex);
void SPH_unpostRoot(int struct_id, int viewIndex);

void SPH_setElementPointer(int pos);
void SPH_moveElementPointerToLabel(int label_id);
void SPH_offsetElementPointer(int offset);
void SPH_deleteElement(void);
void SPH_setModXform(matrix m, int mode);

/* Transformation matrix utilities (angles in degrees) */
double (*SPH_rotateX(double degrees, matrix m))[4];
double (*SPH_rotateY(double degrees, matrix m))[4];
double (*SPH_rotateZ(double degrees, matrix m))[4];
double (*SPH_translate(double dx, double dy, double dz, matrix m))[4];
double (*SPH_scale(double sx, double sy, double sz, matrix m))[4];

/* Input handling */
void SPH_setKeyboardProcessingMode(int mode);
void SPH_setInputMode(int device, int mode);
int  SPH_waitEvent(int maximum_wait_time);
void SPH_getKeyboard(char *measure, int max_len);

#ifdef __cplusplus
}
#endif

#endif /* SPHIGSLOCAL_H */
