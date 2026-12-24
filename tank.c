/* This program draws a tank on screen which the user can animate with the
   keyboard. Press the ',' and '.' keys to rotate the entire tank on its x
   axis. Press the 'a' and 'd' keys to rotate the tank's gun turret. Press
   the 'w' key to raise the tank's gun and the 's' key to lower it.
   Unfortunately you can't move two of the structures simultaneously
   Press 'q' to quit the program. Make sure the caps lock is off.
   Have fun */

#include "sphigslocal.h"
#include <stdio.h>

#define GUN 1
#define TURRETBASE 2
#define TURRET 3
#define TOPBASE 4
#define WHEELBASE 5
#define TANK 6
#define ROTATE_TANK 7
#define ROTATE_TURRET 8
#define MOVE_GUN 9

/* The following three constants can be increased to make tank movement faster
   or decreased to make it slower. However, increasing the values too much will
   make tank movement jerky */

#define TANK_ROTATE_ANGLE 2.0      /* Amount tank rotates by each time key is pressed */
#define TURRET_ROTATE_ANGLE 2.0    /* Amount turret rotates by each time key is pressed */
#define GUN_MOVE_ANGLE 2.0         /* Amount gun is raised or lowered each time key is pressed */

#define MAX_ANGLE 25.0             /* Maximum angle gun can be to z axis*/
#define MIN_ANGLE -2.0             /* Minimum angle gun can be to z axis*/

/* vertices for octagonal prism gun */

static point gun_vertices[] = {
    {15., 32.5, 2.5},
    {120., 32.5, 2.5},
    {120., 35., 5.},
    {15., 35., 5.},
    {15., 40., 5.},
    {120., 40., 5.},
    {120., 42.5, 2.5},
    {15., 42.5, 2.5},
    {15., 42.5, 0.},
    {120., 42.5, 0.},
    {120., 40., -2.5},
    {15., 40., -2.5},
    {15., 35., -2.5},
    {120., 35., -2.5},
    {120., 32.5, 0.},
    {15., 32.5, 0.}
};

/* facets for octagonal prism gun */

static vertex_index gun_facets[] = {
    0,1,2,3, -1,
    3,2,5,4, -1,
    4,5,6,7, -1,
    7,6,9,8, -1,
    8,9,10,11, -1,
    11,10,13,12, -1,
    12,13,14,15, -1,
    15,14,1,0, -1,
    15,0,3,4,7,8,11,12, -1,
    1,14,13,10,9,6,5,2, -1,
};

/* vertices for turret */

static point turret_vertices[] = {
    {-50., 30., 30.},
    {20., 30., 30.},
    {10., 50., 30.},
    {-50., 50., 30.},
    {-50., 30., -30.},
    {20., 30., -30.},
    {10., 50., -30.},
    {-50., 50., -30.}
};

/* facets for turret */

static vertex_index turret_facets[] = {
    0,1,2,3, -1,
    5,4,7,6, -1,
    7,4,0,3, -1,
    1,5,6,2, -1,
    7,3,2,6, -1,
    4,0,1,5, -1,
};

/* The tanks base is centered on the y axes to make rotation easier */

/* vertices for topbase */

static point topbase_vertices[] = {
    { -70., 20., 35.},
    { 70., 20., 35.},
    { 50., 30., 35.},
    { -70., 30., 35.},
    { -70., 20., -35.},
    { 70., 20., -35.},
    { 50., 30., -35.},
    { -70., 30., -35.}
};

/* facets for topbase */

static vertex_index topbase_facets[] = {
    0,1,2,3, -1,
    5,4,7,6, -1,
    7,4,0,3, -1,
    1,5,6,2, -1,
    7,3,2,6, -1,
    4,0,1,5, -1,
};

/* vertices for wheelbase */

static point wheelbase_vertices[] = {
    { -50., 0., 35. },
    { 50., 0., 35. },
    { 70., 20., 35. },
    { -70., 20., 35. },
    { -50., 0., -35. },
    { 50., 0., -35. },
    { 70., 20., -35. },
    { -70., 20., -35. }
};

/* facets for wheelbase */

static vertex_index wheelbase_facets[] = {
    0,1,2,3, -1,
    5,4,7,6, -1,
    7,4,0,3, -1,
    1,5,6,2, -1,
    7,3,2,6, -1,
    4,0,1,5, -1,
};

setup_camera() /* Procedure to initialise the camera angle and position */
{
    point view_ref_point;                      /* view reference point */
    vector view_plane_normal;                  /* view plane normal */
    vector view_up_vector;                     /* view up vector */
    matrix vo_matrix;                          /* view orientation matrix */

    double umin, umax, vmin, vmax;             /* max/min VRC size */
    point proj_ref_point;                      /* projection reference point */
    double proj_viewport_minx, proj_viewport_maxx; /* max/min viewport size */
    double proj_viewport_miny, proj_viewport_maxy; /* max/min viewport size */
    matrix vm_matrix;                          /* view mapping matrix */

    view_ref_point[0] = -17.5;
    view_ref_point[1] = -10.0;
    view_ref_point[2] = -70.0;

    view_plane_normal[0] = 0.0;
    view_plane_normal[1] = 0.0;
    view_plane_normal[2] = 1.0;

    view_up_vector[0] = 0.0;
    view_up_vector[1] = 1.0;
    view_up_vector[2] = 0.0;

    SPH_evaluateViewOrientationMatrix( view_ref_point, view_plane_normal,
    view_up_vector, vo_matrix );

    proj_ref_point[0] = 100.0;
    proj_ref_point[1] = 200.0;
    proj_ref_point[2] = 400.0;

    umin = -220.0;
    umax = 220.0;
    vmin = -200.0;
    vmax = 200.0;

    proj_viewport_minx = 0.0;
    proj_viewport_maxx = 1.0;
    proj_viewport_miny = 0.0;
    proj_viewport_maxy = 1.0;

    SPH_evaluateViewMappingMatrix
        (umin, umax, vmin, vmax, PERSPECTIVE,
        proj_ref_point,
        200.0, -99999999.0,
        proj_viewport_minx, proj_viewport_maxx,
        proj_viewport_miny, proj_viewport_maxy,
        0.0, 1.0,
        vm_matrix);

    SPH_setViewRepresentation
        (0, vo_matrix, vm_matrix, 0.0,1.0, 0.0,1.0, 0.0,1.0);
}

build_structures() /* Procedure to build the structures that make up the tank */
{
    matrix temp_matrix;

    /* Start with the "top most" structure and work down */
    SPH_openStructure (GUN);
        SPH_label(MOVE_GUN);
        SPH_setEdgeColor(2);
        SPH_setInteriorColor(2);
        SPH_polyhedron (16,10, gun_vertices, gun_facets);
    SPH_closeStructure();

    SPH_openStructure (TURRETBASE);
        SPH_polyhedron (8,6, turret_vertices, turret_facets);
    SPH_closeStructure();

    SPH_openStructure (TURRET);
        SPH_label (ROTATE_TURRET);
        SPH_setEdgeColor(2);
        SPH_setInteriorColor(2);
        SPH_executeStructure (GUN);
        SPH_executeStructure (TURRETBASE);
    SPH_closeStructure();

    SPH_openStructure (TOPBASE);
        SPH_polyhedron (8,6, topbase_vertices, wheelbase_facets);
    SPH_closeStructure();

    SPH_openStructure (WHEELBASE);
        SPH_polyhedron (8,6, wheelbase_vertices, wheelbase_facets);
    SPH_closeStructure();

    SPH_openStructure (TANK);
        SPH_label (ROTATE_TANK);
        SPH_setEdgeColor(2);
        SPH_setInteriorColor(2);
        /* Start with the "top most" structure and work down */
        SPH_executeStructure (TURRET);
        SPH_executeStructure (TOPBASE);
        SPH_executeStructure (WHEELBASE);
    SPH_closeStructure();
}

rotate_tank(double angle) /* Procedure to rotate the whole tank */
{
    matrix temp_matrix;

    SPH_openStructure(TANK);
        SPH_setElementPointer(0);
        SPH_moveElementPointerToLabel(ROTATE_TANK);
        SPH_offsetElementPointer(1);
        SPH_deleteElement();
        SPH_setModXform(SPH_rotateY(angle, temp_matrix), ASSIGN);
    SPH_closeStructure();
}

rotate_turret(double angle) /* Procedure to rotate the gun turret */
{
    matrix temp_matrix;

    SPH_openStructure(TURRET);
        SPH_setElementPointer(0);
        SPH_moveElementPointerToLabel(ROTATE_TURRET);
        SPH_offsetElementPointer(1);
        SPH_deleteElement();
        SPH_setModXform(SPH_rotateY(angle, temp_matrix ), ASSIGN);
    SPH_closeStructure();
}

move_gun (double angle) /* Procedure to raise and lower the gun */
{
    matrix temp_matrix;

    SPH_openStructure (GUN);
        SPH_setElementPointer(0);
        SPH_moveElementPointerToLabel(MOVE_GUN);
        SPH_offsetElementPointer(1);
        SPH_deleteElement();
        SPH_setModXform(SPH_rotateZ(angle, temp_matrix), ASSIGN);
    SPH_closeStructure ();
}

controls() /* Procedure to set up the keyboard controls */
{
    int whichdev;
    double tank_angle = 0.0, turret_angle = 0.0, gun_angle = 0.0;
    char keymeasure[81];

    while (1) {
        whichdev = SPH_waitEvent(INDEFINITE);
        if (whichdev == KEYBOARD) {
            SPH_getKeyboard(keymeasure,80);
            if (keymeasure[0] == 'q') break;    /* Wait for the user to press 'q' to quit */
            if (keymeasure[0] == ',') {
                tank_angle += TANK_ROTATE_ANGLE;
                rotate_tank(tank_angle);        /* Rotate the whole tank left */
            }
            if (keymeasure[0] == '.') {
                tank_angle -= TANK_ROTATE_ANGLE;
                rotate_tank(tank_angle);        /* Rotate the whole tank right */
            }
            if (keymeasure[0] == 'a') {
                turret_angle += TURRET_ROTATE_ANGLE;
                rotate_turret(turret_angle);    /* Rotate the gun turret left */
            }
            if (keymeasure[0] == 'd') {
                turret_angle -= TURRET_ROTATE_ANGLE;
                rotate_turret(turret_angle);    /* Rotate the gun turret right */
            }
            if (keymeasure[0] == ('w') && gun_angle < MAX_ANGLE) {
                gun_angle += GUN_MOVE_ANGLE;
                move_gun(gun_angle);            /* Raise gun by 2 degrees */
            }
            if (keymeasure[0] == ('s') && gun_angle > MIN_ANGLE) {
                gun_angle -= GUN_MOVE_ANGLE;
                move_gun(gun_angle);            /* Lower the gun by 2 degrees */
            }
        }
    }
}

main(void)
{
    matrix temp_matrix;

    SPH_begin (750, 500, 0, 10);                /* Initialise SPHIGS with a canvas of 750 by 500 pixels */
    SPH_setDoubleBufferingFlag (TRUE);
    SPH_setRenderingMode (0, LIT_FLAT);
    setup_camera();                             /*Initialise camera position and angle */
    SPH_loadCommonColor (2, "forestgreen");
    SPH_setKeyboardProcessingMode (RAW);
    SPH_setInputMode(KEYBOARD, EVENT);
    SPH_setViewPointLightSource (0, 0.0, 100.0, 150.0);
    build_structures();                         /* Build the structures that make up the tank */
    SPH_postRoot(TANK, 0);
    controls();                                 /* Set up keyboard controls to animate the tank */
}
