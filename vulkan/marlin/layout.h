// Android 7 msm8996 gralloc0 to Android 10 msm8996 gralloc1.
// Only the metadata changes. Both views borrow the same descriptor pair
// from the allocation. Only the original handle may go back to gralloc0.
typedef struct { int32_t version, fds, ints; } GoHeader;
typedef struct {
    GoHeader header;
    int32_t fd, meta, magic, flags;
    uint32_t size, offset;
    int32_t type;
    _Alignas(8) uint64_t base;
    uint32_t meta_offset;
    _Alignas(8) uint64_t gpu;
    int32_t format, width, height;
    _Alignas(8) uint64_t meta_base;
} GoLayout;
typedef struct {
    GoHeader header;
    int32_t fd, meta, magic, flags;
    int32_t width, height, requested_width, requested_height;
    int32_t format, type;
    uint32_t size, offset, meta_offset;
    _Alignas(8) uint64_t base, meta_base, gpu, id, producer, consumer;
    uint32_t layers;
} MarlinLayout;
_Static_assert(sizeof(GoLayout)==88 && offsetof(GoLayout, format)==64, "Go gralloc0 ABI");
_Static_assert(sizeof(MarlinLayout)==120 && offsetof(MarlinLayout, format)==44 &&
               offsetof(MarlinLayout, size)==52, "marlin gralloc1 ABI");

static int marlin_layout(MarlinLayout *out, const Desc *d, Handle h) {
    GoHeader header;
    memcpy(&header, h, sizeof(header));
    if (header.version != sizeof(header) || header.fds != 2 || header.ints != 17) {
        fprintf(stderr, "share.unsupported_layout version=%d fds=%d ints=%d\n",
                header.version, header.fds, header.ints);
        return -ENOTSUP;
    }
    GoLayout src;
    memcpy(&src, h, sizeof(src));
    int small = d->width == 64 && d->height == 64 && d->stride == 64;
    int large = d->width == 1001 && d->height == 733 && d->stride == 1280;
    int xr = d->width == 1024 && d->height == 1024 && d->stride == 1280 &&
        src.flags == 0x4100288;
    if (src.magic != 0x676d736d || src.fd < 0 || src.meta < 0 || src.offset || src.meta_offset ||
            src.format != 1 || d->format != 1 || d->usage != 0x300 || d->layers != 1 ||
            (!small && !large && !xr) || src.width != (int32_t)d->stride ||
            src.height != (small ? 64 : xr ? 1024 : 736) || src.size != d->stride * (uint32_t)src.height * 4 ||
            !(src.flags & 0x08) || (src.flags & 0x0b004400)) {
        fprintf(stderr, "share.unsupported_gralloc magic=%x flags=%x format=%d %dx%d size=%u\n",
                src.magic, src.flags, src.format, src.width, src.height, src.size);
        return -ENOTSUP;
    }
    *out = (MarlinLayout){
        .header={sizeof(GoHeader), 2, 25}, .fd=src.fd, .meta=src.meta,
        .magic=src.magic, .flags=src.flags, .width=src.width, .height=src.height,
        .requested_width=d->width, .requested_height=d->height, .format=src.format,
        .type=src.type, .size=src.size, .producer=0x200, .consumer=0x100, .layers=1};
    return 0;
}
