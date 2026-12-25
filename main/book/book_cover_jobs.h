/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>
#include "book_cover.h"
#define BOOK_COVER_JOB_SLOTS 9
/// 请求只存快照，不借用页面字符串。/ Requests own snapshots instead of borrowing page strings.
typedef struct {
    char path[288],title[256],author[128];
    bool list,fast,natural;
    // Reader idle preparation must never render placeholder glyphs with the reading face.
    bool artwork_only;
    bool metadata_only,with_chapters; ///< 当前页元数据/相邻页预热 / Visible metadata or neighbor warming
    bool disk_only; ///< 全书库预热：只写TF成品缓存，不进内存缓存 / Library warming: card cache only, never the RAM cache
#if !KIIKO_BOARD_METALIO47 || KIIKO_S31_SINGLE_READER
    bool internal_cover; ///< Share one native cover between visible shelf and Home jobs.
#endif
    unsigned width,height,stride,contrast,phase;
    int x,y;
} book_cover_job_t;
typedef struct {
    uint8_t *pixels;
    unsigned width,height;
    bool fast,white_edge;
    /// 由标题生成的默认封面 / A default cover generated from the title.
    bool generated;
    bool metadata;uint16_t chapters; ///< 来源校验后的章节数 / Source-validated chapter total
    char author[128]; ///< 来源校验后的电子书作者 / Source-validated ebook author
    off_t size;
    int64_t modified;
} book_cover_result_t;
/// 新页面代次取消旧结果；切页无需等待解码。/ A new page generation discards stale results without joining a decoder.
unsigned book_cover_jobs_begin(void);
bool book_cover_jobs_submit(unsigned generation,unsigned slot,const book_cover_job_t *request);
/// 0待处理，1完成并转交像素所有权，-1失败；无封面时仅在UI生成字形。
/// 0 pending,1 transfers pixels,-1 failed; missing artwork renders its glyphs only on the UI thread.
/// A readable book has no embedded artwork, so keep its title card.
enum { BOOK_COVER_JOB_NO_ARTWORK = -2 };
int book_cover_jobs_take(unsigned generation,unsigned slot,book_cover_result_t *result);
/// Collect finished work without rendering automatic covers on the caller.
int book_cover_jobs_take_ready(unsigned generation, unsigned slot, book_cover_result_t *result);
void book_cover_jobs_cancel(unsigned generation);
/// 仅卸载/睡眠前收齐文件句柄，导航不等待。/ Join handles only before unmount/sleep; navigation never waits.
bool book_cover_jobs_quiesce(unsigned timeout_ms);

/// 仅在没有待接收/运行作业时让后台预热借用队列。/ Background warming may borrow only an empty/quiescent queue.
/// 请求在空闲时迁移旧平铺封面目录；本次开机完成后再调用无效果。
/// Request migration of the old flat cover folder while idle; a no-op once done this boot.
void book_cover_jobs_sweep_legacy(void);
bool book_cover_jobs_idle(void);
