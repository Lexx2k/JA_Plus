#ifndef HOST_BULLETS_H
#define HOST_BULLETS_H

typedef struct HostBulletPixel { int x, y; unsigned char colour, soldier; } HostBulletPixel;
typedef struct HostBulletView { int scroll_x, scroll_y, left, top, width, height; } HostBulletView;

/* pixels and view are filled only when the return value is positive. */
int HostBulletPixels(unsigned int redraw, const HostBulletPixel **pixels, HostBulletView *view);
int HostBulletTracer(unsigned int redraw, int soldier, double *dx, double *dy);
extern int host_bul_counts[4];

#endif
