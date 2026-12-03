/*
RENDER_DEVICE_D3D8.C

The transitional backend's state (render_device_d3d8.h): one frame memory
ring and one layout table for every moved file.
*/

#include "cseries.h"
#include "rasterizer/render_device_d3d8.h"

struct rd_d3d8_state rd_d3d8;
