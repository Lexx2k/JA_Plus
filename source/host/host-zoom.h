#ifndef HOST_ZOOM_H
#define HOST_ZOOM_H

#include <stdint.h>
#include <stddef.h>

/* Map zoom on the tactical screen (game part: patch-zoom.ps1 and the Hook* functions in host-zoom.c).
 *
 * HostZoomPaint returns the picture (width x height pixels, 0x00RRGGBB) while the map is zoomed
 * out, or while a bullet tracer is drawn over the plain frame; otherwise NULL (show the frame
 * scaled as usual). frame is the 320x200 frame, palette its 256 colours (0x00RRGGBB). It also
 * keeps the zoom level the player chose in ja-zoom.txt in JA_WRITE_ROOT. The picture stays valid
 * until the next call. The pointer of a zoomed-out view is converted by the game itself.
 */
const uint32_t *HostZoomPaint(int width, int height, const unsigned char *frame, const uint32_t *palette);

struct HostRect;
/* Set the native-pixel surplus available for the map. Safe before guest initialization. */
int HostZoomWideExtent(int extra_native_pixels, int client_width, int client_height);
/* -1 outside the field (including modal screens), 0 on sector overview, 1..3 on the field. */
int HostZoomInventoryActive(void);
int HostZoomTacticalMode(const unsigned char *frame);
/* The current map rectangle in the guest frame and its additional displayed width. */
int HostZoomWideMap(const unsigned char *frame, struct HostRect *area);
/* Logical view x to guest map-frame x, relative to the map area. */
int HostZoomMapFrameX(int logical_x);
int HostZoomMapFrameY(int logical_y);
void HostZoomTacticalLifecycle(int reason);

/* Original terrain canvas with 32-pixel margins and additional sprite spill storage. */
enum { HostZoomPictureStride = 960, HostZoomPictureRows = 848, HostZoomSpillRows = 64 };

enum { HostBloodTiles = 56 * 56, HostBloodSaveBytes = 5 + HostBloodTiles };
size_t HostBloodSave(unsigned char data[HostBloodSaveBytes]);
void HostBloodLoad(const unsigned char *data, size_t size);

#endif
