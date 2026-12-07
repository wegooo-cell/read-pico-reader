/*
 * 中文：Adam7只保留目标双线性采样的四角，不申请整张RGBA原图。
 * English: Retain only four bilinear samples per output pixel for Adam7,without a full RGBA source.
 */
static bool png_gray_adam7(png_structp png, uint8_t *row, unsigned height,
    book_crop_t crop, const scale_step_t *xmap, const scale_step_t *ymap,
    unsigned ow, unsigned oh, uint8_t *volatile corners[4], uint8_t *volatile opacity_corners[4],
    uint8_t *out, uint8_t *alpha, uint8_t *output_row,
    bool (*sink)(void *, unsigned, unsigned, const uint8_t *, const uint8_t *), void *context) {
    static const unsigned x0[7]={0,4,0,2,0,1,0}, y0[7]={0,0,4,0,2,0,1};
    static const unsigned dx[7]={8,8,4,4,2,2,1}, dy[7]={8,8,8,4,4,2,2};
    for (unsigned pass=0;pass<7;++pass) {
        unsigned next[2]={0,0};
        for (unsigned y=0;y<height;++y) {
            png_read_row(png,row,NULL);
            decode_yield(y);
            if (y<y0[pass] || (y-y0[pass])%dy[pass]) continue;
            for (unsigned vy=0;vy<2;++vy) {
                while (next[vy]<oh) {
                    unsigned at=ymap[next[vy]].at;
                    unsigned sy=crop.y+(vy ? scale_next(at,crop.height) : at);
                    if (sy>=y) break;
                    ++next[vy];
                }
                while (next[vy]<oh) {
                    unsigned at=ymap[next[vy]].at, oy=next[vy];
                    unsigned sy=crop.y+(vy ? scale_next(at,crop.height) : at);
                    if (sy!=y) break;
                    for (unsigned x=0;x<ow;++x) for (unsigned vx=0;vx<2;++vx) {
                        unsigned sx=crop.x+(vx ? scale_next(xmap[x].at,crop.width) : xmap[x].at);
                        if (sx<x0[pass] || (sx-x0[pass])%dx[pass]) continue;
                        const uint8_t *p=row+4u*sx;
                        size_t index=(size_t)oy*ow+x;unsigned corner=2u*vy+vx;
                        unsigned gray=luminance(p[0],p[1],p[2]);
                        corners[corner][index]=(uint8_t)((gray*p[3]+(opacity_corners[0] ? 0 : 255u*(255u-p[3]))+127u)/255u);
                        if (opacity_corners[0]) opacity_corners[corner][index]=p[3];
                    }
                    ++next[vy];
                }
            }
        }
    }
    for (unsigned y=0;y<oh;++y) {
        uint8_t *destination=sink ? output_row : out+(size_t)y*ow;
        uint8_t *opacity=sink ? output_row+ow : alpha ? alpha+(size_t)y*ow : NULL;
        for (unsigned x=0;x<ow;++x) {
            size_t at=(size_t)y*ow+x;
            destination[x]=bilinear4(corners[0][at],corners[1][at],corners[2][at],corners[3][at],xmap[x].frac,ymap[y].frac);
            if (opacity) {
                opacity[x]=bilinear4(opacity_corners[0][at],opacity_corners[1][at],opacity_corners[2][at],opacity_corners[3][at],xmap[x].frac,ymap[y].frac);
            }
        }
        if (sink && !sink(context,y,ow,destination,opacity)) return false;
    }
    return true;
}
