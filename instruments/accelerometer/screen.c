/* Early single-display KMS client. No window system, libdrm or heap. */
#include "screen.h"
#include "sys.h"
#include <drm/drm.h>
#include <drm/drm_fourcc.h>

enum {
    width = 720, height = 1280,
    connected = 1, /* UAPI enum drm_connector_status */
    max_objects = 32, /* possible_crtcs is a 32-bit mask */
    max_modes = 128,
    max_buffer_bytes = 8 * 1024 * 1024
};

struct buffer {
    struct surface surface;
    unsigned bytes;
    unsigned fb_id;
};

static int card = -1;
static unsigned connector_id, crtc_id, back;
static struct drm_mode_modeinfo mode;
static struct buffer buffers[2];

static void release_card(void)
{
    for (unsigned i = 0; i < 2; i++) {
        if (buffers[i].surface.pixels)
            os_unmap(buffers[i].surface.pixels, buffers[i].bytes);
        buffers[i] = (struct buffer){0};
    }
    /* Final close releases this client's framebuffers, GEM handles and master. */
    os_close(card);
    card = -1;
    back = 0;
}

/* possible_crtcs bits index the resource array, not kernel object IDs.
 * Keep an active route when present, otherwise use an idle controller. */
static unsigned controller(unsigned encoder_id, const unsigned *crtcs, unsigned count)
{
    struct drm_mode_get_encoder encoder = { .encoder_id = encoder_id };
    if (os_ioctl(card, DRM_IOCTL_MODE_GETENCODER, &encoder) < 0)
        return 0;
    for (unsigned i = 0; i < count; i++) {
        if (!(encoder.possible_crtcs & (1u << i)))
            continue;
        if (encoder.crtc_id == crtcs[i])
            return crtcs[i];
        struct drm_mode_crtc candidate = { .crtc_id = crtcs[i] };
        if (!encoder.crtc_id && os_ioctl(card, DRM_IOCTL_MODE_GETCRTC, &candidate) == 0
            && !candidate.mode_valid && !candidate.fb_id)
            return crtcs[i];
    }
    return 0;
}

static int select_connector(unsigned id, const unsigned *crtcs, unsigned count)
{
    struct drm_mode_modeinfo modes[max_modes];
    unsigned encoders[max_objects];
    struct drm_mode_get_connector query = { .connector_id = id };
    /* An initial count of zero probes the display (including EDID if used). */
    if (os_ioctl(card, DRM_IOCTL_MODE_GETCONNECTOR, &query) < 0
        || query.connection != connected || !query.count_modes
        || query.count_modes > max_modes || !query.count_encoders
        || query.count_encoders > max_objects)
        return 0;
    unsigned mode_count = query.count_modes, encoder_count = query.count_encoders;
    query.count_props = 0;
    query.modes_ptr = (unsigned long)modes;
    query.encoders_ptr = (unsigned long)encoders;
    if (os_ioctl(card, DRM_IOCTL_MODE_GETCONNECTOR, &query) < 0
        || query.connection != connected || query.count_modes != mode_count
        || query.count_encoders != encoder_count)
        return 0; /* hotplug race, caller may retry */

    for (unsigned m = 0; m < mode_count; m++) {
        if (modes[m].hdisplay != width || modes[m].vdisplay != height
            || (modes[m].flags & DRM_MODE_FLAG_INTERLACE))
            continue;
        for (unsigned e = 0; e < encoder_count; e++) {
            if (query.encoder_id && encoders[e] != query.encoder_id)
                continue;
            unsigned route = controller(encoders[e], crtcs, count);
            if (route) {
                connector_id = id;
                crtc_id = route;
                mode = modes[m];
                return 1;
            }
        }
        break;
    }
    return 0;
}

static int find_output(void)
{
    unsigned connectors[max_objects], crtcs[max_objects];
    struct drm_mode_card_res resources = {
        .connector_id_ptr = (unsigned long)connectors, .count_connectors = max_objects,
        .crtc_id_ptr = (unsigned long)crtcs, .count_crtcs = max_objects
    };
    struct drm_get_cap cap = { .capability = DRM_CAP_DUMB_BUFFER };
    if (os_ioctl(card, DRM_IOCTL_GET_CAP, &cap) < 0 || !cap.value
        || os_ioctl(card, DRM_IOCTL_SET_MASTER, 0) < 0
        || os_ioctl(card, DRM_IOCTL_MODE_GETRESOURCES, &resources) < 0
        || resources.count_connectors > max_objects || !resources.count_crtcs
        || resources.count_crtcs > max_objects)
        return 0;
    for (unsigned i = 0; i < resources.count_connectors; i++) {
        if (select_connector(connectors[i], crtcs, resources.count_crtcs))
            return 1;
    }
    return 0;
}

static int allocate_buffer(struct buffer *buffer)
{
    struct drm_mode_create_dumb request = { .width = width, .height = height, .bpp = 32 };
    if (os_ioctl(card, DRM_IOCTL_MODE_CREATE_DUMB, &request) < 0
        || !request.handle || request.pitch < width * 4 || (request.pitch & 3)
        || request.size > max_buffer_bytes || request.size < (__u64)request.pitch * height)
        return 0;
    struct drm_mode_fb_cmd2 fb = {
        .width = width, .height = height, .pixel_format = DRM_FORMAT_XRGB8888,
        .handles = { request.handle }, .pitches = { request.pitch }
    };
    struct drm_mode_map_dumb map = { .handle = request.handle };
    if (os_ioctl(card, DRM_IOCTL_MODE_ADDFB2, &fb) < 0 || !fb.fb_id
        || os_ioctl(card, DRM_IOCTL_MODE_MAP_DUMB, &map) < 0)
        return 0;
    buffer->fb_id = fb.fb_id;
    buffer->bytes = (unsigned)request.size;
    buffer->surface.stride = request.pitch / 4;
    buffer->surface.pixels = os_map(card, buffer->bytes, map.offset);
    return buffer->surface.pixels != 0;
}

int screen_open(void)
{
    if (card >= 0)
        return 1;
    char path[] = "/dev/dri/card0";
    for (char digit = '0'; digit <= '3'; digit++) {
        path[sizeof path - 2] = digit;
        card = (int)os_open(path, 2 | 02000000); /* O_RDWR | O_CLOEXEC */
        if (card < 0)
            continue;
        if (find_output() && allocate_buffer(&buffers[0]) && allocate_buffer(&buffers[1]))
            return 1;
        release_card();
    }
    return 0;
}

void screen_report(void)
{
    for (unsigned i = 0; i < 2; ++i) {
        mark("pitch_bytes", buffers[i].surface.stride * 4);
        mark("buffer_bytes", buffers[i].bytes);
    }
}

struct surface screen_back(void)
{
    return buffers[back].surface;
}

int screen_present(void)
{
    if (card < 0)
        return 0;
    struct drm_mode_crtc update = {
        .set_connectors_ptr = (unsigned long)&connector_id, .count_connectors = 1,
        .crtc_id = crtc_id, .fb_id = buffers[back].fb_id, .mode_valid = 1, .mode = mode
    };
    /* Blocking modeset. A successful ioctl is a kernel acknowledgement.
     * Physical visibility still requires observation outside the phone. */
    if (os_ioctl(card, DRM_IOCTL_MODE_SETCRTC, &update) < 0) {
        release_card();
        return 0;
    }
    back ^= 1u;
    return 1;
}
