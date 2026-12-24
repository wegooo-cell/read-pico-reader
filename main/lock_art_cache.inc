/* SPDX-License-Identifier: Apache-2.0 */
#define FRAME_BYTES (684u*1216u/2u)
#ifndef LOCK_SCREEN_CACHE_PARENT
#define LOCK_SCREEN_CACHE_PARENT "/sdcard/.readpico"
#endif
#define LOCK_ART_PATH LOCK_SCREEN_CACHE_PARENT "/locks/pin-background.bin"
// 旧缓存可能保存了临时圆锁；新代号仅持久化成功显示的真实锁图。
// Old caches may contain temporary badges; this generation persists only successfully displayed lock artwork.
#define ART_MAGIC UINT32_C(0x50414434)
typedef struct {uint32_t magic,rotation,style,checksum;uint64_t wallpaper;} art_header_t;
static uint32_t checksum(const uint8_t *bytes){uint32_t h=2166136261u;for(unsigned i=0;i<FRAME_BYTES;++i)h=(h^bytes[i])*16777619u;return h;}
static uint64_t wallpaper_key(uint8_t style) {
    const char *path;
    char resolved[UI_LOCK_PATTERN_PATH_MAX];
    uint64_t key = UINT64_C(14695981039346656037);
    if (ui_lock_pattern_style(style)) {
        app_lock_art_source_t source = APP_LOCK_ART_IMAGE;
        const bool ready = ui_lock_pattern_source_path(style, &source, resolved, sizeof(resolved));
        path = ready ? resolved : "";
        key = (key ^ (unsigned)source) * UINT64_C(1099511628211);
        if (source == APP_LOCK_ART_BOOK) {
            enum { RECENT_COVER_CACHE_VERSION = 1 };
            // Invalidate frames from the fixed-cover firmware and track downloaded or generated cover changes.
            const uint64_t downloaded = ready && book_weread_cover_is_txt(path) ? book_weread_cover_stamp(path) : 0;
            const uint64_t cover[] = {RECENT_COVER_CACHE_VERSION, downloaded, book_auto_cover_font_key()};
            const unsigned char *bytes = (const unsigned char *)cover;
            for (unsigned i = 0; i < sizeof(cover); ++i) key = (key ^ bytes[i]) * UINT64_C(1099511628211);
        }
    } else if (style == APP_LOCK_PNG_COVER) {
        path = app_settings_bookmark_path();
    } else if (style == APP_LOCK_WALLPAPER) {
        path = app_settings_wallpaper_path();
    } else {
        return 0;
    }
    for(const unsigned char *p=(const unsigned char*)path;*p;++p)key=(key^*p)*UINT64_C(1099511628211);
    struct stat st;
    if(stat(path,&st)==0){
        uint64_t info[2]={(uint64_t)st.st_size,(uint64_t)st.st_mtime};
        const unsigned char *bytes=(const unsigned char*)info;
        for(unsigned i=0;i<sizeof(info);++i)key=(key^bytes[i])*UINT64_C(1099511628211);
    }
    return key;
}
bool lock_screen_restore(uint8_t *frame){
    if(!frame)return false;
    FILE *f=fopen(LOCK_ART_PATH,"rb");if(!f)return false;art_header_t h;
    // 跨样式/换壁纸后先拒绝旧图，再由锁屏入口绘制当前选择；不多分配一帧。
    // Reject old art before reading pixels after a style/wallpaper change; the lock entry draws the current choice without another frame.
    bool ok = fread(&h, 1, sizeof(h), f) == sizeof(h) && h.magic == ART_MAGIC &&
              h.rotation == (uint32_t)epd_get_rotation() && (h.style & ~0x107u) == 0;
    const uint8_t style = ok ? ui_lock_pattern_effective_style((h.style & 0x100) != 0) : APP_LOCK_TICKET;
    ok = ok && (h.style & 7u) == style && h.wallpaper == wallpaper_key(style) &&
        fread(frame,1,FRAME_BYTES,f)==FRAME_BYTES&&fgetc(f)==EOF&&h.checksum==checksum(frame);
    fclose(f);return ok;
}
bool lock_screen_save(const uint8_t *frame) {
    return lock_screen_save_context(frame, false, app_settings_lock_style());
}
bool lock_screen_save_context(const uint8_t *frame, bool reader, uint8_t style) {
    (void)mkdir(LOCK_SCREEN_CACHE_PARENT,0775);(void)mkdir(LOCK_SCREEN_CACHE_PARENT "/locks",0775);
    FILE *f=fopen(LOCK_ART_PATH ".tmp","wb");if(!f)return false;
    art_header_t h={.magic=ART_MAGIC,.rotation=(uint32_t)epd_get_rotation(),
        .style=style | (reader ? 0x100u : 0u),.checksum=checksum(frame),.wallpaper=wallpaper_key(style)};
    bool ok=fwrite(&h,1,sizeof(h),f)==sizeof(h)&&fwrite(frame,1,FRAME_BYTES,f)==FRAME_BYTES&&fflush(f)==0;
    if(fclose(f))ok=false;
    if(ok) {
        // FatFS不支持覆盖rename；旧图保留为备份，失败时回滚，不把失败保存标记为可恢复。
        // FatFS cannot replace through rename; keep old art in a backup and roll back failures without marking them cached.
        if(rename(LOCK_ART_PATH ".tmp",LOCK_ART_PATH)==0)return true;
        (void)remove(LOCK_ART_PATH ".bak");
        if(rename(LOCK_ART_PATH,LOCK_ART_PATH ".bak")==0) {
            if(rename(LOCK_ART_PATH ".tmp",LOCK_ART_PATH)==0){(void)remove(LOCK_ART_PATH ".bak");return true;}
            (void)rename(LOCK_ART_PATH ".bak",LOCK_ART_PATH);
        }
    }
    (void)remove(LOCK_ART_PATH ".tmp");return false;
}
