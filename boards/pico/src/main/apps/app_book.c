/*
 * 用户2026-11-21：Books目录仅按文件名顺序且无书架排序入口；已上架书籍保留独立排序。
 * User2026-11-21: Books directories use filename order without shelf sorting; enrolled books keep their selected order.
 * 用户2026-11-21：重新扫描先持久化清空上架成员并重新选择导入；书籍文件与进度保留。
 * User2026-11-21: rescan persists an empty shelf before choosing imports; retain source books and progress.
 * 用户2026-11-11追加：补齐加载提示、贴顶小收藏、封面进度开关、调色板同页入口及进度/升降排序；保留已完成首页与阅读功能。
 * 阅读修订取代旧自动暂停约束：0–10秒±1秒，切换全屏/操作不关闭开关，安全菜单暂缓计时；离书/锁屏/书末保留安全停止。两板原按键页、状态栏避让、控件对齐及黑框提示一并修复。
 * User2026-11-11: complete the remaining shelf previews and retain existing Home/reader work. Auto turns use0–10s steps, keep enabled across fullscreen/manual input, defer in menus and stop at lifecycle/end boundaries. Restore native board-specific key pages, aligned controls, protected touch headers and black notice outlines.
 * 用户2026-11-11授权：阅读设置改三栏和四个排版入口；文字页移走排版/阅读线，AA移到原排版位置；阅读显示无四边等距。
 * 全屏触摸设置按固件板型过滤动作，无机型选择；左右横滑固定翻页，底部三个上滑动作均可改绑，中间默认工具栏。
 * 自动翻页使用原turn_page与波形，手动操作/菜单/离页/锁屏暂停，书末停止，运行状态不保存。仅S31授权保留数据刷写，不发布。
 * User2026-11-11 supersedes old settings/gesture pins: three tabs, four typography entries, isolated text/display/guide pages and board-filtered full-screen touch configuration.
 * Horizontal page swipes stay fixed; all three bottom upward swipes are configurable, with center defaulting to tools. Preserve image/footnote paths.
 * Real timed turns reuse turn_page and existing waveforms, pause for manual/modal/sleep/exit boundaries, stop at EOF and never resume after reboot. S31-only guarded local installation is authorized.
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 图书书架、阅读、目录与页内进度；文件解析和排版由book模块负责。
 * Book shelf, reader, TOC and progress; book modules own parsing and pagination.
 * 用户2026-11-03：阅读线支持跟随文字或整行，默认跟随文字；竖排对应整列。
 * User2026-11-03: reading guides follow text by default with an optional full-row/column span.
 *
 * 用户2026-11-10：非全屏题头右侧使用已选Lucide expand全屏入口，收藏左移到它左边；书名按安全宽度UTF-8省略，按钮保留模态与失败保护，复用原全屏逻辑。
 * User2026-11-10: add the approved expand action at the standard header right,place Favorite to its left,and ellipsize UTF-8 titles inside a safe width. Retain modal/failure guards and the existing fullscreen path.
 * 用户2026-11-10要求：阅读设置的双列顺序/尺寸/字号恢复在线rc105/rc110正式源码52a1ba54；非全屏顶栏和工具栏改为主页底栏同款浅灰，分钟/电量更新保持底色。
 * User revision: use the approved compact two-column reading sheet; tap cycles refresh/effect and key controls retain their secondary page.
 * 冻结：Phase4b统一手势入口并接管三键为上页/工具条/下页；工具条保留强刷。屏幕翻页在抬起提交，不画按下态。
 * 用户修订：图文混排原样采用 PR9 的 book_layout；调用侧只适配图片缓存与上下文生命周期。
 * 晃动默认关；横向左晃上一页、右晃下一页，触摸与回弹不触发；离页恢复加速度配置并休眠。render只绘图。
 * 预渲染与同步推屏重叠、按行可停；推屏返回前交还字体与章节资源。
 * 用户2026-10-29对齐已合PR54：普通/图文一次整屏真实差分，等灰保持，只为变白像素补四相；手动/周期清理仍原完整GC16。
 * User parity 2026-10-29: PR54 ordinary/image turns use one panel-wide true difference, equal-gray holds and four changed-white phases; retain complete native GC16 cleanup.
 * 用户修订：阅读手动与周期全刷恢复 rc90 的原表 GC16 目标页输出，不先擦白再补文字。
 * User revision: restore rc90's original-table GC16 target-page output for manual and periodic refresh, without a white pre-clear and text pass.
 * 用户2026-10-21修订：Pico进入阅读页单次完整GC16清理；普通文字翻页保留校准GL16前导擦除及等灰保持，沿用预读；进度按最新要求在空闲时独立局刷。
 * User revision 2026-10-21: Pico reader entry uses one complete GC16; ordinary text retains calibrated GL16 erasure and equal-gray holds, prefetch and the newly requested idle metadata updates.
 * 用户2026-11-02授权开机书架提速：进度有界批量读取、复用目录stat读取作者缓存，保留封面/排序/递归与现有缓存格式。
 * User2026-11-02 startup optimization: batch progress and reuse directory stat for metadata, retaining artwork/order/recursion and existing cache formats.

 * 用户2026-11-03修订：题头、工具栏与设置悬浮于固定正文；显隐不重排、不改变当前页或阅读进度，沉浸/排版设置变化才重新分页。
 * User2026-11-03: header/tools/settings overlay a fixed body; visibility preserves pagination, page and progress. Only immersive/typographic changes reflow.
 * 用户2026-11-02修订：合并PR68/69；非全屏中间单击进入全屏，全屏按所选分区翻页；插图双击缩放，单击保留延后动作，放大后单击不翻页。
 * User2026-11-02: merge PR68/69; standard centre taps enter fullscreen, fullscreen taps follow turn regions; images retain double-tap zoom and deferred singles, with no turns from zoomed singles.
 * 用户2026-11-01修订：新开书默认非全屏并显示工具栏，可用“默认全屏”改变新开书入口，顶部时间/签名/电量、底部章节/进度；中间单击仅进入全屏，底部上滑退出全屏并显示工具栏，全屏样式保留。
 * User2026-11-01: open standard unless Default fullscreen is enabled; status/footer and tools follow the mode. Centre taps enter fullscreen and bottom swipes exit it, retaining both styles.
 * 用户2026-11-01追加：非沉浸全屏顶栏改为时间、签名及电量，不再显示书名；完整预留状态栏并保留分钟更新。
 * User2026-11-01 follow-up: nonimmersive fullscreen restores time/signature/battery instead of the book title, with full status-row space and minute updates.
 * 用户2026-11-01追加：非全屏在状态栏下恢复返回/书名/收藏行，底部上滑退出全屏并显示此布局和工具栏。
 * User2026-11-01 follow-up: standard mode restores Back/title/Favorite below status; bottom swipes leave fullscreen and reveal this layout with tools.
 * 用户2026-10-30追加：正文与书名/章数/进度独立，停下后精确局刷信息栏；进度条位置不动，仅向下加粗。
 * User2026-10-30 follow-up: crop body turns independently, defer exact metadata updates until idle, and thicken the progress bar downward at its existing position.
 * 用户2026-10-31合并PR55：Pico普通/图文翻页全像素GL16并同轮提交信息栏，速读/水波纹仍保留独立元数据。
 * User2026-10-31 merges PR55: Pico ordinary/image turns use full-pixel GL16 with metadata; Fast BW/ripple retain deferred metadata.
 * 用户2026-11-01追加：普通/图文翻页保留正文GL16，但排除顶部状态/标题和底部章节进度；对齐其他模式，页脚800ms空闲后独立局刷。
 * User2026-11-01 follow-up: retain body GL16 for ordinary/image turns, excluding status/title/footer; align other modes with independent footer updates after800ms idle.
 * 三键单击及中键长按可自定义，提供翻页/工具栏及首页/全屏/工具栏两套推荐；中键长按默认返回主页，阅读页不画右下角菜单图标。
 * 用户授权基础管理：长按书架先看完整详情，清进度与删文件分别确认；失败保留待重试记录，不自动回收其他书进度。
 * 用户2026-11-01确认预览：管理页改为搜索、书架排序、列表/图标及四向分页；点击选择或长按才显示圆形勾选和四项底部操作，返回先退出选择。分页/排序/视图切换保留勾选，应用搜索清空选择。
 * User2026-11-01 approves the preview: management uses search, shelf order, list/grid and four-way paging; Select or hold reveals circular marks and four footer actions; Back first leaves selection. Paging/sort/view retain marks; applied search clears them.
 * 失败进度仅按变更路径失效；删除后的清理重试保留到本次开机结束，不随切页释放。
 * 卡失效时先保存进度并关闭阅读资源，再由主循环回退字体；禁止自动续读失效挂载。
 * 用户2026-11-09修订：深色书轨/亚克力/液态玻璃仍九本，列表为八行小封面、书名/作者及真实进度；收录与隐藏逻辑保持。
 * User2026-11-09: retain nine-book rail/acrylic/liquid shelves; list uses eight compact cover/title/author/progress rows, retaining membership rules.
 * 底栏保留首页/书架/文件/设置，设置直接进入设置页。
 * 用户修订：长按图书可用本机拼音输入编辑书名；阅读时长与翻页真实记录，供票根锁屏使用。
 * 用户最新修订：书名编辑可点选插入位置并用左右键微调，支持在文字中间插入和删除。
 * 用户授权新输入法：书名和搜索共用九宫格/全键盘、中英文及离线词语候选，不改正文排版。
 * 用户修订：首页、书架、文件、设置四栏导航；切换界面采用 GL16，章节首页单独排标题。
 * 用户修订：EPUB 章节首页以书内目录标题为准，正文题头仅在相同时折叠，避免引言误判。
 * 用户2026-10-23确认：阅读统计内增加本章页码跳转，减/加逐页预选、数字键盘确认，跳转后短暂提供返回原位置。
 * User approval 2026-10-23: chapter page jumping in reading statistics, stepwise drafts and numeric confirmation, with a short-lived return anchor.
 * 用户修订：阅读进度条无外伸刻度并使用圆角；继续阅读区显示最近书籍封面。
 * 用户修订：书架整页读取成品缓存后一次显示；首次生成有界分批处理。
 * User revision: read the page's finished caches before its first frame; cold generation is bounded.
 * 用户2026-11-23：大书库整页等齐太慢，冷封面改为逐本显示——每本完成即局刷所在格，未完成格保留书名卡；整页齐备后才存成品页缓存。
 * User 2026-11-23: waiting for a whole page is too slow on large libraries, so cold covers appear one by one; each finished cover refreshes its cell, pending cells keep title cards, and the composed page is cached only once complete.
 * 用户修订：字号和间距重排只保存最终进度，字号使用现有闲置灰阶整理。
 * 用户修订：阅读设置滑杆可拖动并在松手后重排；字体选择可纵向翻页；统计入口显示真实明细与近30天数据。
 * 用户修复：间距滑杆点按和拖动共用完整档位，字间距每次1px，段距按显示档位递进。
 * User fix: spacing taps and drags share the full ladders; tracking steps by 1px and paragraph spacing follows the displayed stops.
 * 用户修订：前后均为纯文字的普通翻页采用柔和 GL16 差分，仅白底灰边提前少量回浅，不改字形或灰度目标；插图、混排、周期全刷及水波纹保留原规则。
 * User revision: soften ordinary pure-text GL16 turns by advancing a few white-to-gray settling pulses; preserve glyph targets, images, mixed pages, cleanup and ripple.
 * 用户修订：目录由独立模块整页绘制与命中；目录标题清理换行并限制为单行，翻页不再沿用书架的局部刷新。
 * 用户修订：书架封面抽出与取消仅驱动变化像素，保持灰阶，不在点按时强制清屏。
 * 用户修订：列表封面上弹8px，松手先回位再开书；只重画两位置的并集，复用缓存，不触碰文字/边框/分隔线。快刷用跟随DU，其他模式保留灰阶差分。
 * User revision: list covers bounce up 8px and settle before opening; repaint only the position union using cached artwork, preserving text, frames and separators. Fast uses FOLLOW DU; other modes retain gray differentials.
 * 用户2026-11-10追加：主书架搜索结果统一八行列表，退出后恢复已存样式；有关键词时底部显示Lucide X，点击X清空筛选，搜索文字保留编辑及下划线。字号100%、紧凑排序、黑色大号进度等保持。
 * User2026-11-10: pin footer text/hits to100% UI scale,retain the approved unframed layout,and compact Sort to124px. Enlarge percentage/chapters to24/22px and use title-black progress ink while retaining title clearance.
 * 用户2026-11-10确认：列表每页八本、51×70封面、26px单行书名最多13字并用...省略，像素不越过右侧进度区、20px作者；右侧22px百分比和18px真实章节同排右对齐，下方短进度条；抽出仍8px。
 * User2026-11-10: eight51×70 covers,26px single-line titles up to13 characters with dots within the progress boundary and20px authors; right-align22px percentages/18px actual chapter counts above short bars, retaining8px lifting.
 * 用户修订：快刷亚克力采用规则一像素棋盘格，与已缓存封面合并输出，不注册灰区或等待框架先显示；未缓存封面继续有界延后解码。普通及水波纹保留灰阶，切页/锁屏取消旧目标。
 * 用户2026-11-09授权：各样式/主页模式按页成品缓存到TF及有界内存；冷封面限时准备并整组显示，文件间检查导航。
 * 用户2026-11-14：预热书架成品留在有界PSRAM，单本封面复用TF缓存，切页一次显示完整封面。
 * User2026-11-14: keep warmed shelf rasters in bounded PSRAM and reuse individual SD cover files; present complete artwork in the first frame.
 * 用户修订：阅读背景先列pictures图片、忽略隐藏文件，点开预览上下切换，返回目录；背景按整屏坐标固定，不随文字边距或全屏状态缩放。
 * User revision: fast acrylic uses a regular one-pixel checkerboard in the same output as cached covers, without gray registration or a furniture-first wait; uncached covers retain bounded lazy decoding. Ordinary/water retain grays; page/lock changes cancel stale targets.
 * 用户要求采用PR17的快速水波纹，并最新指定8条带、每拍11090us；每次显式设置，结束恢复先前节拍，避免影响主页动画。全刷、插图及失败恢复保留原优先级。
 * User requests PR17 fast ripple with the latest 8 bands at 11090us; explicitly select pacing per turn and restore it afterward so main animations remain independent. Retain cleanup, image and recovery priority.
 * 用户2026-11-20：普通/快速翻页只扫描正文；上下栏独立差分，水波纹页数也须真实刷新。
 * User2026-11-20: ordinary/fast turns scan the body only; diff metadata independently so ripple page counts update.
 * 用户2026-11-27：跨章后底栏文字与数字持续叠影，底栏变化区域改用正常GL16灰阶，保留独立局刷。
 * User2026-11-27: persistent chapter-transition footer ghosts require normal GL16 grays within the independently changed footer bounds.
 * 用户2026-11-20：界面仅普通/水波纹/快速，快速沿用GRAY8路径，旧速读黑白设置兼容迁移。
 * User2026-11-20: expose ordinary/ripple/fast; fast retains GRAY8 and migrates the retired FastBW setting.
 * 用户2026-10-22新增Pico可选速读黑白：仅连续纯文字、无背景用本板原厂DU；正文/页脚一次输出，原全刷设置优先。
 * User adds optional Pico Fast BW: native DU for consecutive text without wallpaper, fused body/footer and the existing cleanup preference taking priority.
 * 用户2026-10-20授权S31独立文字水波纹实验包：纯文字水波纹可选四级/22相/8带并合并尾带，合并页脚且最多十页GC48。
 * 用户最新指定本地普通文字也用与水波纹相同的四级22相，同步整页；速读黑白保留DU20。
 * Latest user request: local ordinary text shares ripple's four-level22 phases in one synchronous output; FastBW retainsDU20.
 * 两个短灰阶路径均最多十页GC48；未启用实验、缺相或本次开机扫描失败时回到完整GL48，图片/背景与手动全刷保持。
 * Both short-gray paths useGC48 within ten turns; builds without the experiment,missing phases or boot-local scan failures retain fullGL48, as do images/backgrounds and manual cleanup.
 * User authorizes a separate S31 text-ripple experiment on2026-10-20: four target levels/22 phases/eight bands with a paired tail and fused footer and GC48 within ten turns. Regular builds, main pages, images and manual cleanup retain their paths.
 * 用户随后要求借鉴原厂普通阅读的干净过渡：普通字缘仍保留16级，仅跳过本次所有像素都保持的前导相，不裁有效脉冲。
 * The user then requests clean vendor-like ordinary turns: retain16-level text targets, omitting only actual all-hold leading phases without trimming active pulses.
 * 用户增加管理/导入按压态：复用现有抬起确认流程，按下灰底加深并下沉2px，只推按钮区域。
 * User adds management/import feedback: retain release-confirmed actions, darken and depress controls 2px on press, presenting only their region.
 * 用户修订：快刷封面保留轻量减黑并按最新要求略增黑点密度，在PSRAM缓存最多九张1位缩略图（约40KiB）；进度未改变时不重复丢弃封面。缓存只画封面，收藏与界面文字实时绘制，开书或卡失效时释放。
 * Frozen: Phase4b uses the shared gesture entry and owns previous/tools/next keys; the toolbar keeps full refresh. Screen turns commit on release without pressed decoration.
 * User revision: adopt PR9's book_layout unchanged; callers only adapt bitmap caching and context lifetimes.
 * Authorized keyboard revision: titles and search share T9/QWERTY, bilingual offline phrase candidates; body layout stays intact.
 * 用户修订：输入不重画题头、封面或正文，只刷新输入变化区域，退出后释放查字缓存。
 * 用户修订：新开书默认全屏；双击中间切换，翻页关闭工具栏并回全屏；重排以已选目标页的文字位置为锚，不跳过未读文字。
 * User revision: new books open full screen; center double taps toggle it, turns dismiss tools and return to full screen; reflow anchors the selected destination before changing geometry so unread text is not skipped.
 * 用户修订：字重用横向减/加胶囊，每次微调1/16像素覆盖率；保持字形比例/字宽，不加载额外整份字库。
 * User revision: a horizontal minus/plus pill adjusts coverage by 1/16 pixel per tap, preserving advances/proportions without another font.
 * 用户确认：字体/字重与书内字体/排版分别并排，移除阅读背景入口；字号和阅读线继续可调。
 * User approval: pair face/weight and embedded-face/typography, removing the background entry while keeping size and reading rules adjustable.
 * 用户增加阅读抗锯齿开关，默认开；正文底部上滑固定呼出工具栏，不受翻页/按键设置影响。
 * User adds default-on reading AA; upward swipes from the body bottom always open tools independently of tap/key modes.
 * 用户修订：底部上滑固定呼出工具栏，不随按键及翻页模式变化；取消短按或长按必须保留工具栏的限制。
 * User revision: bottom-edge swipes always open tools independently of key/tap modes; short and hold actions no longer require a toolbar mapping.
 * User revision: input refreshes changed regions without repainting headers, covers or body; release lookup caches on exit.
 * Shake is off by default: left/right impulses turn back/forward, suppressing touch and rebound; exit restores the sensor and sleeps it. Render only paints.
 * Prefetch overlaps synchronous output and stops between rows; no font/chapter resources survive presentation.
 * Ordinary turns refresh only body and footer; manual and periodic ghost cleanup refresh the entire screen.
 * User revision: center body double taps always toggle full screen; single taps use halves or upper 1/3/lower 2/3 independently of key mappings.
 * Short key actions are configurable with two presets; middle holds are configurable and default to home. The reader has no bottom-right menu icon.
 * User-authorized management shows full details before separate clear/delete confirmations; retain failed saves for retry without pruning other books.
 * User revision: single-book actions use a shelf dialog; full management is for batches. Paging/sorting preserve selection; filtering/applied search and rescanning clear it.
 * Invalidate failed progress only for changed paths; retain deletion cleanup retries across page exits for this boot.
 * Lost media saves progress and closes reader resources before global font fallback; never auto-resume an invalid mount.
 * Latest user revision: the retained grid styles including liquid glass hold nine imported or read books; retired styles restore as acrylic, and removal hides until reread.
 * The fourth tab opens Settings directly.
 * User revision: book details lead to an on-device Pinyin title editor; measured reading time and turns feed the ticket lock face.
 * Latest user revision: the title editor can place and move an insertion caret for edits in the middle of text.
 * 用户统一修订：书名与搜索采用共用常亮光标；点文字或箭头定位，按系统字体测量。
 * User-wide revision: title/search share a steady caret, text/arrow positioning and system-font measurement.
 * User revision: home, shelf, files and settings have four-tab navigation; view changes use GL16 and chapter starts have a title lead.
 * User revision: EPUB chapter leads use navigation titles; body headings are folded only when matching, preventing front matter from being mislabeled.
 * User revision: the reader bar is rounded without protruding ticks; continue reading displays the latest cover.
 * User revision: the shelf retains its title layout, reads a complete cached page before painting, and reveals cold artwork only after the page is prepared.
 * User revision: size and spacing reflow saves final progress only; size uses the existing idle grayscale settle.
 * User revision: reader sliders drag and reflow on release; font selection pages vertically; statistics entries show real details and recent-30-day data.
 * User revision: pure-text turns use softened gray-edge differential GL16; images/mixed pages, periodic cleanup and water turns retain their policies.
 * User revision: a standalone module owns full-page TOC rendering and hit testing; normalized single-line titles cannot leak into another row.
 * User revision: cover lift and cancellation drive changed pixels in grayscale, without forced cleanup during a tap.
 * 用户修订：快刷仅常驻黑白缩略图；灰阶解码缓冲转好即释放，灰阶模式按需重建，收藏白边单独记录。
 * User revision: fast mode retains only packed monochrome thumbnails, frees gray decoding buffers immediately after conversion, rebuilds gray on demand, and stores favorite-edge contrast separately.
 * User revision: fast covers retain a light white lift with slightly denser blacks per the latest request and cache at most nine 1-bit thumbnails in PSRAM (about 40 KiB); unchanged progress no longer discards covers. Cache artwork only, draw favorites and UI text live, and release on book opening or media loss.
 * 用户最新修订：阅读书名与章节标题复用当前阅读字体，以原32/48px直接光栅化；首页另用其活动系统字体，不同时加载两份字库。
 * Latest user revision: book/chapter titles reuse the current reader face at the original 32/48px; Home uses its active system face, never retaining both fonts.
 * 用户确认：题头下拉选择 books 子目录，各类别/布局记住页码；去掉题头横线，主体在确认位置基础上下移8px。
 * User approval: choose books subfolders in the title menu, retain per-category/layout pages, remove the header rule and lower the approved body by 8px.
 * 用户2026-11-07新增可选强制四边等距：开启按当前可用正文区重排并锚定文字；关闭保留原浮层逻辑。
 * User2026-11-07 adds optional equal insets: reflow to the current reader area at the text anchor when enabled; retain original overlays when off.
 */
#ifdef ESP_PLATFORM
#include "ui_locale_format.h"
#endif
#include "ui_reader_layout.h"
#include "ui_root_style.h"
#include "ui_book_manage_layout.h"
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <stdatomic.h>
#include <unistd.h>

#include "app.h"
#include "app_content_open.h"
#include "boot_state.h"
#include "app_registry.h"
extern const app_desc_t app_device_settings;
#include "ble_page_turner.h"
#include "book_layout.h"
#include "book_cover.h"
#include "book_cover_auto.h"
#include "book_cover_jobs.h"
#include "../book/pico_reader_image_cache.h"
#include "metalio_cover_cache.h"
#include "ota_online.h"
#include "book_shelf_page_cache.h"
#include "../ui/ui_root_raw.h"
#include "book_lock_collage.h"
#include "book_epub.h"
#include "book_policy.h"
#include "book_file_path.h"
#include "book_progress.h"
#include "book_card_records.h"
#include "book_font_size.h"
#include "book_title.h"
#include "book_chapter_lead.h"
#include "book_weread_cover.h"
#include "book_added.h"
#include "book_ticket.h"
#include "sleep.h"
#include "book_excerpt.h"
#include "book_toc.h"
#include "book_search.h"
#include "app_font_context.h"
#include "book_source.h"
#include "book_store.h"
#include "book_library.h"
#include "book_import.h"
#include "book_shelf_categories.h"
#include "display.h"
#if KIIKO_BOARD_METALIO47 && !defined(KIIKO_HAS_READER_RECTS_CLEAN)
static inline enum EpdDrawError update_display_reader_rects_clean(
    EpdiyHighlevelState *hl, const EpdRect *rects, unsigned count) {
    enum EpdDrawError err = EPD_DRAW_SUCCESS;
    for (unsigned i = 0; i < count; ++i)
        err = update_display_pico_reader_gray(hl, rects[i], true);
    return err;
}
#endif

#include "display_main_waveform.h"
#include "display_reader_waveform.h"
#include "e0470_epaper_waveform.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "read_pico_init.h"
#if KIIKO_BOARD_METALIO47
#include "metalio_hw.h"
#else
#include "read_pico_buzzer.h"
#endif
#include "read_pico_sd.h"
#include "read_pico_transfer.h"
#include "read_pico_search.h"
#include "settings.h"
#include "book/book_reader_input.h"
#include "ttf_font.h"
#include "ui_kit.h"
#include "ui_s31_touch_feedback.h"
#include "ui_boot_progress.h"
#if KIIKO_S31_SINGLE_READER
#include "setup_state.h"
#endif
#include "ui_text_input.h"
#include "ui_keyboard.h"
#include "ui_image_dither.h"
#include "ui_reader_background.h"
#include "ui_gesture.h"
#include "ui/ui_night.h"
#include "continuous_du.h"
#include "ui_menu.h"
#include "ui_nav.h"
#include "ui_click_feedback.h"
#include "app_transfer_mode.h"

// 阅读工具栏图标盒边长；行内图标在 1096..1216 的工具条里以 1138 为中心。
// Reader toolbar icon box; the row centres on y=1138 inside the 1096..1216 bar.
#define READER_TOOL_ICON_PX 40
#define READER_TOOL_SHEET_TOP 1072
#define READER_SHEET_MODULE_GRAY UI_MAIN_MODULE_GRAY
// 二级面板返回键里的箭头边长；圆底半径 24，原来的箭头是 20 像素高。
// Chevron box inside a secondary panel's back control; the old arrow was 20 px tall.
#define READER_SHEET_BACK_PX 52

#define BOOK_ROWS 13
#define BOOK_GRID_ROWS 9
#define BOOK_BULK_ROWS 5
#define BOOK_PX_MIN BOOK_READER_PX_MIN
#define BOOK_PX_MAX BOOK_READER_PX_MAX
#define BOOK_PX_STEP 1
#define BOOK_TOOL_COUNT 5
#define BOOK_FONT_PAGE 9
#define BOOKMARK_MAX 24
#define BOOKMARK_ROWS 6

typedef enum { SHELF, READING, TOC, BOOK_SEARCH, MANAGE, BULK, IMPORT, SEARCH, EDIT, COVER_LOOKUP, SHELF_JUMP } book_view_t;
typedef enum {
    READER_PANEL_NONE,
    READER_PANEL_TOOLS,
    READER_PANEL_FONT_SETTINGS,
    READER_PANEL_LAYOUT_SETTINGS,
    READER_PANEL_LAYOUT_PRESETS,
    READER_PANEL_MARGINS,
    READER_PANEL_WEIGHT_SETTINGS,
    READER_PANEL_RULE_SETTINGS,
    READER_PANEL_FONT_PICKER,
    READER_PANEL_BACKGROUND,
    READER_PANEL_BACKGROUND_PREVIEW,
    READER_PANEL_STATS,
    READER_PANEL_CHAPTER_JUMP,
    READER_PANEL_BOOKMARKS,
    READER_PANEL_STATS_RECENT,
    READER_PANEL_REFRESH_SETTINGS,
    READER_PANEL_TURN_SETTINGS,
    READER_PANEL_KEY_SETTINGS,
    READER_PANEL_KEY_PICKER,
    READER_PANEL_FONT_RECOVERY,
    READER_PANEL_READING_DISPLAY,
    READER_PANEL_TOUCH_SETTINGS,
    READER_PANEL_TOUCH_MORE,
    READER_PANEL_READING_LIGHT,
} reader_panel_t;

static reader_auto_clock_t s_rc_auto;
static bool s_rc_auto_waiting;
static unsigned s_rc_tab;
static bool s_rc_font_root,s_rc_auto_turning,s_rc_full_was_visible;
static bool s_rc_double_pending,s_rc_side_active,s_rc_side_captured,s_rc_light_drag,s_rc_light_warm;
static int64_t s_rc_double_until;
static int s_rc_side_index,s_rc_side_action,s_rc_side_start,s_rc_side_value,s_rc_press_target;
static int s_rc_menu_slot=-1;
static unsigned s_rc_menu_group;
static EpdRect s_rc_anchor;
static int rc_root_top(void);
static void rc_draw_settings(uint8_t*fb);
static bool rc_draw_current(uint8_t*fb);
static bool rc_custom_modal(void);
static void rc_pause_auto(void);
static void rc_stop_auto(void);
static void rc_cancel_side(void);
static app_redraw_t rc_tick(app_ctx_t*ctx);
static app_redraw_t rc_open(app_ctx_t *ctx, reader_panel_t panel);
static app_redraw_t rc_panel_action(app_ctx_t*ctx,int x,int y,bool*handled);
static app_redraw_t rc_bottom_swipe(app_ctx_t*ctx,const ui_gesture_event_t*ev,bool*handled);
static app_redraw_t rc_gesture(app_ctx_t*ctx,const ui_gesture_event_t*ev,bool*handled);
static app_redraw_t rc_body_tap(app_ctx_t*ctx,int x,int y,bool image,bool*handled);

typedef struct {
    char name[256];
    char author[128];
    char path[BOOK_STORE_PATH_MAX];
    uint32_t size;
    int64_t modified;
    bool cover_identity_known;
    uint16_t chapter;
    bool chapters_checked;
    uint16_t chapters; ///< 已有索引的真实总数；0为未知 / Actual cached total, zero means unknown
    bool is_flash;
    bool has_progress;
    uint8_t pct;
    uint32_t recent;
    uint64_t added;
    bool selected, removed, search_match, favorite, shelved, is_dir;
} shelf_entry_t;

static const char* TAG = "book";
static book_view_t s_view;
static int s_presented_view = -1;
static int s_reader_overlay_top, s_presented_overlay_top;
static int s_presented_panel = -1;
#if KIIKO_BOARD_METALIO47
static int s_presented_rc_tab = -1;
static int s_last_slider_committed = -1;
static EpdRect s_rc_clean_rects[3];
static uint8_t s_rc_clean_count;
#endif
static uint32_t s_presented_reader_layout;
static bool s_presented_fullscreen, s_presented_clear;
static bool s_presented_category, s_presented_sort;
static bool s_txt_opening;
static bool s_reader_image_refresh_pending;
static bool s_reader_turn_pending;
#if KIIKO_BOARD_METALIO47
static bool s_reader_tps_prepared;
static void reader_tps_prepare_end(void) {
    if (s_reader_tps_prepared) {
        display_page_prepare_end(true);
        s_reader_tps_prepared = false;
    }
}
#endif
static bool s_reader_turn_background_ready;
// 只记录成功推屏的纯正文基准，避免跨章或退出插图时误用文字波形。
// Track only successfully presented text-only bodies, protecting chapter and image transitions.
#if defined(ESP_PLATFORM) && KIIKO_BOARD_METALIO47
#include "esp_attr.h"
#define S31_BOOK_EXT_BSS EXT_RAM_BSS_ATTR
#else
#define S31_BOOK_EXT_BSS
#endif
static bool s_reader_text_frame;
static S31_BOOK_EXT_BSS char s_requested_open[BOOK_STORE_PATH_MAX];
static bool s_shelf_open_queued;
static bool s_requested_open_home;
static bool s_requested_resume_mode;
static int64_t s_resume_media_deadline_ms;
static S31_BOOK_EXT_BSS char s_lock_reader_path[BOOK_STORE_PATH_MAX];
static bool s_lock_reader_fullscreen, s_lock_reader_reopen;
static bool s_reader_return_home;
static bool s_reader_return_after_present;
static bool s_requested_manage;
static shelf_entry_t* s_shelf;
typedef struct {
    int index;
    uint8_t *gray, *fast_bits;
    unsigned width, height;
    uint8_t fast_contrast, fast_phase;
    bool fast_white_edge, generated;
} shelf_cover_slot_t;
static S31_BOOK_EXT_BSS shelf_cover_slot_t s_covers[BOOK_ROWS];
static unsigned s_cover_pending_mask, s_cover_decode_mask, s_cover_warm_mask;
static unsigned s_cover_dirty_mask, s_cover_present_mask;
static int64_t s_cover_warm_after_ms;
static size_t s_shelf_capacity;
static int s_count, s_visible_count, s_filter;
static bool s_recent_sort;
static uint8_t s_shelf_order;
static bool s_sort_menu;
static bool s_bulk_selecting, s_bulk_grid = true;
static bool s_import_candidates, s_library_setup_pending;
static int s_rescan_leaf;
static bool s_editor_from_bulk;
static bool s_manage_books,s_rescan_prompt,s_import_all_pending,s_import_return_bulk,s_manage_files_return;
static int s_import_leaf;
static S31_BOOK_EXT_BSS char s_manage_dir[BOOK_STORE_PATH_MAX];
// 目录记录有界增长；同一开机周期按完整路径保存两种布局的页码。
// Bounded folder records retain pages by full path for the two layouts during this boot.
#define SHELF_CATEGORY_LIMIT 128
#define SHELF_CATEGORY_ROWS 7
typedef struct { char path[BOOK_STORE_PATH_MAX]; int pages[2], count; bool available; } shelf_category_t;
static shelf_category_t *s_categories;
static int s_category_count, s_category_capacity, s_category_selected, s_category_menu_page;
static bool s_category_menu;
static S31_BOOK_EXT_BSS char s_category_root[BOOK_STORE_PATH_MAX];
static void shelf_category_init(void);
static void shelf_category_remember(app_ctx_t *ctx);
static void shelf_category_restore(app_ctx_t *ctx);
static void shelf_categories_recount(void);
static void draw_category_menu(uint8_t *fb);
static const char *shelf_category_name(int index);
static bool shelf_category_matches(const char *path);
static int shelf_category_add(const char *path);
static app_redraw_t shelf_category_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev);
static S31_BOOK_EXT_BSS shelf_entry_t s_managed;
static S31_BOOK_EXT_BSS char s_managed_excerpt[BOOK_EXCERPT_CAP];
static bool s_delete_confirm, s_file_removed;
static char s_shelf_warning[128], s_manage_message[128];
static char s_query[65], s_search_draft[65], s_batch_message[128];
static ui_text_edit_t s_search_input;
static book_view_t s_search_parent;
static book_search_t s_book_search;
static char s_book_search_query[65];
static int s_book_search_page;
static int64_t s_book_search_paint_ms;
static bool s_search_preview;
static bool s_presented_search_preview;
static char s_search_preview_banner[128];
static struct {
    bool valid;
    size_t chapter;
    size_t offset;
} s_search_origin;
static char s_shelf_jump_digits[12];
static int s_shelf_jump_pages;
static bool s_shelf_jump_error;
// 批量操作需要二次确认的三类：删文件、清进度、从书架移除。前两类动数据，后一类只动书架。
// Three batch actions need confirmation: delete files, clear progress, remove from the shelf.
// The first two touch stored data; the last one only touches shelf membership.
typedef enum {
    BATCH_DELETE,
    BATCH_CLEAR,
    BATCH_UNSHELF,
} batch_kind_t;
static bool s_batch_confirm;
static batch_kind_t s_batch_kind;
typedef struct pending_progress {
    char path[BOOK_STORE_PATH_MAX];
    book_progress_t value;
    bool dirty, progress_saved, internally_saved, media_bound;
    uint32_t media;
    int64_t modified;
    book_progress_watch_t* watch;
    struct pending_progress* next;
} pending_progress_t;
static pending_progress_t *s_pending, *s_pending_latest;
typedef struct delete_retry {
    shelf_entry_t entry;
    struct delete_retry* next;
} delete_retry_t;
static delete_retry_t* s_delete_retries;
static S31_BOOK_EXT_BSS char s_latest_path[BOOK_STORE_PATH_MAX];
static char s_editor_title[121], s_editor_notice[96];
static ui_text_edit_t s_editor_input;
static uint8_t* s_editor_cover;
static bool s_save_failed;
static bool s_pending_invalidated;
static int64_t s_save_retry_ms;
static unsigned s_store_revision;
static uint32_t s_progress_revision=UINT32_MAX;
static bool s_manage_style_restore;
void app_book_return_from_shelf_style(void){s_manage_style_restore=true;}
static bool s_shelf_cache_valid, s_cache_sd_present, s_cache_sd_mounted;
static uint8_t s_cache_shelf_style;
static bool s_scan_pending, s_clear_confirm;
static bool s_shelf_prepare_pending, s_shelf_read_index;
static bool shelf_waiting_for_index(void) {
    if (s_view == SHELF && s_visible_count > 0) return false;
    return s_scan_pending;
}
static reader_panel_t s_reader_panel;
// 本章页码草稿不改变阅读位置；撤销保存文字锚点，重排后仍能回到原文。
// Draft chapter pages never move the reader; undo keeps a text anchor across reflow.
static size_t s_chapter_jump_page;
static char s_chapter_jump_digits[24];
static bool s_chapter_jump_replace, s_chapter_jump_error;
static struct {
    bool valid;
    size_t chapter, offset;
    int64_t until_ms;
} s_chapter_jump_undo;
// 微调长按只更新预览，松手后统一重排和保存；离开控件即取消。
// Held indent adjustments update the preview only; release reflows/saves once and leaving the control cancels.
static struct {
    bool active, cancelled, repeated;
    int control, value;
    int64_t next_ms, last_ms;
} s_indent_hold;
static bool s_indent_feedback_pending;
static void reader_indent_hold_cancel(void);
static bool s_reader_fullscreen;
static bool s_shelf_key_mode;
static int s_shelf_key_pressed,s_shelf_key_delta;
static int64_t s_shelf_key_until;
static int64_t s_reader_clock_minute = -1, s_reader_clock_painted_minute = -1;
static bool s_reader_clock_pending;
static S31_BOOK_EXT_BSS char s_message[128], s_path[BOOK_STORE_PATH_MAX], s_title[128];
// 当前章节脚注（切片指向 s_text）与已打开的注号；点注号弹卡片，不跳转。
// Current chapter footnotes (slices point into s_text) and the opened marker; a tap shows a card without jumping.
static html_note_t *s_notes;
static size_t s_note_count;
static int s_footnote_note = -1;
static int s_footnote_page;
static int s_footnote_pages;
// 打开卡片时点中的注号位置：卡片靠近它弹出，而不是永远居中。
// Marker rect of the opened note: the card pops near it instead of always centring.
static EpdRect s_footnote_marker;
static EpdRect s_footnote_prev_rect, s_footnote_next_rect;
static void footnote_reset(void) {
    s_footnote_note = -1;
    s_footnote_page = 0;
    s_footnote_pages = 0;
    s_footnote_prev_rect = (EpdRect){0};
    s_footnote_next_rect = (EpdRect){0};
}
static char s_book_title[128];
static char s_chapter_heading_title[128], s_chapter_heading_label[32];
static size_t s_chapter_lead_skip;
static unsigned s_chapter_lead_height;
// 横排题头该占的行高，与当前模式无关地记着：首块是插图时它是 0，
// 切回横排要用它，而不是拿竖排留下的 0 去算。
// The row height a horizontal heading should take, remembered independently of the current mode:
// it is zero when the chapter opens with an illustration, and switching back must use it rather
// than the zero a vertical heading left behind.
static unsigned s_chapter_lead_row_height;
// 竖排首页为题头预留的列宽；横排为 0。/ Columns reserved for a vertical heading; 0 horizontally.
static unsigned s_chapter_lead_width;
static char s_font_path[192];
static char* s_text;
bool app_book_reader_body_visible(void) {
    return s_view == READING && s_text && s_reader_panel == READER_PANEL_NONE && !s_clear_confirm;
}
bool app_book_reading_active(void) {
    return s_view == READING && s_text;
}
static blk_t* s_blocks;
// 书内字体的 run 表与块表同生共死：都来自同一次 html_text 解析，排版直接借用。
// The face run table lives and dies with the block table: both come from the same html_text
// parse, and the layout borrows them.
static html_run_t* s_runs;
static size_t s_run_count;
// 上一次排版用的书内字体开关：字体页改过之后，回阅读页要重排当前章才看得出来。
// The embedded-face setting the current layout was built with: after the font page changes
// it, the reader must re-typeset the chapter before the change is visible.
static bool s_book_fonts_applied;
// 字体开关改了之后要重排当前章，但那次重排不能在触摸回调里做：栈太深。
// The font switch needs the current chapter re-typeset, but not from the touch callback: the
// stack there is too deep.
static bool s_fonts_reload_pending, s_reader_rule_pending;
// 只计用户主动换字体后的实际回退，每次选择最多记一次；预览和后台重试不计数。
// Count actual fallbacks after explicit choices once each, excluding preview loads and background retries.
static unsigned s_font_fallbacks;
static bool s_font_choice_pending, s_font_recovery_pending, s_font_restart_pending;
static bool s_font_recovery_save_failed;
static void reader_font_choice_begin(const char *path) {
    if (ttf_font_path_is_builtin(path)) {
        s_font_fallbacks = 0;
        s_font_choice_pending = s_font_recovery_pending = false;
    } else s_font_choice_pending = true;
}
static void reader_font_choice_finish(void) {
    if (!s_font_choice_pending) return;
    s_font_choice_pending = false;
    if (ttf_font_is_builtin()) {
        if (s_font_fallbacks < 3) ++s_font_fallbacks;
        if (s_font_fallbacks == 3) s_font_recovery_pending = true;
    } else if (ttf_font_ready()) s_font_fallbacks = 0;
}
static void reader_font_recovery_reset(void) {
    s_font_fallbacks = 0;
    s_font_choice_pending = s_font_recovery_pending = s_font_restart_pending = false;
    s_font_recovery_save_failed = false;
}
static char** s_images;
static size_t s_image_count;
// PR #7 的当前页图片集合：只保留显示页的灰阶，不限制为八张。
// PR #7's current-page image set retains visible grayscale only, without an eight-image limit.
typedef struct {
    uint8_t *gray;
    int width, height;
    uint64_t pending_cache_key;
} reader_image_t;
#if KIIKO_S31_SINGLE_READER
enum { READER_IMAGE_PREFETCH_COUNT = 3, READER_IMAGE_PREFETCH_BYTES = 1536 * 1024,
       READER_IMAGE_PREFETCH_ITEM = 840 * 1024 };
#else
enum { READER_IMAGE_PREFETCH_COUNT = 3, READER_IMAGE_PREFETCH_BYTES = 320 * 1024,
       READER_IMAGE_PREFETCH_ITEM = 128 * 1024 };
#endif
static struct {
    size_t page, bytes;
    uint32_t generation, mount;
    int tried;
    reader_image_t slots[READER_IMAGE_PREFETCH_COUNT];
} s_image_prefetch = {.page = SIZE_MAX};
static int64_t s_image_source_modified;
static reader_image_t *s_page_images;
static int s_page_image_count;
static size_t s_page_images_for = SIZE_MAX;
static int64_t s_page_image_retry_at;
static int s_page_images_ready;
static uint32_t s_page_images_generation;
static size_t s_block_count;
static size_t s_text_len, s_chapter, s_page;
static size_t s_part_base, s_part_begin, s_part_end;
static bool s_part_more;
// 整页插图的双指缩放：1000 为原始大小；缩放与位置只属于当时那一页，换页自动还原。
// 图像中心用屏幕坐标保存，双指中点既是缩放锚点也是平移把手；单指拖动同样平移。
// Two-finger zoom for a whole-page illustration: 1000 is original size, and the scale plus
// position belong to the page they were made on. The image centre is kept in screen
// coordinates; the contact midpoint anchors the scale and doubles as the pan handle, and a
// one-finger drag pans as well.
#define READER_IMAGE_ZOOM_MAX 4000
#define READER_IMAGE_ZOOM_MIN 1000
static int s_image_zoom = READER_IMAGE_ZOOM_MIN;
static size_t s_image_zoom_page = SIZE_MAX;
// 正文插图缩放模式：双击正文里的一张图后，单独按整页方式缩放它。
// Inline image zoom mode: after double-tapping an illustration inside the text, that image is
// zoomed as if it were a whole-page sheet.
static bool s_zoom_active;
static int s_zoom_slot;
static int s_image_zoom_cx, s_image_zoom_cy;
static uint32_t s_image_zoom_start_distance;
static int s_image_zoom_start_scale = READER_IMAGE_ZOOM_MIN;
static int s_image_zoom_anchor_dx, s_image_zoom_anchor_dy;
static int64_t s_image_zoom_draw_ms;
static bool s_image_zoom_bw;
static struct { int scale, cx, cy; } s_image_zoom_presented;
static enum { ZOOM_PRESENT_NONE, ZOOM_PRESENT_MOTION, ZOOM_PRESENT_GRAY } s_zoom_present;
static EpdRect s_zoom_motion_area;
static bool s_image_pan_active;
static uint16_t s_image_pan_x, s_image_pan_y;
static size_t s_selected_toc = SIZE_MAX, s_selected_toc_offset;
static bool s_toc_jump_open, s_toc_jump_drag;
static int s_toc_jump_percent, s_toc_jump_origin_leaf;
static size_t s_jump_offset = SIZE_MAX, s_jump_page;
static uint32_t s_file_size;
static int s_px, s_line_spacing, s_turns, s_unsaved;
static uint32_t s_reader_edges;
static int64_t s_poll_ms, s_last_turn_ms;
// 每 8 页的进度保存（约 160–250 ms）不再卡在翻页路径上：翻页只做标记，翻页后连续
// BOOK_SAVE_IDLE_MS 无操作时再写。一直快翻时，标记后再翻 8 页仍没写成就回到翻页时同步写。
// 锁屏、离开阅读和跨章仍按原样立即保存。
// The every-eighth-turn progress save (about 160-250 ms) no longer blocks the turn: the turn
// only marks it due, and it runs after BOOK_SAVE_IDLE_MS without input. During continuous fast
// paging it falls back to a synchronous save once eight more turns pass. Lock, leaving the
// reader and chapter changes still save immediately.
#define BOOK_SAVE_IDLE_MS 1200
static bool s_save_due;
static uint8_t s_save_due_turns;
static int64_t s_size_save_after_ms;
static int64_t s_size_present_start_us;
static int64_t s_stats_activity_ms;
static uint32_t s_session_read_ms, s_session_turns;
static int s_font_page;
static int s_reader_slider = -1;
static bool s_font_slider_repaint_pending;
static bool s_reader_slider_endpoint;
static int s_reader_preview_px, s_reader_preview_line, s_reader_preview_para;
static struct {
    int side;
    uint32_t drawn;
    int64_t shown_ms;
    uint8_t *preview_bits;
    uint8_t *drag_base;
    EpdRect preview_source;
    uint32_t preview_generation;
    size_t preview_page;
    bool preview_tried;
    bool editing, replace, for_background, moved;
    char digits[4];
    const char *error;
} s_margin_drag;
static int s_reader_preview_tracking;
static uint32_t s_recent_days[30];
static bool s_recent_days_valid;
static char s_reader_notice[64];
static int64_t s_reader_notice_until;
static int s_bookmark_page;
static bool s_bookmark_edit, s_bookmark_delete_confirm, s_bookmark_delete_error;
static uint32_t s_bookmark_selected;
typedef struct { char path[288]; bool directory; } reader_background_item_t;
static reader_background_item_t *s_backgrounds;
static int s_background_count, s_background_selected, s_background_page;
enum { READER_BACKGROUND_ROWS = 7, READER_BACKGROUND_LIMIT = 129, READER_BACKGROUND_DEPTH = 2 };
static const char s_background_root[] = "/sdcard/pictures";
static S31_BOOK_EXT_BSS char s_background_directory[288];
static unsigned s_background_depth;
static EpdRect s_background_preview_frame;
static uint32_t s_background_preview_edges;
static uint8_t s_background_preview_status_mode;
static bool s_background_show_frame;
static bool s_background_ready, s_background_apply_pending;
static S31_BOOK_EXT_BSS char s_background_apply_path[288];
static bool s_reader_has_background;
static bool s_margin_du_visible;
static char s_background_notice[96];
static char s_background_preview_notice[96];
static bool s_background_prepare_pending;
static EpdRect s_area;
static enum EpdDrawMode s_mode = MODE_GL16;
static ui_keyboard_update_t s_input_update;
static bool s_reader_cleanup;
static bool s_reader_footer_pending;
static int64_t s_reader_footer_due_ms;
static bool s_water_turn_pending;
static e0470_turn_dir_t s_water_turn_dir;
static int s_pressed_control = -1;
static bool s_shelf_feedback_pending;
static bool s_cover_batch_present_pending;
static bool s_shelf_page_pending;
static book_reader_tap_t s_reader_tap;
static unsigned s_reader_key_pick;
static char s_reader_key_error[64];
static int64_t s_du_ms;
static unsigned s_du_count;
static EpdRect s_du_area;
static SemaphoreHandle_t s_draw_lock, s_prep_done;
static TaskHandle_t s_prep_task;
static atomic_bool s_prep_stop;
static book_layout_draw_cursor_t s_prep_cursor;
static uint32_t s_next_generation;
static uint8_t* s_next_fb;
static int s_next_page = -1, s_prep_page = -1;
// 纯文字页的正文层（不含题头、信息栏等覆盖层）多留两份：当前页与刚离开的那页。
// 往回翻或两页来回翻时直接拷贝；三块缓冲与 s_next_fb 轮换，不额外拷贝。
// Keep two more body-only layers of text pages (no chrome): the current page and the page just
// left. Backward and alternating turns copy them directly; the three buffers rotate with s_next_fb.
typedef struct { uint8_t *fb; int page; uint32_t generation; } reader_keep_t;
static reader_keep_t s_keep_cur = {NULL, -1, 0}, s_keep_prev = {NULL, -1, 0};
// 连续往回翻的次数，决定预绘上一页还是下一页。有保留页时回翻一次即预绘上一页，
// 因为再往后翻会命中刚离开的页；没有保留页时从第二次起，免得回看一页再往后翻落空。
// Consecutive backward turns pick the prefetch direction. With kept pages one backward turn
// suffices, as a forward turn then hits the page just left; without them wait for the second,
// so a single look back followed by a forward turn still hits the prefetched next page.
static uint8_t s_back_turns;
// 跨章预排切换到新章后，等真实推屏成功才允许写入新章进度。
// After adopting a staged chapter, defer persisting its position until the panel push succeeds.
static bool s_chapter_display_pending;

/* ---- 翻页分段计时 / Per-turn stage timing ---- */
// 本地测时构建（--pico-turn-timing）每次翻页打一行 TURN 汇总：准备拆成载章、存进度、
// 插图准备与正文绘制，推屏拆成主扫描与信息栏补白，另记字形与扫描帧数。交付构建不编入。
// Local timing builds (--pico-turn-timing) print one TURN line per page turn: preparation split
// into chapter load, progress save, image preparation and body drawing; output split into the
// main scan and metadata whitening, plus glyph and scan-frame counts. Delivery builds omit it.
#ifdef KIIKO_TURN_TIMING
typedef struct {
    bool active;
    int dir;
    int hit;                    ///< 0 现画 / 1 预绘命中 / 2 接着画完预绘 / 3 保留页 / drawn, prefetched, resumed, kept
    int64_t t0, load, save, prep, draw, turn_end, present_in, present_start, push_main;
    ttf_bench_stats_t glyph;
} turn_timing_t;
static turn_timing_t s_tt;
static void tt_begin(int dir) {
    memset(&s_tt, 0, sizeof(s_tt));
    s_tt.active = true;
    s_tt.dir = dir;
    s_tt.t0 = esp_timer_get_time();
    ttf_bench_begin();
}
#define TT_SPAN(field, ...) do { const int64_t tt_span_start = esp_timer_get_time(); __VA_ARGS__; \
    if (s_tt.active) s_tt.field += esp_timer_get_time() - tt_span_start; } while (0)
#define TT_STAMP(field) do { if (s_tt.active && !s_tt.field) s_tt.field = esp_timer_get_time(); } while (0)
#else
#define TT_SPAN(field, ...) do { __VA_ARGS__; } while (0)
#define TT_STAMP(field) do {} while (0)
#endif

#define s_toolbar (s_reader_panel != READER_PANEL_NONE)

static void render(app_ctx_t* ctx, uint8_t* fb);
static void draw_reader_panel(uint8_t* fb);
static void reader_footer_progress(char *text,size_t cap,size_t page);
static EpdRect reader_slider_rect(int slider);
static void scan_shelf(app_ctx_t* ctx);
static void refresh_cached_progress(app_ctx_t *ctx);
static void copy_text(char* dst, size_t cap, const char* src);
static void fit_text(char* text, int px, int width);
static void free_book(void);
static app_redraw_t library_open_candidates(app_ctx_t *ctx);
static app_redraw_t library_cancel_candidates(app_ctx_t *ctx);
static app_redraw_t library_import_all(app_ctx_t *ctx);
static app_redraw_t library_import_selected(app_ctx_t *ctx);
static void library_scan_again(app_ctx_t *ctx);
static void library_draw_setup(uint8_t *fb);
static app_redraw_t library_setup_action(app_ctx_t *ctx,int x,int y);
static bool save_progress(void);
static void set_reader_view(book_view_t view);
static void before_lock(app_ctx_t *ctx);
static void invalidate_prep(void);
static void next_chapter_clear(void);
static void prepare_inline_image(void);
static void release_page_images(void);
static void reader_image_prefetch_clear(void);
static void reader_image_cache_idle(app_ctx_t *ctx);
static void sort_shelf(app_ctx_t* ctx);
static void prepare_covers(app_ctx_t* ctx);
static void library_restore_import_selection(void);
static app_redraw_t toggle_reader_fullscreen(app_ctx_t* ctx);
#if KIIKO_S31_SINGLE_READER
static app_redraw_t rc_open(app_ctx_t *ctx, reader_panel_t panel);
#endif
static app_redraw_t reader_return(app_ctx_t *ctx);
bool app_book_request_open(const char* path) {
    if (!path || !path[0] || strnlen(path, sizeof(s_requested_open)) >= sizeof(s_requested_open)) return false;
    if (!book_file_path_supported(path)) return false;
    copy_text(s_requested_open, sizeof(s_requested_open), path);
    s_shelf_open_queued = false;
    s_requested_open_home = false;
    s_requested_resume_mode = false;
    s_resume_media_deadline_ms = 0;
    return true;
}
bool app_book_request_open_from_home(const char* path) {
    if (!app_book_request_open(path)) return false;
    s_requested_open_home = true;
    return true;
}
bool app_book_request_resume(const char *path, bool fullscreen) {
    (void)fullscreen;
    if (!app_book_request_open_from_home(path)) return false;
    s_requested_resume_mode = true;
    return true;
}
bool app_book_resume_context(char *path, size_t capacity, bool *fullscreen) {
    if (!s_text || !s_path[0] || s_view == SHELF || s_view == MANAGE || s_view == BULK ||
        !path || !fullscreen || strlen(s_path) >= capacity) return false;
    copy_text(path, capacity, s_path);
    *fullscreen = s_reader_fullscreen;
    return true;
}
void app_book_request_manage(void) { s_requested_manage = true; }
static void draw_control(uint8_t* fb, EpdRect rect, const char* label, int id) {
    if(s_view==BULK){
        bool active=id==112&&s_query[0];
        if(active)ui_fill_round_rect(fb,rect,UI_BTN_RADIUS,UI_GRAY_BLACK);
        else if(s_pressed_control==id)ui_draw_pressed_round_rect(fb,rect,UI_BTN_RADIUS);
        else ui_draw_choice_round_rect(fb,rect,UI_BTN_RADIUS,false);
        ui_text_box(fb,(EpdRect){rect.x+10,rect.y+4,rect.width-20,rect.height-8},26,label,EPD_DRAW_ALIGN_CENTER,active);
        return;
    }
    if (id == 112 && s_query[0]) {
        ui_fill_round_rect(fb, rect, UI_BTN_RADIUS, UI_GRAY_BLACK);
        ui_text_vc(fb, rect.x + rect.width / 2, rect.y + rect.height / 2,
                   UI_PX_BTN, label, EPD_DRAW_ALIGN_CENTER, true);
        return;
    }
    if (s_pressed_control == id) ui_draw_pressed_round_rect(fb, rect, UI_BTN_RADIUS);
    ui_draw_button(fb, rect, label, false);
}
static void lock_draw(void) { if (s_draw_lock) xSemaphoreTake(s_draw_lock, portMAX_DELAY); }
static void unlock_draw(void) { if (s_draw_lock) xSemaphoreGive(s_draw_lock); }
static size_t fb_bytes(void) { return (size_t)epd_width() * epd_height() / 2; }
static bool reader_tools_visible(void) {
    return s_reader_panel == READER_PANEL_TOOLS;
}
static bool reader_immersive(void) {
    return !app_settings_reader_show_status();
}
static EpdRect reader_area(void) {
    const int top = reader_immersive() ? UI_READER_FULLSCREEN_TOP : UI_PICO_READER_STATUS_BOTTOM;
    return (EpdRect){0, top, UI_LOCK_WIDTH, UI_READER_FULLSCREEN_BOTTOM - top};
}
static uint32_t reader_edges_set(uint32_t edges, int side, unsigned value) {
    const unsigned shift = side * 8u;
    return (edges & ~(UINT32_C(255) << shift)) | ((uint32_t)value << shift);
}

static EpdRect reader_body_for_edges(bool immersive, uint32_t edges) {
    return ui_pico_reader_body(immersive, edges);
}

static EpdRect body_rect_for_tracking(int tracking_index) {
    (void)tracking_index;
    return reader_body_for_edges(reader_immersive(), s_reader_edges);
}
static EpdRect body_rect(void) {
    return reader_body_for_edges(reader_immersive(), s_reader_edges);
}

// Page-start images and notes stay at the content top rather than the display refresh crop.
static int reader_image_top(void) {
    return s_reader_has_background ? body_rect().y :
        reader_area().y + reader_edge(s_reader_edges, READER_EDGE_TOP);
}
static EpdRect reader_fullscreen_progress_area(void) { return ui_reader_fullscreen_footer(); }
static EpdRect progress_rect(void) {
#if KIIKO_S31_SINGLE_READER
    return ui_reader_fullscreen_footer();
#else
    return ui_reader_footer_for(true, reader_immersive());
#endif
}
// 搜索只覆盖当前显示样式，不写用户已保存的书架样式。
// Search overrides the current presentation without changing the saved shelf preference.
static int shelf_style_for_query(const char *query) { return query[0] ? 5 : app_settings_shelf_style(); }
static int shelf_display_style(void) { return shelf_style_for_query(s_query); }
static int shelf_rows_for_query(const char *query) {
    return shelf_style_for_query(query) == 5 ? 8 : BOOK_GRID_ROWS;
}
static int shelf_rows(void) {
    if (s_view == BULK) return ui_book_manage_rows(s_bulk_grid);
    return s_view == SHELF ? shelf_rows_for_query(s_query) : BOOK_GRID_ROWS;
}
#define SHELF_BOOK_LIFT_PX 16
#define SHELF_LIST_BOUNCE_PX 8
#define SHELF_FAST_COVER_WIDTH 164
#define SHELF_FAST_COVER_HEIGHT 214
#define SHELF_FAST_COVER_STRIDE ((SHELF_FAST_COVER_WIDTH + 7) / 8)
#define SHELF_FAST_COVER_BYTES (SHELF_FAST_COVER_STRIDE * SHELF_FAST_COVER_HEIGHT)
#define SHELF_FAST_CACHE_RESERVE (512u * 1024u)
#define SHELF_GUARD_CACHE_BYTES (644u * 90u / 2u)
typedef struct { EpdRect rect; int rotation, contrast; uint8_t style; bool binary, valid; } shelf_guard_key_t;
static uint8_t *s_guard_cache;
static shelf_guard_key_t s_guard_keys[3];
static bool s_guard_cache_attempted;
static void release_guard_cache(void) {
    free(s_guard_cache); s_guard_cache=NULL; s_guard_cache_attempted=false;
    memset(s_guard_keys,0,sizeof(s_guard_keys));
}
// 缓存精确的输入和成品；逐行比对底图，任何封面、位置或模式变化均重绘。
// Cache exact inputs and finished pixels; compare every input row so art, position and mode changes redraw.
static void draw_shelf_guard(uint8_t *fb,EpdRect rect,int slot) {
    const uint8_t style=shelf_display_style();
    const bool binary=s_view==SHELF&&app_settings_main_fast_refresh();
    EpdRect p=ui_rotate_rect_to_fb(rect);
    const bool fits=slot>=0&&slot<3&&!(p.x&1)&&!(p.width&1)&&p.x>=0&&p.y>=0&&
        p.x+p.width<=epd_width()&&p.y+p.height<=epd_height()&&
        (size_t)p.width*p.height/2<=SHELF_GUARD_CACHE_BYTES;
    if(fits&&!s_guard_cache&&!s_guard_cache_attempted) {
        s_guard_cache_attempted=true;
        size_t bytes=6u*SHELF_GUARD_CACHE_BYTES;
        if(heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)>=bytes+2u*1024u*1024u)
            s_guard_cache=heap_caps_malloc(bytes,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    }
    if(!fits||!s_guard_cache){if(style==6)ui_draw_liquid_shelf_rail(fb,rect);else ui_draw_acrylic_guard(fb,rect);if(binary)ui_acrylic_bw_rect(fb,rect);return;}
    shelf_guard_key_t *key=&s_guard_keys[slot];
    size_t stride=(size_t)epd_width()/2,span=(size_t)p.width/2;
    uint8_t *input=s_guard_cache+2u*slot*SHELF_GUARD_CACHE_BYTES,*output=input+SHELF_GUARD_CACHE_BYTES;
    bool same=key->valid&&key->rotation==epd_get_rotation()&&key->contrast==app_settings_system_contrast()&&
        key->style==style&&key->binary==binary&&!memcmp(&key->rect,&rect,sizeof(rect));
    for(int y=0;same&&y<p.height;++y)
        same=!memcmp(fb+(size_t)(p.y+y)*stride+p.x/2,input+(size_t)y*span,span);
    if(!same) {
        key->valid=false;
        for(int y=0;y<p.height;++y)memcpy(input+(size_t)y*span,fb+(size_t)(p.y+y)*stride+p.x/2,span);
        if(style==6)ui_draw_liquid_shelf_rail(fb,rect);else ui_draw_acrylic_guard(fb,rect);
        if(binary)ui_acrylic_bw_rect(fb,rect);
        for(int y=0;y<p.height;++y)memcpy(output+(size_t)y*span,fb+(size_t)(p.y+y)*stride+p.x/2,span);
        *key=(shelf_guard_key_t){.rect=rect,.rotation=epd_get_rotation(),.contrast=app_settings_system_contrast(),.style=style,.binary=binary,.valid=true};
    } else for(int y=0;y<p.height;++y)memcpy(fb+(size_t)(p.y+y)*stride+p.x/2,output+(size_t)y*span,span);
}
static EpdRect row_rect(int row) {
    if (s_view == SHELF && shelf_display_style() == 5)
        return (EpdRect){36, 184 + row * 96, 612, 96};
    if (s_view != BULK) {
        int col = row % 3, line = row / 3;
        int cell = (ui_content_width() - 2 * UI_GAP) / 3;
        return (EpdRect){UI_MARGIN + col * (cell + UI_GAP), (s_view == SHELF ? 192 : 224) + line * 282, cell, 260};
    }
    if(s_import_candidates)return ui_book_import_entry(s_bulk_grid,row);
    return ui_book_manage_entry(s_bulk_grid,row);
}
static EpdRect shelf_cover_image(int row) {
    EpdRect card = row_rect(row);
    if(s_view==BULK)return s_import_candidates?ui_book_import_cover(s_bulk_grid,row):ui_book_manage_cover(s_bulk_grid,row);
    if (s_view != SHELF || shelf_display_style() != 5)
        return (EpdRect){card.x + (card.width - 164) / 2, card.y, 164, 214};
    // 列表所有封面统一尺寸；原图按比例铺满并居中裁切。/ Uniform list boxes use aspect fill and center crop.
    return (EpdRect){48, card.y + 13, 51, 70};
}
static unsigned s_cover_generation;
static unsigned s_chapters_pending;static bool s_chapters_started,s_chapters_changed;
static int s_prefetch_step,s_prefetch_index;static bool s_prefetch_active;static int64_t s_prefetch_after;
static book_shelf_page_key_t s_shelf_page_base;
static bool s_shelf_page_key_valid,s_shelf_page_loading,s_shelf_page_cached,s_shelf_page_cache_allowed;
static uint8_t s_cover_retry_count[BOOK_ROWS];
static int64_t s_cover_retry_ms[BOOK_ROWS];
static unsigned s_chapters_pending;static bool s_chapters_started,s_chapters_changed;
static int shelf_record_prefetch_result(unsigned generation, unsigned slot, int index, bool render_auto, bool compose);
static int shelf_library_warm_take(unsigned generation);
static uint32_t s_shelf_catalog_epoch;
static bool s_shelf_recheck_on_return;
static unsigned s_shelf_no_artwork_mask;
static struct {
    unsigned generation;
    unsigned pending;
    int64_t next_ms;
} s_first_page_warm;
// 全书库预热游标：近页准备完后，空闲时逐本只写TF成品缓存；书目、排序或样式变化后重来一轮。
// Whole-library warming cursor: once nearby pages are ready, idle time writes card-only rasters one
// book at a time; catalog, order or style changes start a new pass.
// 一轮从近页窗口之后开始、绕回书库开头，先覆盖用户接下来最可能翻到的页。
// A pass starts just past the nearby window and wraps to the start, covering the pages the user is
// most likely to reach next first.
static struct {
    uint64_t key;
    int next, index, walked;
    bool active, home;
} s_library_warm;
static void shelf_library_warm_abort(void) {
    if (!s_library_warm.active) return;
    s_library_warm.active = false;
    s_library_warm.next = s_library_warm.index;
    --s_library_warm.walked;
}
static bool s_shelf_index_preloaded;
static int64_t s_shelf_input_ms;
static void shelf_neighbor_begin(int leaf, bool reclaim);
static void shelf_neighbor_draw(int index, const shelf_cover_slot_t *cover, bool title_card);
static void shelf_neighbor_result(int index, int state, const book_cover_result_t *result);
static bool shelf_neighbor_finish_idle(void);
static struct {
    uint8_t *fb;
    uint64_t source_key;
    book_shelf_page_key_t page_key;
    int leaf, count, rail;
    unsigned covers, edges;
    bool has_artwork, staged, reclaim;
} s_neighbor;

static void shelf_cancel_neighbor(void) {
    if (!s_neighbor.fb) return;
    book_shelf_page_prime_cancel();
    free(s_neighbor.fb);
    s_neighbor.fb = NULL;
}

static void invalidate_covers(void) {
    shelf_cancel_neighbor();
    if (!s_library_warm.home) shelf_library_warm_abort();
    s_shelf_no_artwork_mask = 0;
    s_chapters_pending=0;s_chapters_started=s_chapters_changed=false;
    s_prefetch_step=0;s_prefetch_active=false;s_prefetch_after=0;
    s_shelf_page_key_valid=s_shelf_page_loading=s_shelf_page_cached=s_shelf_page_cache_allowed=false;
    book_cover_jobs_cancel(s_cover_generation);s_cover_generation=0;
    release_guard_cache();
    s_cover_pending_mask = s_cover_decode_mask = s_cover_warm_mask = 0;
    s_cover_dirty_mask = s_cover_present_mask = 0;
    memset(s_cover_retry_count, 0, sizeof(s_cover_retry_count));
    memset(s_cover_retry_ms, 0, sizeof(s_cover_retry_ms));
    for (int i = 0; i < BOOK_ROWS; ++i) {
        free(s_covers[i].gray);
        free(s_covers[i].fast_bits);
        s_covers[i].gray = NULL;
        s_covers[i].fast_bits = NULL;
        s_covers[i].index = -1;
    }
}
static void release_fast_covers(void) {
    for (int i=0;i<BOOK_ROWS;++i) {
        free(s_covers[i].fast_bits);
        s_covers[i].fast_bits=NULL;
    }
}
static bool shelf_fast_slot_matches(const shelf_cover_slot_t *cover, EpdRect image) {
    return cover->fast_bits && cover->fast_contrast == app_settings_system_contrast() &&
        cover->fast_phase == ((image.x & 3) | ((image.y & 3) << 2));
}
static bool fast_cover_matches(int row, EpdRect image) {
    return shelf_fast_slot_matches(&s_covers[row], image);
}
static bool cover_favorite_needs_white_edge(const uint8_t *gray, EpdRect image, unsigned sw, unsigned sh);
static void prepare_fast_covers(void) {
    // 转换成功即释放灰阶；不释放仍有效的黑白缓存，避免重复切页重新解码。
    // Release gray immediately after conversion, retaining valid packed artwork across tab changes.
    if (s_view != SHELF || !app_settings_main_fast_refresh()) { release_fast_covers(); return; }
    for (int row = 0; row < BOOK_ROWS; ++row) {
        if (!s_covers[row].gray) continue;
        EpdRect image = shelf_cover_image(row);
        if (row < shelf_rows() && row < BOOK_GRID_ROWS && !fast_cover_matches(row, image)) {
            free(s_covers[row].fast_bits); s_covers[row].fast_bits = NULL;
            const unsigned sw = s_covers[row].width, sh = s_covers[row].height;
            // 转换后回收的灰阶空间也计入保留量；内存不足时显示标题，不长期保留灰阶副本。
            // Count reclaimed gray toward the reserve; on OOM show a title rather than retain a gray duplicate.
            size_t free_after = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) + (size_t)sw * sh;
            uint8_t *bits = free_after >= SHELF_FAST_CACHE_RESERVE + SHELF_FAST_COVER_BYTES
                ? heap_caps_calloc(1, SHELF_FAST_COVER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : NULL;
            if (bits) {
                book_crop_t crop = book_cover_crop(sw, sh, image.width, image.height);
                unsigned sample_x[SHELF_FAST_COVER_WIDTH];
                uint8_t tones[256];
                for(int x=0;x<image.width;++x)sample_x[x]=crop.x+(uint64_t)(unsigned)x*crop.width/(unsigned)image.width;
                for(unsigned v=0;v<256;++v)tones[v]=(ui_contrast_gray((uint8_t)v)>>4)*17u;
                for (int y = 0; y < image.height; ++y) {
                    const unsigned sy = crop.y + (uint64_t)(unsigned)y * crop.height / (unsigned)image.height;
                    for (int x = 0; x < image.width; ++x) {
                        const unsigned sx = sample_x[x];
                        uint8_t tone = tones[s_covers[row].gray[sy * sw + sx]];
                        if (ui_image_dither_cover_bw(tone, image.x + x, image.y + y))
                            bits[y * SHELF_FAST_COVER_STRIDE + x / 8] |= (uint8_t)(1u << (x & 7));
                    }
                }
                s_covers[row].fast_white_edge = cover_favorite_needs_white_edge(s_covers[row].gray, image, sw, sh);
                s_covers[row].fast_bits = bits;
                s_covers[row].fast_contrast = app_settings_system_contrast();
                s_covers[row].fast_phase = (image.x & 3) | ((image.y & 3) << 2);
            }
        }
        free(s_covers[row].gray); s_covers[row].gray = NULL;
    }
}
void app_book_cover_mode_changed(void) {
    app_book_shelf_prefetch_cancel();
    metalio_cover_cache_clear();
    invalidate_covers();
}
static uint8_t* load_cover_gray(const char* source, const char* title, const char* author,
                                bool decode, bool* pending) {
    *pending = false;
    if (!pico_boot_asset_allowed(source)) return NULL;
    uint8_t* gray = heap_caps_malloc(BOOK_COVER_W * BOOK_COVER_H, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!gray) return NULL;
    if (!book_cover_load_gray(source, title, author, gray, decode, pending)) {
        free(gray); return NULL;
    }
    return gray;
}
static uint8_t *load_shelf_cover_gray(int row, const char *source, const char *title,
                                      const char *author, bool decode, bool *pending) {
    s_covers[row].width = BOOK_COVER_W; s_covers[row].height = BOOK_COVER_H;
    if (s_view != SHELF || shelf_display_style() != 5)
        return load_cover_gray(source, title, author, decode, pending);
    *pending = false;
    if (!pico_boot_asset_allowed(source)) return NULL;
    uint8_t *gray = heap_caps_malloc(BOOK_COVER_W * BOOK_COVER_H, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (gray && !book_cover_load_list_gray(source, title, author, gray, decode, pending,
                                          &s_covers[row].width, &s_covers[row].height)) {
        free(gray); gray = NULL;
    }
    return gray;
}

// 直接读最终点阵：不分配灰阶工作区，也不在每次书架切页重新转换。
// Read the finished raster: no gray workspace or repeated conversion on shelf paging.
static bool load_shelf_cover_fast(int row, int index) {
    if (s_view != SHELF || !app_settings_main_fast_refresh() || row >= BOOK_GRID_ROWS ||
        !pico_boot_asset_allowed(s_shelf[index].path)) return false;
    EpdRect image = shelf_cover_image(row);
    size_t bytes = (size_t)SHELF_FAST_COVER_STRIDE * image.height;
    if (bytes > SHELF_FAST_COVER_BYTES || heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
        < SHELF_FAST_CACHE_RESERVE + SHELF_FAST_COVER_BYTES) return false;
    uint8_t *bits = heap_caps_calloc(1, SHELF_FAST_COVER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!bits) return false;
    book_fast_cover_key_t key = {(unsigned)image.width, (unsigned)image.height, SHELF_FAST_COVER_STRIDE,
        app_settings_system_contrast(), (image.x&3)|((image.y&3)<<2)};
    bool edge;
    if (!book_cover_fast_cache_read(s_shelf[index].path, s_shelf[index].name, s_shelf[index].author,
                                   key, bits, &edge)) { free(bits); return false; }
    s_covers[row].fast_bits = bits; s_covers[row].fast_white_edge = edge;
    s_covers[row].fast_contrast = key.contrast; s_covers[row].fast_phase = key.phase;
    return true;
}
static void save_shelf_cover_fast(int row, int index) {
    if (!s_covers[row].fast_bits) return;
    EpdRect image = shelf_cover_image(row);
    book_fast_cover_key_t key = {(unsigned)image.width, (unsigned)image.height, SHELF_FAST_COVER_STRIDE,
        s_covers[row].fast_contrast, s_covers[row].fast_phase};
    book_cover_fast_cache_write(s_shelf[index].path, s_shelf[index].name, s_shelf[index].author,
                                key, s_covers[row].fast_bits, s_covers[row].fast_white_edge);
}


// 每个布局/模式按实际页面内容校验；进度、收藏和状态信息不进入静态像素。
// Validate actual page contents per layout/mode; progress, favorites and status stay live.
static unsigned shelf_page_mask(app_ctx_t *ctx) {
    int count=s_visible_count-ctx->leaf*shelf_rows();
    if(count>shelf_rows())count=shelf_rows();
    return count>0?(1u<<count)-1:0;
}
static bool shelf_cover_read_ram(int index, int row, shelf_cover_slot_t *cover, bool *title_card) {
    const shelf_entry_t *item = &s_shelf[index];
    if (!item->cover_identity_known || !pico_boot_asset_allowed(item->path)) return false;
    if (book_cover_shelf_no_artwork(item->path, item->name, item->author, item->size, item->modified, false)) {
        if (title_card) *title_card = true;
        return true;
    }
    const EpdRect rect = shelf_cover_image(row);
    const bool fast = app_settings_main_fast_refresh();
    const bool list = shelf_display_style() == 5;
    const book_fast_cover_key_t key = {
        rect.width, rect.height, SHELF_FAST_COVER_STRIDE, app_settings_system_contrast(),
        (rect.x & 3) | ((rect.y & 3) << 2),
    };
    metalio_cover_meta_t meta;
    // 成品键与工作线程一致，首帧只拷贝内存，不重新访问原书或TF封面文件。
    // Match the worker's finished raster key; the first frame copies RAM without accessing the book or SD cache.
    if (!book_cover_shelf_ram_read(item->path, item->name, item->author, item->size, item->modified,
                                 list, fast, key, NULL, 0, &meta)) return false;
    if (!cover) return true;
    const size_t bytes = (size_t)(fast ? key.stride : meta.width) * meta.height;
    if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) < SHELF_FAST_CACHE_RESERVE + bytes) return false;
    uint8_t *pixels = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pixels) return false;
    if (!book_cover_shelf_ram_read(item->path, item->name, item->author, item->size, item->modified,
                                 list, fast, key, pixels, bytes, &meta)) {
        free(pixels);
        return false;
    }
    cover->gray = fast ? NULL : pixels;
    cover->fast_bits = fast ? pixels : NULL;
    cover->width = meta.width;
    cover->height = meta.height;
    cover->fast_white_edge = meta.white_edge;
    cover->fast_contrast = key.contrast;
    cover->fast_phase = key.phase;
    cover->generated = false;
    return true;
}
static bool shelf_cover_ram_hit(int index, int row, bool load) {
    bool title_card = false;
    if (!shelf_cover_read_ram(index, row, load ? &s_covers[row] : NULL, &title_card)) return false;
    if (load) {
        if (title_card) s_shelf_no_artwork_mask |= 1u << row;
        else s_cover_dirty_mask |= 1u << row;
    }
    return true;
}
static bool shelf_apply_metadata_author(shelf_entry_t *item, const char *raw_author) {
    if (!raw_author || !raw_author[0]) return false;
    char author[sizeof(item->author)];
    copy_text(author, sizeof(author), raw_author);
    const bool chinese = book_author_clean_display(author, sizeof(author));
    if (!author[0] || (!chinese && book_author_clean_display(item->author, sizeof(item->author))))
        return false;
    if (!strcmp(item->author, author)) return false;
    copy_text(item->author, sizeof(item->author), author);
    return true;
}
static void shelf_record_cover_result(int index, int state, const book_cover_result_t *result) {
    shelf_entry_t *item = &s_shelf[index];
    if ((state <= 0 && state != BOOK_COVER_JOB_NO_ARTWORK) || result->size != item->size) return;
    item->modified = result->modified;
    item->cover_identity_known = true;
    if (result->metadata) {
        item->chapters = result->chapters;
        item->chapters_checked = true;
        (void)shelf_apply_metadata_author(item, result->author);
    }
    if (state == BOOK_COVER_JOB_NO_ARTWORK)
        book_cover_shelf_no_artwork(item->path, item->name, item->author, item->size, item->modified, true);
}
static book_shelf_page_layout_t shelf_page_identity(int leaf, book_shelf_page_key_t *key) {
    book_shelf_page_key_t base;book_shelf_page_key_init(&base);
    const int options[]={leaf,shelf_rows(),shelf_display_style(),
        app_settings_main_refresh_mode(),app_settings_system_contrast(),epd_get_rotation(),
        app_settings_system_font_size(),s_category_selected,app_settings_shelf_order(), app_settings_night_mode()};
    book_shelf_page_key_add(&base,options,sizeof(options));
    const unsigned cover_style_revision = 3 + (UI_MAIN_MODULE_GRAY != 0xe0);
    book_shelf_page_key_add(&base, &cover_style_revision, sizeof(cover_style_revision));
    book_shelf_page_key_add(&base,s_query,strlen(s_query)+1);
    const char *font=app_settings_system_font_path();
    book_shelf_page_key_add(&base,font,strlen(font)+1);
    const uint64_t cover_font = book_auto_cover_font_key();
    book_shelf_page_key_add(&base, &cover_font, sizeof(cover_font));
    book_shelf_page_layout_t layout={.area=ui_rotate_rect_to_fb((EpdRect){0,160,UI_LOCK_WIDTH,832}),
        .width=epd_width(),.height=epd_height()};
    for(int row=0;row<shelf_rows();++row){
        int index=leaf*shelf_rows()+row;if(index>=s_visible_count)break;
        shelf_entry_t *item=&s_shelf[index];
        book_shelf_page_key_add(&base,item->path,strlen(item->path)+1);
        book_shelf_page_key_add(&base,item->name,strlen(item->name)+1);
        book_shelf_page_key_add(&base,item->author,strlen(item->author)+1);
        book_shelf_page_key_add(&base,&item->removed,sizeof(item->removed));
        book_shelf_page_key_add(&base,&item->size,sizeof(item->size));
        book_shelf_page_key_add(&base,&item->modified,sizeof(item->modified));
        layout.covers[layout.count++]=ui_rotate_rect_to_fb(shelf_cover_image(row));
    }
    book_shelf_page_key_add(&base,&layout,sizeof(layout));
    const uint32_t catalog[] = {s_shelf_catalog_epoch, book_store_revision()};
    book_shelf_page_key_add(&base, catalog, sizeof(catalog));
    *key = base;
    return layout;
}
static bool prepare_shelf_page(app_ctx_t *ctx) {
    if (s_prefetch_active && (!s_shelf_page_key_valid ||
        s_covers[0].index != ctx->leaf * shelf_rows())) {
        if (s_library_warm.active && !s_library_warm.home) (void)shelf_library_warm_take(s_cover_generation);
        else (void)shelf_record_prefetch_result(s_cover_generation, 0, s_prefetch_index, false, false);
    }
    book_shelf_page_key_t base;
    const book_shelf_page_layout_t layout = shelf_page_identity(ctx->leaf, &base);
    if(s_shelf_page_key_valid&&!memcmp(&base,&s_shelf_page_base,sizeof(base)))
        return s_shelf_page_cached||s_shelf_page_loading;
    invalidate_covers();s_shelf_page_base=base;s_shelf_page_key_valid=true;
    s_shelf_page_cache_allowed = layout.count > 0;
    book_shelf_page_state_t state = book_shelf_page_request_memory(base, layout);
    s_shelf_page_cached=state==BOOK_SHELF_PAGE_HIT;
#ifdef KIIKO_LOCAL_LATENCY
    ESP_LOGI(TAG, "shelf raw request leaf=%d hit=%d", ctx->leaf, s_shelf_page_cached);
#endif
    s_shelf_page_loading=state==BOOK_SHELF_PAGE_WAIT;
    if(state==BOOK_SHELF_PAGE_MISS)return false;
    for(int row=0;row<shelf_rows();++row)s_covers[row].index=ctx->leaf*shelf_rows()+row;
    s_cover_pending_mask=0;
    s_cover_dirty_mask=s_shelf_page_cached?shelf_page_mask(ctx):0;
    return true;
}

static bool shelf_is_txt(const char *path) {
    const char *ext = strrchr(path, '.');
    return ext && !strcasecmp(ext, ".txt");
}
static unsigned prepare_cover_batch(app_ctx_t *ctx,bool cache_only) {
    if(s_view==SHELF&&s_shelf_page_loading){
        book_shelf_page_state_t state=book_shelf_page_poll();
        if(state==BOOK_SHELF_PAGE_WAIT)return 0;
        s_shelf_page_loading=false;
        if(state==BOOK_SHELF_PAGE_HIT){
            s_shelf_page_cached=true;s_cover_pending_mask=0;s_cover_dirty_mask|=shelf_page_mask(ctx);
            return shelf_page_mask(ctx);
        }
        for(int row=0;row<BOOK_ROWS;++row)s_covers[row].index=-1;
        prepare_covers(ctx);return 0;
    }
    if((s_view!=SHELF&&s_view!=MANAGE&&s_view!=BULK)||(!cache_only&&ctx->touch&&ctx->touch->touched))return 0;
    unsigned changed=0;
    const bool visible_shelf = s_view == SHELF;
    for(int row=0;row<shelf_rows();++row){
        unsigned bit=1u<<row;if(!(s_cover_pending_mask&bit))continue;
        // 失败退避窗口内不再入队，避免每帧重复解码同一本坏书。
        // Do not re-arm a failed cell inside its backoff window; avoids re-decoding it every frame.
        if(s_cover_retry_ms[row] > ctx->now_ms) continue;
        if(s_view==SHELF&&app_touch_input_pending(ctx))return changed;
        int index=ctx->leaf*shelf_rows()+row;
        if(index<0||index>=s_visible_count||s_covers[row].index!=index||s_shelf[index].removed){s_cover_pending_mask&=~bit;continue;}
        EpdRect image=shelf_cover_image(row);
        book_cover_job_t request={.list=s_view==SHELF&&shelf_display_style()==5,
            .fast=s_view==SHELF&&app_settings_main_fast_refresh(),.width=image.width,.height=image.height,
            .internal_cover=visible_shelf,
            .artwork_only=visible_shelf && !shelf_is_txt(s_shelf[index].path),
            .stride=SHELF_FAST_COVER_STRIDE,.contrast=app_settings_system_contrast(),
            .phase=(image.x&3)|((image.y&3)<<2),.x=image.x,.y=image.y};
        copy_text(request.path,sizeof(request.path),s_shelf[index].path);
        copy_text(request.title,sizeof(request.title),s_shelf[index].name);
        copy_text(request.author,sizeof(request.author),s_shelf[index].author);
        if (s_view == SHELF && !pico_boot_asset_allowed(request.path)) {
            s_cover_pending_mask &= ~bit;
            continue;
        }
        if(!s_cover_generation)s_cover_generation=book_cover_jobs_begin();
        // 用户2026-11-11：挂载交接/SD未就绪时保留该格稍后重试，不再静默丢弃。
        // User2026-11-11: keep the cell for a later retry instead of dropping it silently when the
        // card is in a mount handoff.
        if(strncmp(request.path,"/sdcard/",8)==0 && !read_pico_sd_io_ready()){
            if (visible_shelf && ++s_cover_retry_count[row] >= 8) s_cover_pending_mask &= ~bit;
            else s_cover_retry_ms[row]=ctx->now_ms+500;
            continue;
        }
        if(!book_cover_jobs_submit(s_cover_generation,row,&request)){
            // 槽位仍被上一页请求占用时换一代重试；仍失败则退避，绝不丢格。
            // A generation bump clears stale slot ownership; on failure back off without dropping.
            s_cover_generation=book_cover_jobs_begin();
            if(!book_cover_jobs_submit(s_cover_generation,row,&request)){
                if (visible_shelf) {
                    if (++s_cover_retry_count[row] >= 2) s_cover_pending_mask &= ~bit;
                    else s_cover_retry_ms[row] = ctx->now_ms + 60;
                    continue;
                }
                s_cover_retry_ms[row]=ctx->now_ms+800;
                ESP_LOGW(TAG,"cover submit wait %s",request.path);
                continue;
            }
        }
        book_cover_result_t result={0};
        int state = visible_shelf && cache_only ? book_cover_jobs_take_ready(s_cover_generation,row,&result)
                                               : book_cover_jobs_take(s_cover_generation,row,&result);
        if(!state)continue;
        if (visible_shelf && (state > 0 || state == BOOK_COVER_JOB_NO_ARTWORK) &&
            result.size != s_shelf[index].size) {
            free(result.pixels);
            s_scan_pending = true;
            state = -1;
        }
        if (visible_shelf) shelf_record_cover_result(index, state, &result);
        if (visible_shelf && state == BOOK_COVER_JOB_NO_ARTWORK) {
            s_shelf_no_artwork_mask |= bit;
            s_cover_pending_mask &= ~bit;
            continue;
        }
        if(state<0){
            unsigned attempts = 3, retry_ms = 1200;
            // Retry once quickly so a bad book cannot hold the complete shelf for seconds.
            if (visible_shelf) { attempts = 2; retry_ms = 60; }
            if(++s_cover_retry_count[row] < attempts){
                s_cover_retry_ms[row]=ctx->now_ms+retry_ms;
                ESP_LOGW(TAG,"cover retry %u %s",(unsigned)s_cover_retry_count[row],request.path);
            } else {
                s_cover_pending_mask&=~bit;
                s_cover_decode_mask&=~bit;
                s_cover_retry_ms[row]=ctx->now_ms+5000;
                ESP_LOGW(TAG,"cover failed %s",request.path);
            }
            continue;
        }
        s_cover_pending_mask&=~bit;s_cover_decode_mask&=~bit;
        s_cover_retry_count[row]=0;s_cover_retry_ms[row]=0;
        free(s_covers[row].gray);free(s_covers[row].fast_bits);
        s_covers[row].gray=result.fast?NULL:result.pixels;
        s_covers[row].fast_bits=result.fast?result.pixels:NULL;
        s_covers[row].width=result.width;s_covers[row].height=result.height;
        s_covers[row].fast_white_edge=result.white_edge;
        s_covers[row].generated=result.generated;
        s_covers[row].fast_contrast=request.contrast;s_covers[row].fast_phase=request.phase;
        changed|=bit;s_cover_dirty_mask|=bit;
    }
    return changed;
}

static bool shelf_cover_frame_ready(void) {
    return s_view != SHELF ||
        (!shelf_waiting_for_index() && !s_shelf_page_loading && !s_cover_pending_mask);
}

static void prepare_shelf_cover_slots(app_ctx_t *ctx) {
    if (s_covers[0].index >= 0) return;
    const int rows = shelf_rows();
    for (int row = 0; row < rows; ++row) {
        const int index = ctx->leaf * rows + row;
        if (index >= s_visible_count) break;
        s_covers[row].index = index;
        if (!s_shelf[index].removed &&
            pico_boot_asset_allowed(s_shelf[index].path) && !shelf_cover_ram_hit(index, row, true))
            s_cover_pending_mask |= 1u << row;
    }
}
static void prepare_covers(app_ctx_t* ctx) {
    if((s_view==BULK&&!s_bulk_grid)||(s_import_candidates&&book_import_running()))return;
    if(s_view!=SHELF&&s_shelf_page_key_valid)invalidate_covers();
    if(s_view==SHELF&&prepare_shelf_page(ctx))return;
    if (s_view != SHELF && s_view != MANAGE && s_view != BULK) return;
    // Cold rasters and decoding belong to the worker.
    if (s_view == SHELF) {
        prepare_shelf_cover_slots(ctx);
        return;
    }
    int rows = shelf_rows();
    if (s_covers[0].index != ctx->leaf * rows) {
        book_cover_jobs_cancel(s_cover_generation);s_cover_generation=book_cover_jobs_begin();
        s_cover_pending_mask = s_cover_decode_mask = s_cover_warm_mask = 0;
        s_cover_dirty_mask = s_cover_present_mask = 0;
        // 换页重试计数归零；新页上的同一本书仍会重新尝试一次。
        // Reset per-row retry state on a page change; the new page starts fresh attempts.
        memset(s_cover_retry_count, 0, sizeof(s_cover_retry_count));
        memset(s_cover_retry_ms, 0, sizeof(s_cover_retry_ms));
    }
    for (int row = 0; row < rows; ++row) {
        int index = ctx->leaf * rows + row;
        EpdRect image = shelf_cover_image(row);
        bool packed = s_view == SHELF && app_settings_main_fast_refresh();
        if (s_covers[row].index == index &&
            (packed ? fast_cover_matches(row, image) : s_covers[row].gray != NULL)) continue;
        // 仍待后台解码（或失败退避中）的格子保留原请求，不因首帧渲染重复入队。
        // A cell still queued (or in failure backoff) keeps its request; a bare failed cell is
        // retried the next time this page is prepared.
        if (s_covers[row].index == index && !s_covers[row].gray && !s_covers[row].fast_bits &&
            ((s_cover_pending_mask & (1u << row)) || s_cover_retry_ms[row] > ctx->now_ms)) continue;
        const bool index_changed = s_covers[row].index != index;
        free(s_covers[row].gray); free(s_covers[row].fast_bits);
        s_covers[row].gray = s_covers[row].fast_bits = NULL;
        s_covers[row].index = index;
        // 换页/换书才重置重试计数；同一格的重试沿用已累计次数，避免反复解码。
        // Reset attempt counters only for a different page/book; retries keep their counts.
        if (index_changed) { s_cover_retry_count[row] = 0; s_cover_retry_ms[row] = 0; }
        s_cover_dirty_mask &= ~(1u<<row);
        if (index >= s_visible_count || index < 0 || s_shelf[index].removed || s_shelf[index].is_dir) continue;
        // 用户2026-11-11：成品缓存先同步读卡，首帧就带封面；只有缓存缺失才进后台解码。
        // User2026-11-11: preload finished rasters from the card so the first frame carries covers;
        // only cache misses go to the bounded background decoder.
        bool ready = false;
        if (packed) {
            ready = load_shelf_cover_fast(row, index);
        } else {
            bool cache_pending = false;
            uint8_t *gray = load_shelf_cover_gray(row, s_shelf[index].path, s_shelf[index].name,
                                                  s_shelf[index].author, false, &cache_pending);
            (void)cache_pending;
            if (gray) {
                s_covers[row].gray = gray;
                ready = true;
            }
        }
        if(ready){s_cover_pending_mask&=~(1u<<row);s_cover_decode_mask&=~(1u<<row);s_cover_dirty_mask|=1u<<row;continue;}
        s_cover_pending_mask |= 1u << row;
        s_cover_warm_mask |= 1u << row;
        s_cover_warm_after_ms = ctx->now_ms + 1500;
    }
    prepare_fast_covers();
    (void)prepare_cover_batch(ctx, true);
    ESP_LOGI(TAG, "covers leaf=%d pending=%x decode=%x packed=%d style=%d visible=%d count=%d",
             ctx->leaf ? 1 : 0, s_cover_pending_mask, s_cover_decode_mask,
             (int)app_settings_main_fast_refresh(), app_settings_shelf_style(),
             s_visible_count, s_count);
}


// 后台缓存以TF等待为主，按体积优化以保留Pico原4MiB应用分区。
// Background cache work is IO-bound; size optimization preserves Pico's original 4MiB app slots.
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
// 先显示完整封面，再由原工作队列读取当前页的章节摘要；一批完成后仅局刷信息区。
// Show complete artwork first, then read visible chapter summaries in the existing worker and update metadata once.
static bool shelf_chapters_tick(app_ctx_t *ctx) {
    if(s_view!=SHELF||shelf_display_style()!=5||s_cover_pending_mask)return false;
    if(!s_chapters_started){
        s_chapters_started=true;s_chapters_pending=s_chapters_changed=0;
        for(int row=0;row<shelf_rows();++row){int i=ctx->leaf*shelf_rows()+row;if(i>=s_visible_count)break;if(!s_shelf[i].chapters_checked)s_chapters_pending|=1u<<row;}
        if(!s_chapters_pending)return false;
        s_cover_generation=book_cover_jobs_begin();
        for(int row=0;row<shelf_rows();++row)if(s_chapters_pending&(1u<<row)){
            int i=ctx->leaf*shelf_rows()+row;book_cover_job_t q={.metadata_only=true};
            copy_text(q.path,sizeof(q.path),s_shelf[i].path);
            copy_text(q.author,sizeof(q.author),s_shelf[i].author);
            if(!pico_boot_asset_allowed(q.path)||!book_cover_jobs_submit(s_cover_generation,row,&q)){
                s_chapters_pending&=~(1u<<row);s_shelf[i].chapters_checked=true;
            }
        }
    }
    for(int row=0;row<shelf_rows();++row)if(s_chapters_pending&(1u<<row)){
        book_cover_result_t result={0};int ready=book_cover_jobs_take(s_cover_generation,row,&result);if(!ready)continue;
        int i=ctx->leaf*shelf_rows()+row;s_chapters_pending&=~(1u<<row);
        if(i<s_visible_count){shelf_entry_t *item=&s_shelf[i];item->chapters_checked=true;
            if(ready>0&&result.metadata&&result.size==item->size){
                s_chapters_changed|=item->chapters!=result.chapters;
                item->chapters=result.chapters;
                s_chapters_changed|=shelf_apply_metadata_author(item,result.author);
            }}
        free(result.pixels);
    }
    if(s_chapters_pending)return false;
    bool changed=s_chapters_changed;s_chapters_changed=false;return changed;
}


// 空闲时一次预热一本相邻页封面和章节；整页命中仍预热，切页沿用代次取消。
// Warm one neighbor cover/count at a time even after composed hits; page changes cancel by generation.
static int shelf_record_prefetch_result(unsigned generation, unsigned slot, int index, bool render_auto, bool compose) {
    book_cover_result_t result = {0};
    const int state = render_auto ? book_cover_jobs_take(generation, slot, &result)
                                  : book_cover_jobs_take_ready(generation, slot, &result);
    if (state && index >= 0 && index < s_visible_count && s_store_revision == book_store_revision())
        shelf_record_cover_result(index, state, &result);
    if (compose && state) shelf_neighbor_result(index, state, &result);
    free(result.pixels);
    return state;
}

// 书目、排序、筛选与封面几何的摘要；变化后从头再预热一轮。
// Digest of catalog, order, filter and cover geometry; a change restarts the warming pass.
static uint64_t shelf_library_warm_key(void) {
    const uint64_t parts[] = {
        s_shelf_catalog_epoch, book_store_revision(), book_progress_revision(), (uint64_t)s_visible_count,
        (uint64_t)shelf_rows(), (uint64_t)shelf_display_style(), app_settings_main_fast_refresh(),
        (uint64_t)app_settings_system_contrast(), (uint64_t)app_settings_shelf_order(),
        (uint64_t)s_category_selected, (uint64_t)epd_get_rotation(), book_auto_cover_font_key(),
    };
    uint64_t hash = UINT64_C(14695981039346656037);
    const uint8_t *bytes = (const uint8_t *)parts;
    for (size_t i = 0; i < sizeof(parts); ++i) hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    for (const char *q = s_query; *q; ++q) hash = (hash ^ (uint8_t)*q) * UINT64_C(1099511628211);
    return hash;
}
// 提交下一本需要预热的书；[skip_first, skip_first+skip_count) 由近页预热负责。
// 与正常显示用同一请求（格位决定尺寸与抖动相位），只是不进内存缓存、不生成标题封面。
// Submit the next book needing a card raster; [skip_first, skip_first+skip_count) belongs to nearby
// warming. The request matches on-page display (the cell sets size and dither phase) but stays out
// of the RAM cache and never renders title art.
static bool shelf_library_warm_submit(int skip_first, int skip_count, unsigned *generation) {
    const uint64_t key = shelf_library_warm_key();
    if (key != s_library_warm.key) {
        const int origin = skip_first + skip_count;
        s_library_warm.key = key;
        s_library_warm.next = origin > 0 && origin < s_visible_count ? origin : 0;
        s_library_warm.walked = 0;
    }
    const int rows = shelf_rows();
    const bool list = shelf_display_style() == 5;
    while (rows > 0 && s_library_warm.walked < s_visible_count) {
        const int index = s_library_warm.next;
        s_library_warm.next = index + 1 < s_visible_count ? index + 1 : 0;
        ++s_library_warm.walked;
        if (index >= skip_first && index < skip_first + skip_count) continue;
        const shelf_entry_t *item = &s_shelf[index];
        if (item->removed || item->is_dir || shelf_is_txt(item->path) || !pico_boot_asset_allowed(item->path)) continue;
        if (!strncmp(item->path, "/sdcard/", 8) && !read_pico_sd_io_ready()) {
            s_library_warm.next = index;
            --s_library_warm.walked;
            return false;
        }
        const int row = index % rows;
        if (shelf_cover_ram_hit(index, row, false)) continue;
        const EpdRect image = shelf_cover_image(row);
        book_cover_job_t q = {
            .list = list, .fast = app_settings_main_fast_refresh(), .artwork_only = true, .disk_only = true,
            .internal_cover = true,
            .width = image.width, .height = image.height, .stride = SHELF_FAST_COVER_STRIDE,
            .contrast = app_settings_system_contrast(), .phase = (image.x & 3) | ((image.y & 3) << 2),
            .x = image.x, .y = image.y,
        };
        copy_text(q.path, sizeof(q.path), item->path);
        copy_text(q.title, sizeof(q.title), item->name);
        copy_text(q.author, sizeof(q.author), item->author);
        *generation = book_cover_jobs_begin();
        if (!book_cover_jobs_submit(*generation, 0, &q)) {
            s_library_warm.next = index;
            --s_library_warm.walked;
            return false;
        }
        s_library_warm.index = index;
        s_library_warm.active = true;
        return true;
    }
    return false;
}
// 收取预热结果，只记录文件身份；像素已在工作线程写卡，这里直接释放。
// Collect a warming result and record only the file identity; the worker already wrote the card.
static int shelf_library_warm_take(unsigned generation) {
    book_cover_result_t result = {0};
    const int state = book_cover_jobs_take_ready(generation, 0, &result);
    if (!state) return 0;
    const int index = s_library_warm.index;
    s_library_warm.active = false;
    if ((state > 0 || state == BOOK_COVER_JOB_NO_ARTWORK) && index >= 0 && index < s_visible_count &&
        s_store_revision == book_store_revision() && result.size == s_shelf[index].size) {
        s_shelf[index].modified = result.modified;
        s_shelf[index].cover_identity_known = true;
    }
    free(result.pixels);
    return state;
}

static void shelf_prefetch_tick(app_ctx_t *ctx) {
    if(s_view!=SHELF||s_cover_pending_mask||s_chapters_pending||ctx->consumed||ctx->request_app||ctx->request_menu||ctx->request_return||
       (ctx->touch&&ctx->touch->touched)||s_clear_confirm||s_batch_confirm)return;
    if (s_shelf_page_pending || s_category_menu || s_sort_menu || pico_online_busy()) return;
    if(!s_prefetch_after){
        s_prefetch_after=ctx->now_ms+300;
        return;
    }
    if(ctx->now_ms<s_prefetch_after)return;
    if(s_prefetch_active){
        if (s_library_warm.active && !s_library_warm.home) {
            if (!shelf_library_warm_take(s_cover_generation)) return;
        } else if (!shelf_record_prefetch_result(s_cover_generation, 0, s_prefetch_index, true, true)) return;
        s_prefetch_active = false;
        s_prefetch_after = ctx->now_ms + 25;
        return;
    }
    int rows=shelf_rows();
    if(!book_cover_jobs_idle())return;
    // 先准备下一页、上一页，再准备往前第二页，最后补全书库在卡上的缩略图。
    // Warm the next, previous and second-next pages before filling the card cache for the rest of the library.
    static const int offsets[] = {1, -1, 2};
    if (shelf_neighbor_finish_idle()) return;
    if(s_prefetch_step>=rows*3){
        shelf_library_warm_abort();
        s_library_warm.home = false;
        const int first_leaf = ctx->leaf > 0 ? ctx->leaf - 1 : 0;
        s_prefetch_active = shelf_library_warm_submit(first_leaf * rows, (ctx->leaf - first_leaf + 3) * rows,
            &s_cover_generation);
        if (!s_prefetch_active && s_library_warm.walked < s_visible_count) s_prefetch_after = ctx->now_ms + 500;
        else if (!s_prefetch_active) book_cover_jobs_sweep_legacy();
        return;
    }
    const int step = s_prefetch_step++;
    const int row = step % rows;
    const int leaf = ctx->leaf + offsets[step / rows];
    if (!row && s_neighbor.fb && leaf != s_neighbor.leaf) shelf_cancel_neighbor();
    if (!row && step / rows < 2 && !s_neighbor.fb) {
        const bool first_neighbor = step < rows || (ctx->leaf + 1) * rows >= s_visible_count;
        shelf_neighbor_begin(leaf, first_neighbor);
    }
    const int index = leaf * rows + row;
    if (index < 0 || index >= s_visible_count) {
        s_prefetch_step = (step / rows + 1) * rows;
        return;
    }
    if(s_shelf[index].removed||!pico_boot_asset_allowed(s_shelf[index].path))return;
    const bool list = shelf_display_style() == 5;
    shelf_cover_slot_t warmed = {0};
    bool title_card = false;
    const bool composing = s_neighbor.fb && s_neighbor.leaf == leaf;
    if (shelf_cover_read_ram(index, row, composing ? &warmed : NULL, &title_card)) {
        if (composing) shelf_neighbor_draw(index, &warmed, title_card);
        free(warmed.gray);
        free(warmed.fast_bits);
        return;
    }
    EpdRect image=shelf_cover_image(row);
    book_cover_job_t q={.list=list,.fast=app_settings_main_fast_refresh(),.with_chapters=true,
        .internal_cover=true,
        .artwork_only=!shelf_is_txt(s_shelf[index].path),
        .width=image.width,.height=image.height,.stride=SHELF_FAST_COVER_STRIDE,.contrast=app_settings_system_contrast(),
        .phase=(image.x&3)|((image.y&3)<<2),.x=image.x,.y=image.y};
    copy_text(q.path,sizeof(q.path),s_shelf[index].path);copy_text(q.title,sizeof(q.title),s_shelf[index].name);copy_text(q.author,sizeof(q.author),s_shelf[index].author);
    s_cover_generation=book_cover_jobs_begin();s_prefetch_index=index;
    s_prefetch_active=book_cover_jobs_submit(s_cover_generation,0,&q);
    if (!s_prefetch_active) {
        --s_prefetch_step;
        s_prefetch_after = ctx->now_ms + 500;
    }
}


#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

#include "apps/book_shelf_badges.inc"

static void draw_favorite_icon(uint8_t *fb, int x, int y, int w, int h, bool filled, uint8_t ink) {
    // 只绘制标记本身，封面上不加矩形衬底。/ Draw only the glyph, without a rectangular cover underlay.
    const int notch_y = y + h - 9;
    if (filled) {
        // 把 V 形尾部也填满，避免选中后只剩矩形黑块、尾部仍是空心。
        // Fill the V-shaped tail as well so the selected glyph is solid throughout.
        for (int py = y; py <= y + h; ++py) {
            int arm = py <= notch_y ? w / 2 : (w / 2) * (y + h - py) / 9;
            ui_fill_rect_fast((EpdRect){x, py, arm + 1, 1}, ink, fb);
            ui_fill_rect_fast((EpdRect){x + w - arm, py, arm + 1, 1}, ink, fb);
        }
        return;
    }
    // 空心态使用与阅读工具栏相近的两像素线宽。
    // Keep the outline close to the other reader toolbar icons in visual weight.
    ui_fill_rect_fast((EpdRect){x, y, w + 1, 2}, ink, fb);
    ui_fill_rect_fast((EpdRect){x, y, 2, h - 1}, ink, fb);
    ui_fill_rect_fast((EpdRect){x + w - 1, y, 2, h - 1}, ink, fb);
    epd_draw_line(x, y + h, x + w / 2, notch_y, ink, fb);
    epd_draw_line(x + 1, y + h - 1, x + w / 2, notch_y + 1, ink, fb);
    epd_draw_line(x + w / 2, notch_y, x + w, y + h, ink, fb);
    epd_draw_line(x + w / 2, notch_y + 1, x + w - 1, y + h - 1, ink, fb);
}
static void draw_shelf_favorite_icon(uint8_t *fb, int x, int y, int w, int h, bool white_edge) {
    if (white_edge) {
        // 仅沿书签轮廓扩两像素白边，深封面上也不出现白色矩形底块。
        // Dilate only the bookmark silhouette by two pixels, never a white backing box.
        const int notch_y = y + h - 9;
        for (int py = y; py <= y + h; ++py) {
            int arm = py <= notch_y ? w / 2 : (w / 2) * (y + h - py) / 9;
            ui_fill_rect_fast((EpdRect){x - 2, py - 2, arm + 5, 5}, UI_GRAY_WHITE, fb);
            ui_fill_rect_fast((EpdRect){x + w - arm - 2, py - 2, arm + 5, 5}, UI_GRAY_WHITE, fb);
        }
    }
    draw_favorite_icon(fb, x, y, w, h, true, UI_GRAY_BLACK);
}
static bool cover_favorite_needs_white_edge(const uint8_t *gray, EpdRect image, unsigned sw, unsigned sh) {
    if (!gray || !sw || !sh || image.width <= 0 || image.height <= 0) return false;
    unsigned sum = 0, count = 0;
    const book_crop_t crop = book_cover_crop(sw, sh, image.width, image.height);
    // 只在标记周围采样；图标始终为黑色，深封面才加白边。
    // Sample the badge area; keep the glyph black and outline it only on dark covers.
    for (int y = 9; y < 39; y += 5) {
        for (int x = 11; x < 35; x += 4) {
            unsigned sx = crop.x + (uint64_t)(unsigned)x * crop.width / (unsigned)image.width;
            unsigned sy = crop.y + (uint64_t)(unsigned)y * crop.height / (unsigned)image.height;
            if (sx >= sw) sx = sw - 1;
            if (sy >= sh) sy = sh - 1;
            sum += ui_contrast_gray(gray[sy * sw + sx]);
            ++count;
        }
    }
    return sum < count * 145;
}
static bool shelf_slot_white_edge(const shelf_cover_slot_t *cover, EpdRect image) {
    return app_settings_main_fast_refresh() && s_view == SHELF && shelf_fast_slot_matches(cover,image)
        ? cover->fast_white_edge
        : cover_favorite_needs_white_edge(cover->gray,image,cover->width,cover->height);
}
static bool shelf_cover_white_edge(int row, EpdRect image) {
    if (s_view == SHELF && s_shelf_page_cached) return (book_shelf_page_favorite_edges() & (1u << row)) != 0;
    return shelf_cover_frame_ready() && shelf_slot_white_edge(&s_covers[row], image);
}
static void draw_shelf_cover_favorite(uint8_t *fb,int row,EpdRect image,bool favorite) {
    if(!favorite)return;
    bool list=s_view==SHELF&&shelf_display_style()==5;
    const int x=image.x+(list?5:10),y=image.y,w=list?12:24,h=list?16:31,notch=list?4:9;
    bool edge=list||shelf_cover_white_edge(row,image);
    for(int halo=edge?1:0;halo>=0;--halo)for(int py=0;py<h;++py)for(int px=0;px<w;++px){
        bool inside=py<h-notch||px<(h-py)*w/(2*notch)||px>=w-(h-py)*w/(2*notch);
        if(!inside)continue;
        if(halo)for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx){
            int tx=x+px+dx,ty=y+py+dy;
            if(tx>=image.x&&tx<image.x+image.width&&ty>=image.y&&ty<image.y+image.height)epd_draw_pixel(tx,ty,255,fb);
        }else epd_draw_pixel(x+px,y+py,0,fb);
    }
}
static void draw_shelf_cover_art(uint8_t *fb, EpdRect image, int row, const shelf_entry_t *book,
                                 const shelf_cover_slot_t *cover, bool artwork, bool cached) {
    const bool rounded = s_view == SHELF && (s_category_menu || shelf_display_style() == 6);
    if (!rounded) ui_root_shadow(fb, image, 2);
    ui_book_cover_corners_t corners;
    if (rounded) ui_book_cover_begin(fb, image, &corners);
    ui_fill_rect_fast(image, UI_GRAY_LIGHT, fb);
    const bool copied = cached &&
        book_shelf_page_copy_cover(fb, (unsigned)row, ui_rotate_rect_to_fb(image));
    bool preserve_art = false;
    if (copied) {
        // 未遮挡原图保留按下抽出效果，挡板仍留在原位。/ Unobscured pixels preserve lifting while rails stay put.
    } else if (rounded && (!artwork || cover->generated ||
                           (!cover->gray && !cover->fast_bits))) {
        ui_book_cover_placeholder(fb, image, book->path, book->name);
    } else if (artwork && app_settings_main_fast_refresh() && s_view==SHELF && shelf_fast_slot_matches(cover,image)) {
        ui_blit_mono_bitmap(fb,image,cover->fast_bits,SHELF_FAST_COVER_STRIDE);
        if (app_settings_night_mode() && !cover->generated)
            preserve_art = !ui_cover_is_light(cover->fast_bits, SHELF_FAST_COVER_STRIDE, true,
                (book_crop_t){.width = image.width, .height = image.height});
    } else if (artwork && cover->gray) {

        const uint8_t *gray = cover->gray;
        // 机身缩略图保留原图比例，每行长度由解码结果决定。
        // Internal thumbnails keep their aspect ratio, so use the decoded width as the row stride.
        const unsigned frame_width = (unsigned)image.width, frame_height = (unsigned)image.height;
        const unsigned sw = cover->width, sh = cover->height;
        const book_crop_t crop = book_cover_crop(sw, sh, frame_width, frame_height);
        if (app_settings_night_mode() && !cover->generated)
            preserve_art = !ui_cover_is_light(gray, sw, false, crop);
        unsigned sample_x[SHELF_FAST_COVER_WIDTH];
        uint8_t tones[256];
        const bool sampled=image.width<=SHELF_FAST_COVER_WIDTH;
        const bool binary=app_settings_main_fast_refresh()&&s_view==SHELF;
        if(sampled)for(int x=0;x<image.width;++x)sample_x[x]=crop.x+(uint64_t)(unsigned)x*crop.width/frame_width;
        for(unsigned v=0;v<256;++v)tones[v]=ui_contrast_gray((uint8_t)v);
        for (int y = 0; y < image.height; ++y) {
            const int sy = (int)(crop.y + (uint64_t)(unsigned)y * crop.height / frame_height);
            for (int x = 0; x < image.width; ++x) {
                const unsigned sx = sampled?sample_x[x]:crop.x+(uint64_t)(unsigned)x*crop.width/frame_width;
                const uint8_t tone = tones[gray[sy * sw + sx]];
                epd_draw_pixel(image.x + x, image.y + y,
                               binary
                                   ? ui_image_dither_cover_bw((tone>>4)*17u, image.x + x, image.y + y)
                                   : ui_image_dither_gray(tone, image.x + x, image.y + y), fb);
            }
        }
    } else {
        char title[80]; copy_text(title, sizeof(title), book->name);
        char *dot = strrchr(title, '.'); if (dot) *dot = 0;
        fit_text(title, 26, image.width - 22);
        ui_text_vc(fb, image.x + image.width / 2, image.y + image.height / 2, 26,
                   title, EPD_DRAW_ALIGN_CENTER, false);
    }
    if (preserve_art) {
        const EpdRect physical = ui_rotate_rect_to_fb(image);
        ui_night_invert_rows(fb, epd_width() / 2, physical.x, physical.y, physical.width, physical.height);
    }
    if (rounded) {
        if (!copied) ui_book_cover_end(fb, image, &corners);
        if (app_settings_main_fast_refresh())
            ui_acrylic_bw_rect(fb, (EpdRect){image.x, image.y, image.width + 6, image.height + 4});
    }
}
static void draw_shelf_cover(uint8_t* fb, EpdRect card, int row, const shelf_entry_t *book, bool favorite) {
    EpdRect image = shelf_cover_image(row);
    image.y += card.y - row_rect(row).y;
    draw_shelf_cover_art(fb, image, row, book, &s_covers[row], shelf_cover_frame_ready(),
                        s_view == SHELF && s_shelf_page_cached);
    draw_shelf_cover_favorite(fb, row, image, favorite);
}
static EpdRect paint_list_cover_feedback(app_ctx_t *ctx, int row) {
    EpdRect image = shelf_cover_image(row);
    EpdRect area = image;
    area.y -= SHELF_LIST_BOUNCE_PX;
    area.height += SHELF_LIST_BOUNCE_PX;
    // 封面右2/下6像素的阴影也随上弹擦净，避免快刷留下旧边缘。
    // Include the2px right/6px lower shadow so fast bounce does not retain old cover edges.
    area.width += 2;area.height += 6;
    // 两位置均位于白色列表卡片内；不清整行，也不绘制额外反馈框。
    // Both positions stay within the white list card; never clear a whole row or add a feedback frame.
    ui_fill_rect_fast(area, UI_GRAY_WHITE, ctx->fb);
    EpdRect card = row_rect(row);
    if (s_pressed_control == row) card.y -= SHELF_LIST_BOUNCE_PX;
    int index = ctx->leaf * shelf_rows() + row;
    if (index >= 0 && index < s_visible_count)
        draw_shelf_cover(ctx->fb, card, row, &s_shelf[index], s_shelf[index].favorite);
    return area;
}
static void draw_list_title(uint8_t *fb,const char *name,int top,int width) {
    char title[260];const int px=ttf_em_height_px(26);
    copy_text(title,sizeof(title),name);
    // 按UTF-8字符计数，保留最多13字；...及右侧真实信息都计入像素边界。
    // Keep up to13 UTF-8 characters; dots and actual right-hand metadata share the pixel budget.
    size_t used=0;unsigned count=0;
    while(title[used]&&count<13){
        ++used;while(((unsigned char)title[used]&0xc0)==0x80)++used;
        ++count;
    }
    if(title[used])memcpy(title+used,"...",4);
    if(ui_text_fixed_width_px(px,title)>width){
        do{
            if(used){--used;while(used&&((unsigned char)title[used]&0xc0)==0x80)--used;}
            memcpy(title+used,"...",4);
        }while(used&&ui_text_fixed_width_px(px,title)>width);
    }
    ui_text_fixed_vc(fb,120,top+22,px,title,EPD_DRAW_ALIGN_LEFT,false);
}
static void draw_list_row(uint8_t *fb,int row,const shelf_entry_t *item) {
    EpdRect card=row_rect(row);
    ui_fill_round_rect(fb, (EpdRect){106, card.y + 4, 542, 86}, 18, 0xf0);
    unsigned progress=item->has_progress?item->pct:0;if(progress>100)progress=100;
    char label[16],current[16],suffix[32];
    snprintf(label,sizeof(label),"%u%%",progress);
    // 使用真实阅读分段编号；没有可用索引时不推算总章节数。
    // Use actual reader chapter IDs; never infer a total when the index is unavailable.
    if(item->has_progress&&item->chapters&&item->chapter>=item->chapters)
        copy_text(current,sizeof(current),"—");
    else snprintf(current,sizeof(current),"%u",item->has_progress?(unsigned)item->chapter+1:0);
    if(item->chapters)snprintf(suffix,sizeof(suffix)," / %u 章",(unsigned)item->chapters);
    else copy_text(suffix,sizeof(suffix)," / — 章");
    int current_width=ui_text_fixed_width_px(22,current),suffix_width=ui_text_fixed_width_px(22,suffix);
    int chapter_col_width=ui_text_fixed_width_px(22,"00 / 00 章");
    if(current_width+suffix_width>chapter_col_width)chapter_col_width=current_width+suffix_width;
    int bar_width=ui_text_fixed_width_px(24,"100%")+16+chapter_col_width+24;
    EpdRect track={644-bar_width,card.y+60,bar_width,7};
    draw_list_title(fb,item->name,card.y+10,track.x-128);
    char author[128];copy_text(author,sizeof(author),item->author[0]?item->author:"作者未知");
    fit_text(author,20,220);
    ui_text_fixed_ink_vc(fb,120,card.y+63,20,author,EPD_DRAW_ALIGN_LEFT,0x70);
    ui_text_fixed_ink_vc(fb,644-chapter_col_width-16,card.y+32,24,label,EPD_DRAW_ALIGN_RIGHT,UI_GRAY_BLACK);
    ui_text_fixed_ink_vc(fb,644-suffix_width,card.y+32,22,current,EPD_DRAW_ALIGN_RIGHT,UI_GRAY_BLACK);
    ui_text_fixed_ink_vc(fb,644,card.y+32,22,suffix,EPD_DRAW_ALIGN_RIGHT,UI_GRAY_BLACK);
    ui_fill_round_rect(fb,track,3,UI_SURFACE_SHADE(0xc0));
    if(progress){
        EpdRect fill={track.x+1,track.y+1,(track.width-2)*(int)progress/100,track.height-2};
        if(fill.width<2)fill.width=2;
        ui_fill_round_rect(fb,fill,2,UI_GRAY_BLACK);
    }
}
static EpdRect shelf_rail_rect(int row, int style) {
    const int top = (s_view == SHELF ? 192 : 224) + row * 282;
    switch (style) {
        case 1: return (EpdRect){36, top + 214, 612, 12};
        case 2: return (EpdRect){20, top + 136, 644, 90};
        case 6: return (EpdRect){20, top + 182, 644, 48};
        default: return (EpdRect){0};
    }
}
static void draw_shelf_rail(uint8_t *fb, int row, bool cache) {
    const int style = shelf_display_style();
    const EpdRect rail = shelf_rail_rect(row, style);
    if (!rail.width) return;
    if (style == 1) {
        ui_fill_rect_fast(rail, 0x30, fb);
        ui_hairline(fb, rail.y, rail.x, rail.width, 0x58);
        ui_hairline(fb, rail.y + rail.height - 1, rail.x, rail.width, 0x10);
    } else {
        draw_shelf_guard(fb, rail, cache ? row : -1);
    }
}
static void draw_shelf_furniture(uint8_t *fb) {
    for (int row = 0; row < 3; ++row) draw_shelf_rail(fb, row, true);
}

// 在现有缩略图队列交回像素时逐张合成，避免依赖通用缓存是否保留原图。
// Compose from thumbnail results as they arrive, independently of shared raster retention.
static void shelf_neighbor_begin(int leaf, bool reclaim) {
#ifdef KIIKO_LOCAL_LATENCY
    if (!ui_root_raw_probe_enabled()) return;
#endif
    if (leaf < 0 || leaf * shelf_rows() >= s_visible_count) return;
    book_shelf_page_key_t key;
    const book_shelf_page_layout_t layout = shelf_page_identity(leaf, &key);
    if (!layout.count || book_shelf_page_memory_ready(key, layout)) return;
    const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    const size_t bytes = (size_t)epd_width() * epd_height() / 2;
    const size_t need = book_shelf_page_prime_required_free(layout, bytes);
    if (!need) return;
    if (heap_caps_get_free_size(caps) < need) {
        if (!reclaim) return;
        ui_root_raw_trim_for_shelf(need);
        if (!book_shelf_page_trim_inactive(need)) return;
    }
    s_neighbor.fb = heap_caps_malloc(bytes, caps);
    if (!s_neighbor.fb) return;
    memset(s_neighbor.fb, 255, bytes);
    if (shelf_display_style() != 5) ui_root_background(s_neighbor.fb);
    s_neighbor.source_key = shelf_library_warm_key();
    s_neighbor.leaf = leaf;
    s_neighbor.count = layout.count;
    s_neighbor.covers = s_neighbor.edges = 0;
    s_neighbor.rail = 0;
    s_neighbor.staged = s_neighbor.has_artwork = false;
    s_neighbor.reclaim = reclaim;
}

static void shelf_neighbor_draw(int index, const shelf_cover_slot_t *cover, bool title_card) {
    if (!s_neighbor.fb || index / shelf_rows() != s_neighbor.leaf) return;
    const int row = index % shelf_rows();
    if (row >= s_neighbor.count || s_neighbor.source_key != shelf_library_warm_key()) {
        shelf_cancel_neighbor();
        return;
    }
    const EpdRect image = shelf_cover_image(row);
    const unsigned bit = 1u << row;
    draw_shelf_cover_art(s_neighbor.fb, image, row, &s_shelf[index], cover, true, false);
    s_neighbor.covers |= bit;
    if (shelf_slot_white_edge(cover, image)) s_neighbor.edges |= bit;
    s_neighbor.has_artwork |= !title_card;
}

static void shelf_neighbor_result(int index, int state, const book_cover_result_t *result) {
    if (!s_neighbor.fb || index / shelf_rows() != s_neighbor.leaf || index >= s_visible_count) return;
    const bool title_card = state == BOOK_COVER_JOB_NO_ARTWORK;
    const bool art = state > 0 && result->pixels && (!result->generated || shelf_is_txt(s_shelf[index].path));
    if ((!title_card && !art) || s_shelf[index].removed || s_shelf[index].size != result->size) {
#ifdef KIIKO_LOCAL_LATENCY
        ESP_LOGI(TAG, "shelf raw skipped leaf=%d row=%d state=%d", s_neighbor.leaf, index % shelf_rows(), state);
#endif
        shelf_cancel_neighbor();
        return;
    }
    const EpdRect image = shelf_cover_image(index % shelf_rows());
    const shelf_cover_slot_t cover = {
        .gray = art && !result->fast ? result->pixels : NULL,
        .fast_bits = art && result->fast ? result->pixels : NULL,
        .width = result->width, .height = result->height, .generated = result->generated,
        .fast_white_edge = result->white_edge, .fast_contrast = app_settings_system_contrast(),
        .fast_phase = (image.x & 3) | ((image.y & 3) << 2),
    };
    shelf_neighbor_draw(index, &cover, title_card);
}

static bool shelf_neighbor_finish_idle(void) {
    if (!s_neighbor.fb || s_neighbor.covers != (1u << s_neighbor.count) - 1) return false;
    book_shelf_page_key_t key;
    const book_shelf_page_layout_t layout = shelf_page_identity(s_neighbor.leaf, &key);
    if (!s_neighbor.has_artwork || s_neighbor.source_key != shelf_library_warm_key() ||
        (s_neighbor.staged && memcmp(&key, &s_neighbor.page_key, sizeof(key)))) {
        shelf_cancel_neighbor();
        return false;
    }
    if (!s_neighbor.staged) {
        const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
        const size_t need = book_shelf_page_prime_required_free(layout, 0);
        if ((!s_neighbor.reclaim && heap_caps_get_free_size(caps) < need) ||
            !book_shelf_page_prime_begin(key, layout)) {
            shelf_cancel_neighbor();
            return false;
        }
        s_neighbor.page_key = key;
        for (int row = 0; row < s_neighbor.count; ++row) book_shelf_page_prime_cover(s_neighbor.fb, row);
        s_neighbor.staged = true;
        return true;
    }
    if (s_neighbor.rail < 3) {
        draw_shelf_rail(s_neighbor.fb, s_neighbor.rail++, false);
        return true;
    }
    if (book_shelf_page_prime_finish(s_neighbor.fb, s_neighbor.edges)) {
#ifdef KIIKO_LOCAL_LATENCY
        ESP_LOGI(TAG, "shelf raw ready leaf=%d covers=%d", s_neighbor.leaf, s_neighbor.count);
#endif
    }
    shelf_cancel_neighbor();
    return true;
}

static EpdRect tool_rect(int i) {
    int x0 = i * UI_LOCK_WIDTH / BOOK_TOOL_COUNT;
    int x1 = (i + 1) * UI_LOCK_WIDTH / BOOK_TOOL_COUNT;
    return (EpdRect){x0, UI_READER_TOOLS_TOP, x1 - x0, UI_LOCK_HEIGHT - UI_READER_TOOLS_TOP};
}
static int leaves(void) {
    if (s_view == TOC) return book_toc_pages(book_navigation_count());
    if (s_view == BOOK_SEARCH) return book_search_pages(&s_book_search, BOOK_TOC_SEARCH_ROWS);
    int count = s_visible_count;
    int rows = shelf_rows();
    return count ? 1 + (count - 1) / rows : 1;
}
static EpdRect shelf_manage_rect(void) { return (EpdRect){590, 90, 58, 58}; }
enum { SHELF_PAGER_TOP = 1020, SHELF_PAGER_CENTER = 303 };
static EpdRect shelf_pager_area(void) { return ui_number_pager_area(SHELF_PAGER_CENTER, SHELF_PAGER_TOP); }
static EpdRect shelf_search_rect(void) {
    return ui_number_pager_rect(shelf_pager_area(), UI_NUMBER_PAGER_SLOTS);
}
static EpdRect shelf_search_clear_rect(void) {
    return ui_number_pager_rect(shelf_pager_area(), UI_NUMBER_PAGER_SLOTS + 1);
}
static bool shelf_pager_circle_hit(EpdRect circle, int x, int y) {
    if (!ui_rect_hit(circle, x, y)) return false;
    const int radius = circle.width / 2;
    const int dx = x - circle.x - radius, dy = y - circle.y - radius;
    return dx * dx + dy * dy <= radius * radius;
}
enum { SHELF_RING_X = UI_LOCK_WIDTH / 2, SHELF_RING_Y = 580 };
static bool s_shelf_ring_drawn, s_shelf_ring_presented, s_shelf_ring_animated;

static void draw_shelf_loading(uint8_t *fb) {
    ui_text_fixed_ink_vc(fb, SHELF_RING_X, SHELF_RING_Y - 62, 27, "正在载入书架", EPD_DRAW_ALIGN_CENTER, 0x40);
    ui_loading_ring_draw(fb, SHELF_RING_X, SHELF_RING_Y, UI_LOADING_RING_RADIUS,
                         shelf_display_style() == 5 ? UI_GRAY_WHITE : UI_ROOT_GRAY,
                         s_shelf_ring_animated ? UI_LOADING_RING_STEPS : 0);
}

static EpdRect shelf_cover_refresh_rect(int slot) {
    EpdRect image = shelf_cover_image(slot);
    // Include the existing shadow and the binary cover edge.
    image.width += 6;
    image.height += 6;
    return image;
}

_Static_assert(PICO_UI_RECT_LIMIT >= BOOK_GRID_ROWS + 3 + 2, "cover, rail, pager and loading regions must fit");

static unsigned shelf_refresh_rects(EpdRect areas[PICO_UI_RECT_LIMIT], unsigned covers, bool page) {
    const int style = shelf_display_style();
    unsigned count = 0;
    for (int slot = 0; slot < shelf_rows(); ++slot) {
        if (!(covers & (1u << slot))) continue;
        if (page && style == 5) {
            // A list page also replaces the book title and progress card.
            areas[count++] = row_rect(slot);
        } else {
            areas[count++] = s_view == SHELF ? shelf_cover_refresh_rect(slot) : row_rect(slot);
        }
    }
    if (s_view == SHELF && style != 5) {
        for (int rail = 0; rail < 3; ++rail) {
            if (!(covers & (7u << (3 * rail)))) continue;
            const EpdRect area = shelf_rail_rect(rail, style);
            if (area.width) areas[count++] = area;
        }
    }
    if (page) {
        areas[count++] = shelf_pager_area();
        if (s_shelf_ring_drawn || s_shelf_ring_presented)
            areas[count++] = (EpdRect){SHELF_RING_X - 130, SHELF_RING_Y - 94, 260, 130};
    }
    return count;
}

static bool shelf_loading_has_input(void *context) {
    return app_touch_input_pending(context);
}

// 静态整页与实时信息分层；不在绘图中读写文件。/ Split static artwork and live information; no file IO while painting.
static void draw_shelf_page_artwork(app_ctx_t *ctx,uint8_t *fb) {
    s_shelf_read_ready = false;
    const bool lifting=s_pressed_control>=0&&s_pressed_control<shelf_rows();
    const bool restored=!lifting&&s_shelf_page_cached&&book_shelf_page_restore(fb);
    if(!restored){
        bool complete=s_shelf_page_cache_allowed&&!lifting&&!s_shelf_page_loading&&!s_cover_pending_mask;
        unsigned edges=0;
        bool has_artwork = false;
        for(int row=0;row<shelf_rows();++row){
            int i=ctx->leaf*shelf_rows()+row;if(i>=s_visible_count)break;
            EpdRect r=row_rect(row);
            if(s_pressed_control==row)r.y-=shelf_display_style()==5?SHELF_LIST_BOUNCE_PX:SHELF_BOOK_LIFT_PX;
            draw_shelf_cover(fb,r,row,&s_shelf[i],false);
            bool artwork = (s_covers[row].gray || s_covers[row].fast_bits) &&
                           (!s_covers[row].generated || shelf_is_txt(s_shelf[i].path));
            has_artwork |= artwork;
            const bool title_card = (s_shelf_no_artwork_mask & (1u << row)) != 0;
            complete = complete && !s_shelf[i].removed && (artwork || title_card);
            if(shelf_cover_white_edge(row,shelf_cover_image(row)))edges|=1u<<row;
        }
        complete = complete && has_artwork;
        const bool staged=complete&&!s_shelf_page_cached&&book_shelf_page_stage_covers(fb);
        draw_shelf_furniture(fb);
        if(staged)s_shelf_page_cached=book_shelf_page_capture(fb,edges,ctx->now_ms);
    }
    for(int row=0;row<shelf_rows();++row){
        int i=ctx->leaf*shelf_rows()+row;if(i>=s_visible_count)break;
        EpdRect image=shelf_cover_image(row);
        if(s_pressed_control==row)image.y-=shelf_display_style()==5?SHELF_LIST_BOUNCE_PX:SHELF_BOOK_LIFT_PX;
        draw_shelf_cover_favorite(fb,row,image,s_shelf[i].favorite);
        if(shelf_display_style()==5)draw_list_row(fb,row,&s_shelf[i]);
        else draw_cover_progress(fb,image,s_shelf[i].has_progress?s_shelf[i].pct:0);
    }
}
static int shelf_order_mode(void);
static bool shelf_order_desc(void);
static const char*shelf_order_label(void){static const char*const labels[]={"书名排序","最近阅读","添加时间","阅读进度"};return labels[shelf_order_mode()];}
static void draw_shelf_order_button(uint8_t *fb,EpdRect r,int control) {
    bool pressed=s_pressed_control==control,compact=control==115;
    if(pressed)ui_draw_pressed_round_rect(fb,r,14);
    else ui_fill_round_rect(fb,r,14,UI_SURFACE_SHADE(0xe8));
    ui_text_box(fb,(EpdRect){r.x+(compact?8:10),r.y+4,r.width-(compact?34:42),r.height-8},compact?20:24,shelf_order_label(),EPD_DRAW_ALIGN_CENTER,false);
    ui_draw_icon(fb,r.x+r.width-(compact?18:19),r.y+r.height/2,compact?18:21,
        s_sort_menu?UI_ICON_CHEVRON_UP:UI_ICON_CHEVRON_DOWN,0x30);
}
static void draw_shelf_header_button(uint8_t *fb) {
    const EpdRect r = shelf_manage_rect();
    ui_fill_round_rect(fb, r, 29, ui_main_module_gray());
    ui_draw_icon(fb, r.x + r.width / 2, r.y + r.height / 2, 31, UI_ICON_LIBRARY_BIG, UI_GRAY_BLACK);
}
// 图标和搜索文字共用点击区；无外框，按下下沉，筛选激活时以细下划线提示。
// Share the icon/text hit area without a frame; inset on press and underline an active query.
static void draw_shelf_search_button(uint8_t *fb) {
    const EpdRect search = shelf_search_rect();
    ui_fill_round_rect(fb, search, search.height / 2, UI_MAIN_MODULE_GRAY);
    ui_draw_icon(fb, search.x + search.width / 2, search.y + search.height / 2, 28, UI_ICON_SEARCH, UI_GRAY_BLACK);
    if (s_query[0]) {
        const EpdRect clear = shelf_search_clear_rect();
        ui_fill_round_rect(fb, clear, clear.height / 2, UI_MAIN_MODULE_GRAY);
        ui_draw_icon(fb, clear.x + clear.width / 2, clear.y + clear.height / 2, 28, UI_ICON_X, UI_GRAY_BLACK);
    }
}

static void draw_shelf_pager(uint8_t *fb, int page, int pages) {
    ui_number_pager_draw(fb, shelf_pager_area(), page, pages, -1);
    draw_shelf_search_button(fb);
}
static bool shelf_main_key(app_ctx_t *ctx,int key,app_redraw_t *redraw) {
    if(s_view!=SHELF || s_sort_menu || s_clear_confirm || s_batch_confirm)return false;
    if(key==UI_KEY_2){
        s_shelf_key_mode=!s_shelf_key_mode;s_shelf_key_delta=s_shelf_key_pressed=0;
        *redraw = s_category_menu ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
        s_category_menu = false;
        return true;
    }
    if(!s_shelf_key_mode || (key!=UI_KEY_1 && key!=UI_KEY_3))return false;
    int dir=key==UI_KEY_1?-1:1;
    s_shelf_key_pressed=dir;s_shelf_key_delta+=dir;
    if(s_shelf_key_delta>8)s_shelf_key_delta=8;
    if(s_shelf_key_delta< -8)s_shelf_key_delta= -8;
    s_shelf_key_until=ctx->now_ms+35;
    *redraw = APP_REDRAW_NONE;
    return true;
}
static app_redraw_t shelf_turn_page(app_ctx_t *ctx, int direction);
// 页码与设置页一样在有效点击后提交整页灰阶。
// Like Settings, a valid pager tap submits one final gray page.
static bool shelf_pager_event(app_ctx_t *ctx, const ui_gesture_event_t *ev, app_redraw_t *redraw) {
    if (s_view != SHELF || s_category_menu || s_sort_menu || s_clear_confirm || s_batch_confirm) return false;
    if (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R) return false;
    const EpdRect area = shelf_pager_area();
    const int pages = leaves();
    const int page = ui_number_pager_hit(area, ev->x0, ev->y0, ctx->leaf, pages);
    if (page < 0) return false;
    *redraw = APP_REDRAW_NONE;
    if (ev->type == UI_GESTURE_TAP &&
        ui_number_pager_hit(area, ev->x, ev->y, ctx->leaf, pages) == page && !shelf_waiting_for_index())
        *redraw = shelf_turn_page(ctx, page - ctx->leaf);
    return true;
}
static EpdRect import_rect(int index) { return (EpdRect){36, 214 + index * 124, 612, 110}; }
static void clean_filename(char *dst, size_t cap, const char *filename) {
    copy_text(dst, cap, filename);
    char *ext = strrchr(dst, '.');
    if (ext) *ext = 0;
    char *start = dst;
    while (*start == ' ' || *start == '\t') ++start;
    if (start != dst) memmove(dst, start, strlen(start) + 1);
    size_t len = strlen(dst);
    while (len && (dst[len - 1] == ' ' || dst[len - 1] == '\t')) dst[--len] = 0;
}

// 截断必须停在UTF8字符边界。/ Truncation must stop at a UTF8 character boundary.
static void copy_text(char* dst, size_t cap, const char* src) {
    if (!cap) return;
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n && ((unsigned char)src[n] & 0xc0) == 0x80) --n;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}
static void fit_text(char* text, int px, int width) {
    while (*text && ttf_text_width_px(ui_text_effective_px(px), text) > width) {
        size_t n = strlen(text) - 1;
        while (n && ((unsigned char)text[n] & 0xc0) == 0x80) --n;
        text[n] = 0;
    }
}

static void fit_fixed_text(char* text, int px, int width) {
    while (*text && ui_text_fixed_width_px(px, text) > width) {
        size_t n = strlen(text) - 1;
        while (n && ((unsigned char)text[n] & 0xc0) == 0x80) --n;
        text[n] = 0;
    }
}

static void reader_footer_strip_number(char *dst, size_t cap, const char *source) {
    char title[128];
    copy_text(title, sizeof(title), source ? source : "");
// name 只被读取，但下面会把字符串字面量赋给它。CI 的 sdkconfig.ci 开了
// CONFIG_COMPILER_WARN_WRITE_STRINGS，字面量因此是 const char[]，赋给 char* 会丢 const 并在
// -Werror 下报错。声明成 const 指针即可。
// name is only read from, but it is assigned a string literal below. CI's sdkconfig.ci enables
// CONFIG_COMPILER_WARN_WRITE_STRINGS, which makes literals const char[], so assigning one to a
// char* discards the qualifier and fails under -Werror. A const pointer is enough.
    const char *name = title;
    while (*name == ' ' || *name == '\t') ++name;
    char *chapter_mark = !strncmp(name, "第", strlen("第")) ? strstr(name, "章") : NULL;
    if (chapter_mark && chapter_mark - name < 24) {
        char *after = chapter_mark + strlen("章");
        while (*after == ' ' || *after == '\t' || *after == ':' || *after == '-' ||
               !strncmp(after, "：", strlen("：")) || !strncmp(after, "、", strlen("、")) ||
               !strncmp(after, "·", strlen("·"))) {
            if (*after == ' ' || *after == '\t' || *after == ':' || *after == '-') ++after;
            else after += strlen("：");
        }
        if (*after) name = after;
    }
    // 无名页不给占位名：底栏只留页码与全书进度。
    // Unnamed pages get no placeholder label; the footer keeps only page and book progress.
    if (!*name || !strcmp(name, "本章") || !strcmp(name, "章节")) name = "";
    copy_text(dst, cap, name);
}
static size_t reader_page_offset(size_t page);
#include "book_reader_chapter.inc"
static void reader_footer_chapter_name(char *dst, size_t cap) {
    char source[128];
    reader_current_chapter(source, sizeof(source));
    reader_footer_strip_number(dst, cap, source);
}
static uint32_t chapter_end(void) {
    return s_chapter + 1 < book_chapter_count()
        ? book_chapter_byte_offset(s_chapter + 1) : book_total_bytes();
}
static size_t reader_page_offset(size_t page) {
    size_t off = book_layout_page_start_offset(page);
    if (s_jump_offset != SIZE_MAX && page == s_jump_page && s_jump_offset > off)
        off = s_jump_offset;
    return off;
}
static size_t reader_saved_offset(size_t page) {
    return s_part_base + reader_page_offset(page);
}
static unsigned percent(size_t page) {
    uint32_t total = book_total_bytes();
    if (!total) return 0;
    if (!s_part_more && s_chapter + 1 == book_chapter_count() && page + 1 == book_layout_page_count()) return 100;
    uint32_t off = book_position_bytes(book_chapter_byte_offset(s_chapter), chapter_end(),
                                       reader_page_offset(page), s_text_len);
    if (s_part_more || s_part_base) {
        uint32_t start = book_chapter_byte_offset(s_chapter);
        off = book_position_bytes(start + s_part_begin, start + s_part_end, reader_page_offset(page), s_text_len);
    }
    return (unsigned)((uint64_t)off * 100 / total);
}
static pending_progress_t* pending_find(const char* path) {
    for (pending_progress_t* p = s_pending; p; p = p->next) if (!strcmp(p->path, path)) return p;
    return NULL;
}
static int layout_name(uint8_t* fb, const char* name, int y, bool draw);
static EpdRect manage_panel(void) {
    int height = layout_name(NULL, s_managed.name, 0, false) + 495;
    return (EpdRect){UI_MARGIN - 16, 190 + (876 - height) / 2, ui_content_width() + 32, height};
}
static EpdRect manage_rect(int index, int count) {
    EpdRect panel = manage_panel();
    return ui_row_rect(index, count, panel.y + panel.height - 94, 76);
}
// 选择模式四格操作栏；前三项仍需二次确认。
// Four selection-mode actions; the first three still require confirmation.
static EpdRect batch_rect(int id) {
    return ui_book_manage_action(id);
}
static EpdRect manage_back_rect(void) { return (EpdRect){534, 80, 114, 58}; }
static EpdRect bulk_filter_rect(int id) {
    return id==0?ui_book_manage_layout():id==1?ui_book_manage_sort():ui_book_manage_search();
}
static EpdRect search_rect(int id) {
    if (id < 40) {
        int width = (ui_content_width() - 54) / 10;
        return (EpdRect){UI_MARGIN + id % 10 * (width + 6), 388 + id / 10 * 100, width, 88};
    }
    if (id < 43) return ui_row_rect(id - 40, 3, 808, 80);
    return ui_bar_rect(id - 43, 2);
}
static size_t selected_count(void) {
    if(s_import_candidates)return book_import_choice_count();
    size_t selected = 0;
    for (int i = 0; i < s_count; ++i) if (s_shelf[i].selected) ++selected;
    return selected;
}
static void clear_selection(void) {
    for (int i = 0; i < s_count; ++i) s_shelf[i].selected = false;
}
static void toggle_selection(int index) {
    if(index<0||index>=s_visible_count)return;
    shelf_entry_t *item=&s_shelf[index];
    if(s_import_candidates){
        if(item->shelved||book_import_selection(item->path)==BOOK_IMPORT_COVERED)return;
        if(book_import_select(item->path,item->is_dir,book_import_selection(item->path)!=BOOK_IMPORT_EXPLICIT)!=ESP_OK)copy_text(s_batch_message,sizeof(s_batch_message),"选择过多，请分批导入");
        library_restore_import_selection();
    }else if(!item->is_dir)item->selected=!item->selected;
}

static bool search_is_book_mode(void) {
    return s_search_parent == TOC || s_search_parent == BOOK_SEARCH;
}
static EpdRect search_preview_panel_rect(void) {
#if KIIKO_S31_SINGLE_READER
    return (EpdRect){20, 1094, 644, 96};
#else
    return (EpdRect){20, reader_immersive() ? 1094 : 1066, 644, 96};
#endif
}
static EpdRect search_preview_back_rect(void) {
    EpdRect bar = search_preview_panel_rect();
    return (EpdRect){36, bar.y + 16, 298, 64};
}
static EpdRect search_preview_commit_rect(void) {
    EpdRect bar = search_preview_panel_rect();
    return (EpdRect){350, bar.y + 16, 298, 64};
}
static void book_search_clear_state(void) {
    book_search_reset(&s_book_search);
    s_book_search_query[0] = 0;
    s_book_search_page = 0;
    s_search_preview = false;
    s_search_origin.valid = false;
    s_search_preview_banner[0] = 0;
}
static void book_search_open_input(book_view_t parent) {
    s_pressed_control = -1;
    book_search_stop(&s_book_search);
    s_search_parent = parent;
    memcpy(s_search_draft, s_book_search_query, sizeof(s_book_search_query));
    ui_text_edit_init(&s_search_input, s_search_draft, sizeof(s_search_draft));
    ui_keyboard_begin(&s_search_input, false);
    s_view = SEARCH;
}

static void search_begin(void) {
    s_pressed_control=-1;
    s_shelf_key_mode=false;s_shelf_key_delta=s_shelf_key_pressed=0;
    s_search_parent = s_view;
    memcpy(s_search_draft, s_query, sizeof(s_query));
    ui_text_edit_init(&s_search_input, s_search_draft, sizeof(s_search_draft));
    ui_keyboard_begin(&s_search_input, false);
    s_view = SEARCH;
}
// 用户2026-11-23：已上架书籍同时按书名和作者搜索；目录与导入视图仍只按文件名。
// User 2026-11-23: enrolled books match the query by title or author; directory and import views keep filenames only.
static bool shelf_search_match_query(const char *name, const char *author, const char *query) {
    return read_pico_search_match(name, query) ||
        (query[0] && author && author[0] && read_pico_search_match(author, query));
}

static bool shelf_search_match(const char *name, const char *author) {
    return shelf_search_match_query(name, author, s_query);
}

static bool shelf_scope_matches(const shelf_entry_t *item) {
    return shelf_category_matches(item->path) &&
        (s_filter == 0 || (s_filter == 1 && !item->is_flash) || (s_filter == 2 && item->is_flash));
}

static int shelf_jump_page_count(const char *query) {
    int matches = s_visible_count;
    if (strcmp(query, s_query)) {
        matches = 0;
        for (int i = 0; i < s_count; ++i) {
            const shelf_entry_t *item = &s_shelf[i];
            if (shelf_scope_matches(item) && shelf_search_match_query(item->name, item->author, query)) ++matches;
        }
    }
    const int rows = shelf_rows_for_query(query);
    return (matches + rows - 1) / rows;
}

static int shelf_jump_parse(const char *digits, int pages) {
    int number = 0;
    for (const char *p = digits; *p; ++p) {
        const int digit = *p - '0';
        if (digit < 0 || digit > 9 || number > pages / 10 || (number == pages / 10 && digit > pages % 10)) return 0;
        number = number * 10 + digit;
    }
    return number;
}
static void refresh_search_matches(void) {
    for (int i = 0; i < s_count; ++i){
        const char *name=s_shelf[i].name;
        if(s_import_candidates||s_manage_books){const char *base=strrchr(s_shelf[i].path,'/');name=base?base+1:s_shelf[i].path;
            s_shelf[i].search_match=read_pico_search_match(name,s_query);continue;}
        s_shelf[i].search_match=shelf_search_match(name,s_shelf[i].author);
    }
}
static void search_finish(app_ctx_t* ctx, bool apply) {
    ui_keyboard_end();
    if (search_is_book_mode()) {
        if (apply) {
            const char *start = s_search_draft;
            while (*start && ((uint8_t)*start <= 0x20u)) ++start;
            size_t len = strlen(start);
            while (len && ((uint8_t)start[len - 1] <= 0x20u)) --len;
            if (len) {
                if (len >= sizeof(s_book_search_query)) len = sizeof(s_book_search_query) - 1;
                while (len && ((uint8_t)start[len] & 0xc0u) == 0x80u) --len;
                memcpy(s_book_search_query, start, len);
                s_book_search_query[len] = 0;
                s_book_search_page = 0;
                s_book_search_paint_ms = ctx->now_ms;
                (void)book_search_start(&s_book_search, s_book_search_query);
                set_reader_view(BOOK_SEARCH);
            } else {
                s_view = s_search_parent;
            }
        } else {
            s_view = s_search_parent;
        }
        memset(s_search_draft, 0, sizeof(s_search_draft));
        ui_text_edit_init(&s_search_input, s_search_draft, sizeof(s_search_draft));
        return;
    }
    s_view = s_search_parent;
    if (apply) {
        memcpy(s_query, s_search_draft, sizeof(s_query));
        refresh_search_matches();
        clear_selection();
        sort_shelf(ctx);
        s_batch_message[0] = 0;
    }
    memset(s_search_draft, 0, sizeof(s_search_draft));
    ui_text_edit_init(&s_search_input, s_search_draft, sizeof(s_search_draft));
}

static app_redraw_t shelf_search_jump_begin(void) {
    ui_keyboard_end();
    s_shelf_jump_pages = shelf_jump_page_count(s_search_draft);
    s_shelf_jump_digits[0] = 0;
    s_shelf_jump_error = false;
    s_view = SHELF_JUMP;
    return APP_REDRAW_PAGE;
}

static app_redraw_t shelf_search_jump_back(void) {
    ui_keyboard_begin(&s_search_input, false);
    s_view = SEARCH;
    return APP_REDRAW_PAGE;
}

static app_redraw_t shelf_search_clear(app_ctx_t* ctx) {
    if(!s_query[0])return APP_REDRAW_NONE;
    s_pressed_control=-1;
    s_shelf_key_mode=false;s_shelf_key_delta=s_shelf_key_pressed=0;
    s_query[0]=0;refresh_search_matches();clear_selection();sort_shelf(ctx);
    s_batch_message[0]=0;
    return APP_REDRAW_PAGE;
}

static bool pending_reserve(const char* path) {
    if (pending_find(path)) return true;
    pending_progress_t* p = heap_caps_malloc(sizeof(*p), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = malloc(sizeof(*p));
    if (!p) return false;
    memset(p, 0, sizeof(*p));
    copy_text(p->path, sizeof(p->path), path);
    // 阅读页内注册；传书 HTTP 尚未启动，退出后也不注销失败项。
    // Register in reading before transfer HTTP starts; failed records survive page exit.
    p->watch = book_progress_watch_create(path);
    if (!p->watch) { free(p); return false; }
    pending_progress_t** tail = &s_pending;
    while (*tail) tail = &(*tail)->next;
    *tail = p;
    return true;
}
static bool pending_card_matches(const pending_progress_t *p) {
    uint32_t media, mount;
    return !p->media_bound || (read_pico_sd_cover_identity(&media, &mount) && media == p->media);
}
static bool pending_restore(const char* path, uint32_t size, int64_t modified, book_progress_t* out) {
    pending_progress_t* pending = pending_find(path);
    if (!pending || !pending->dirty || pending->value.file_size != size ||
        pending->modified != modified || !pending_card_matches(pending)) return false;
    *out = pending->value;
    return true;
}
static void pending_discard(const char* path) {
    pending_progress_t** p = &s_pending;
    while (*p) {
        if (!strcmp((*p)->path, path)) {
            pending_progress_t* old = *p;
            *p = old->next;
            if (s_pending_latest == old) s_pending_latest = NULL;
            book_progress_watch_destroy(old->watch);
            free(old);
            break;
        }
        p = &(*p)->next;
    }
    s_save_failed = false;
    for (pending_progress_t* item = s_pending; item; item = item->next) if (item->dirty) s_save_failed = true;
}
static void pending_mark_latest(const char* path) {
    pending_progress_t** item = &s_pending;
    while (*item && strcmp((*item)->path, path)) item = &(*item)->next;
    s_pending_latest = *item;
    if (s_pending_latest) {
        *item = s_pending_latest->next;
        s_pending_latest->next = NULL;
        pending_progress_t** tail = &s_pending;
        while (*tail) tail = &(*tail)->next;
        *tail = s_pending_latest;
    }
    copy_text(s_latest_path, sizeof(s_latest_path), path);
}
static void pending_drop_invalidated(void) {
    pending_progress_t* p = s_pending;
    while (p) {
        pending_progress_t* next = p->next;
        if (book_progress_watch_invalidated(p->watch)) {
            if (p->dirty) s_pending_invalidated = true;
            pending_discard(p->path);
        }
        p = next;
    }
}
static delete_retry_t* delete_retry_find(const char* path) {
    for (delete_retry_t* p = s_delete_retries; p; p = p->next)
        if (!strcmp(p->entry.path, path)) return p;
    return NULL;
}
static bool pending_flush(pending_progress_t* p) {
    if (!p->dirty) return true;
    if (!pending_card_matches(p)) return false;
    if (!p->progress_saved) {
        if (book_progress_save(p->path, &p->value) != ESP_OK) return false;
        p->progress_saved = true;
    }
    // 书架重载可以恢复旧的显示顺序，待保存记录仍属于最后实际打开的书。
    // Shelf reload can restore old display order; keep the write attached to the actual last-opened book.
    if (p == s_pending_latest && (!pending_card_matches(p) || book_progress_set_last_path(p->path) != ESP_OK))
        return false;
    p->dirty = false;
    return true;
}
static bool pending_stage(pending_progress_t *p) {
    if (!p->media_bound || book_progress_watch_invalidated(p->watch) ||
        book_progress_stage(p->path, p->media, p->modified, &p->value, p == s_pending_latest) != ESP_OK)
        return false;
    p->internally_saved = true;
    p->dirty = false;
    return true;
}
static void retry_progress(void) {
    s_save_failed = false;
    bool had_dirty = false;
    pending_progress_t* p = s_pending;
    while (p) {
        pending_progress_t* next = p->next;
        bool dirty = p->dirty;
        had_dirty |= dirty;
        if (s_text && !strcmp(p->path, s_path)) { p = next; continue; }
        if (!pending_flush(p) && !pending_stage(p)) s_save_failed = true;
        else if (strcmp(p->path, s_path)) pending_discard(p->path);
        else if (dirty) s_unsaved = 0;
        p = next;
    }
    if (s_text && (s_unsaved || had_dirty)) save_progress();
    s_save_failed = false;
    for (pending_progress_t* item = s_pending; item; item = item->next) if (item->dirty) s_save_failed = true;
}

/* ---- 管理详情 / Management details ---- */
static int layout_name(uint8_t* fb, const char* name, int y, bool draw) {
    const char* at = name;
    while (*at) {
        char line[256];
        size_t used = 0;
        while (at[used]) {
            unsigned char first = (unsigned char)at[used];
            size_t n = first < 0x80 ? 1 : first < 0xe0 ? 2 : first < 0xf0 ? 3 : 4;
            size_t remain = strlen(at + used);
            if (n > remain) n = 1;
            if (used + n >= sizeof(line)) break;
            memcpy(line + used, at + used, n);
            line[used + n] = 0;
            if (ttf_text_width_px(UI_PX_CAPTION, line) > ui_content_width() && used) break;
            used += n;
        }
        if (!used) break;
        line[used] = 0;
        if (draw) ui_text(fb, UI_MARGIN, y, UI_PX_CAPTION, line, EPD_DRAW_ALIGN_LEFT, false);
        y += 36;
        at += used;
    }
    return y;
}
static int draw_wrapped_name(uint8_t* fb, const char* name, int y) {
    return layout_name(fb, name, y, true);
}
// Native management/keyboard painting is cold; reader frames retain their existing flags.
#if !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif
static void manage_load_excerpt(void) {
    s_managed_excerpt[0] = 0;
    book_progress_t progress;
    if (s_managed.has_progress &&
        book_progress_load_checked(s_managed.path, s_managed.size, &progress) == ESP_OK)
        book_excerpt_load(s_managed.path, progress.chapter, s_managed_excerpt);
}

static void draw_manage(uint8_t* fb) {
    EpdRect panel = manage_panel();
    ui_fill_round_rect(fb, panel, UI_BTN_RADIUS, UI_SURFACE_SHADE(0xe8));
    ui_text(fb, UI_MARGIN, panel.y + 18, UI_PX_BODY,
            s_clear_confirm ? (s_delete_confirm ? "确认删除文件？" : "确认清除进度？") : "图书详情", EPD_DRAW_ALIGN_LEFT, false);
    int y = draw_wrapped_name(fb, s_managed.name, panel.y + 74) + 12;
    char info[96];
    snprintf(info, sizeof(info), "%s · %s · %.2f MB", s_managed.is_flash ? "内置存储" : "TF 卡",
             strrchr(s_managed.name, '.') ? strrchr(s_managed.name, '.') + 1 : "", s_managed.size / 1048576.0);
    ui_text(fb, UI_MARGIN, y, UI_PX_CAPTION, info, EPD_DRAW_ALIGN_LEFT, false);
    snprintf(info, sizeof(info), s_managed.has_progress ? "阅读进度 %u%%" : "尚无阅读进度", s_managed.pct);
    ui_text(fb, UI_MARGIN, y + 44, UI_PX_CAPTION, info, EPD_DRAW_ALIGN_LEFT, false);
    ui_text(fb, UI_MARGIN, y + 88, UI_PX_CAPTION,
            s_managed.is_flash ? "/flash/books" : !strncmp(s_managed.path, "/sdcard/book/", 13) ? "/sdcard/book" : app_settings_books_dir(),
            EPD_DRAW_ALIGN_LEFT, false);
    if (!s_clear_confirm && !s_file_removed && !s_manage_message[0] && s_managed_excerpt[0] &&
        y + 176 < panel.y + panel.height - 270) {
        char excerpt[BOOK_EXCERPT_CAP];
        copy_text(excerpt, sizeof(excerpt), s_managed_excerpt);
        fit_text(excerpt, UI_PX_CAPTION, ui_content_width());
        ui_text(fb, UI_MARGIN, y + 140, UI_PX_CAPTION, excerpt, EPD_DRAW_ALIGN_LEFT, false);
    }
    if (s_manage_message[0]) ui_text(fb, UI_MARGIN, panel.y + panel.height - 270, UI_PX_CAPTION, s_manage_message, EPD_DRAW_ALIGN_LEFT, false);
    if (s_clear_confirm) {
        ui_text(fb, UI_MARGIN, panel.y + panel.height - 142, UI_PX_CAPTION, s_delete_confirm ? "删除后文件无法恢复" : "仅清阅读进度，保留图书文件", EPD_DRAW_ALIGN_LEFT, false);
        draw_control(fb, manage_rect(0, 2), "取消", 300);
        draw_control(fb, manage_rect(1, 2), s_delete_confirm ? "确认删除" : "确认清除", 301);
    } else if (s_file_removed) {
        draw_control(fb, manage_rect(0, 2), "返回", 400);
        draw_control(fb, manage_rect(1, 2), "重试清理", 403);
    } else {
        draw_control(fb, (EpdRect){UI_MARGIN, panel.y + panel.height - 190, ui_content_width(), 68}, "前往文件管理重命名", 404);
        draw_control(fb, manage_rect(0, 3), "返回", 400);
        draw_control(fb, manage_rect(1, 3), "清进度", 401);
        draw_control(fb, manage_rect(2, 3), "删除文件", 402);
    }
}

static void editor_start(void) {
    free(s_editor_cover);
    bool pending = false;
    s_editor_cover = load_cover_gray(s_managed.path, s_managed.name, "", false, &pending);
    copy_text(s_editor_title, sizeof(s_editor_title), s_managed.name);
    ui_text_edit_init(&s_editor_input, s_editor_title, sizeof(s_editor_title));
    s_editor_notice[0] = 0;
    ui_keyboard_begin(&s_editor_input, false);
    s_view = EDIT;
}



static void draw_editor(uint8_t* fb) {
    ui_clear_page(fb);
    ui_nav_status(fb);
    ui_nav_back(fb, 36, 79);
    ui_text_vc(fb, UI_LOCK_WIDTH / 2, 107, 31, "编辑书籍", EPD_DRAW_ALIGN_CENTER, false);
    ui_text_vc(fb, 646, 107, 26, "完成", EPD_DRAW_ALIGN_RIGHT, false);
    ui_hairline(fb, 133, 36, 612, UI_GRAY_LIGHT);
    EpdRect cover = {36, 175, 112, 152};
    ui_fill_rect_fast(cover, UI_GRAY_LIGHT, fb);
    if (s_editor_cover) {

        for (int y = 0; y < cover.height; ++y) {
            for (int x = 0; x < cover.width; ++x) {
                const uint8_t tone = ui_contrast_gray(
                    s_editor_cover[(y * BOOK_COVER_H / cover.height) * BOOK_COVER_W +
                                   x * BOOK_COVER_W / cover.width]);
                epd_draw_pixel(cover.x + x, cover.y + y,
                    ui_image_dither_gray(tone, cover.x + x, cover.y + y), fb);
            }
        }
    } else {
        char title[80]; copy_text(title, sizeof(title), s_managed.name);
        fit_text(title, 22, cover.width - 16);
        ui_text_vc(fb, cover.x + cover.width / 2, cover.y + cover.height / 2, 22, title, EPD_DRAW_ALIGN_CENTER, false);
    }
    ui_draw_round_rect(fb, cover, 0, UI_GRAY_BLACK);
    char title[128]; copy_text(title, sizeof(title), s_managed.name);
    fit_text(title, 30, 460);
    ui_text(fb, 174, 192, 30, title, EPD_DRAW_ALIGN_LEFT, false);
    ui_text(fb, 174, 244, 22, "只修改书架显示名称", EPD_DRAW_ALIGN_LEFT, false);
    ui_hairline(fb, 356, 36, 612, UI_GRAY_LIGHT);
    ui_text(fb, 36, 378, 24, "书名", EPD_DRAW_ALIGN_LEFT, false);
    EpdRect field = {36, 424, 612, 83};
    ui_keyboard_draw_field(fb, &s_editor_input, field, 31, false, NULL);
    if (s_editor_notice[0]) ui_text_fixed_vc(fb, 36, 530, 22, s_editor_notice, EPD_DRAW_ALIGN_LEFT, false);
    ui_keyboard_draw(fb, UI_SYSTEM_KEYBOARD_TOP);
}
static const EpdRect s_search_jump_button = {468, 392, 180, 66};

static void draw_search(uint8_t* fb) {
    const bool book_mode = search_is_book_mode();
    ui_clear_page(fb); ui_nav_status(fb);
    ui_nav_back(fb, 36, 79);
    ui_text_vc(fb, 342, 107, 34, book_mode ? "全书搜索" : "搜索图书", EPD_DRAW_ALIGN_CENTER, false);
    ui_text_vc(fb, 646, 107, 25, "搜索", EPD_DRAW_ALIGN_RIGHT, false);
    ui_keyboard_draw_field(fb, &s_search_input, (EpdRect){UI_MARGIN, 200, ui_content_width(), 88}, UI_PX_BODY, false, NULL);
    ui_text_fixed_vc(fb, 36, 337, 23,
                     book_mode ? "输入关键词搜索全书章节标题与正文" : "可输入中文、完整拼音、首字母或英文",
                     EPD_DRAW_ALIGN_LEFT, false);
    ui_draw_button(fb, (EpdRect){36, 392, 180, 66}, "清空", false);
    if (s_search_parent == SHELF) {
        ui_draw_button(fb, s_search_jump_button, "跳页", false);
    } else if (book_mode) {
        ui_fill_round_rect(fb, s_search_jump_button, UI_BTN_RADIUS, 0x40);
        ui_text_box(fb, ui_inset_rect(s_search_jump_button, 6), 26, "开始搜索", EPD_DRAW_ALIGN_CENTER, true);
    }
    ui_keyboard_draw(fb, UI_SYSTEM_KEYBOARD_TOP);
}
static void draw_import(uint8_t* fb) {
    ui_clear_page(fb);
    ui_nav_status(fb);
    ui_nav_back(fb, 36, 79);
    ui_text_vc(fb, 342, 107, 34, "导入图书", EPD_DRAW_ALIGN_CENTER, false);
    ui_text(fb, 36, 166, 20, "选择导入方式", EPD_DRAW_ALIGN_LEFT, false);
    ui_hairline(fb, 207, 36, 612, UI_GRAY_LIGHT);
    static const char *titles[] = {"选择 books 书籍", "浏览 TF 卡", "WiFi 传书", "热点传书", "USB 读卡", "阅星瞳APP导入"};
    static const char *details[] = {
        "选择部分已有书籍加入书架", "查看目录，打开或管理已有图书", "手机与墨水屏连接同一网络",
        "连接 kiikoread 热点后上传图书", "连接电脑，把图书放入 books 文件夹", "扫码绑定，下载书籍、字体与壁纸"
    };
    for (int i = 0; i < 6; ++i) {
        EpdRect r = import_rect(i);
        ui_fill_round_rect(fb, r, 22, UI_GRAY_WHITE);
        ui_draw_control_frame(fb, r, 22, 0xb0);
        ui_text(fb, r.x + 24, r.y + 25, 27, titles[i], EPD_DRAW_ALIGN_LEFT, false);
        ui_text(fb, r.x + 24, r.y + 68, 19, details[i], EPD_DRAW_ALIGN_LEFT, false);
        ui_text_vc(fb, r.x + r.width - 24, r.y + r.height / 2, 26, "›", EPD_DRAW_ALIGN_RIGHT, false);
    }
    ui_text(fb, 36, 985, 19, "图书放入 books 文件夹后，在书架管理中选择导入。",
            EPD_DRAW_ALIGN_LEFT, false);
    ui_nav_draw_back_hint(fb);
}
static void draw_batch_confirmation(uint8_t* fb) {
    if (!s_batch_confirm) return;
    EpdRect panel = {54, 406, 576, 330};
    ui_fill_round_rect(fb, panel, 25, UI_GRAY_WHITE);
    ui_draw_control_frame(fb, panel, 25, 0x48);
    char title[96];
    const char* verb = s_batch_kind == BATCH_DELETE ? "删除" :
                       s_batch_kind == BATCH_CLEAR ? "清除进度：" : "从书架移除";
    const char* note = s_batch_kind == BATCH_DELETE ? "删除文件不可撤销，失败项可重试" :
                       s_batch_kind == BATCH_CLEAR ? "仅清阅读进度，所有文件保留" :
                       "只移出书架，文件与阅读进度都保留";
    snprintf(title, sizeof(title), "%s %u 本图书？", verb, (unsigned)selected_count());
    ui_text_vc(fb, 342, 477, 28, title, EPD_DRAW_ALIGN_CENTER, false);
    ui_text_vc(fb, 342, 541, 19, note, EPD_DRAW_ALIGN_CENTER, false);
    draw_control(fb, ui_row_rect(0, 2, 620, UI_BTN_H), "取消", 600);
    draw_control(fb, ui_row_rect(1, 2, 620, UI_BTN_H), "确认", 601);
}

#if !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
static EpdRect bulk_pager_area(void) {
    return ui_number_pager_area(342, s_import_candidates ? 1018 : 1006);
}
static EpdRect shelf_sort_menu_rect(int row) {
    return row<0?(EpdRect){378,160,270,382}:(EpdRect){390,172+row*70,246,70};
}
static void draw_shelf_sort_menu(uint8_t *fb) {
    EpdRect panel=shelf_sort_menu_rect(-1);
    ui_fill_round_rect(fb,panel,18,UI_GRAY_WHITE);ui_draw_control_frame(fb,panel,18,0x70);
    const char *labels[]={"最近阅读","添加时间","书名排序","阅读进度"};const int modes[]={1,2,0,3};
    for(int i=0;i<4;++i){
        EpdRect r=shelf_sort_menu_rect(i);bool selected=shelf_order_mode()==modes[i];
        if(selected)ui_fill_round_rect(fb,(EpdRect){r.x,r.y+3,r.width,64},12,UI_SURFACE_SHADE(0xee));
        ui_text_box(fb,(EpdRect){r.x+12,r.y+12,186,46},27,labels[i],EPD_DRAW_ALIGN_LEFT,false);
        if(selected){epd_draw_circle(615,r.y+35,9,0x20,fb);epd_fill_circle(615,r.y+35,4,0x20,fb);}
    }
    ui_hairline(fb,466,402,222,0xd0);
    for(int i=0;i<2;++i){EpdRect r={390+i*124,482,122,46};bool selected=shelf_order_desc()==(i==1);
        ui_fill_round_rect(fb,r,13,selected?UI_GRAY_BLACK:UI_GRAY_WHITE);ui_draw_control_frame(fb,r,13,0x60);
        ui_text_box(fb,ui_inset_rect(r,5),22,i?"降序":"升序",EPD_DRAW_ALIGN_CENTER,selected);
    }
}
static EpdRect bulk_sort_rect(int i) {
    if(i<4)return (EpdRect){60,338+i*92,564,84};
    if(i<6)return (EpdRect){60+(i-4)*290,748,274,66};
    return (EpdRect){60,884,564,72};
}
static int shelf_order_mode(void){return s_shelf_order>=6?3:s_shelf_order<2?s_shelf_order:s_shelf_order<4?s_shelf_order-2:2;}
static bool shelf_order_desc(void){return s_shelf_order==1||s_shelf_order==2||s_shelf_order==5||s_shelf_order==7;}
static void draw_bulk_sort(uint8_t *fb) {
    EpdRect panel={36,230,612,770};ui_fill_round_rect(fb,panel,26,UI_GRAY_WHITE);ui_draw_control_frame(fb,panel,26,0x90);
    ui_text_box(fb,(EpdRect){64,260,548,58},31,"书架排序",EPD_DRAW_ALIGN_LEFT,false);
    ui_text_box(fb,(EpdRect){64,311,548,25},19,"排序依据",EPD_DRAW_ALIGN_LEFT,false);
    const char *labels[]={"名称","最近阅读","添加时间","阅读进度"};
    const char *details[]={"按中文拼音、字母和数字排列","按最后阅读顺序排列","按首次收录顺序排列","按已读百分比排列"};
    for(int i=0;i<4;++i){EpdRect r=bulk_sort_rect(i);
        ui_text_box(fb,(EpdRect){r.x+8,r.y+4,r.width-72,38},27,labels[i],EPD_DRAW_ALIGN_LEFT,false);
        ui_text_box(fb,(EpdRect){r.x+8,r.y+44,r.width-72,30},19,details[i],EPD_DRAW_ALIGN_LEFT,false);
        epd_draw_circle(r.x+r.width-27,r.y+39,13,0x80,fb);if(shelf_order_mode()==i)epd_fill_circle(r.x+r.width-27,r.y+39,7,0x30,fb);
        ui_hairline(fb,r.y+r.height,r.x,r.width,0xd8);
    }
    ui_text_box(fb,(EpdRect){60,714,564,25},19,"排列方向",EPD_DRAW_ALIGN_LEFT,false);
    for(int i=4;i<6;++i){bool active=shelf_order_desc()==(i==5);EpdRect r=bulk_sort_rect(i);
        ui_fill_round_rect(fb,r,18,active?UI_GRAY_BLACK:UI_GRAY_WHITE);ui_draw_control_frame(fb,r,18,UI_GRAY_BLACK);
        ui_text_box(fb,ui_inset_rect(r,8),25,i==4?"升序":"降序",EPD_DRAW_ALIGN_CENTER,active);
    }
    ui_text_box(fb,(EpdRect){60,822,564,54},21,shelf_order_mode()==3?(shelf_order_desc()?"已读百分比高的排在前面":"已读百分比低的排在前面"):shelf_order_mode()==2?(shelf_order_desc()?"最新添加的排在前面":"最早添加的排在前面"):shelf_order_mode()==1?(shelf_order_desc()?"最近读过的排在前面":"较早读过的排在前面"):(shelf_order_desc()?"书名 Z 到 A":"书名 A 到 Z"),EPD_DRAW_ALIGN_CENTER,false);
    EpdRect done=bulk_sort_rect(6);ui_fill_round_rect(fb,done,18,UI_GRAY_BLACK);ui_text_box(fb,ui_inset_rect(done,8),27,"完成",EPD_DRAW_ALIGN_CENTER,true);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif
static bool shelf_hidden_load(const char *path);
static bool shelf_hidden_save(const char *path,bool hidden);
static void library_scan_again(app_ctx_t *ctx);
#include "apps/book_directory_ui.inc"
#include "book_manage_ui.h"
#define SHELF_FILTER_IN_APP
#include "apps/book_library_ui.inc"
#undef SHELF_FILTER_IN_APP
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
static book_progress_t reader_progress(void) {
    return (book_progress_t){
        .file_size = s_file_size, .chapter = (uint16_t)s_chapter,
        .byte_off = (uint32_t)reader_saved_offset(s_page),
        .px = (uint8_t)s_px, .pct = (uint8_t)percent(s_page),
    };
}
static bool save_progress(void) {
    if (!s_text || !s_path[0] || !book_layout_page_count() || s_chapter_display_pending ||
        s_search_preview || s_search_origin.valid) return false;
    s_size_save_after_ms = 0;
    bool was_failed = s_save_failed;
    const book_progress_t p = reader_progress();
    char chapter[128];
    reader_current_chapter(chapter, sizeof(chapter));
    pending_progress_t *pending = pending_find(s_path);
    if (!pending) {
        s_save_failed = true;
        book_ticket_note_position(s_path, &p, chapter, false);
        return false;
    }
    if (pending->value.file_size != p.file_size || pending->value.chapter != p.chapter ||
        pending->value.byte_off != p.byte_off || pending->value.px != p.px || pending->value.pct != p.pct) {
        const uint32_t prior_order = pending->value.last_open_s;
        pending->value = p;
        pending->value.last_open_s = prior_order;
        pending->progress_saved = pending->internally_saved = false;
    }
    // 已确认的同一位置不用在退出钩子里再写一次；仅最近记录失败时只重试该记录。
    // Skip a duplicate exit write for an already committed position; retry only the recent marker if it failed.
    if (!pending->progress_saved && !pending->internally_saved) pending->dirty = true;
    const bool saved = pending_flush(pending) || pending_stage(pending);
    book_ticket_note_position(s_path, &p, chapter, pending->progress_saved);
    if (saved) {
        s_unsaved = 0;
        s_save_due = false;
        s_save_due_turns = 0;
        s_save_failed = false;
        for (pending_progress_t* item = s_pending; item; item = item->next) if (item->dirty) s_save_failed = true;
    }
    else { if (!s_unsaved) s_unsaved = 1; s_save_failed = true; }
    if (was_failed != s_save_failed) invalidate_prep();
    return saved;
}

static void save_ticket_excerpt(void) {
    if (!s_text || !s_path[0] || !book_layout_page_count() || s_chapter_display_pending ||
        s_search_preview || s_search_origin.valid) return;
    const book_progress_t position = reader_progress();
    const pending_progress_t *pending = pending_find(s_path);
    const bool saved = pending && pending->progress_saved &&
        pending->value.chapter == position.chapter && pending->value.byte_off == position.byte_off &&
        pending->value.file_size == position.file_size;
    const bool plain = book_kind() == BOOK_KIND_TXT;
    const bool anchored = !plain && s_selected_toc < book_navigation_count() &&
        book_navigation_chapter(s_selected_toc) == s_chapter;
    const html_text_t text = {
        .utf8 = s_text, .len = s_text_len, .blocks = s_blocks, .count = s_block_count, .part_base = s_part_base,
    };
    book_excerpt_offer_position(s_path, &position, &text, plain, anchored ? s_selected_toc_offset : 0, saved);
}
static void reset_prefetch(void) { s_next_page = s_prep_page = -1; s_next_generation=0; memset(&s_prep_cursor,0,sizeof(s_prep_cursor)); }
// 字体、排版或显示设置可能改了正文像素，保留的页一并作废。
// Font, layout or display changes may alter body pixels, so kept pages are dropped too.
static void invalidate_prep(void) { reset_prefetch(); s_keep_cur.page = s_keep_prev.page = -1; next_chapter_clear(); }
// 与 s_next_fb 同时释放；调用方持有显示锁或预绘任务已停。
// Freed together with s_next_fb; callers hold the draw lock or the prefetch task is stopped.
static void reader_keep_free(void) {
    free(s_keep_cur.fb); free(s_keep_prev.fb);
    s_keep_cur = s_keep_prev = (reader_keep_t){NULL, -1, 0};
}

// 页面恢复与其他书的保存状态无关；仅当前书的实际位置决定能否安全断电。
// Restore context independently of unrelated saves; only this book's persisted position gates power-off.
bool app_book_checkpoint_ready(void) {
    if (!s_text || !s_path[0]) return true;
    pending_progress_t *pending = pending_find(s_path);
    return pending && (pending->progress_saved || pending->internally_saved);
}

// 目录使用系统字体；切换前等待预渲染结束，回正文时恢复阅读字体与字形缓存。
// The directory uses the system face; join painting before switching and restore the reader face on return.
static void set_reader_view(book_view_t view) {
    reader_indent_hold_cancel();
    s_reader_tap.pending = false;
    lock_draw();
    invalidate_prep();
    if (view == READING) app_font_activate_reading();
    else app_font_activate_system();
    s_view = view;
    unlock_draw();
}

/* ---- 阅读工具层 / Reader overlays ---- */
typedef struct {
    uint32_t magic, file_size, byte_off;
    uint16_t chapter;
    char path[BOOK_STORE_PATH_MAX];
} legacy_reader_bookmark_t;

typedef struct {
    uint16_t chapter;
    uint16_t reserved;
    uint32_t byte_off;
    uint32_t saved_s;
} reader_bookmark_entry_t;

typedef struct {
    uint32_t magic, file_size;
    uint16_t count, reserved;
    char path[BOOK_STORE_PATH_MAX];
    reader_bookmark_entry_t entries[BOOKMARK_MAX];
} reader_bookmarks_t;

#if KIIKO_PICO_RESCUE_LAYOUT
static esp_err_t bookmark_read_card(const char *path, reader_bookmarks_t *marks);
#endif

static void bookmark_key(const char* path, char key[11]) {
    uint32_t hash = UINT32_C(2166136261);
    for (const unsigned char* p = (const unsigned char*)path; *p; ++p)
        hash = (hash ^ *p) * UINT32_C(16777619);
    snprintf(key, 11, "m_%08lx", (unsigned long)hash);
}
// 收藏按完整路径持久化，与章节书签分别存放。/ Persist whole-book favorites separately from page bookmarks.
static void favorite_key(const char *path, char key[11]) {
    uint32_t hash = UINT32_C(2166136261);
    for (const unsigned char *p = (const unsigned char *)path; *p; ++p)
        hash = (hash ^ *p) * UINT32_C(16777619);
    snprintf(key, 11, "f_%08lx", (unsigned long)hash);
}
static bool favorite_read_handle(nvs_handle_t h, const char *path) {
    uint8_t value = 0;
    char key[11]; favorite_key(path, key);
    return nvs_get_u8(h, key, &value) == ESP_OK && value == 1;
}
static bool favorite_load(const char *path) {
    nvs_handle_t h;
    if (nvs_open("rp_favs", NVS_READONLY, &h) != ESP_OK) return false;
    bool value = favorite_read_handle(h, path);
    nvs_close(h);
    return value;
}
static bool favorite_save(const char *path, bool value) {
    nvs_handle_t h;
    if (nvs_open("rp_favs", NVS_READWRITE, &h) != ESP_OK) return false;
    char key[11]; favorite_key(path, key);
    esp_err_t err = value ? nvs_set_u8(h, key, 1) : nvs_erase_key(h, key);
    if (err == ESP_ERR_NVS_NOT_FOUND && !value) err = ESP_OK;
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err == ESP_OK;
}

// 从书架移除只隐藏条目，不动文件也不清进度；再次打开这本书会重新上书架。
// Removing from the shelf hides the entry only: no file or progress is touched, and opening the
// book again puts it back. 值为完整路径，命中的同键记录属于别的书时拒绝覆盖。
// The value is the full path, so a colliding key owned by a different book is never overwritten.
#define SHELF_HIDDEN_NS "rp_shelf"
static void shelf_hidden_key(const char *path, char key[11]) {
    uint32_t hash = UINT32_C(2166136261);
    for (const unsigned char *p = (const unsigned char *)path; *p; ++p)
        hash = (hash ^ *p) * UINT32_C(16777619);
    snprintf(key, 11, "h_%08lx", (unsigned long)hash);
}
static bool shelf_hidden_read_handle(nvs_handle_t h, const char *path) {
    char stored[BOOK_STORE_PATH_MAX];
    char key[11];
    shelf_hidden_key(path, key);
    size_t len = sizeof(stored);
    return nvs_get_str(h, key, stored, &len) == ESP_OK && strcmp(stored, path) == 0;
}
static bool shelf_hidden_load(const char *path) {
    nvs_handle_t h;
    if (nvs_open(SHELF_HIDDEN_NS, NVS_READONLY, &h) != ESP_OK) return false;
    bool hidden = shelf_hidden_read_handle(h, path);
    nvs_close(h);
    return hidden;
}

bool app_book_shelf_contains_prepared(const char *path) {
    return book_library_contains_prepared(path) && !shelf_hidden_load(path);
}

static bool shelf_hidden_save(const char *path, bool hidden) {
    nvs_handle_t h;
    if (nvs_open(SHELF_HIDDEN_NS, NVS_READWRITE, &h) != ESP_OK) return false;
    char key[11];
    shelf_hidden_key(path, key);
    char stored[BOOK_STORE_PATH_MAX];
    size_t len = sizeof(stored);
    esp_err_t existing = nvs_get_str(h, key, stored, &len);
    esp_err_t err = existing == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : existing;
    if (existing == ESP_OK && strcmp(stored, path) != 0) err = ESP_ERR_INVALID_STATE;
    // 恢复上架也校验路径，避免擦掉碰撞键属于另一书的隐藏记录。
    // Check ownership when unhiding too, so a collision cannot erase a different book removal.
    if (err == ESP_OK && hidden) err = nvs_set_str(h, key, path);
    else if (err == ESP_OK) {
        err = nvs_erase_key(h, key);
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
    }
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if(err==ESP_OK)book_lock_collage_invalidate();
    return err == ESP_OK;
}
// Management, rename and import event handlers are outside reader drawing/turn paths.
#if !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif
bool app_book_copy_file_identity(const char *old_path,const char *new_path){
    if(!shelf_hidden_save(new_path,!book_library_contains(old_path)||shelf_hidden_load(old_path)))return false;
    if(!favorite_save(new_path,favorite_load(old_path)))return false;
#if KIIKO_PICO_RESCUE_LAYOUT
    reader_bookmarks_t marks;
    esp_err_t previous = bookmark_read_card(new_path, &marks);
    if (previous != ESP_OK && previous != ESP_ERR_NVS_NOT_FOUND) return false;
    char key[11];
    bookmark_key(new_path, key);
    esp_err_t err = bookmark_read_card(old_path, &marks);
    if (err == ESP_ERR_NVS_NOT_FOUND)
        return book_card_write(BOOK_CARD_MARKS, key, NULL, 0) == ESP_OK;
    if (err != ESP_OK) return false;
    copy_text(marks.path, sizeof(marks.path), new_path);
    return book_card_write(BOOK_CARD_MARKS, key, &marks, sizeof(marks)) == ESP_OK;
#else
    nvs_handle_t h;
#if KIIKO_BOARD_METALIO47
    if(nvs_open("mt_marks",NVS_READWRITE,&h)!=ESP_OK)return false;
#else
    if(nvs_open("rp_marks",NVS_READWRITE,&h)!=ESP_OK)return false;
#endif
    char from[11],to[11];bookmark_key(old_path,from);bookmark_key(new_path,to);
    reader_bookmarks_t marks,existing;size_t target_length=sizeof(existing);
    esp_err_t target=nvs_get_blob(h,to,&existing,&target_length);
    if(target!=ESP_ERR_NVS_NOT_FOUND&&(target!=ESP_OK||target_length!=sizeof(existing)||!memchr(existing.path,0,sizeof(existing.path))||strcmp(existing.path,new_path))){nvs_close(h);return false;}
    size_t length=sizeof(marks);esp_err_t error=nvs_get_blob(h,from,&marks,&length);
    if(error==ESP_ERR_NVS_NOT_FOUND){error=nvs_erase_key(h,to);if(error==ESP_ERR_NVS_NOT_FOUND)error=ESP_OK;if(error==ESP_OK)error=nvs_commit(h);}
    else if(error==ESP_OK){
        if(length!=sizeof(marks)||marks.magic!=UINT32_C(0x52504d32)||!memchr(marks.path,0,sizeof(marks.path))||strcmp(marks.path,old_path))error=ESP_ERR_INVALID_STATE;
        else{copy_text(marks.path,sizeof(marks.path),new_path);error=nvs_set_blob(h,to,&marks,sizeof(marks));if(error==ESP_OK)error=nvs_commit(h);}
    }
    nvs_close(h);return error==ESP_OK;
#endif
}
#if !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
#if KIIKO_PICO_RESCUE_LAYOUT
static esp_err_t bookmark_read_card(const char *path, reader_bookmarks_t *marks) {
    char key[11];
    bookmark_key(path, key);
    union { legacy_reader_bookmark_t legacy; reader_bookmarks_t current; } raw;
    size_t size = sizeof(raw);
    const esp_err_t err = book_card_read_legacy(BOOK_CARD_MARKS, key, &raw, &size);
    if (err != ESP_OK) return err;
    if (size == sizeof(raw.legacy)) {
        const legacy_reader_bookmark_t *old = &raw.legacy;
        if (old->magic != UINT32_C(0x52504d31) ||
            !memchr(old->path, 0, sizeof(old->path)) || strcmp(old->path, path)) return ESP_ERR_INVALID_CRC;
        *marks = (reader_bookmarks_t){.magic = UINT32_C(0x52504d32), .file_size = old->file_size,
            .count = 1, .entries = {{.chapter = old->chapter, .byte_off = old->byte_off}}};
        copy_text(marks->path, sizeof(marks->path), path);
    } else {
        if (size != sizeof(raw.current) || raw.current.magic != UINT32_C(0x52504d32) ||
            raw.current.count > BOOKMARK_MAX || !memchr(raw.current.path, 0, sizeof(raw.current.path)) ||
            strcmp(raw.current.path, path)) return ESP_ERR_INVALID_CRC;
        *marks = raw.current;
    }
    return ESP_OK;
}
static bool bookmark_load(reader_bookmarks_t *marks) {
    return s_path[0] && bookmark_read_card(s_path, marks) == ESP_OK && marks->file_size == s_file_size;
}
#else
static bool bookmark_read_handle(nvs_handle_t h, reader_bookmarks_t* marks) {
    if (!marks || !s_path[0]) return false;
    memset(marks, 0, sizeof(*marks));
    char key[11]; bookmark_key(s_path, key);
    size_t size = 0;
    if (nvs_get_blob(h, key, NULL, &size) != ESP_OK) return false;
    if (size == sizeof(legacy_reader_bookmark_t)) {
        legacy_reader_bookmark_t old;
        size = sizeof(old);
        if (nvs_get_blob(h, key, &old, &size) != ESP_OK ||
            old.magic != UINT32_C(0x52504d31) || old.file_size != s_file_size ||
            strcmp(old.path, s_path)) return false;
        marks->magic = UINT32_C(0x52504d32);
        marks->file_size = old.file_size;
        marks->count = 1;
        copy_text(marks->path, sizeof(marks->path), old.path);
        marks->entries[0] = (reader_bookmark_entry_t){
            .chapter = old.chapter, .byte_off = old.byte_off,
        };
        return true;
    }
    if (size != sizeof(*marks) || nvs_get_blob(h, key, marks, &size) != ESP_OK) return false;
    return marks->magic == UINT32_C(0x52504d32) && marks->file_size == s_file_size &&
        marks->count <= BOOKMARK_MAX && !strcmp(marks->path, s_path);
}

static bool bookmark_load(reader_bookmarks_t* marks) {
    if (!marks || !s_path[0]) return false;
    nvs_handle_t h;
    if (nvs_open("rp_marks", NVS_READONLY, &h) != ESP_OK) return false;
    bool ok = bookmark_read_handle(h, marks);
    nvs_close(h);
    return ok;
}
#endif
static bool bookmark_is_current(void) {
    reader_bookmarks_t marks;
    if (!bookmark_load(&marks)) return false;
    size_t offset = s_part_base + book_layout_page_start_offset(s_page);
    for (size_t i = 0; i < marks.count; ++i)
        if (marks.entries[i].chapter == s_chapter && marks.entries[i].byte_off == offset) return true;
    return false;
}
static size_t bookmark_count(void) {
    reader_bookmarks_t marks;
    return bookmark_load(&marks) ? marks.count : 0;
}
static int bookmark_row_step(void) {
    int scale=app_settings_system_font_size();
    if(scale<100)scale=100;
    if(scale>200)scale=200;
    return 82+(scale-100)/2;
}
static int bookmark_rows(void) { return (s_bookmark_edit?424:492)/bookmark_row_step(); }
static EpdRect bookmark_row_rect(int row) {
    int step=bookmark_row_step();
    return (EpdRect){36,656+row*step,612,step-10};
}
static int bookmark_pages(size_t count) {
    return count ? ((int)count + bookmark_rows() - 1) / bookmark_rows() : 1;
}
static unsigned bookmark_selected_count(void) {
    unsigned count = 0;
    for (unsigned i = 0; i < BOOKMARK_MAX; ++i) if (s_bookmark_selected & (UINT32_C(1) << i)) ++count;
    return count;
}
static void bookmark_compact(reader_bookmarks_t* marks, uint32_t selected) {
    size_t write = 0;
    for (size_t i = 0; i < marks->count; ++i)
        if (!(selected & (UINT32_C(1) << i))) marks->entries[write++] = marks->entries[i];
    marks->count = (uint16_t)write;
}
static bool bookmark_delete_selected(void) {
    if (!s_bookmark_selected || !s_path[0]) return false;
#if KIIKO_PICO_RESCUE_LAYOUT
    reader_bookmarks_t marks;
    if (!bookmark_load(&marks)) return false;
    bookmark_compact(&marks, s_bookmark_selected);
    char key[11]; bookmark_key(s_path, key);
    esp_err_t err = book_card_write(BOOK_CARD_MARKS, key, &marks, marks.count ? sizeof(marks) : 0);
#else
    nvs_handle_t h;
    if (nvs_open("rp_marks", NVS_READWRITE, &h) != ESP_OK) return false;
    reader_bookmarks_t marks;
    bool valid = bookmark_read_handle(h, &marks);
    esp_err_t err = valid ? ESP_OK : ESP_ERR_NOT_FOUND;
    if (valid) {
        bookmark_compact(&marks, s_bookmark_selected);
        char key[11]; bookmark_key(s_path, key);
        err = marks.count ? nvs_set_blob(h, key, &marks, sizeof(marks)) : nvs_erase_key(h, key);
        if (err == ESP_OK) err = nvs_commit(h);
    }
    nvs_close(h);
#endif
    if (err != ESP_OK) return false;
    s_bookmark_selected = 0;
    s_bookmark_page = 0;
    s_bookmark_edit = marks.count != 0;
    return true;
}
static bool bookmark_toggle(void) {
    if (!s_path[0]) return false;
#if KIIKO_PICO_RESCUE_LAYOUT
    char key[11]; bookmark_key(s_path, key);
    reader_bookmarks_t marks;
    const esp_err_t prior = bookmark_read_card(s_path, &marks);
    if (prior != ESP_OK && prior != ESP_ERR_NVS_NOT_FOUND) return false;
    const bool valid = prior == ESP_OK && marks.file_size == s_file_size;
#else
    nvs_handle_t h;
    if (nvs_open("rp_marks", NVS_READWRITE, &h) != ESP_OK) return false;
    char key[11]; bookmark_key(s_path, key);
    reader_bookmarks_t marks;
    bool valid = bookmark_read_handle(h, &marks);
#endif
    if (!valid) {
        memset(&marks, 0, sizeof(marks));
        marks.magic = UINT32_C(0x52504d32);
        marks.file_size = s_file_size;
        copy_text(marks.path, sizeof(marks.path), s_path);
    }
    uint32_t offset = (uint32_t)(s_part_base + book_layout_page_start_offset(s_page));
    size_t found = marks.count;
    for (size_t i = 0; i < marks.count; ++i)
        if (marks.entries[i].chapter == s_chapter && marks.entries[i].byte_off == offset) { found = i; break; }
    bool remove = found < marks.count;
    if (remove) {
        memmove(&marks.entries[found], &marks.entries[found + 1],
                (marks.count - found - 1) * sizeof(marks.entries[0]));
        --marks.count;
    } else {
        if (marks.count == BOOKMARK_MAX) {
            memmove(&marks.entries[0], &marks.entries[1],
                    (BOOKMARK_MAX - 1) * sizeof(marks.entries[0]));
            --marks.count;
        }
        time_t now = time(NULL);
        marks.entries[marks.count++] = (reader_bookmark_entry_t){
            .chapter = (uint16_t)s_chapter, .byte_off = offset,
            .saved_s = now >= 1704067200 ? (uint32_t)now : 0,
        };
    }
#if KIIKO_PICO_RESCUE_LAYOUT
    esp_err_t err = book_card_write(BOOK_CARD_MARKS, key, &marks, marks.count ? sizeof(marks) : 0);
#else
    esp_err_t err = marks.count ? nvs_set_blob(h, key, &marks, sizeof(marks)) : nvs_erase_key(h, key);
    if (err == ESP_ERR_NVS_NOT_FOUND && !marks.count) err = ESP_OK;
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
#endif
    if (err == ESP_OK) {
        copy_text(s_reader_notice, sizeof(s_reader_notice), remove ? "书签已移除" : "书签已添加");
        s_reader_notice_until = esp_timer_get_time() / 1000 + 1600;
    } else {
        copy_text(s_reader_notice, sizeof(s_reader_notice), "书签保存失败");
        s_reader_notice_until = esp_timer_get_time() / 1000 + 2200;
    }
    return err == ESP_OK;
}

static void draw_reader_tool_icon(uint8_t* fb, int cx, int cy, int kind, bool selected) {
    // 阅读工具栏图标全部来自 Lucide；已保存的书签用带勾的一档区分未保存。
    // Reader toolbar icons all come from Lucide; a saved bookmark uses the check variant.
    static const ui_icon_t tools[] = {
        UI_ICON_LIST,          // 0 目录
        UI_ICON_BOOKMARK,      // 1 书签
        UI_ICON_CHART_COLUMN,  // 2 阅读统计
        UI_ICON_BOOK_OPEN,     // 3 阅读设置 / Reading settings
        UI_ICON_HOUSE,         // 4 返回主页
    };
    if (kind < 0 || kind >= (int)(sizeof(tools) / sizeof(tools[0]))) return;
    const ui_icon_t icon = (kind == 1 && selected) ? UI_ICON_BOOKMARK_CHECK : tools[kind];
    ui_draw_icon(fb, cx, cy, READER_TOOL_ICON_PX, icon, 0x38);
}

// 单行辅助文字保持在当前控件内；本机只使用当前活动字库，按原轮廓重新光栅化。
// Keep one-line UI text inside its slot, rasterizing native outlines in the existing active font.
static void reader_panel_text_vc(uint8_t *fb,int x,int cy,int px,const char *text,
                                  enum EpdFontFlags align,bool inverted) {
    int width=align==EPD_DRAW_ALIGN_LEFT?642-x:align==EPD_DRAW_ALIGN_RIGHT?x-42:
              2*(x<342?x-42:642-x);
    int left=align==EPD_DRAW_ALIGN_LEFT?x:align==EPD_DRAW_ALIGN_RIGHT?x-width:x-width/2;
    ui_text_box(fb,(EpdRect){left,cy-22,width,44},px,text,align,inverted);
}
static void reader_panel_text(uint8_t *fb,int x,int y,int px,const char *text,
                               enum EpdFontFlags align,bool inverted) {
    int height=ui_text_effective_px(px);if(height>44)height=44;
    reader_panel_text_vc(fb,x,y+height/2,px,text,align,inverted);
}

static void draw_reader_sheet_surface(uint8_t *fb, int top) {
    if (top < s_reader_overlay_top) s_reader_overlay_top = top;
    const int radius = 26;
    ui_fill_round_rect_aa(fb, (EpdRect){0, top, UI_LOCK_WIDTH, 2 * radius}, radius, UI_SURFACE_SHADE(0xb0));
    ui_fill_round_rect_aa(fb, (EpdRect){3, top + 3, UI_LOCK_WIDTH - 6, 2 * radius}, radius, UI_GRAY_BLACK);
    ui_fill_round_rect_aa(fb, (EpdRect){5, top + 5, UI_LOCK_WIDTH - 10, 2 * radius}, radius - 2, UI_GRAY_WHITE);
    ui_fill_rect_fast((EpdRect){0, top + radius, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - top - radius},
                      UI_GRAY_WHITE, fb);
    ui_fill_round_rect_aa(fb, (EpdRect){316, top + 15, 52, 6}, 3, 0x88);
}

static void draw_sheet(uint8_t* fb, int top, const char* title) {
    if (s_view == READING) {
        draw_reader_sheet_surface(fb, top);
        ui_text_box(fb,(EpdRect){110,top+26,464,66},30,title,EPD_DRAW_ALIGN_CENTER,false);
        return;
    }
    if (top < s_reader_overlay_top) s_reader_overlay_top = top;
    ui_fill_round_rect(fb, (EpdRect){0, top, UI_LOCK_WIDTH, 56}, 28, ui_main_module_gray());
    ui_fill_rect_fast((EpdRect){0, top + 28, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - top - 28},
                      ui_contrast_gray(ui_main_module_gray()), fb);
    ui_text_box(fb,(EpdRect){110,top+26,464,66},30,title,EPD_DRAW_ALIGN_CENTER,false);
}

// 二级面板共用 AnimateIcons circle-chevron-left，含圆环与箭头，避免叠加手画框线。
// Secondary panels share the complete AnimateIcons circle-chevron-left without an extra hand-drawn ring.
static void draw_sheet_back(uint8_t *fb, int top) {
    ui_nav_back(fb, 42, top + 22);
}

static int reader_slider_inset(EpdRect r) { return r.width < 400 ? 46 : 64; }

static void draw_pill_slider(uint8_t* fb, EpdRect r, const char* left, const char* right,
                             const char* value, int index, int count, int left_px, int right_px) {
    ui_fill_round_rect(fb, r, r.height / 2, UI_MAIN_CONTROL_GRAY);
    const int inset = reader_slider_inset(r);
    const int label_width = inset - 24;
    int cy = r.y + r.height / 2;
    ui_text_box(fb,(EpdRect){r.x+12,cy-26,label_width,52},left_px,left,EPD_DRAW_ALIGN_CENTER,false);
    ui_text_box(fb,(EpdRect){r.x+r.width-12-label_width,cy-26,label_width,52},right_px,right,EPD_DRAW_ALIGN_CENTER,false);
    int span = r.width - 2 * inset;
    int cx = r.x + inset + (count > 1 ? span * index / (count - 1) : 0);
    EpdRect track = {r.x + inset - 5, cy - 3, span + 10, 6};
    ui_fill_round_rect(fb, track, 3, 0x78);
    track.width = cx - track.x;
    if (track.width > 0) ui_fill_round_rect(fb, track, 3, 0x40);
    epd_fill_circle(cx, cy, 37, UI_GRAY_WHITE, fb);
    ui_text_box(fb,(EpdRect){cx-31,cy-28,62,56},22,value,EPD_DRAW_ALIGN_CENTER,false);
}

static EpdRect reader_slider_refresh_rect(int slider) {
    EpdRect r = reader_slider_rect(slider);
    // The knob extends four pixels outside the pill. Include that margin so
    // moving it restores the old white footprint and the rail beneath it.
    r.x -= 8; r.y -= 8; r.width += 16; r.height += 16;
    return r;
}

static const char* font_friendly_name(const ttf_font_item_t* item) {
    return item ? ttf_font_localized_name(item->name) : "";
}

static void draw_font_name_with_current_face(uint8_t* fb, int x, int y, const char* name, int width) {
    int above = 0, below = 0;
    int px=ui_text_effective_px(25);
    while (px>1 && ttf_text_width_px(px,name)>width) --px;
    ttf_measure_line_px(px, name, &above, &below);
    ttf_draw_text_px(fb, x, y + (above - below) / 2, px, name,
                     EPD_DRAW_ALIGN_CENTER, UI_INK_BLACK, UI_INK_WHITE);
}

// 用户确认双列：字体/字重在第一行，书内字体/排版在第二行；绘制与命中共用矩形。
// Approved paired rows: face/weight, then embedded faces/layout; paint and touch share rectangles.
// 放大文字时向上展开面板，保持双列与底部完成键的位置；命中也使用这些矩形。
// Expand sheets upward for larger UI text, retaining paired columns and the Done button; hits share these rectangles.
static int reader_ui_extra(int maximum) {
    int scale = app_settings_system_font_size();
    if (scale < 100) scale = 100;
    if (scale > 200) scale = 200;
    return (scale-100)*maximum/100;
}
static int reader_font_top(void) { return 664-reader_ui_extra(112); }
static EpdRect reader_font_card(int index) {
    int extra=reader_ui_extra(48), footer=reader_ui_extra(16);
    if (index>=4) return (EpdRect){index==4?36:350,1054-footer,298,72+footer};
    int row=index/2;
    return (EpdRect){index%2?350:36,880+row*132-(2-row)*extra-footer,
                     298,(row?110:116)+extra};
}
#define s_font_card reader_font_card(0)
#define s_weight_card reader_font_card(1)
#define s_bookfont_card reader_font_card(2)
#define s_layout_card reader_font_card(3)
#define s_rule_card reader_font_card(4)
#define s_antialias_card reader_font_card(5)
static void draw_reading_switch(uint8_t *fb, EpdRect track, bool on);

static int background_compare(const void *a, const void *b) {
    const reader_background_item_t *left = a, *right = b;
    if (left->directory != right->directory) return left->directory ? -1 : 1;
    return strcasecmp(left->path, right->path);
}
static const char *reader_background_name(const char *path) {
    const char *base = strrchr(path, '/');
    return base ? base + 1 : path;
}

static void reader_margin_preview_release(void);

// 打开或解码阅读背景前回收所有可重建缓存；只在不影响当前书和用户字体的前提下腾出 PSRAM。
// Reclaim rebuildable caches before opening or decoding a reading background without dropping the book or user font.
static void reader_background_reclaim_headroom(bool for_decode) {
    lock_draw();
    invalidate_prep();
    reader_keep_free();
    free(s_next_fb);
    s_next_fb = NULL;
    reader_margin_preview_release();
    e0470_page_turn_release();
    unlock_draw();
    reader_image_prefetch_clear();
    shelf_cancel_neighbor();
    book_shelf_page_release();
    ui_root_raw_release();
    release_guard_cache();
    metalio_cover_cache_trim(0);
    invalidate_covers();
    lock_draw();
    (void)ttf_font_cache_clear_all();
    unlock_draw();
    if (!for_decode) return;
    const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    if (heap_caps_get_free_size(caps) < 2048u * 1024u ||
        heap_caps_get_largest_free_block(caps) < 1024u * 1024u) {
        release_page_images();
    }
    if (heap_caps_get_free_size(caps) < 1792u * 1024u ||
        heap_caps_get_largest_free_block(caps) < 1024u * 1024u) {
        lock_draw();
        (void)ttf_font_release_maps();
        unlock_draw();
    }
}

static bool reader_background_prepare_safe(const char *path) {
    if (!path || !*path) {
        ui_reader_background_release();
        return false;
    }
    if (ui_reader_background_prepare(path)) return true;
    reader_background_reclaim_headroom(true);
    return ui_reader_background_prepare(path);
}

static void reader_background_scan(const char *directory, unsigned depth, const char *focus) {
    copy_text(s_background_directory, sizeof(s_background_directory), directory);
    s_background_depth = depth;
    s_background_count = s_background_selected = s_background_page = 0;
    s_background_notice[0] = s_background_preview_notice[0] = 0;
    s_background_ready = s_background_prepare_pending = false;
    if (!s_backgrounds) {
        s_backgrounds = heap_caps_malloc(READER_BACKGROUND_LIMIT * sizeof(*s_backgrounds),
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_backgrounds) {
            reader_background_reclaim_headroom(true);
            s_backgrounds = heap_caps_malloc(READER_BACKGROUND_LIMIT * sizeof(*s_backgrounds),
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        }
    }
    if (!s_backgrounds) {
        copy_text(s_background_notice, sizeof(s_background_notice), "内存不足，请重试");
        return;
    }
    const unsigned first = s_background_count;
    DIR *dir = opendir(s_background_directory);
    if (dir) {
        struct dirent *ent;
        while (s_background_count < READER_BACKGROUND_LIMIT && (ent = readdir(dir)) != NULL) {
            if (ent->d_name[0] == '.') continue;
            reader_background_item_t item = {0};
            const int n = snprintf(item.path, sizeof(item.path), "%s/%s", s_background_directory, ent->d_name);
            struct stat st;
            if (n < 0 || n >= (int)sizeof(item.path) || stat(item.path, &st)) continue;
            item.directory = S_ISDIR(st.st_mode);
            if (item.directory) {
                if (depth >= READER_BACKGROUND_DEPTH) continue;
            } else {
                if (!S_ISREG(st.st_mode) || st.st_size <= 0 || (uint64_t)st.st_size > BOOK_IMAGE_FILE_MAX) continue;
                const char *ext = strrchr(ent->d_name, '.');
                if (!ext || (strcasecmp(ext, ".jpg") && strcasecmp(ext, ".jpeg") &&
                             strcasecmp(ext, ".png") && strcasecmp(ext, ".xth"))) continue;
            }
            s_backgrounds[s_background_count++] = item;
        }
        closedir(dir);
        if (s_background_count == (int)first && depth)
            copy_text(s_background_notice, sizeof(s_background_notice), "此文件夹没有可用图片");
    } else {
        copy_text(s_background_notice, sizeof(s_background_notice), "无法读取该文件夹");
    }
    qsort(s_backgrounds + first, s_background_count - first, sizeof(*s_backgrounds), background_compare);
    for (int i = 0; i < s_background_count; ++i) {
        if (!strcmp(s_backgrounds[i].path, focus)) {
            s_background_selected = i;
            s_background_page = i / READER_BACKGROUND_ROWS;
            break;
        }
    }
}
static void reader_background_open(void) {
    // Return rebuildable caches before the picker needs a temporary full-size decode buffer.
    reader_background_reclaim_headroom(false);
    reader_background_scan(s_background_root, 0, app_settings_book_background_path());
    s_reader_panel = READER_PANEL_BACKGROUND;
}
static int reader_background_pages(void) {
    return s_background_count ? (s_background_count + READER_BACKGROUND_ROWS - 1) / READER_BACKGROUND_ROWS : 1;
}
static EpdRect reader_background_row(int row) { return (EpdRect){36, 344 + row * 96, 612, 96}; }
static const EpdRect s_background_clear = {197, 1083, 290, 64};
static const EpdRect s_background_preview_mode_a = {36, 1015, 298, 56};
static const EpdRect s_background_preview_mode_b = {350, 1015, 298, 56};
static const EpdRect s_background_preview_detect = {36, 1083, 196, 64};
static const EpdRect s_background_preview_adjust = {244, 1083, 196, 64};
static const EpdRect s_background_preview_apply = {452, 1083, 196, 64};
static void reader_status_paint(uint8_t *fb);
static int reader_background_fit_top(uint8_t mode) {
    return (!reader_immersive() && mode == 1) ? UI_PICO_READER_STATUS_BOTTOM : 0;
}
static void paint_reader_background(uint8_t *fb, EpdRect area, uint8_t mode) {
    const int min_y = reader_immersive() ? 0 : UI_PICO_READER_STATUS_BOTTOM;
    int bottom = area.y + area.height;
    if (area.y < min_y) area.y = min_y;
    if (bottom <= area.y) return;
    area.height = bottom - area.y;
    ui_reader_background_paint_fit(fb, area, reader_background_fit_top(mode));
}
static EpdRect reader_background_mapped_frame(EpdRect raw, uint8_t mode) {
    const int fit_top = reader_background_fit_top(mode);
    if (fit_top <= 0 || raw.width <= 0 || raw.height <= 0) return raw;
    const int dst_h = UI_LOCK_HEIGHT - fit_top;
    EpdRect mapped = raw;
    mapped.y = fit_top + (int)((int64_t)raw.y * dst_h / UI_LOCK_HEIGHT);
    mapped.height = (int)((int64_t)raw.height * dst_h / UI_LOCK_HEIGHT);
    if (mapped.height < 1) mapped.height = 1;
    return mapped;
}
static void draw_reader_preview_page(uint8_t *fb, EpdRect body, bool background);
static void reader_margin_preview_release(void);
static void reader_margin_capture_drag_base(uint8_t *fb);
static app_redraw_t reader_margin_open(bool for_background);

static void draw_background_directory(uint8_t *fb) {
    draw_sheet(fb, 200, "阅读背景");
    char directory[288];
    copy_text(directory, sizeof(directory), s_background_directory + sizeof("/sdcard/") - 1);
    fit_text(directory, 25, 590);
    reader_panel_text(fb, 42, 303, 25, directory, EPD_DRAW_ALIGN_LEFT, false);
    if (s_background_count) ui_fill_round_rect(fb, (EpdRect){36,344,612,672}, 20, UI_GRAY_WHITE);
    for (int row = 0; row < READER_BACKGROUND_ROWS; ++row) {
        int index = s_background_page * READER_BACKGROUND_ROWS + row;
        if (index >= s_background_count) break;
        const reader_background_item_t *item = &s_backgrounds[index];
        const EpdRect r = reader_background_row(row);
        const bool active = !item->directory && !strcmp(item->path, app_settings_book_background_path());
        if (active) ui_fill_round_rect(fb, (EpdRect){r.x+6,r.y+6,r.width-12,r.height-12}, 16, UI_SURFACE_SHADE(0xe0));
        if (row) ui_hairline(fb, r.y, r.x+20, r.width-40, 0x78);
        ui_draw_icon(fb, 78, r.y+48, 30, item->directory ? UI_ICON_FOLDER_OPEN : UI_ICON_FILE, 0x38);
        char name[128]; copy_text(name, sizeof(name), reader_background_name(item->path));
        fit_text(name, 25, 470);
        reader_panel_text_vc(fb, 112, r.y+48, 25, name, EPD_DRAW_ALIGN_LEFT, false);
        if (active) epd_fill_circle(595, r.y+48, 4, UI_GRAY_BLACK, fb);
        ui_draw_icon(fb, 623, r.y+48, 23, UI_ICON_CHEVRON_RIGHT, 0x38);
    }
    if (s_background_notice[0])
        reader_panel_text_vc(fb, 342, s_background_count ? 1042 : 655, 21,
                             s_background_notice, EPD_DRAW_ALIGN_CENTER, false);
    ui_draw_button(fb, s_background_clear, "无背景", false);
    ui_nav_draw_page_keys(fb, s_background_page, reader_background_pages());
}
static void draw_background_picker(uint8_t *fb) {
    s_reader_overlay_top = 0;
    const EpdRect body = s_background_ready ?
        ui_pico_reader_body(reader_immersive(), s_background_preview_edges) : body_rect();
    draw_reader_preview_page(fb, body, s_background_ready);
    if (s_background_ready && !reader_immersive()) {
        reader_status_paint(fb);
    } else {
        ui_status_mark_visible(NULL);
    }
    ui_text_set_system_scale(true);
    if (s_background_ready && s_background_show_frame)
        ui_draw_control_frame(fb, body, 0, 0x78);
    const bool show_mode_row = s_background_ready && !reader_immersive();
    const int row_top = show_mode_row ? s_background_preview_mode_a.y : s_background_preview_detect.y;
    const int notice_y = show_mode_row ? 957 : 1029;
    const int controls_top = s_background_preview_notice[0] ? notice_y - 12 :
        s_background_ready ? row_top - 12 : UI_NAV_BACK_TOP;
    ui_fill_rect_fast((EpdRect){0, controls_top, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - controls_top},
                      ui_main_module_gray(), fb);
    if (s_background_preview_notice[0]) {
        const EpdRect notice = {36, notice_y, 612, 46};
        ui_fill_round_rect_aa(fb, notice, 16, UI_GRAY_WHITE);
        ui_text_box(fb, notice, 21, s_background_preview_notice, EPD_DRAW_ALIGN_CENTER, false);
    }
    if (show_mode_row) {
        ui_draw_button(fb, s_background_preview_mode_a, "纯白裁顶", s_background_preview_status_mode == 0);
        ui_draw_button(fb, s_background_preview_mode_b, "避让缩放", s_background_preview_status_mode == 1);
    }
    if (s_background_ready) {
        ui_draw_button(fb, s_background_preview_detect, "自动识别", false);
        ui_draw_button(fb, s_background_preview_adjust, "微调页边距", false);
        ui_draw_button(fb, s_background_preview_apply, "使用背景", true);
    }
    ui_nav_draw_page_keys(fb, s_background_selected, s_background_count);
    ui_text_set_system_scale(false);
}
static bool reader_background_preview(int index) {
    if (index < 0 || index >= s_background_count || s_backgrounds[index].directory) return false;
    s_background_selected = index; s_background_page = index / READER_BACKGROUND_ROWS;
    s_reader_panel = READER_PANEL_BACKGROUND_PREVIEW;
    s_background_ready = false;
    s_background_prepare_pending = true;
    s_background_preview_frame = (EpdRect){0};
    s_background_preview_edges = s_reader_edges;
    s_background_preview_status_mode = app_settings_book_background_status_mode();
    s_background_show_frame = false;
    s_background_preview_notice[0] = 0;
    return true;
}
static app_redraw_t reader_background_step(int dir) {
    if (s_reader_panel == READER_PANEL_BACKGROUND) {
        int next = s_background_page + dir;
        if (next < 0 || next >= reader_background_pages()) return APP_REDRAW_NONE;
        s_background_page = next;
        return APP_REDRAW_PAGE;
    }
    for (int next = s_background_selected + dir; next >= 0 && next < s_background_count; next += dir)
        if (reader_background_preview(next)) break;
    return APP_REDRAW_NONE; // Decode from the idle tick.
}
static app_redraw_t reader_background_schedule(const char *path) {
    copy_text(s_background_apply_path, sizeof(s_background_apply_path), path);
    s_background_apply_pending = true;
    return APP_REDRAW_NONE;
}
static app_redraw_t reader_background_detect(void) {
    const bool found = s_background_preview_frame.width > 0;
    s_background_show_frame = found;
    if (found) {
        const EpdRect frame = reader_background_mapped_frame(s_background_preview_frame, s_background_preview_status_mode);
        const EpdRect base = ui_pico_reader_body(reader_immersive(), 0);
        const int suggestion[] = {frame.x - base.x, base.x + base.width - frame.x - frame.width,
                                  frame.y - base.y, base.y + base.height - frame.y - frame.height};
        for (int side = 0; side < 4; ++side) {
            const unsigned value = suggestion[side] > 0 ? (unsigned)suggestion[side] : 0;
            const unsigned limit = reader_edge_limit(side);
            s_background_preview_edges = reader_edges_set(s_background_preview_edges, side,
                                                          value < limit ? value : limit);
        }
    }
    copy_text(s_background_preview_notice, sizeof(s_background_preview_notice),
              found ? "已识别正文边界" : "未识别到边框，沿用手动页边距");
    return APP_REDRAW_PAGE;
}
static app_redraw_t reader_background_action(uint16_t x, uint16_t y) {
    const int key = ui_nav_page_key_hit(x, y);
    if (key == UI_KEY_1 || key == UI_KEY_3) return reader_background_step(key == UI_KEY_1 ? -1 : 1);
    if (s_reader_panel == READER_PANEL_BACKGROUND_PREVIEW) {
        if (s_background_ready && !reader_immersive()) {
            if (ui_rect_hit(s_background_preview_mode_a, x, y)) {
                if (s_background_preview_status_mode != 0) {
                    s_background_preview_status_mode = 0;
                    if (s_background_show_frame) (void)reader_background_detect();
                    copy_text(s_background_preview_notice, sizeof(s_background_preview_notice),
                              "状态栏纯白隔离，背景原比例裁去顶部");
                    return APP_REDRAW_PAGE;
                }
                return APP_REDRAW_NONE;
            }
            if (ui_rect_hit(s_background_preview_mode_b, x, y)) {
                if (s_background_preview_status_mode != 1) {
                    s_background_preview_status_mode = 1;
                    if (s_background_show_frame) (void)reader_background_detect();
                    copy_text(s_background_preview_notice, sizeof(s_background_preview_notice),
                              "状态栏纯白隔离，背景完整缩放至下方");
                    return APP_REDRAW_PAGE;
                }
                return APP_REDRAW_NONE;
            }
        }
        if (s_background_ready && ui_rect_hit(s_background_preview_detect, x, y))
            return reader_background_detect();
        if (s_background_ready && ui_rect_hit(s_background_preview_adjust, x, y))
            return reader_margin_open(true);
        if (s_background_ready && ui_rect_hit(s_background_preview_apply, x, y))
            return reader_background_schedule(s_backgrounds[s_background_selected].path);
        if (key != UI_KEY_2) return APP_REDRAW_NONE;
        s_background_prepare_pending = s_background_ready = false;
        reader_margin_preview_release();
        s_reader_panel = READER_PANEL_BACKGROUND;
        invalidate_prep();
        return APP_REDRAW_PAGE;
    }
    if (key == UI_KEY_2) {
        if (s_background_depth) {
            char child[sizeof(s_background_directory)], parent[sizeof(s_background_directory)];
            copy_text(child, sizeof(child), s_background_directory);
            copy_text(parent, sizeof(parent), child);
            *strrchr(parent, '/') = 0;
            reader_background_scan(parent, s_background_depth - 1, child);
        } else {
            s_reader_panel = READER_PANEL_READING_DISPLAY;
            s_background_prepare_pending = false;
            free(s_backgrounds); s_backgrounds = NULL; s_background_count = s_background_page = 0;
        }
        invalidate_prep();
        return APP_REDRAW_PAGE;
    }
    if (ui_rect_hit(s_background_clear, x, y)) return reader_background_schedule("");
    for (int row = 0; row < READER_BACKGROUND_ROWS; ++row) {
        int index = s_background_page * READER_BACKGROUND_ROWS + row;
        if (index >= s_background_count || !ui_rect_hit(reader_background_row(row), x, y)) continue;
        const reader_background_item_t *item = &s_backgrounds[index];
        if (item->directory) {
            reader_background_scan(item->path, s_background_depth + 1, app_settings_book_background_path());
            return APP_REDRAW_PAGE;
        }
        if (reader_background_preview(index)) invalidate_prep();
        return APP_REDRAW_NONE;
    }
    return APP_REDRAW_NONE;
}
static app_redraw_t reader_background_tick(void) {
    if (s_view != READING || s_reader_panel != READER_PANEL_BACKGROUND_PREVIEW || !s_background_prepare_pending)
        return APP_REDRAW_NONE;
    s_background_prepare_pending = false;
    s_background_ready = s_backgrounds && s_background_selected >= 0 &&
        s_background_selected < s_background_count && reader_background_prepare_safe(s_backgrounds[s_background_selected].path);
    if (s_background_ready)
        (void)ui_reader_background_frame(s_backgrounds[s_background_selected].path, &s_background_preview_frame);
    if (!s_background_ready)
        copy_text(s_background_preview_notice, sizeof(s_background_preview_notice), "图片无法解码或内存不足，请换一张");
    invalidate_prep();
    return APP_REDRAW_PAGE;
}
// 字体名称复用已加载的阅读字库；不让UI字体选择规则把它换成内建界面字形。
// Preview the name in the loaded reader face, bypassing the built-in UI-face preference.
static void draw_reading_font_name(uint8_t *fb,EpdRect box,const char *name) {
    char shown[TTF_FONT_NAME_MAX];copy_text(shown,sizeof(shown),name);
    int prior_slot=ttf_font_select(TTF_FONT_SLOT_SYSTEM);
    bool prior_aa=ttf_get_antialias();ttf_set_antialias(true);
    int px=ui_text_effective_px(27),above=0,below=0;
    while(px>1){
        ttf_measure_line_px(px,shown,&above,&below);
        if(above+below+2<=box.height)break;
        --px;
    }
    while(*shown && ttf_text_width_px(px,shown)>box.width){
        size_t n=strlen(shown)-1;
        while(n && ((unsigned char)shown[n]&0xc0)==0x80)--n;
        shown[n]=0;
    }
    ttf_measure_line_px(px,shown,&above,&below);
    ttf_draw_text_px(fb,box.x,box.y+box.height/2+(above-below)/2,px,shown,
                     EPD_DRAW_ALIGN_LEFT, UI_INK_BLACK, ui_contrast_gray(READER_SHEET_MODULE_GRAY) >> 4);
    ttf_set_antialias(prior_aa);ttf_font_select(prior_slot);
}
static void draw_font_pair(uint8_t *fb, EpdRect card, const char *title, const char *value) {
    ui_fill_round_rect(fb, card, 20, READER_SHEET_MODULE_GRAY);
    ui_text_box(fb,(EpdRect){card.x+21,card.y+6,card.width-42,card.height/2-12},23,title,EPD_DRAW_ALIGN_LEFT,false);
    char shown[64]; copy_text(shown, sizeof(shown), value);
    EpdRect value_box={card.x+21,card.y+card.height/2,card.width-76,card.height/2-8};
    if (!strcmp(title,"阅读字体"))draw_reading_font_name(fb,value_box,shown);
    else ui_text_box(fb,value_box,27,shown,EPD_DRAW_ALIGN_LEFT,false);
    ui_draw_icon(fb,card.x+card.width-23,card.y+3*card.height/4,26,UI_ICON_CHEVRON_RIGHT,0x38);
}
static void reader_weight_value(char *out,size_t size,int steps){
    if(!steps){snprintf(out,size,"标准");return;}
    unsigned amount=steps<0?-steps:steps,whole=amount/16,fraction=(amount%16)*625;
    snprintf(out,size,"%c%u.%04u",steps<0?'-':'+',whole,fraction);
    size_t n=strlen(out);while(n&&out[n-1]=='0')out[--n]=0;if(n&&out[n-1]=='.')out[--n]=0;
}
// 显示层按体积编译；保留实际绘制参数与全部阅读子操作。
// Size-optimize presentation while retaining drawing arguments and reader operations.
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
static void draw_font_size_slider(uint8_t *fb) {
    int shown_px = s_reader_slider == 0 ? s_reader_preview_px : s_px;
    char value[16];
    snprintf(value, sizeof(value), "%d", shown_px);
    draw_pill_slider(fb, reader_slider_rect(0), "A", "A", value,
                     shown_px - BOOK_PX_MIN, BOOK_PX_MAX - BOOK_PX_MIN + 1, 20, 31);
}

static void draw_font_settings(uint8_t* fb) {
    // 界面标签独立于正文AA开关，退出后恢复正文设置。/ UI labels stay smooth independently of body AA; restore it afterward.
    bool prior_aa=ttf_get_antialias();ttf_set_antialias(true);
    draw_sheet(fb, reader_font_top(), "文字设置");
    draw_sheet_back(fb,reader_font_top());
    draw_font_size_slider(fb);
    draw_font_pair(fb, s_font_card, "阅读字体", ttf_font_display_name());
    char weight_value[20];reader_weight_value(weight_value,sizeof(weight_value),app_settings_book_weight_fine());
    draw_font_pair(fb, s_weight_card, "字重", weight_value);
    {
        EpdRect card = {36, s_layout_card.y, 612, s_layout_card.height};
        int cy = card.y + card.height / 2;
        ui_fill_round_rect(fb, card, 20, READER_SHEET_MODULE_GRAY);
        ui_text_fixed_vc(fb, card.x + 21, cy, 23, "抗锯齿", EPD_DRAW_ALIGN_LEFT, false);
        draw_reading_switch(fb, (EpdRect){card.x + card.width - 89, cy - 19, 69, 39}, app_settings_book_antialias());
    }
    ui_nav_draw_reader_back_hint(fb);
    ttf_set_antialias(prior_aa);
}
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

static EpdRect reader_weight_rect(int index) { return (EpdRect){index?542:56,909,86,86}; }
static int reader_weight_step(int x,int y) {
    if(ui_rect_hit(reader_weight_rect(0),x,y))return -1;
    if(ui_rect_hit(reader_weight_rect(1),x,y))return 1;
    return 0;
}
static void draw_weight_settings(uint8_t *fb) {
    draw_sheet(fb, 580, "字重");
    draw_sheet_back(fb, 580);
    reader_panel_text_vc(fb, 342, 730, 22, "调整阅读文字粗细", EPD_DRAW_ALIGN_CENTER, false);
    ttf_font_select(TTF_FONT_SLOT_SYSTEM);
    int weight=app_settings_book_weight_fine(),prior_weight=ttf_get_stroke_adjust_fine();
    ttf_set_stroke_adjust_fine(weight);
    ttf_draw_text_px(fb, 342, 833, 48, "阅读文字 Aa 123", EPD_DRAW_ALIGN_CENTER, 0, 15);
    ttf_set_stroke_adjust_fine(prior_weight);
    ui_fill_round_rect(fb,(EpdRect){36,895,612,114},57,UI_SURFACE_SHADE(0xe0));
    for(int i=0;i<2;++i){EpdRect control=reader_weight_rect(i);epd_fill_circle(control.x+43,952,43,UI_GRAY_WHITE,fb);}
    ui_fill_rect_fast((EpdRect){87,951,24,3},weight<=-APP_BOOK_WEIGHT_FINE_MAX?0xa0:0x20,fb);
    ui_fill_rect_fast((EpdRect){573,951,24,3},weight>=APP_BOOK_WEIGHT_FINE_MAX?0xa0:0x20,fb);
    ui_fill_rect_fast((EpdRect){584,941,3,24},weight>=APP_BOOK_WEIGHT_FINE_MAX?0xa0:0x20,fb);
    char value[20];reader_weight_value(value,sizeof(value),weight);
    reader_panel_text_vc(fb,342,936,44,value,EPD_DRAW_ALIGN_CENTER,false);
    reader_panel_text_vc(fb,342,975,20,"像素 · 每次 1/16",EPD_DRAW_ALIGN_CENTER,false);
    reader_panel_text_vc(fb, 342, 1030, 20, "标准保留字体原始笔画", EPD_DRAW_ALIGN_CENTER, false);
    reader_panel_text_vc(fb, 342, 1070, 20, "同时适用于导入字体和书内字体", EPD_DRAW_ALIGN_CENTER, false);
    ui_nav_draw_reader_back_hint(fb);
}

static EpdRect rule_style_rect(int index) {
    return (EpdRect){36 + index * 208, 766, 196, 104};
}

static EpdRect rule_span_rect(int index) {
    return (EpdRect){244 + index * 208, 894, 196, 56};
}

// Size optimization only; retain all drawing arguments and settings behavior.
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
static EpdRect rule_back_rect(void) { return ui_nav_reader_back_rect(); }

static void draw_rule_settings(uint8_t *fb) {
    const int top = 580;
    draw_sheet(fb, top, "阅读线");
    draw_sheet_back(fb, top);
    reader_panel_text(fb, 42, 710, 21, "选择样式", EPD_DRAW_ALIGN_LEFT, false);
    static const char *const names[] = {"无", "虚线", "点线"};
    int selected = app_settings_book_reading_line();
    for (int i = 0; i < 3; ++i) {
        EpdRect card = rule_style_rect(i);
        ui_fill_round_rect(fb, card, 20, READER_SHEET_MODULE_GRAY);
        reader_panel_text_vc(fb, card.x + card.width / 2, card.y + 29, 24, names[i], EPD_DRAW_ALIGN_CENTER, false);
        if (selected == i) epd_fill_circle(card.x + card.width - 18, card.y + 18, 4, UI_GRAY_BLACK, fb);
        if (i) {
            int span = i == 1 ? 14 : 3, step = i == 1 ? 24 : 13;
            int start = card.x + 25, end = card.x + card.width - 25;
            for (int x = start; x < end; x += step)
                ui_fill_rect_fast((EpdRect){x, card.y + 73, x + span <= end ? span : end - x, 2}, 0x48, fb);
        } else reader_panel_text_vc(fb, card.x + card.width / 2, card.y + 73, 17, "不显示", EPD_DRAW_ALIGN_CENTER, false);
    }
    reader_panel_text_vc(fb, 42, 922, 21, "范围", EPD_DRAW_ALIGN_LEFT, false);
    static const char *const spans[] = {"跟随文字", "整行"};
    bool full = app_settings_book_reading_line_full();
    for (int i = 0; i < 2; ++i) {
        EpdRect choice = rule_span_rect(i);
        bool active = full == (i != 0);
        ui_fill_round_rect(fb, choice, 16, READER_SHEET_MODULE_GRAY);
        ui_text_box(fb, (EpdRect){choice.x+8, choice.y+6, choice.width-16, choice.height-12},
                    23, spans[i], EPD_DRAW_ALIGN_CENTER, false);
        if (active) epd_fill_circle(choice.x + choice.width - 18, choice.y + choice.height / 2, 4, UI_GRAY_BLACK, fb);
    }
    ui_nav_draw_reader_back_hint(fb);
}
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif


#define READER_LAYOUT_TOP 380
static EpdRect indent_adjust_rect(int index) {
    const EpdRect controls[] = {{214,1044,100,72}, {322,1044,208,72}, {538,1044,100,72}};
    return controls[index];
}
static EpdRect reader_layout_back_rect(void) { return ui_nav_reader_back_rect(); }
static const EpdRect reader_margin_entry = {36, 818, 298, 78};
static const EpdRect reader_preset_entry = {350, 818, 298, 78};
static int s_preset_confirm_slot = -1;
static int s_preset_confirm_kind = 0; // 1=overwrite, 2=clear
static bool reader_preset_layout_matches(const app_book_layout_preset_t *p);
static void reader_preset_summary(const app_book_layout_preset_t *p, char *buf, size_t cap) {
    const unsigned left = reader_edge(p->edges, READER_EDGE_LEFT);
    const unsigned right = reader_edge(p->edges, READER_EDGE_RIGHT);
    const int track = (int)p->tracking + APP_BOOK_TRACK_MIN;
    if (left == right) {
        snprintf(buf, cap, "%u · 行%u%% · 段%d%% · 字距%+d · 边%u",
                 (unsigned)p->px, (unsigned)p->line, (int)p->para, track, left);
    } else {
        snprintf(buf, cap, "%u · 行%u%% · 段%d%% · 字距%+d · 边%u/%u",
                 (unsigned)p->px, (unsigned)p->line, (int)p->para, track, left, right);
    }
}

static uint32_t reader_margin_edges(void) {
    return s_margin_drag.for_background ? s_background_preview_edges : s_reader_edges;
}

bool app_book_margin_drag_active(void) {
    return s_view == READING && s_reader_panel == READER_PANEL_MARGINS &&
        s_margin_drag.side >= 0 && !s_margin_drag.editing;
}

static EpdRect reader_margin_body(uint32_t edges) {
    return ui_pico_reader_body(reader_immersive(), edges);
}

static EpdRect reader_margin_border(EpdRect body, int side) {
    const int stroke = 2;
    if (side == READER_EDGE_LEFT) return (EpdRect){body.x, body.y, stroke, body.height};
    if (side == READER_EDGE_RIGHT) return (EpdRect){body.x + body.width - stroke, body.y, stroke, body.height};
    if (side == READER_EDGE_TOP) return (EpdRect){body.x, body.y, body.width, stroke};
    return (EpdRect){body.x, body.y + body.height - stroke, body.width, stroke};
}

static EpdRect reader_margin_handle(EpdRect body, int side) {
    const int width = 76, height = 54;
    int x = (UI_LOCK_WIDTH - width) / 2, y = (UI_LOCK_HEIGHT - height) / 2;
    if (side == READER_EDGE_LEFT) x = body.x;
    if (side == READER_EDGE_RIGHT) x = body.x + body.width - width;
    if (side == READER_EDGE_TOP) y = body.y;
    if (side == READER_EDGE_BOTTOM) y = body.y + body.height - height;
    return (EpdRect){x, y, width, height};
}

static void draw_reader_margin_handle(uint8_t *fb, EpdRect body, int side) {
    const EpdRect handle = reader_margin_handle(body, side);
    char value[8];
    snprintf(value, sizeof(value), "%u", reader_edge(s_margin_drag.drawn, side));
    ui_fill_round_rect(fb, handle, 16, UI_GRAY_BLACK);
    ui_text_box(fb, handle, 22, value, EPD_DRAW_ALIGN_CENTER, true);
    ui_image_bw_rect(fb, handle);
}

static void draw_reader_margin_guides(uint8_t *fb) {
    s_reader_overlay_top = 0;
    const EpdRect body = reader_margin_body(s_margin_drag.drawn);
    for (int side = 0; side < 4; ++side)
        ui_fill_rect_fast(reader_margin_border(body, side), UI_GRAY_BLACK, fb);
    for (int side = 0; side < 4; ++side)
        draw_reader_margin_handle(fb, body, side);
}
static int indent_adjust_hit(int x, int y) {
    for(int i=0;i<3;++i){
        EpdRect r=indent_adjust_rect(i);
        r.x-=4;r.width+=8;r.y-=6;r.height+=16;
        if(ui_rect_hit(r,x,y))return i;
    }
    return -1;
}
static void reader_indent_hold_cancel(void) {
    memset(&s_indent_hold,0,sizeof(s_indent_hold));
    s_indent_feedback_pending=false;
}
static void draw_indent_adjustments(uint8_t *fb) {
    bool preview=s_indent_hold.active&&!s_indent_hold.cancelled;
    int value=preview?s_indent_hold.value:app_settings_book_indent_adjust();
    char adjustment[28];snprintf(adjustment,sizeof(adjustment),"%+d px · 复位",value);
    const char *labels[]={"−",adjustment,"+"};
    for(int i=0;i<3;++i){
        EpdRect control=indent_adjust_rect(i);
        bool pressed=preview&&s_indent_hold.control==i;
        ui_fill_round_rect(fb,control,16,pressed?UI_GRAY_BLACK:0xf0);
        ui_text_box(fb,(EpdRect){control.x+8,control.y+5,control.width-16,control.height-10},i==1?22:31,labels[i],EPD_DRAW_ALIGN_CENTER,pressed);
    }
}
static app_redraw_t reader_indent_feedback(app_ctx_t *ctx) {
    ui_text_set_system_scale(true);draw_indent_adjustments(ctx->fb);ui_text_set_system_scale(false);
    s_area=(EpdRect){214,1044,424,72};s_mode=MODE_DU;s_indent_feedback_pending=true;
    return APP_REDRAW_AREA;
}
static bool reader_indent_present(app_ctx_t *ctx,app_redraw_t redraw) {
    bool pending=s_indent_feedback_pending;s_indent_feedback_pending=false;
    if(!pending||redraw!=APP_REDRAW_AREA||s_view!=READING||s_reader_panel!=READER_PANEL_LAYOUT_SETTINGS||ctx->request_app)return false;
    const bool held = s_indent_hold.active && !s_indent_hold.cancelled;
    guard_draw_result(ctx->hl, held
        ? update_display_area_diff_with(ctx->hl, &E0470_FOLLOW_WAVEFORM, MODE_DU, s_area)
        : update_display_ui_control(ctx->hl, s_area));
    return true;
}
// 显示层按体积编译；保留实际绘制参数与全部阅读子操作。
// Size-optimize presentation while retaining drawing arguments and reader operations.
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
static void draw_layout_settings(uint8_t* fb) {
    const int top = READER_LAYOUT_TOP;
    draw_sheet(fb, top, "排版设置");
    draw_sheet_back(fb, top);
    int shown_line = s_reader_slider >= 0 ? s_reader_preview_line : app_settings_book_line_spacing();
    int shown_para = s_reader_slider >= 0 ? s_reader_preview_para : app_settings_book_paragraph_spacing();
    int shown_tracking = s_reader_slider >= 0 ? s_reader_preview_tracking : app_settings_book_tracking();
    char value[24];
    ui_text_box(fb, (EpdRect){42,505,282,38}, 21, "行距", EPD_DRAW_ALIGN_LEFT, false);
    ui_text_box(fb, (EpdRect){360,505,282,38}, 21, "字间距 · px", EPD_DRAW_ALIGN_LEFT, false);
    snprintf(value, sizeof(value), "%d%%", shown_line);
    int line_i = shown_line - BOOK_READER_LINE_MIN;
    if (line_i < 0) line_i = 0;
    if (line_i >= BOOK_READER_LINE_COUNT) line_i = BOOK_READER_LINE_COUNT-1;
    draw_pill_slider(fb, reader_slider_rect(2), "紧", "松", value, line_i, BOOK_READER_LINE_COUNT, 21, 21);
    snprintf(value, sizeof(value), "%+d", shown_tracking + APP_BOOK_TRACK_MIN);
    draw_pill_slider(fb, reader_slider_rect(4), "紧", "松", value, shown_tracking, APP_BOOK_TRACK_COUNT, 21, 21);
    ui_text_box(fb, (EpdRect){42,655,282,38}, 21, "段距", EPD_DRAW_ALIGN_LEFT, false);
    snprintf(value, sizeof(value), "%d%%", shown_para);
    draw_pill_slider(fb, reader_slider_rect(3), "紧", "松", value, app_settings_book_paragraph_level(shown_para), APP_BOOK_PARAGRAPH_COUNT, 21, 21);
    ui_fill_round_rect(fb, reader_margin_entry, 20, 0x44);
    ui_text_box(fb, reader_margin_entry, 25, "页边距", EPD_DRAW_ALIGN_CENTER, true);
    {
        static const app_book_theme_t order[4] = {
            APP_BOOK_THEME_NONE, APP_BOOK_THEME_GRIDNOTE,
            APP_BOOK_THEME_JOURNAL, APP_BOOK_THEME_MODERNIST
        };
        static const char *const preset_labels[4] = {"预设·均衡", "预设·紧凑", "预设·稀疏", "预设·大字"};
        const char *label = "排版预设";
        app_book_layout_preset_t bp;
        bool matched = false;
        for (int i = 0; i < 4; ++i) {
            app_settings_book_builtin_preset(order[i], &bp);
            if (reader_preset_layout_matches(&bp)) { label = preset_labels[i]; matched = true; break; }
        }
        if (!matched) {
            for (int slot = 0; slot < APP_BOOK_CUSTOM_PRESET_COUNT; ++slot) {
                if (reader_preset_layout_matches(app_settings_book_custom_preset((unsigned)slot))) {
                    label = slot == 0 ? "预设·自定1" : "预设·自定2";
                    break;
                }
            }
        }
        ui_fill_round_rect(fb, reader_preset_entry, 20, 0x44);
        ui_text_box(fb, reader_preset_entry, 24, label, EPD_DRAW_ALIGN_CENTER, true);
    }
    ui_text_box(fb,(EpdRect){42,970,154,64},24,"首行缩进",EPD_DRAW_ALIGN_LEFT,false);
    static const char* indent_names[] = {"无", "1字", "2字", "3字"};
    int indent = app_settings_book_indent();
    for (int i = 0; i < 4; ++i) {
        EpdRect choice = {214 + i * 108, 970, 100, 64};
        bool selected = i == indent;
        ui_fill_round_rect(fb, choice, 16, selected ? UI_GRAY_BLACK : UI_SURFACE_SHADE(0xe4));
        ui_text_box(fb,(EpdRect){choice.x+8,choice.y+5,choice.width-16,choice.height-10},23,indent_names[i],EPD_DRAW_ALIGN_CENTER,selected);
    }
    ui_text_box(fb,(EpdRect){42,1044,154,72},24,"缩进微调",EPD_DRAW_ALIGN_LEFT,false);
    draw_indent_adjustments(fb);
    ui_nav_draw_reader_back_hint(fb);
}
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

// 按用户要求恢复在线正式版双列和末行整宽按键入口；绘制与命中共用矩形。
// Restore released paired controls and the full-width final key row, sharing paint/hit geometry.
static EpdRect reading_setting_rect(int index) {
    int extra=reader_ui_extra(56), footer=reader_ui_extra(36);
    if (index < 0 || index >= 9) return (EpdRect){0,0,0,0};
    int row=index/2;
    return (EpdRect){index==8?36:36+(index%2)*314,
        590+row*104-(4-row)*extra-footer,index==8?612:298,98+extra};
}
static int reading_settings_top(void){return rc_root_top();}
static EpdRect reading_toggle_rect(int index) {
    return reading_setting_rect(index == 0 ? 3 : index == 1 ? 5 : index == 2 ? 6 : index == 3 ? 7 : 4);
}
static void draw_reading_switch(uint8_t *fb, EpdRect track, bool on) {
    ui_fill_round_rect(fb, track, 19, on ? 0x38 : UI_SURFACE_SHADE(0xc4));
    int cx = track.x + (on ? 49 : 20);
    epd_fill_circle(cx, track.y + 19, 16, UI_GRAY_WHITE, fb);
    epd_draw_circle(cx, track.y + 19, 16, 0x78, fb);
}
static void draw_reading_item(uint8_t *fb, EpdRect card, const char *title,
                              const char *value, bool cycle) {
    ui_fill_round_rect(fb, card, 20, READER_SHEET_MODULE_GRAY);
    ui_text_box(fb,(EpdRect){card.x+21,card.y+6,card.width-42,card.height/2-12},32,title,EPD_DRAW_ALIGN_LEFT,false);
    char shown[96]; copy_text(shown,sizeof(shown),value);
    for(char *p=shown;*p;++p)if(*p=='\n')*p=' ';
    ui_text_box(fb,(EpdRect){card.x+21,card.y+card.height/2,card.width-76,card.height/2-8},17,shown,EPD_DRAW_ALIGN_LEFT,false);
    ui_draw_icon(fb,card.x+card.width-26,card.y+3*card.height/4,26,
                 cycle ? UI_ICON_ROTATE_CW : UI_ICON_CHEVRON_RIGHT, 0x38);
}
static void draw_reading_card(uint8_t *fb, int index, const char *title,
                              const char *value, bool cycle) {
    EpdRect card = reading_setting_rect(index);
    ui_fill_round_rect(fb, card, 20, READER_SHEET_MODULE_GRAY);
    ui_text_box(fb,(EpdRect){card.x+21,card.y+6,card.width-42,card.height/2-12},23,title,EPD_DRAW_ALIGN_LEFT,false);
    char shown[48]; copy_text(shown,sizeof(shown),value);
    ui_text_box(fb,(EpdRect){card.x+21,card.y+card.height/2,card.width-76,card.height/2-8},26,shown,EPD_DRAW_ALIGN_LEFT,false);
    ui_draw_icon(fb,card.x+card.width-26,card.y+3*card.height/4,26,
                 cycle ? UI_ICON_ROTATE_CW : UI_ICON_CHEVRON_RIGHT, 0x38);
}
static void draw_reading_toggle(uint8_t *fb, int index, const char *title,
                                const char *detail, bool on) {
    (void)detail;
    EpdRect row = reading_toggle_rect(index);
    ui_fill_round_rect(fb,row,20,READER_SHEET_MODULE_GRAY);
    ui_text_box(fb,(EpdRect){row.x+21,row.y+6,row.width-42,row.height/2-12},23,title,EPD_DRAW_ALIGN_LEFT,false);
    ui_text_box(fb,(EpdRect){row.x+21,row.y+row.height/2,166,row.height/2-8},26,on?"开启":"关闭",EPD_DRAW_ALIGN_LEFT,false);
    draw_reading_switch(fb,(EpdRect){row.x+209,row.y+3*row.height/4-19,69,39},on);
}
static void draw_reading_settings(uint8_t*fb){rc_draw_settings(fb);}

static void draw_turn_settings(uint8_t *fb) {
    draw_sheet(fb, 270, "翻页方向");
    draw_sheet_back(fb, 270);
    bool vertical = app_settings_reader_vertical_turn();
    for (int i = 0; i < 2; ++i) {
        int y = 370 + i * 322;
        bool selected = vertical == (i != 0);
        EpdRect card = {36, y, 612, 292};
        ui_fill_round_rect(fb, card, 22, selected ? UI_SURFACE_SHADE(0xe0) : 0xf0);
        EpdRect diagram = {64, y + 37, 182, 220};
        ui_fill_round_rect(fb, diagram, 12, READER_SHEET_MODULE_GRAY);
        ui_draw_control_frame(fb, diagram, 12, 0x58);
        if (i) {
            ui_hairline(fb, diagram.y + 73, 65, 180, 0x58);
            reader_panel_text_vc(fb, 155, diagram.y + 36, 21, "上一页", EPD_DRAW_ALIGN_CENTER, false);
            reader_panel_text_vc(fb, 155, diagram.y + 147, 21, "下一页", EPD_DRAW_ALIGN_CENTER, false);
        } else {
            ui_fill_rect_fast((EpdRect){155, diagram.y + 1, 1, 218}, 0x58, fb);
            ui_text_box(fb,(EpdRect){110-39,diagram.y+94-15,78,30},21,"上一",EPD_DRAW_ALIGN_CENTER,false);
            ui_text_box(fb,(EpdRect){110-39,diagram.y+126-15,78,30},21,"页",EPD_DRAW_ALIGN_CENTER,false);
            ui_text_box(fb,(EpdRect){201-39,diagram.y+94-15,78,30},21,"下一",EPD_DRAW_ALIGN_CENTER,false);
            ui_text_box(fb,(EpdRect){201-39,diagram.y+126-15,78,30},21,"页",EPD_DRAW_ALIGN_CENTER,false);
        }
        ui_text_box(fb,(EpdRect){274,y+43,350,44},32,i ? "上下翻页" : "左右翻页",EPD_DRAW_ALIGN_LEFT,false);
        ui_text_box(fb,(EpdRect){274,y+112,350,44},23,i ? "上 1/3：上一页" : "左侧：上一页",EPD_DRAW_ALIGN_LEFT,false);
        ui_text_box(fb,(EpdRect){274,y+158,350,44},23,i ? "下 2/3：下一页" : "右侧：下一页",EPD_DRAW_ALIGN_LEFT,false);
        ui_text_box(fb,(EpdRect){274,y+213,350,44},21,"左右滑动均可翻页",EPD_DRAW_ALIGN_LEFT,false);
        epd_draw_circle(610, y + 61, 12, 0x38, fb);
        if (selected) epd_fill_circle(610, y + 61, 7, UI_GRAY_BLACK, fb);
    }
    reader_panel_text_vc(fb, 342, 1051, 21,
#if KIIKO_S31_SINGLE_READER
                        "中间打开工具栏 · 按区域翻页",
#else
                        "中间单击全屏 · 全屏按区域翻页 · 上滑返回",
#endif
                        EPD_DRAW_ALIGN_CENTER, false);
    ui_nav_draw_reader_back_hint(fb);
}

static const char *reader_key_label(app_reader_key_action_t action) {
    static const char *const labels[] = {"上一页", "下一页", "阅读工具栏", "切换全屏", "返回主页", "手动全刷", "不操作"};
    return labels[action >= 0 && action < APP_READER_KEY_COUNT ? action : APP_READER_KEY_NONE];
}
static EpdRect reader_key_card(unsigned key) {
#if KIIKO_S31_SINGLE_READER
    static const int columns[] = {1, 0, 2};
    return (EpdRect){36 + columns[key] * 208, 506, 196, 114};
#else
    return (EpdRect){36 + (int)key * 208, 506, 196, 114};
#endif
}
static EpdRect reader_key_preset_card(unsigned preset) { return (EpdRect){36, 769 + (int)(preset - 1) * 148, 612, 136}; }
static bool reader_key_preset_selected(unsigned preset) {
    static const app_reader_key_action_t actions[2][3] = {
        {APP_READER_KEY_PREV, APP_READER_KEY_TOOLS, APP_READER_KEY_NEXT},
#if KIIKO_S31_SINGLE_READER
        {APP_READER_KEY_HOME, APP_READER_KEY_TOOLS, APP_READER_KEY_REFRESH}
#else
        {APP_READER_KEY_HOME, APP_READER_KEY_FULLSCREEN, APP_READER_KEY_TOOLS}
#endif
    };
    for (unsigned i = 0; i < 3; ++i) if (app_settings_reader_key_action(i) != actions[preset - 1][i]) return false;
    return app_settings_reader_hold_action() == (preset == 1 ? APP_READER_KEY_HOME : APP_READER_KEY_REFRESH);
}
static void draw_key_settings(uint8_t *fb) {
    draw_sheet(fb, 270, "按键控制");
    draw_sheet_back(fb, 270);
#if KIIKO_S31_SINGLE_READER
    static const char *const names[] = {"左键", "圆圈键", "右键"};
    const char *hold_label = "圆圈键长按";
    const char *preset_one = "圆圈工具栏 · 左上一页 · 右下一页";
    const char *preset_two = "圆圈工具栏 · 左回首页 · 右全刷";
    const char *hold_home = "圆圈键长按：返回主页";
    const char *hold_refresh = "圆圈键长按：手动全刷";
#else
    static const char *const names[] = {"左键", "中键", "右键"};
    const char *hold_label = "中键长按";
    const char *preset_one = "左上一页 · 中工具栏 · 右下一页";
    const char *preset_two = "左回首页 · 中全屏 · 右工具栏";
    const char *hold_home = "中键长按：返回主页";
    const char *hold_refresh = "中键长按：手动全刷";
#endif
    for (unsigned i = 0; i < 3; ++i) {
        const EpdRect card = reader_key_card(i);
        const int cx = card.x + card.width / 2;
        if (i == 1) {
            epd_draw_circle(cx, 418, 25, UI_GRAY_BLACK, fb);
            epd_draw_circle(cx, 418, 24, UI_GRAY_BLACK, fb);
        } else ui_fill_round_rect(fb, (EpdRect){cx - 26, 415, 52, 6}, 3, UI_GRAY_BLACK);
        reader_panel_text_vc(fb, cx, 473, 22, names[i], EPD_DRAW_ALIGN_CENTER, false);
        ui_fill_round_rect(fb, card, 20, 0xf0);
        ui_text_box(fb,(EpdRect){card.x+17,card.y+7,card.width-57,36},20,"单击",EPD_DRAW_ALIGN_LEFT,false);
        ui_text_box(fb,(EpdRect){card.x+12,card.y+52,card.width-24,52},24,reader_key_label(app_settings_reader_key_action(i)),EPD_DRAW_ALIGN_CENTER,false);
        ui_draw_icon(fb, card.x + card.width - 23, card.y + 24, 20, UI_ICON_CHEVRON_DOWN, 0x38);
    }
    EpdRect hold = {36, 646, 612, 96};
    ui_fill_round_rect(fb, hold, 20, 0xf0);
    ui_text_box(fb,(EpdRect){58,652,238,48},26,hold_label,EPD_DRAW_ALIGN_LEFT,false);
    ui_text_box(fb,(EpdRect){322,652,270,48},25,reader_key_label(app_settings_reader_hold_action()),EPD_DRAW_ALIGN_RIGHT,false);
    ui_draw_icon(fb, 625, 679, 20, UI_ICON_CHEVRON_DOWN, 0x38);
    reader_panel_text(fb, 58, 710, 19, "点击选择长按功能，例如返回主页", EPD_DRAW_ALIGN_LEFT, false);
    for (unsigned preset = 1; preset <= 2; ++preset) {
        EpdRect card = reader_key_preset_card(preset);
        bool selected = reader_key_preset_selected(preset);
        ui_fill_round_rect(fb, card, 20, selected ? UI_SURFACE_SHADE(0xd8) : READER_SHEET_MODULE_GRAY);
        char title[32]; snprintf(title, sizeof(title), "推荐设置 %u", preset);
        ui_text_box(fb,(EpdRect){58,card.y+7,344,49},26,title,EPD_DRAW_ALIGN_LEFT,false);
        ui_text_box(fb,(EpdRect){435,card.y+7,186,49},20,selected?"已应用":"点击应用",EPD_DRAW_ALIGN_RIGHT,false);
        ui_text_box(fb,(EpdRect){58,card.y+59,564,40},21,preset==1?preset_one:preset_two,EPD_DRAW_ALIGN_LEFT,false);
        ui_text_box(fb,(EpdRect){58,card.y+103,564,34},19,preset==1?hold_home:hold_refresh,EPD_DRAW_ALIGN_LEFT,false);
    }
    ui_nav_draw_reader_back_hint(fb);
}
static void draw_key_picker(uint8_t *fb) {
#if KIIKO_S31_SINGLE_READER
    static const char *const titles[] = {"左键功能", "圆圈键功能", "右键功能", "圆圈键长按功能"};
#else
    static const char *const titles[] = {"左键功能", "中键功能", "右键功能", "中键长按功能"};
#endif
    draw_sheet(fb, 270, titles[s_reader_key_pick < 4 ? s_reader_key_pick : 0]);
    draw_sheet_back(fb, 270);
    int row = 0;
    for (int i = 0; i < APP_READER_KEY_COUNT; ++i) {
        if (!app_settings_reader_key_action_allowed(s_reader_key_pick, i)) continue;
        EpdRect card = {36, 390 + row++ * 94, 612, 78};
        bool selected = (s_reader_key_pick == 3 ? app_settings_reader_hold_action() : app_settings_reader_key_action(s_reader_key_pick)) == i;
        ui_fill_round_rect(fb, card, 20, selected ? UI_SURFACE_SHADE(0xd8) : READER_SHEET_MODULE_GRAY);
        reader_panel_text_vc(fb, 58, card.y + 39, 27, reader_key_label(i), EPD_DRAW_ALIGN_LEFT, false);
        epd_draw_circle(608, card.y + 39, 11, 0x38, fb);
        if (selected) epd_fill_circle(608, card.y + 39, 6, UI_GRAY_BLACK, fb);
    }
    reader_panel_text_vc(fb, 342, 1112, 20, s_reader_key_error[0] ? s_reader_key_error : "底部上滑动作可在触摸操作中设置", EPD_DRAW_ALIGN_CENTER, false);
    ui_nav_draw_reader_back_hint(fb);
}

static int reader_font_picker_top(void) { return app_settings_system_font_size()>=150?270:584; }
static EpdRect reader_font_pick_rect(int slot) {
    bool large=app_settings_system_font_size()>=150;
    int columns=large?2:3;
    return (EpdRect){36+(slot%columns)*(large?314:204),
                     reader_font_picker_top()+(large?150:131)+(slot/columns)*146,
                     large?298:180,126};
}
static int reader_font_pages(void) {
    const int count = ttf_font_count();
    return count ? (count + BOOK_FONT_PAGE - 1) / BOOK_FONT_PAGE : 1;
}

typedef struct {
    uint8_t *fb;
    EpdRect card;
    char *name;
} reader_font_preview_t;

static bool draw_font_card_preview(void *data) {
    reader_font_preview_t *preview = data;
    const EpdRect card = preview->card;
    fit_text(preview->name, 25, card.width - 32);
    draw_font_name_with_current_face(preview->fb, card.x + card.width / 2,
                                     card.y + 63, preview->name, card.width - 32);
    return true;
}

static app_redraw_t reader_font_page_key(int key) {
    if (key == UI_KEY_2) {
        s_reader_panel = READER_PANEL_FONT_SETTINGS;
        return APP_REDRAW_PAGE;
    }
    const int next = ui_nav_page_key_step(key, s_font_page, reader_font_pages());
    if (next == s_font_page) return APP_REDRAW_NONE;
    s_font_page = next;
    return APP_REDRAW_PAGE;
}
// Size optimization only; retain all drawing arguments and settings behavior.
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
static void draw_font_picker(uint8_t* fb) {
    const int top = reader_font_picker_top();
    draw_sheet(fb, top, "字体");
    epd_draw_line(55, top + 49, 64, top + 58, UI_GRAY_BLACK, fb);
    epd_draw_line(64, top + 58, 73, top + 49, UI_GRAY_BLACK, fb);
    int count = ttf_font_count();
    const int pages = reader_font_pages();
    char current[96];
    snprintf(current, sizeof(current), "当前选择 · %s  %d/%d", ttf_font_display_name(), s_font_page + 1, pages);
    fit_text(current, 20, 540);
    ui_text_box(fb,(EpdRect){90,top+94,504,32},20,current,EPD_DRAW_ALIGN_CENTER,false);
    int start = s_font_page * BOOK_FONT_PAGE;
    const char *active = ttf_font_path();
    for (int slot = 0; slot < BOOK_FONT_PAGE && start + slot < count; ++slot) {
        const ttf_font_item_t* item = ttf_font_item(start + slot);
        EpdRect card = reader_font_pick_rect(slot);
        bool selected = !strcmp(active, item->path);
        ui_fill_round_rect(fb, card, 18, READER_SHEET_MODULE_GRAY);
        char label[TTF_FONT_NAME_MAX];
        copy_text(label, sizeof(label), font_friendly_name(item));
        reader_font_preview_t preview = {fb, card, label};
        if (!ttf_font_draw_with_path(item->path, draw_font_card_preview, &preview)) {
            fit_fixed_text(label, ui_text_effective_px(25), card.width - 32);
            ui_text_box(fb,ui_inset_rect(card,16),25,label,EPD_DRAW_ALIGN_CENTER,false);
        }
        if (selected) epd_fill_circle(card.x+card.width-22,card.y+22,7,UI_GRAY_BLACK,fb);
    }
    reader_font_choice_finish();
    if (!count) reader_panel_text_vc(fb, 342, 780, 24, "所选字体目录中没有可用字体", EPD_DRAW_ALIGN_CENTER, false);
    ui_nav_draw_page_keys(fb, s_font_page, pages);
}
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif


static EpdRect reader_font_recovery_button(int index) {
    return (EpdRect){66 + index * 286, 764, 266, 82};
}
static void draw_font_recovery(uint8_t *fb) {
    ui_text_set_system_scale(true);
    EpdRect card = {42, 410, 600, 464};
    ui_fill_round_rect(fb, card, 26, UI_GRAY_WHITE);
    ui_draw_control_frame(fb, card, 26, UI_GRAY_BLACK);
    ui_text_box(fb, (EpdRect){66,438,552,80}, 30, "阅读字体加载异常", EPD_DRAW_ALIGN_CENTER, false);
    ui_text_box(fb, (EpdRect){66,538,552,66}, 24, "已多次回退到内建字体", EPD_DRAW_ALIGN_CENTER, false);
    ui_text_box(fb, (EpdRect){66,610,552,66}, 24, "可尝试重启后重新选择", EPD_DRAW_ALIGN_CENTER, false);
    ui_text_box(fb, (EpdRect){66,688,552,58}, 21,
        s_font_recovery_save_failed ? "进度保存失败，请重试" : "重启前将保存阅读进度", EPD_DRAW_ALIGN_CENTER, false);
    for (int i = 0; i < 2; ++i) {
        EpdRect button = reader_font_recovery_button(i);
        ui_fill_round_rect(fb, button, 22, i ? UI_GRAY_BLACK : UI_GRAY_WHITE);
        ui_draw_control_frame(fb, button, 22, UI_GRAY_BLACK);
        ui_text_box(fb, ui_inset_rect(button, 12), 25,
            i ? "立即重启" : "暂不重启", EPD_DRAW_ALIGN_CENTER, i != 0);
    }
    ui_text_set_system_scale(false);
}

// 绘制与命中共用矩形，留出键盘、按钮与底部安全间距。
// Drawing and hit testing share geometry with space around keys, actions and the bottom edge.
#define READER_STATS_TOP 586
#define READER_JUMP_TOP 518
static EpdRect reader_stats_control_rect(int control) {
    if (control == 1) return (EpdRect){32, READER_STATS_TOP + 25, 64, 64};
    if (control == 2) return (EpdRect){54, READER_STATS_TOP + 348, 74, 72};
    if (control == 3) return (EpdRect){128, READER_STATS_TOP + 348, 254, 72};
    if (control == 4) return (EpdRect){382, READER_STATS_TOP + 348, 74, 72};
    if (control == 5) return (EpdRect){476, READER_STATS_TOP + 348, 154, 72};
    if (control == 6) return (EpdRect){36, READER_STATS_TOP + 480, 294, 78};
    if (control == 7) return (EpdRect){354, READER_STATS_TOP + 480, 294, 78};
    return (EpdRect){0};
}
static const char *const reader_numeric_key_labels[] = {
    "1", "2", "3", "4", "5", "6", "7", "8", "9", "清空", "0", "退格",
};
static EpdRect page_number_key_rect(int top, int key) {
    if (key >= 0 && key < 12)
        return (EpdRect){54 + key % 3 * 196, top + 269 + key / 3 * 75, 184, 65};
    if (key == 12) return (EpdRect){54, top + 582, 278, 72};
    if (key == 13) return (EpdRect){352, top + 582, 278, 72};
    return (EpdRect){0};
}
static EpdRect reader_numeric_key_rect(int key) {
    return page_number_key_rect(READER_JUMP_TOP, key);
}

enum { SHELF_JUMP_TOP = 425 };
static const EpdRect s_shelf_jump_back = {36, 79, 58, 58};
static const EpdRect s_shelf_jump_value = {54, SHELF_JUMP_TOP + 138, 576, 78};
static const EpdRect s_shelf_jump_hint = {54, SHELF_JUMP_TOP + 224, 576, 34};
static EpdRect reader_chapter_undo_rect(void) { return (EpdRect){178, 224, 328, 46}; }
static bool reader_chapter_undo_visible(void) {
    return s_chapter_jump_undo.valid && s_text && s_view == READING && !s_search_preview &&
        s_chapter_jump_undo.chapter == s_chapter && s_reader_panel == READER_PANEL_NONE;
}
static int reader_chapter_jump_hit(uint16_t x, uint16_t y) {
    if (s_reader_panel == READER_PANEL_STATS) {
        if (y < READER_STATS_TOP) return 0;
        for (int i = 1; i <= 7; ++i) if (ui_rect_hit(reader_stats_control_rect(i), x, y)) return i;
    } else if (s_reader_panel == READER_PANEL_CHAPTER_JUMP) {
        if (y < READER_JUMP_TOP) return 32;
        for (int i = 0; i < 14; ++i) if (ui_rect_hit(reader_numeric_key_rect(i), x, y)) return 20 + i;
    }
    return -1;
}
// 显示层按体积编译；保留实际绘制参数与全部阅读子操作。
// Size-optimize presentation while retaining drawing arguments and reader operations.
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
static void draw_reader_stats(uint8_t* fb) {
    const int top = READER_STATS_TOP;
    draw_sheet(fb, top, "阅读统计");
    epd_draw_line(55, top + 49, 64, top + 58, UI_GRAY_BLACK, fb);
    epd_draw_line(64, top + 58, 73, top + 49, UI_GRAY_BLACK, fb);
    char values[3][32];
    snprintf(values[0], sizeof(values[0]), "%u%%", percent(s_page));
    book_ticket_format_time(values[1], sizeof(values[1]), s_session_read_ms);
    snprintf(values[2], sizeof(values[2]), "%lu 次", (unsigned long)s_session_turns);
    const char* labels[] = {"阅读进度", "本次阅读", "翻页"};
    ui_fill_round_rect(fb, (EpdRect){24, top + 96, 636, 90}, 22, READER_SHEET_MODULE_GRAY);
    for (int i = 0; i < 3; ++i) {
        int cx = 114 + i * 228;
        ui_text_box(fb,(EpdRect){cx-100,top+100,200,48},33,values[i],EPD_DRAW_ALIGN_CENTER,false);
        ui_text_box(fb,(EpdRect){cx-100,top+154,200,36},20,labels[i],EPD_DRAW_ALIGN_CENTER,false);
        if (i < 2) ui_fill_rect_fast((EpdRect){228 + i * 228, top + 99, 1, 74}, 0x98, fb);
    }
    ui_text_box(fb,(EpdRect){54,top+194,450,36},21,"本书进度",EPD_DRAW_ALIGN_LEFT,false);
    ui_text_box(fb,(EpdRect){514,top+194,116,36},19,values[0],EPD_DRAW_ALIGN_RIGHT,false);
    EpdRect track = {54, top + 240, 576, 12};
    ui_fill_round_rect(fb, track, 6, UI_SURFACE_SHADE(0xd0));
    EpdRect fill = track; fill.width = fill.width * (int)percent(s_page) / 100;
    if (fill.width) ui_fill_round_rect(fb, fill, 6, 0x40);
    ui_hairline(fb, top + 276, 36, 612, 0xb0);
    ui_text_box(fb,(EpdRect){54,top+292,190,38},23,(s_part_more || s_part_base) ? "本段跳转" : "本章跳转",EPD_DRAW_ALIGN_LEFT,false);
    ui_text_box(fb,(EpdRect){258,top+292,372,38},19,s_title,EPD_DRAW_ALIGN_RIGHT,false);
    size_t count = book_layout_page_count();
    size_t draft = count ? (s_chapter_jump_page < count ? s_chapter_jump_page : count - 1) : 0;
    EpdRect stepper = {54, top + 348, 402, 72};
    ui_fill_round_rect(fb, stepper, 36, UI_SURFACE_SHADE(0xe8)); ui_draw_control_frame(fb, stepper, 36, 0x78);
    ui_fill_rect_fast((EpdRect){128,top+360,1,48},0xb0,fb);
    ui_fill_rect_fast((EpdRect){382,top+360,1,48},0xb0,fb);
    ui_text_box(fb,reader_stats_control_rect(2),32,"−",EPD_DRAW_ALIGN_CENTER,false);
    ui_text_box(fb,reader_stats_control_rect(4),32,"+",EPD_DRAW_ALIGN_CENTER,false);
    char page[64];
    snprintf(page,sizeof(page),"%u / %u 页",count ? (unsigned)draft + 1 : 0,(unsigned)count);
    ui_text_box(fb,reader_stats_control_rect(3),26,page,EPD_DRAW_ALIGN_CENTER,false);
    EpdRect jump = reader_stats_control_rect(5);
    ui_fill_round_rect(fb,jump,36,UI_GRAY_BLACK);
    ui_text_box(fb,jump,24,"跳转",EPD_DRAW_ALIGN_CENTER,true);
    char hint[96];
    snprintf(hint,sizeof(hint),"当前第 %u 页，点按数字可输入页码",count ? (unsigned)s_page + 1 : 0);
    ui_text_box(fb,(EpdRect){54,top+432,576,34},18,hint,EPD_DRAW_ALIGN_LEFT,false);
    for (int i = 6; i <= 7; ++i) {
        EpdRect rect=reader_stats_control_rect(i);
        ui_fill_round_rect(fb,rect,20,UI_SURFACE_SHADE(0xd8));ui_draw_control_frame(fb,rect,20,0x68);
        char label[48];
        if(i==6)snprintf(label,sizeof(label),"查看书签 · %u",(unsigned)bookmark_count());
        else copy_text(label,sizeof(label),"最近 30 天");
        ui_text_box(fb,rect,24,label,EPD_DRAW_ALIGN_CENTER,false);
    }
}
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
static void draw_page_number_keys(uint8_t *fb, int top) {
    for (int i = 0; i < 14; ++i) {
        const EpdRect rect = page_number_key_rect(top, i);
        ui_fill_round_rect(fb, rect, i < 12 ? 14 : 36, i == 13 ? UI_GRAY_BLACK : i == 12 ? UI_GRAY_WHITE : UI_SURFACE_SHADE(0xe8));
        ui_draw_control_frame(fb, rect, i < 12 ? 14 : 36, i >= 12 ? 0x58 : 0x98);
        const char *label = i < 12 ? reader_numeric_key_labels[i] : i == 12 ? "取消" : "跳转";
        ui_text_box(fb, rect, i < 9 || i == 10 ? 29 : 23, label, EPD_DRAW_ALIGN_CENTER, i == 13);
    }
}

static void draw_shelf_jump_value(uint8_t *fb) {
    ui_fill_round_rect(fb, s_shelf_jump_value, 18, UI_GRAY_WHITE);
    ui_draw_control_frame(fb, s_shelf_jump_value, 18, 0x58);
    ui_text_box(fb, s_shelf_jump_value, 36, s_shelf_jump_digits, EPD_DRAW_ALIGN_CENTER, false);
    ui_fill_rect_fast(s_shelf_jump_hint, ui_contrast_gray(ui_main_module_gray()), fb);
    char hint[80];
    if (s_shelf_jump_pages < 1) copy_text(hint, sizeof(hint), "没有可跳转的页面");
    else snprintf(hint, sizeof(hint), s_shelf_jump_error ? "请输入 1–%d 之间的页码" : "输入页码（1–%d）",
                  s_shelf_jump_pages);
    ui_text_box(fb, s_shelf_jump_hint, 20, hint, EPD_DRAW_ALIGN_CENTER, false);
}

static void draw_shelf_jump(uint8_t *fb) {
    ui_clear_page(fb);
    ui_nav_status(fb);
    ui_nav_back(fb, s_shelf_jump_back.x, s_shelf_jump_back.y);
    draw_sheet(fb, SHELF_JUMP_TOP, "书架跳页");
    char caption[80];
    snprintf(caption, sizeof(caption), "%s · 共 %d 页",
             s_search_draft[0] ? "搜索结果" : "当前分类", s_shelf_jump_pages);
    ui_text_box(fb, (EpdRect){54, SHELF_JUMP_TOP + 85, 576, 36}, 23, caption, EPD_DRAW_ALIGN_CENTER, false);
    draw_shelf_jump_value(fb);
    draw_page_number_keys(fb, SHELF_JUMP_TOP);
}

static void draw_reader_chapter_jump(uint8_t *fb) {
    const int top=READER_JUMP_TOP;
    draw_sheet(fb,top,"跳转到本章");
    char caption[160];
    snprintf(caption,sizeof(caption),"%s · 共 %u 页",s_title,(unsigned)book_layout_page_count());
    ui_text_box(fb,(EpdRect){54,top+85,576,36},20,caption,EPD_DRAW_ALIGN_CENTER,false);
    EpdRect input={54,top+138,576,78};
    ui_fill_round_rect(fb,input,18,READER_SHEET_MODULE_GRAY);ui_draw_control_frame(fb,input,18,0x58);
    ui_text_box(fb,(EpdRect){74,top+138,60,78},23,"第",EPD_DRAW_ALIGN_CENTER,false);
    ui_text_box(fb,(EpdRect){550,top+138,60,78},23,"页",EPD_DRAW_ALIGN_CENTER,false);
    ui_text_box(fb,(EpdRect){142,top+138,400,78},36,s_chapter_jump_digits,EPD_DRAW_ALIGN_CENTER,false);
    char error[80]={0};
    if(s_chapter_jump_error)snprintf(error,sizeof(error),"请输入 1—%u 之间的页码",(unsigned)book_layout_page_count());
    ui_text_box(fb,(EpdRect){54,top+224,576,34},18,error,EPD_DRAW_ALIGN_CENTER,false);
    draw_page_number_keys(fb, top);
}

static const EpdRect reader_margin_input = {54, READER_JUMP_TOP + 138, 576, 78};
static const EpdRect reader_margin_input_hint = {54, READER_JUMP_TOP + 224, 576, 34};
static const EpdRect reader_margin_confirm = {54, READER_JUMP_TOP + 582, 576, 58};

static void draw_reader_margin_editor(uint8_t *fb) {
    static const char *const titles[] = {"左边距", "右边距", "上边距", "下边距"};
    draw_sheet(fb, READER_JUMP_TOP, titles[s_margin_drag.side]);
    ui_fill_round_rect(fb, reader_margin_input, 18, READER_SHEET_MODULE_GRAY);
    ui_text_box(fb, reader_margin_input, 36, s_margin_drag.digits, EPD_DRAW_ALIGN_CENTER, false);
    ui_text_box(fb, (EpdRect){554, reader_margin_input.y, 56, reader_margin_input.height},
                20, "px", EPD_DRAW_ALIGN_CENTER, false);
    char range[48];
    const unsigned limit = reader_edge_limit(s_margin_drag.side);
    snprintf(range, sizeof(range), "0–%u px", limit);
    ui_text_box(fb, reader_margin_input_hint, 20, s_margin_drag.error ? s_margin_drag.error : range,
                EPD_DRAW_ALIGN_CENTER, false);
    for (int i = 0; i < 12; ++i) {
        EpdRect key = reader_numeric_key_rect(i);
        ui_fill_round_rect(fb, key, 14, READER_SHEET_MODULE_GRAY);
        ui_text_box(fb, key, i == 9 || i == 11 ? 23 : 29, reader_numeric_key_labels[i], EPD_DRAW_ALIGN_CENTER, false);
    }
    ui_fill_round_rect(fb, reader_margin_confirm, 20, 0x44);
    ui_text_box(fb, reader_margin_confirm, 25, "确定", EPD_DRAW_ALIGN_CENTER, true);
    ui_nav_draw_reader_back_hint(fb);
}

// Size optimization only; retain all drawing arguments and settings behavior.
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
static void draw_reader_bookmarks(uint8_t* fb) {
    const int top = 560;
    draw_sheet(fb, top, "书签");
    epd_draw_line(55, top + 49, 64, top + 58, UI_GRAY_BLACK, fb);
    epd_draw_line(64, top + 58, 73, top + 49, UI_GRAY_BLACK, fb);
    reader_bookmarks_t marks = {0};
    bool valid = bookmark_load(&marks);
    int pages = bookmark_pages(valid ? marks.count : 0);
    if (s_bookmark_page >= pages) s_bookmark_page = pages - 1;
    if (valid && marks.count) {
        EpdRect manage = {544, top + 30, 104, 54};
        ui_fill_round_rect(fb, manage, 20, s_bookmark_edit ? UI_SURFACE_SHADE(0xd8) : UI_SURFACE_SHADE(0xe8));
        ui_draw_control_frame(fb, manage, 20, 0x78);
        reader_panel_text_vc(fb, 596, top + 57, 20, s_bookmark_edit ? "完成" : "管理", EPD_DRAW_ALIGN_CENTER, false);
    }
    if (!valid || !marks.count) {
        reader_panel_text_vc(fb, 342, top + 260, 26, "还没有保存书签", EPD_DRAW_ALIGN_CENTER, false);
        reader_panel_text_vc(fb, 342, top + 309, 18, "阅读时点按“书签”即可保存当前位置", EPD_DRAW_ALIGN_CENTER, false);
        return;
    }
    int first = s_bookmark_page * bookmark_rows();
    for (int row = 0; row < bookmark_rows() && first + row < marks.count; ++row) {
        int newest = (int)marks.count - 1 - (first + row);
        const reader_bookmark_entry_t* mark = &marks.entries[newest];
        EpdRect item = bookmark_row_rect(row);
        bool current = mark->chapter == s_chapter && mark->byte_off == s_part_base + book_layout_page_start_offset(s_page);
        bool selected = s_bookmark_edit && (s_bookmark_selected & (UINT32_C(1) << newest));
        ui_fill_round_rect(fb, item, 14, selected ? UI_SURFACE_SHADE(0xc0) : current ? UI_SURFACE_SHADE(0xc8) : UI_SURFACE_SHADE(0xe8));
        ui_draw_control_frame(fb, item, 14, current ? 0x50 : 0x98);
        char chapter[96];
        if (book_chapter_title(mark->chapter, chapter, sizeof(chapter)) != ESP_OK) chapter[0] = 0;
        char where[52];
        if (mark->chapter == s_chapter &&
            mark->byte_off >= s_part_base && mark->byte_off <= s_part_base + s_text_len)
            snprintf(where, sizeof(where), "第 %u 页", (unsigned)book_layout_page_for_offset(mark->byte_off - s_part_base) + 1);
        else snprintf(where, sizeof(where), "章节 %u", (unsigned)mark->chapter + 1);
        int end=item.x+item.width-(s_bookmark_edit?70:20);
        int where_width=ui_text_fixed_width_px(ui_text_effective_px(20),where);
        if(where_width>220)where_width=220;
        int chapter_width=end-where_width-item.x-34;
        fit_text(chapter,24,chapter_width);
        ui_text_box(fb,(EpdRect){item.x+18,item.y+5,chapter_width,item.height/2-10},24,chapter,EPD_DRAW_ALIGN_LEFT,false);
        ui_text_box(fb,(EpdRect){end-where_width,item.y+5,where_width,item.height/2-10},20,where,EPD_DRAW_ALIGN_RIGHT,false);
        ui_text_box(fb,(EpdRect){item.x+18,item.y+item.height/2,item.width-90,item.height/2-5},18,
                    s_bookmark_edit?"点按选择":current?"当前阅读位置":"点按跳转到此处",EPD_DRAW_ALIGN_LEFT,false);
        if (s_bookmark_edit) {
            epd_draw_circle(item.x + item.width - 35, item.y + 36, 12, 0x48, fb);
            if (selected) epd_fill_circle(item.x + item.width - 35, item.y + 36, 7, 0x38, fb);
        }
    }
    if (s_bookmark_edit) {
        EpdRect all = {36, top + 520, 258, 64}, remove = {312, top + 520, 336, 64};
        ui_draw_button(fb, all, "全选本页", false);
        char label[40]; snprintf(label, sizeof(label), "删除已选 · %u", bookmark_selected_count());
        ui_draw_button(fb, remove, label, bookmark_selected_count() > 0);
    }
    char page[32]; snprintf(page, sizeof(page), "‹   %d / %d   ›", s_bookmark_page + 1, pages);
    reader_panel_text_vc(fb, 342, top + 606, 22, page, EPD_DRAW_ALIGN_CENTER, false);
    if (s_bookmark_delete_confirm) {
        EpdRect panel = {54, top + 196, 576, 240};
        ui_fill_round_rect(fb, panel, 24, READER_SHEET_MODULE_GRAY);
        ui_draw_control_frame(fb, panel, 24, 0x48);
        reader_panel_text_vc(fb, 342, top + 252, 27,
                   s_bookmark_delete_error ? "删除失败，请重试" : "删除选中的书签？", EPD_DRAW_ALIGN_CENTER, false);
        reader_panel_text_vc(fb, 342, top + 298, 18, "只删除书签，不影响阅读进度", EPD_DRAW_ALIGN_CENTER, false);
        ui_draw_button(fb, (EpdRect){76, top + 348, 244, 64}, "取消", false);
        ui_draw_button(fb, (EpdRect){364, top + 348, 244, 64}, "确认删除", true);
    }
}
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif


static void draw_reader_stats_recent(uint8_t* fb) {
    const int top = 584;
    draw_sheet(fb, top, "最近 30 天");
    epd_draw_line(55, top + 49, 64, top + 58, UI_GRAY_BLACK, fb);
    epd_draw_line(64, top + 58, 73, top + 49, UI_GRAY_BLACK, fb);
    if (!s_recent_days_valid) {
        reader_panel_text_vc(fb, 342, top + 280, 23, "请先完成日期与时间设置", EPD_DRAW_ALIGN_CENTER, false);
        return;
    }
    uint64_t sum = 0;
    uint32_t maximum = 0;
    for (int i = 0; i < 30; ++i) {
        sum += s_recent_days[i];
        if (s_recent_days[i] > maximum) maximum = s_recent_days[i];
    }
    char total[64];
    snprintf(total, sizeof(total), "累计 %llu 小时 %llu 分钟",
             (unsigned long long)(sum / 3600), (unsigned long long)((sum / 60) % 60));
    reader_panel_text_vc(fb, 342, top + 112, 28, total, EPD_DRAW_ALIGN_CENTER, false);
    const int base_y = top + 438, max_h = 250;
    ui_hairline(fb, base_y, 42, 600, 0xb0);
    for (int i = 0; i < 30; ++i) {
        int h = maximum ? (int)((uint64_t)s_recent_days[i] * max_h / maximum) : 0;
        if (s_recent_days[i] && h < 5) h = 5;
        if (h) ui_fill_round_rect(fb, (EpdRect){47 + i * 20, base_y - h, 10, h}, 5, 0x38);
    }
    reader_panel_text(fb, 42, base_y + 22, 19, "30 天前", EPD_DRAW_ALIGN_LEFT, false);
    reader_panel_text(fb, 642, base_y + 22, 19, "今天", EPD_DRAW_ALIGN_RIGHT, false);
}

// 显示层按体积编译；保留实际绘制参数与全部阅读子操作。
// Size-optimize presentation while retaining drawing arguments and reader operations.
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
static void draw_layout_presets(uint8_t *fb);
static void draw_reader_panel(uint8_t* fb) {
    if(rc_draw_current(fb))return;
    if (s_reader_panel == READER_PANEL_NONE) return;
    ui_text_set_system_scale(true);
    if (reader_tools_visible()) {
        const int top = READER_TOOL_SHEET_TOP;
        draw_reader_sheet_surface(fb, top);
        const char* labels[] = {"目录", "书签", "阅读统计", "阅读设置", "返回主页"};
        for (int i = 0; i < BOOK_TOOL_COUNT; ++i) {
            EpdRect rect = tool_rect(i);
            int cx = rect.x + rect.width / 2;
            bool bookmarked = i == 1 && bookmark_is_current();
            draw_reader_tool_icon(fb, cx, 1138, i, bookmarked);
            ui_text_box(fb,(EpdRect){rect.x+6,1159,rect.width-12,40},20,bookmarked?"已书签":labels[i],EPD_DRAW_ALIGN_CENTER,false);
        }
    } else if (s_reader_panel == READER_PANEL_FONT_SETTINGS) draw_font_settings(fb);
    else if (s_reader_panel == READER_PANEL_WEIGHT_SETTINGS) draw_weight_settings(fb);
    else if (s_reader_panel == READER_PANEL_LAYOUT_SETTINGS) draw_layout_settings(fb);
    else if (s_reader_panel == READER_PANEL_LAYOUT_PRESETS) draw_layout_presets(fb);
    else if (s_reader_panel == READER_PANEL_RULE_SETTINGS) draw_rule_settings(fb);
    else if (s_reader_panel == READER_PANEL_BACKGROUND) draw_background_directory(fb);
    else if (s_reader_panel == READER_PANEL_FONT_PICKER) draw_font_picker(fb);
    else if (s_reader_panel == READER_PANEL_STATS) draw_reader_stats(fb);
    else if (s_reader_panel == READER_PANEL_CHAPTER_JUMP) draw_reader_chapter_jump(fb);
    else if (s_reader_panel == READER_PANEL_BOOKMARKS) draw_reader_bookmarks(fb);
    else if (s_reader_panel == READER_PANEL_STATS_RECENT) draw_reader_stats_recent(fb);
    else if (s_reader_panel == READER_PANEL_REFRESH_SETTINGS) draw_reading_settings(fb);
    else if (s_reader_panel == READER_PANEL_TURN_SETTINGS) draw_turn_settings(fb);
    else if (s_reader_panel == READER_PANEL_KEY_SETTINGS) draw_key_settings(fb);
    else if (s_reader_panel == READER_PANEL_KEY_PICKER) draw_key_picker(fb);
    ui_text_set_system_scale(false);
}
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

/* ---- 绘制与预渲染 / Drawing and preparation ---- */
static uint8_t inline_ink_gray(uint8_t gray) {
    // 解码器已提供灰阶；再次加深并叠加系统对比度会压死抖动前的中间色阶。
    // The decoder already supplies grayscale; extra darkening and UI contrast clip midtones.
    return gray;
}

// PICO 的两个 4 MiB 升级槽限制题头和设置页的代码体积。/ Keep heading and settings code within Pico's 4 MiB slots.
#if defined(__XTENSA__) && defined(__GNUC__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif
#include "apps/book_reader_heading.inc"
#include "apps/book_reader_themes.inc"

#define READER_PRESET_TOP 250
static EpdRect reader_preset_bookfont_rect(void) {
    return (EpdRect){36, 366, 612, 82};
}
static EpdRect reader_preset_builtin_rect(int i) {
    return (EpdRect){36 + (i % 2) * 314, 464 + (i / 2) * 184, 298, 170};
}
static EpdRect reader_preset_custom_rect(int slot) {
    return (EpdRect){36, 868 + slot * 124, 612, 110};
}
static EpdRect reader_preset_custom_btn(int slot, int which) {
    // which: 0=覆盖, 1=清除
    const EpdRect card = reader_preset_custom_rect(slot);
    return (EpdRect){card.x + card.width - 196 + which * 96, card.y + 31, 84, 48};
}
static bool reader_preset_layout_matches(const app_book_layout_preset_t *p) {
    return p && p->valid &&
           p->px == s_px &&
           p->line == (uint16_t)app_settings_book_line_spacing() &&
           p->para == (int8_t)app_settings_book_paragraph_spacing() &&
           p->tracking == app_settings_book_tracking() &&
           p->indent == app_settings_book_indent() &&
           p->indent_adjust == app_settings_book_indent_adjust() &&
           p->reading_line == app_settings_book_reading_line() &&
           p->reading_line_full == (app_settings_book_reading_line_full() ? 1 : 0) &&
           p->reading_line_offset == app_settings_book_reading_line_offset() &&
           p->edges == s_reader_edges;
}
static bool reader_preset_matches(const app_book_layout_preset_t *p) {
    return reader_preset_layout_matches(p);
}
static void draw_layout_presets(uint8_t *fb) {
    draw_sheet(fb, READER_PRESET_TOP, "排版预设");
    draw_sheet_back(fb, READER_PRESET_TOP);
    {
        const EpdRect bf = reader_preset_bookfont_rect();
        const int cy = bf.y + bf.height / 2;
        const bool structured = book_kind_is_structured(book_kind());
        ui_fill_round_rect(fb, bf, 20, READER_SHEET_MODULE_GRAY);
        ui_text_fixed_vc(fb, bf.x + 22, cy, structured ? 24 : 21,
                         structured ? "书内自带格式（字体）" : "书内自带格式（TXT 不适用）",
                         EPD_DRAW_ALIGN_LEFT, false);
        draw_reading_switch(fb, (EpdRect){bf.x + bf.width - 89, cy - 19, 69, 39}, app_settings_book_fonts());
    }
    static const app_book_theme_t order[4] = {
        APP_BOOK_THEME_NONE, APP_BOOK_THEME_GRIDNOTE,
        APP_BOOK_THEME_JOURNAL, APP_BOOK_THEME_MODERNIST
    };
    static const char *const specs1[4] = {
        "46 · 行142% · 段50%",
        "38 · 行115% · 段10%",
        "44 · 行192% · 段100%",
        "56 · 行146% · 段60%"
    };
    static const char *const specs2[4] = {
        "字距+1 · 边34 · 2字",
        "字距-1 · 边18 · 2字",
        "字距+4 · 边58 · 无",
        "字距+1 · 边26 · 2字"
    };
    for (int i = 0; i < 4; ++i) {
        const EpdRect r = reader_preset_builtin_rect(i);
        app_book_layout_preset_t bp;
        app_settings_book_builtin_preset(order[i], &bp);
        const bool selected = reader_preset_layout_matches(&bp);
        ui_fill_round_rect(fb, r, 20, READER_SHEET_MODULE_GRAY);
        if (selected) ui_draw_round_rect(fb, r, 20, UI_GRAY_BLACK);
        theme_draw_swatch(fb, (EpdRect){r.x + 14, r.y + 16, 108, 138}, order[i]);
        ui_text_box(fb, (EpdRect){r.x + 132, r.y + 28, 154, 38}, 25, k_book_theme_names[order[i]],
                    EPD_DRAW_ALIGN_LEFT, false);
        ui_text_box(fb, (EpdRect){r.x + 132, r.y + 78, 158, 28}, 16, specs1[i],
                    EPD_DRAW_ALIGN_LEFT, false);
        ui_text_box(fb, (EpdRect){r.x + 132, r.y + 108, 158, 28}, 16, specs2[i],
                    EPD_DRAW_ALIGN_LEFT, false);
        if (selected) epd_fill_circle(r.x + r.width - 20, r.y + 20, 6, UI_GRAY_BLACK, fb);
    }
    ui_text_box(fb, (EpdRect){42, 828, 300, 34}, 21, "自定义预设（2 个槽位）", EPD_DRAW_ALIGN_LEFT, false);
    for (int slot = 0; slot < APP_BOOK_CUSTOM_PRESET_COUNT; ++slot) {
        const EpdRect card = reader_preset_custom_rect(slot);
        const app_book_layout_preset_t *cp = app_settings_book_custom_preset((unsigned)slot);
        const bool valid = cp && cp->valid;
        const bool active = valid && reader_preset_matches(cp);
        ui_fill_round_rect(fb, card, 20, READER_SHEET_MODULE_GRAY);
        if (active) ui_draw_round_rect(fb, card, 20, UI_GRAY_BLACK);
        char heading[32], detail[80];
        snprintf(heading, sizeof(heading), "自定义 %d", slot + 1);
        if (valid) reader_preset_summary(cp, detail, sizeof(detail));
        else snprintf(detail, sizeof(detail), "空槽位 · 点击保存当前排版");
        ui_text_box(fb, (EpdRect){card.x + 22, card.y + 16, card.width - 230, 38}, 25, heading,
                    EPD_DRAW_ALIGN_LEFT, false);
        ui_text_box(fb, (EpdRect){card.x + 22, card.y + 58, card.width - 230, 34}, 18, detail,
                    EPD_DRAW_ALIGN_LEFT, false);
        if (!valid) {
            EpdRect save_btn = {card.x + card.width - 132, card.y + 31, 108, 48};
            ui_fill_round_rect(fb, save_btn, 16, UI_GRAY_BLACK);
            ui_text_box(fb, save_btn, 21, "保存", EPD_DRAW_ALIGN_CENTER, true);
        } else {
            const bool c_over = s_preset_confirm_slot == slot && s_preset_confirm_kind == 1;
            const bool c_clr = s_preset_confirm_slot == slot && s_preset_confirm_kind == 2;
            EpdRect b0 = reader_preset_custom_btn(slot, 0);
            EpdRect b1 = reader_preset_custom_btn(slot, 1);
            ui_fill_round_rect(fb, b0, 14, c_over ? UI_GRAY_BLACK : UI_GRAY_WHITE);
            ui_text_box(fb, b0, 19, c_over ? "确认?" : "覆盖", EPD_DRAW_ALIGN_CENTER, c_over);
            ui_fill_round_rect(fb, b1, 14, c_clr ? UI_GRAY_BLACK : UI_GRAY_WHITE);
            ui_text_box(fb, b1, 19, c_clr ? "确认?" : "清除", EPD_DRAW_ALIGN_CENTER, c_clr);
        }
    }
    ui_nav_draw_reader_back_hint(fb);
}
#if defined(__XTENSA__) && defined(__GNUC__)
#pragma GCC pop_options
#endif
static void draw_vertical_heading(uint8_t *fb, EpdRect body) {
    reader_heading_t metrics = reader_heading_metrics(s_chapter_heading_title, s_chapter_heading_label, body);
    if (metrics.width)
        draw_vertical_heading_style(fb, body, metrics, s_chapter_heading_title, s_chapter_heading_label);
}

// 重排前把章节题头的几何重新说给排版：竖排留右侧列宽、横排留顶部行高，
// 绘制侧读的是同一组 s_chapter_lead_*。切模式、切全屏、改字号都必须走这里，
// 否则排版按旧模式预留、题头按新模式绘制，题头就会压到正文上。
// Tell the layout the chapter heading geometry before every re-layout: columns to the right in
// vertical setting, rows at the top in horizontal. Drawing reads the same s_chapter_lead_*
// values. Switching mode or full screen or changing the type size must all come through here;
// otherwise the layout reserves for the old mode while the heading draws in the new one and lands
// on top of the body.
// 题头几何按当前模式重算：竖排留右侧列宽、横排留顶部行高。
// height 由调用方按原有规矩算好（首块是插图、或没有可用标题时为 0），这里不再自己推导——
// 无条件按 214 算会把不该出现的题头带出来，正文里那份标题就与它并排成了两个标题。
// Heading geometry for the current mode: columns to the right vertically, rows at the top
// horizontally. `height` arrives already decided by the caller (zero when the first block is an
// illustration or no title is usable); deriving it here unconditionally brought a heading onto
// sheets that should have none, leaving it side by side with the body's own copy.
static void compute_chapter_lead_metrics(const char *title, const char *label, unsigned height,
                                         unsigned size, unsigned *out_height, unsigned *out_width) {
    *out_height = 0;
    *out_width = 0;
    reader_heading_viewport();
    s_heading_layout_size = size;
    const bool vertical = app_settings_book_vertical();
    const int band = reader_heading_band_height(size);
    book_layout_set_heading_extent(vertical ? 2 * reader_heading_column_px(size) + 28 : band);
    book_layout_set_heading_measure(measure_reader_flow_heading);
    book_layout_set_reader_spacing(true);
    if (!book_kind_is_structured(book_kind()) || title == NULL || title[0] == 0 || !height) return;
    if (vertical) {
        *out_width = (unsigned)reader_heading_metrics_at_size(title, label, body_rect(), size).width;
    } else {
        *out_height = (unsigned)horizontal_heading_at_size(NULL, body_rect(), title, label,
            app_settings_book_heading_style(), app_settings_book_heading_align(), size);
    }
}

static void apply_chapter_lead_at_size(const char *title, const char *label, size_t skip,
                                       unsigned height, unsigned size) {
    unsigned lead_height = 0, lead_width = 0;
    compute_chapter_lead_metrics(title, label, height, size, &lead_height, &lead_width);
    if (!lead_height && !lead_width) {
        s_chapter_lead_skip = skip;
        s_chapter_lead_height = s_chapter_lead_width = 0;
        book_layout_set_chapter_lead(0, 0);
        book_layout_set_chapter_lead_width(0);
        return;
    }
    s_chapter_lead_skip = skip;
    s_chapter_lead_height = lead_height;
    s_chapter_lead_width = lead_width;
    if (lead_width) {
        book_layout_set_chapter_lead(skip, 0);
        book_layout_set_chapter_lead_width(lead_width);
    } else {
        book_layout_set_chapter_lead(skip, lead_height);
        book_layout_set_chapter_lead_width(0);
    }
}

// 重排前把题头几何交给排版；调用方须持有绘制锁。所有正文重排都要走这一句，
// 否则换了模式或字号之后，排版按上一次的题头尺寸预留，题头就会压住正文。
// Hand the heading geometry to the layout before a re-layout; the caller holds the draw lock.
// Every body re-layout needs this line, otherwise a mode or size change reserves room for the
// previous heading and the heading lands on the body.
static void apply_chapter_lead(const char *title, const char *label, size_t skip, unsigned height) {
    apply_chapter_lead_at_size(title, label, skip, height, app_settings_book_heading_size());
}

static void refresh_chapter_lead(void) {
    apply_chapter_lead(s_chapter_heading_title, s_chapter_heading_label, s_chapter_lead_skip,
                       s_chapter_lead_row_height);
}

static void reader_background_geometry(bool active) {
    s_reader_has_background = active;
    book_layout_set_image_bleed_width(active ? 0 : UI_LOCK_WIDTH);
}

static app_redraw_t reader_background_commit(void) {
    s_background_apply_pending = false;
    if (!s_text || s_view != READING) return APP_REDRAW_NONE;
    const char *path = s_background_apply_path;
    const bool had_background = s_reader_has_background;
    const uint32_t old_edges = s_reader_edges;
    char old_path[288];
    copy_text(old_path, sizeof(old_path), app_settings_book_background_path());
    const uint8_t old_bg_mode = app_settings_book_background_status_mode();
    const bool from_preview = *path && s_reader_panel == READER_PANEL_BACKGROUND_PREVIEW;
    if (*path && !reader_background_prepare_safe(path)) {
        copy_text(s_background_preview_notice, sizeof(s_background_preview_notice), "背景无法加载，请重试");
        return APP_REDRAW_PAGE;
    }
    const size_t offset = book_layout_page_start_offset(s_page);
    lock_draw();
    invalidate_prep();
    if (from_preview) s_reader_edges = s_background_preview_edges;
    reader_background_geometry(*path != 0);
    refresh_chapter_lead();
    bool laid_out = book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    if (!laid_out) {
        unlock_draw();
        reader_background_reclaim_headroom(true);
        lock_draw();
        laid_out = book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    }
    const bool layout_saved = laid_out && app_settings_try_book_background_layout(path, s_reader_edges);
    bool saved = layout_saved;
    if (saved && from_preview && !app_settings_set_book_background_status_mode(s_background_preview_status_mode)) {
        saved = false;
    }
    bool restored = true;
    if (!saved) {
        if (layout_saved) (void)app_settings_try_book_background_layout(old_path, old_edges);
        (void)app_settings_set_book_background_status_mode(old_bg_mode);
        s_reader_edges = old_edges;
        reader_background_geometry(had_background);
        refresh_chapter_lead();
        restored = book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    }
    if (saved || restored) s_page = book_layout_page_for_offset(offset);
    unlock_draw();
    if (!restored) {
        free_book();
        s_view = SHELF;
        copy_text(s_message, sizeof(s_message), "排版失败，请重新打开图书");
        return APP_REDRAW_PAGE;
    }
    if (!saved) {
        if (had_background && *old_path) (void)reader_background_prepare_safe(old_path);
        else ui_reader_background_release();
        prepare_inline_image();
        const char *message = laid_out ? "保存失败，请重试" : "背景排版失败，请重试";
        char *notice = s_reader_panel == READER_PANEL_BACKGROUND_PREVIEW
            ? s_background_preview_notice : s_background_notice;
        copy_text(notice, sizeof(s_background_notice), message);
        return APP_REDRAW_PAGE;
    }
    s_background_ready = s_background_prepare_pending = false;
    reader_margin_preview_release();
    if (!*path) ui_reader_background_release();
    free(s_backgrounds); s_backgrounds = NULL; s_background_count = s_background_page = 0;
    s_reader_panel = READER_PANEL_NONE;
    s_reader_text_frame = false;
    release_page_images();
    prepare_inline_image();
    save_progress();
    return APP_REDRAW_FULL;
}

// PR9 未知尺寸整页图没有混排槽；在调用侧适配原有位图缓存。/ PR9's unknown-size page has no inline slot; adapt the bitmap cache here.
static int reader_image_slots(size_t page) {
    int count = book_layout_page_image_count(page);
    return count ? count : book_layout_page_image(page) >= 0 ? 1 : 0;
}
static bool reader_image_slot(size_t page, int slot, int *index, int *y, int *width, int *height) {
    if (book_layout_page_image_count(page))
        return book_layout_page_image_at(page, slot, index, y, width, height);
    int image = book_layout_page_image(page);
    if (slot != 0 || image < 0) return false;
    // 未知尺寸的整页图同样通栏，不能拿正文栏宽当上限。
    // An unknown-size whole-page image bleeds as well, so the body column is not its ceiling.
    EpdRect band = book_layout_image_rect();
    if (index) *index = image;
    if (y) *y = 0;
    if (width) *width = band.width;
    if (height) *height = band.height;
    return true;
}
// 整数平方根：双指距离只用来比比例，不必引入浮点。
// Integer square root: pinch distance only feeds a ratio, so no floating point is needed.
static uint32_t reader_sqrt(uint32_t v) {
    uint32_t r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return r;
}

// 缓存必须属于当前阅读页和布局；解码失败或换章时不能引用旧槽。
// Require the active page and layout: failed decoding or chapter changes cannot borrow stale slots.
static bool reader_image_cache_ready(void) {
    return s_view == READING && s_text && !app_settings_reader_hide_images() &&
        s_page_images && s_page_image_count > 0 && s_page_images_for == s_page &&
        s_page_images_generation == book_layout_generation();
}

// 这一页是不是整屏只有一张插图，且它的灰阶位图已经就绪。
// Whether this page is one illustration and nothing else, with its gray bitmap decoded.
static bool reader_single_image_page(void) {
    return reader_image_cache_ready() &&
           book_layout_page_image(s_page) >= 0 && reader_image_slots(s_page) == 1 &&
           s_page_image_count == 1 && s_page_images[0].gray &&
           s_page_images[0].width > 0 && s_page_images[0].height > 0;
}


// 当前缩放目标：整页插图的唯一一张，或正文里双击进入缩放的那一张。
// Zoom target: the sole illustration of a whole-page sheet, or the inline image a double tap
// opened in zoom mode.
static const reader_image_t *reader_zoom_image(void) {
    if (!reader_image_cache_ready()) return NULL;
    if (s_zoom_active)
        return s_zoom_slot >= 0 && s_zoom_slot < s_page_image_count &&
            s_page_images[s_zoom_slot].gray && s_page_images[s_zoom_slot].width > 0 &&
            s_page_images[s_zoom_slot].height > 0 ? &s_page_images[s_zoom_slot] : NULL;
    return reader_single_image_page() ? &s_page_images[0] : NULL;
}
// 有可缩放目标（整页插图，或已进入正文插图缩放模式）。
// Whether a zoom surface is available: a whole-page illustration, or an inline image already
// opened in zoom mode.
static bool reader_zoom_mode(void) {
    return s_reader_panel == READER_PANEL_NONE && !s_toolbar && reader_zoom_image() != NULL;
}

static bool reader_image_zoomed(void) {
    return s_zoom_active || (s_image_zoom_page == s_page && s_image_zoom > READER_IMAGE_ZOOM_MIN);
}

// 1:1 时缩放目标在插图区域里的显示尺寸：等比缩小到能放下，不放大。
// The display size of the zoom target at 1:1: aspect-fit into the illustration region, never
// upscaled.
static void reader_image_base_size(int *out_w, int *out_h) {
    const reader_image_t *image = reader_zoom_image();
    EpdRect band = book_layout_image_rect();
    int64_t w = image ? image->width : 1, h = image ? image->height : 1;
    if (w > band.width) { h = h * band.width / w; w = band.width; }
    if (h > band.height) { w = w * band.height / h; h = band.height; }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    *out_w = (int)w;
    *out_h = (int)h;
}

// 正文里按点选中的插图槽；不在任何插图矩形里返回 false。
// The inline illustration slot under a tap, or false when the tap misses every image rectangle.
static bool reader_inline_image_at(uint16_t x, uint16_t y, int *slot) {
    if (!slot || s_reader_panel != READER_PANEL_NONE || s_toolbar || !reader_image_cache_ready()) return false;
    EpdRect band = book_layout_image_rect();
    for (int i = 0; i < reader_image_slots(s_page) && i < s_page_image_count; ++i) {
        int iy = 0, width = 0, height = 0;
        if (!reader_image_slot(s_page, i, NULL, &iy, &width, &height)) continue;
        const reader_image_t *image = &s_page_images[i];
        if (!image->gray || image->width <= 0 || image->height <= 0) continue;
        int left = band.x + (band.width - image->width) / 2;
        int top = band.y + iy + (height - image->height) / 2;
        if (iy == 0) top = reader_image_top();
        if (x >= left && x < left + image->width && y >= top && y < top + image->height) {
            *slot = i;
            return true;
        }
    }
    return false;
}

// 这一页上点到的是不是一张插图（正文插图或整页插图）。
// Whether a tap landed on an illustration of the current page.
static bool reader_page_image_hit(uint16_t x, uint16_t y) {
    int slot = 0;
    return reader_inline_image_at(x, y, &slot);
}

// 图片中心活动范围：图比区域大时图像边缘不能缩进区域里，比区域小时固定在中心。
// Where the image centre may sit: while the image is larger than the region its edges must not
// pull inside it, and while it is smaller the centre stays put.
static void reader_image_clamp_center(int *cx, int *cy, int w, int h, EpdRect band) {
    if (w <= band.width) *cx = band.x + band.width / 2;
    else {
        int low = band.x + band.width - w / 2, high = band.x + w / 2;
        if (*cx < low) *cx = low;
        if (*cx > high) *cx = high;
    }
    if (h <= band.height) *cy = band.y + band.height / 2;
    else {
        int low = band.y + band.height - h / 2, high = band.y + h / 2;
        if (*cy < low) *cy = low;
        if (*cy > high) *cy = high;
    }
}

// 4x4 有序抖动点阵：连续 DU 只认纯黑/纯白，靠点的密度表现灰阶。
// 4x4 ordered-dither matrix: continuous DU only drives pure black and white, so dot density
// carries the gray level.
static const uint8_t s_bayer4[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

// 把 0=黑…255=白 的一档灰度摊成纯黑/白点阵。/ Turn a 0=black..255=white tone into black/white dots.
static uint8_t reader_bw_tone(uint8_t gray, int x, int y) {
    const unsigned threshold = (unsigned)s_bayer4[((y & 3) << 2) | (x & 3)] * 16u + 8u;
    return gray >= threshold ? 0xff : 0x00;
}

// 双线性取样：放大时比最近邻平滑，缩小时也不会出现整片跳变。
// Bilinear sampling: smoother than nearest neighbour when enlarging, without whole-pixel jumps
// when shrinking.
static uint8_t reader_sample_bilinear(const reader_image_t *image, int sx_fp, int sy_fp) {
    int x0 = sx_fp >> 16, y0 = sy_fp >> 16;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x0 >= image->width) x0 = image->width - 1;
    if (y0 >= image->height) y0 = image->height - 1;
    int x1 = x0 + 1 < image->width ? x0 + 1 : x0;
    int y1 = y0 + 1 < image->height ? y0 + 1 : y0;
    unsigned fx = ((unsigned)sx_fp >> 8) & 0xffu, fy = ((unsigned)sy_fp >> 8) & 0xffu;
    const uint8_t *p = image->gray;
    unsigned top = (unsigned)p[(size_t)y0 * image->width + x0] * (256u - fx) +
                   (unsigned)p[(size_t)y0 * image->width + x1] * fx;
    unsigned bottom = (unsigned)p[(size_t)y1 * image->width + x0] * (256u - fx) +
                      (unsigned)p[(size_t)y1 * image->width + x1] * fx;
    return (uint8_t)((top * (256u - fy) + bottom * fy) >> 16);
}

// 物理像素转为逻辑坐标。用两条轴的步长顺序写入面板帧缓冲。
// Convert panel pixels to logical coordinates, then use axis increments to write in framebuffer order.
static void reader_phys_to_logical(int px, int py, int *lx, int *ly) {
    switch (epd_get_rotation()) {
    case EPD_ROT_PORTRAIT: *lx = py; *ly = epd_width() - 1 - px; break;
    case EPD_ROT_INVERTED_LANDSCAPE: *lx = epd_width() - 1 - px; *ly = epd_height() - 1 - py; break;
    case EPD_ROT_INVERTED_PORTRAIT: *lx = epd_height() - 1 - py; *ly = px; break;
    default: *lx = px; *ly = py; break;
    }
}

// 拖动只采最近点；松手仍使用双线性灰阶。整字节覆盖两个像素，边缘只改对应半字节。
// Use nearest sampling in motion and bilinear grayscale on release. Write pixel pairs as bytes,
// preserving the neighboring nibble at an odd boundary.
static void __attribute__((optimize("O2"))) reader_zoom_raster(
    uint8_t *fb, const reader_image_t *image, EpdRect logical, int left, int top, int width, int height, bool bw
) {
    const EpdRect panel = ui_rotate_rect_to_fb(logical);
    const size_t stride = (size_t)epd_width() / 2;
    const int right = panel.x + panel.width;
    int lx0, ly0, lx1, ly1, lx2, ly2;
    reader_phys_to_logical(panel.x, panel.y, &lx0, &ly0);
    reader_phys_to_logical(panel.x + 1, panel.y, &lx1, &ly1);
    reader_phys_to_logical(panel.x, panel.y + 1, &lx2, &ly2);
    const int logical_x_step = lx1 - lx0, logical_y_step = ly1 - ly0;
    const int sx_step = (int)(((int64_t)image->width << 16) / width);
    const int sy_step = (int)(((int64_t)image->height << 16) / height);
    const int sx_column = logical_x_step * sx_step, sy_column = logical_y_step * sy_step;
    const int sx_row = (lx2 - lx0) * sx_step, sy_row = (ly2 - ly0) * sy_step;
    for (int py = panel.y, lx_row = lx0, ly_row = ly0,
             sx0 = (lx0 - left) * sx_step, sy0 = (ly0 - top) * sy_step;
         py < panel.y + panel.height;
         ++py, lx_row += lx2 - lx0, ly_row += ly2 - ly0, sx0 += sx_row, sy0 += sy_row) {
        uint8_t *out = fb + (size_t)py * stride + (size_t)panel.x / 2;
        unsigned packed = panel.x & 1 ? *out & 0x0f : 0;
        for (int px = panel.x, lx = lx_row, ly = ly_row, sx = sx0, sy = sy0; px < right;
             ++px, lx += logical_x_step, ly += logical_y_step, sx += sx_column, sy += sy_column) {
            const uint8_t tone = bw
                ? reader_bw_tone(image->gray[(size_t)(sy >> 16) * image->width + (sx >> 16)], px, py)
                : ui_image_dither_gray(inline_ink_gray(reader_sample_bilinear(image, sx, sy)), lx, ly);
            if (px & 1) *out++ = packed | (tone & 0xf0);
            else packed = tone >> 4;
        }
        if (right & 1) *out = (*out & 0xf0) | packed;
    }
}

static bool draw_zoomed_image(uint8_t *fb, EpdRect band, int scale, int cx, int cy, bool bw) {
    const reader_image_t *image = reader_zoom_image();
    if (!fb || !image || image->width > INT16_MAX || image->height > INT16_MAX ||
        scale < READER_IMAGE_ZOOM_MIN || scale > READER_IMAGE_ZOOM_MAX) return false;
    if (!epd_width() || (epd_width() & 1) || epd_height() <= 0) return false;
    int right = band.x + band.width, bottom = band.y + band.height;
    if (band.x < 0) band.x = 0;
    if (band.y < 0) band.y = 0;
    if (right > epd_rotated_display_width()) right = epd_rotated_display_width();
    if (bottom > epd_rotated_display_height()) bottom = epd_rotated_display_height();
    if (right <= band.x || bottom <= band.y) return false;
    band.width = right - band.x;
    band.height = bottom - band.y;

    int base_w, base_h;
    reader_image_base_size(&base_w, &base_h);
    const int width = (int)((int64_t)base_w * scale / READER_IMAGE_ZOOM_MIN);
    const int height = (int)((int64_t)base_h * scale / READER_IMAGE_ZOOM_MIN);
    const int left = cx - width / 2, top = cy - height / 2;
    const int x0 = left > band.x ? left : band.x;
    const int y0 = top > band.y ? top : band.y;
    const int x1 = left + width < right ? left + width : right;
    const int y1 = top + height < bottom ? top + height : bottom;
    if (bw && (x0 != band.x || y0 != band.y || x1 != right || y1 != bottom))
        ui_fill_rect_fast(band, UI_GRAY_WHITE, fb);
    if (x1 > x0 && y1 > y0)
        reader_zoom_raster(fb, image, (EpdRect){x0, y0, x1 - x0, y1 - y0}, left, top, width, height, bw);
    return true;
}

static void zoom_record_presented(void) {
    s_image_zoom_presented.scale = s_image_zoom;
    s_image_zoom_presented.cx = s_image_zoom_cx;
    s_image_zoom_presented.cy = s_image_zoom_cy;
}

static void reader_zoom_reset(void) {
    s_zoom_active = false; s_zoom_slot = -1;
    s_image_zoom = READER_IMAGE_ZOOM_MIN; s_image_zoom_page = SIZE_MAX;
    s_image_zoom_start_distance = 0; s_image_pan_active = false;
    s_image_zoom_bw = false; s_reader_tap.pending = false;
    s_image_zoom_draw_ms = 0;
    s_zoom_present = ZOOM_PRESENT_NONE;
}

// 命中页内注号图标：用排版槽位判定，不要求图像已解码，GIF解码失败也能弹注。
// Hit-test a marker by its layout slot so the card still opens when the icon did not decode.
// 交互参考 whiteos（https://github.com/446599/whiteos，固件源码 Apache-2.0）的 EPUB 脚注卡片：
// 点击注号在其附近弹卡片、点击空白关闭；本仓库未复制其源码，实现为独立编写。
// Interaction reference: whiteos (https://github.com/446599/whiteos, firmware source Apache-2.0)
// pops a note card near the marker and closes on blank taps; no source was copied and this
// implementation is written independently.
static int reader_footnote_hit(uint16_t x, uint16_t y, EpdRect *marker) {
    if (!s_notes || !s_note_count) return -1;
    EpdRect band = book_layout_image_rect();
    // 热区比 1em 图标大一圈：上下各留约 1/2 字号，左右各留约 1 字号，手指好点。
    // Hotspot pads the 1em icon by ~half a font above/below and ~one font left/right.
    const int pad_x = s_px > 0 ? s_px : 20;
    const int pad_y = s_px > 0 ? s_px / 2 : 10;
    // 文字注号按排版记下的行内矩形命中（注号是正文文字，没有图标）。
    // Text markers hit-test their in-line rect: they are body text, not icons.
    const int text_markers = book_layout_page_note_marker_count(s_page);
    for (int i = 0; i < text_markers; ++i) {
        int note = -1, mx = 0, my = 0, mw = 0, mh = 0;
        if (!book_layout_page_note_marker_rect(s_page, i, &note, &mx, &my, &mw, &mh)) continue;
        if (note < 0 || (size_t)note >= s_note_count) continue;
        EpdRect rect = {mx, my, mw > 0 ? mw : pad_x, mh > 0 ? mh : pad_x};
        EpdRect hot = {mx - pad_x, my - pad_y, rect.width + pad_x * 2, mh + pad_y * 2};
        if (!ui_rect_hit(hot, x, y)) continue;
        if (marker) *marker = rect;
        return note;
    }
    for (int i = 0; i < reader_image_slots(s_page); ++i) {
        int index = -1, raw_x = -1, slot_y = 0, width = 0, height = 0;
        if (!book_layout_page_image_rect(s_page, i, &index, &raw_x, &slot_y, &width, &height)) continue;
        int left = raw_x >= 0 ? raw_x : band.x + (band.width - width) / 2;
        int top = band.y + slot_y;
        if (slot_y == 0) top = reader_image_top();
        EpdRect rect = {left, top, width, height};
        EpdRect hot = {left - pad_x, top - pad_y, width + pad_x * 2, height + pad_y * 2};
        if (!ui_rect_hit(hot, x, y)) continue;
        for (size_t n = 0; n < s_note_count; ++n) {
            if (s_notes[n].image != index) continue;
            if (marker) *marker = rect;
            return (int)n;
        }
        return -1;
    }
    return -1;
}
static uint32_t note_utf8_cp(const char *s, size_t len, size_t *step) {
    unsigned char c = (unsigned char)s[0];
    size_t n = 1;
    if (c >= 0xf0) n = 4;
    else if (c >= 0xe0) n = 3;
    else if (c >= 0xc0) n = 2;
    if (n > len) { *step = 1; return c; }
    uint32_t cp = c;
    if (n == 2) cp = ((uint32_t)(c & 0x1f) << 6) | ((unsigned char)s[1] & 0x3f);
    else if (n == 3) cp = ((uint32_t)(c & 0x0f) << 12) |
        (((unsigned char)s[1] & 0x3f) << 6) | ((unsigned char)s[2] & 0x3f);
    else if (n == 4) cp = ((uint32_t)(c & 0x07) << 18) |
        (((unsigned char)s[1] & 0x3f) << 12) |
        (((unsigned char)s[2] & 0x3f) << 6) | ((unsigned char)s[3] & 0x3f);
    *step = n;
    return cp;
}

static bool note_cp_is_wrapper(uint32_t cp) {
    return cp <= ' ' || cp == 0xa0 || cp == 0x200b || cp == 0x200c || cp == 0x200d ||
           cp == 0x2060 || cp == 0xfeff || cp == 0x3000 ||
           cp == '[' || cp == ']' || cp == '(' || cp == ')' || cp == '{' || cp == '}' ||
           cp == 0x3014 || cp == 0x3015 || cp == 0xff08 || cp == 0xff09 ||
           cp == 0x3010 || cp == 0x3011 || cp == 0x300c || cp == 0x300d ||
           cp == 0xff3b || cp == 0xff3d;
}

static bool note_cp_is_closing_punct(uint32_t cp) {
    return cp == 0x3002 || cp == 0xff0c || cp == 0x3001 || cp == 0xff1a || cp == 0xff1b ||
           cp == 0xff01 || cp == 0xff1f || cp == 0x201d || cp == 0x2019 || cp == 0xff09 ||
           cp == 0x3015 || cp == 0x3011 || cp == 0x300b || cp == 0x300d || cp == 0x300f ||
           cp == '.' || cp == ',' || cp == ';' || cp == ':' || cp == '!' || cp == '?' ||
           cp == ')' || cp == ']';
}

// 识别正文注号是否为短角标（如 [1]/①/注1/*）；长词组注号走下划线，避免圆标遮挡正文。
// Classify a text marker as a short circular badge vs an annotated word/phrase (underlined).
static bool reader_footnote_marker_label(int note_idx, char *badge, size_t badge_cap) {
    if (badge && badge_cap) badge[0] = 0;
    if (!s_notes || note_idx < 0 || (size_t)note_idx >= s_note_count || !s_text) return false;
    const html_note_t *note = &s_notes[note_idx];
    if (note->image >= 0 || !note->marker_len || note->marker_offset + note->marker_len > s_text_len)
        return false;
    const char *src = s_text + note->marker_offset;
    size_t len = note->marker_len;
    uint32_t cps[8];
    int count = 0;
    for (size_t i = 0; i < len && count < 8;) {
        size_t step = 1;
        uint32_t cp = note_utf8_cp(src + i, len - i, &step);
        i += step;
        if (note_cp_is_wrapper(cp)) continue;
        cps[count++] = cp;
    }
    if (!count || count > 4) return false;
    int num = -1;
    if (count == 1) {
        uint32_t c = cps[0];
        if (c >= 0x2460 && c <= 0x2473) num = (int)(c - 0x2460 + 1);       // ①..⑳
        else if (c >= 0x2474 && c <= 0x2487) num = (int)(c - 0x2474 + 1);  // ⑴..⒇
        else if (c >= 0x2488 && c <= 0x249b) num = (int)(c - 0x2488 + 1);  // ⒈..⒛
        else if (c >= 0x2776 && c <= 0x277f) num = (int)(c - 0x2776 + 1);  // ❶..❿
        else if (c >= '0' && c <= '9') num = (int)(c - '0');
        else if (c >= 0xff10 && c <= 0xff19) num = (int)(c - 0xff10);
        else if (c == '*' || c == 0x2020 || c == 0x2021 || c == 0x203b || c == 0x00a7 || c == 0x6ce8) {
            if (badge && badge_cap) {
                if (c == 0x6ce8) snprintf(badge, badge_cap, "注");
                else if (c == 0x203b) snprintf(badge, badge_cap, "※");
                else if (c == 0x2020) snprintf(badge, badge_cap, "†");
                else if (c == 0x2021) snprintf(badge, badge_cap, "‡");
                else if (c == 0x00a7) snprintf(badge, badge_cap, "§");
                else snprintf(badge, badge_cap, "*");
            }
            return true;
        } else return false;
    } else {
        int start = (cps[0] == 0x6ce8) ? 1 : 0; // "注1" / "注12"
        if (count - start <= 0 || count - start > 3) return false;
        int val = 0;
        for (int k = start; k < count; ++k) {
            int d = -1;
            if (cps[k] >= '0' && cps[k] <= '9') d = (int)(cps[k] - '0');
            else if (cps[k] >= 0xff10 && cps[k] <= 0xff19) d = (int)(cps[k] - 0xff10);
            if (d < 0) return false;
            val = val * 10 + d;
        }
        num = val;
    }
    if (num >= 0 && num <= 999) {
        if (badge && badge_cap) snprintf(badge, badge_cap, "%d", num);
        return true;
    }
    return false;
}

static EpdRect reader_footnote_badge_pill(EpdRect rect, const char *label, EpdRect body) {
    int d = (s_px > 0 ? s_px : 44) * 60 / 100;
    if (d < 24) d = 24;
    if (d > 30) d = 30;
    int chars = 0;
    if (label) {
        size_t len = strlen(label);
        for (size_t i = 0; i < len;) {
            size_t step = 1;
            (void)note_utf8_cp(label + i, len - i, &step);
            i += step;
            ++chars;
        }
    }
    int pw = chars >= 3 ? d + 16 : (chars >= 2 ? d + 8 : d);
    int px = rect.x + (rect.width - pw) / 2;
    if (rect.width < pw && px < rect.x) px = rect.x;
    if (px < body.x) px = body.x;
    if (px + pw > body.x + body.width) px = body.x + body.width - pw;
    int py = rect.y + 2;
    if (py < body.y) py = body.y;
    if (py + d > body.y + body.height) py = body.y + body.height - d;
    return (EpdRect){px, py, pw, d};
}

static void draw_reader_footnote_badge(uint8_t *fb, int note_idx, EpdRect rect, EpdRect body, bool active) {
    char label[12];
    if (reader_footnote_marker_label(note_idx, label, sizeof(label))) {
        int cx0 = rect.x < 0 ? 0 : rect.x;
        int cy0 = rect.y < body.y ? body.y : rect.y;
        int cx1 = rect.x + rect.width > UI_LOCK_WIDTH ? UI_LOCK_WIDTH : rect.x + rect.width;
        int cy1 = rect.y + rect.height > body.y + body.height ? body.y + body.height : rect.y + rect.height;
        if (cx1 > cx0 && cy1 > cy0) {
            EpdRect clear_rect = {cx0, cy0, cx1 - cx0, cy1 - cy0};
            ui_fill_rect_fast(clear_rect, UI_GRAY_WHITE, fb);
            if (app_settings_book_background_path()[0])
                paint_reader_background(fb, clear_rect, app_settings_book_background_status_mode());
        }
        EpdRect pill = reader_footnote_badge_pill(rect, label, body);
        int text_px = pill.height - 9;
        if (text_px < 14) text_px = 14;
        if (active) {
            ui_fill_round_rect_aa(fb, pill, pill.height / 2, 0x1e);
            ui_text_composite_vc(fb, pill.x + pill.width / 2, pill.y + pill.height / 2,
                                 text_px, label, EPD_DRAW_ALIGN_CENTER, UI_GRAY_WHITE);
        } else {
            ui_fill_round_rect_aa(fb, pill, pill.height / 2, 0xe8);
            ui_draw_control_frame(fb, pill, pill.height / 2, 0x70);
            ui_text_composite_vc(fb, pill.x + pill.width / 2, pill.y + pill.height / 2,
                                 text_px, label, EPD_DRAW_ALIGN_CENTER, 0x28);
        }
    } else {
        int ux0 = rect.x < body.x ? body.x : rect.x;
        int ux1 = rect.x + rect.width > body.x + body.width ? body.x + body.width : rect.x + rect.width;
        int uy = rect.y + rect.height - 2;
        if (uy >= body.y && uy + 2 <= body.y + body.height && ux1 > ux0) {
            ui_fill_rect_fast((EpdRect){ux0, uy, ux1 - ux0, active ? 3 : 2}, active ? UI_GRAY_BLACK : 0x66, fb);
        }
    }
}

static void draw_reader_footnote_badges(uint8_t *fb, size_t page, EpdRect body) {
    if (!app_settings_reader_show_footnotes() || !s_notes || !s_note_count || !s_text) return;
    const int text_markers = book_layout_page_note_marker_count(page);
    for (int i = 0; i < text_markers; ++i) {
        int note = -1, mx = 0, my = 0, mw = 0, mh = 0;
        if (!book_layout_page_note_marker_rect(page, i, &note, &mx, &my, &mw, &mh)) continue;
        if (note < 0 || (size_t)note >= s_note_count) continue;
        EpdRect rect = {mx, my, mw > 0 ? mw : (s_px > 0 ? s_px : 20), mh > 0 ? mh : (s_px > 0 ? s_px : 20)};
        draw_reader_footnote_badge(fb, note, rect, body, note == s_footnote_note);
    }
}

static void draw_footnote_caret(uint8_t *fb, int tip_x, int tip_y, int base_y, int half_w, uint8_t border) {
    const int h = base_y > tip_y ? base_y - tip_y : tip_y - base_y;
    if (h < 4 || half_w < 4) return;
    const int dir = base_y > tip_y ? 1 : -1;
    // Mask the card border under the triangle base so the caret joins seamlessly.
    ui_fill_rect_fast((EpdRect){tip_x - half_w + 2, dir > 0 ? base_y - 1 : base_y - 2,
                                half_w * 2 - 4, 4}, UI_GRAY_WHITE, fb);
    for (int dy = 0; dy <= h; ++dy) {
        int y = tip_y + dy * dir;
        int span = (dy * half_w) / h;
        if (span > 0)
            ui_fill_rect_fast((EpdRect){tip_x - span, y, span * 2 + 1, 1}, UI_GRAY_WHITE, fb);
        int edge_w = dy == 0 ? 2 : 2;
        ui_fill_rect_fast((EpdRect){tip_x - span, y, edge_w, 1}, border, fb);
        ui_fill_rect_fast((EpdRect){tip_x + span - edge_w + 1, y, edge_w, 1}, border, fb);
    }
}

// 学术注常见格式「正文词条］具体注释」（单边右全角括号 U+FF3D，无配对 U+FF3B）。
// Split an unpaired leading scholarly lemma ("phrase］note") for display without mutating source text.
static bool footnote_split_lemma(char *text, size_t len,
                                 const char **out_lemma, const char **out_body, size_t *out_body_len) {
    if (!text || !len || !out_lemma || !out_body || !out_body_len) return false;
    size_t i = 0;
    int chars = 0;
    while (i < len && chars < 48) {
        size_t n = 1;
        uint32_t cp = note_utf8_cp(text + i, len - i, &n);
        if (i + n > len) return false;
        if (cp == 0xff3b) return false; // paired ［...］ citation, keep as normal prose
        if (cp == 0xff3d) {
            if (chars == 0) return false;
            size_t body_off = i + n;
            while (body_off < len && text[body_off] == ' ') ++body_off;
            if (body_off >= len) return false;
            text[i] = 0;
            size_t lem_end = i;
            while (lem_end > 0 && text[lem_end - 1] == ' ') text[--lem_end] = 0;
            if (!text[0]) return false;
            *out_lemma = text;
            *out_body = text + body_off;
            *out_body_len = len - body_off;
            return true;
        }
        i += n;
        ++chars;
    }
    return false;
}

// 方案 A 脚注浮卡：轻偏移阴影 + 指向三角 + 深色编号角标 + 学术词条弱化 + 长注分页；点空白关闭，不改阅读位置。
// Option A footnote card: offset shadow, pointer caret, dark index pill, optional lemma bar, and pagination.
static void draw_reader_footnote_card(uint8_t *fb, size_t page, EpdRect body) {
    s_footnote_prev_rect = (EpdRect){0};
    s_footnote_next_rect = (EpdRect){0};
    s_footnote_pages = 0;
    if (!app_settings_reader_show_footnotes()) { footnote_reset(); return; }
    if (s_footnote_note < 0 || !s_text) return;
    if ((size_t)s_footnote_note >= s_note_count) { footnote_reset(); return; }
    // 卡片使用当前可见区，正文仍按固定区域分页；工具栏显隐不重排。
    // Bound the card to the visible viewport without changing the stable body pagination.
    EpdRect visible = reader_area();
    int bottom = body.y + body.height;
    if (body.y < visible.y) body.y = visible.y;
    if (bottom > visible.y + visible.height) bottom = visible.y + visible.height;
    body.height = bottom - body.y;
    const html_note_t *note = &s_notes[s_footnote_note];
    if (!note->text_len) return;
    // 跨文件注号自带文本；同章注号仍切当前正文。
    // Cross-file notes carry their own text; same-chapter notes slice the body.
    if (!note->owned_text && note->text_start + note->text_len > s_text_len) return;
    const char *note_src = note->owned_text ? note->owned_text : s_text + note->text_start;
    static S31_BOOK_EXT_BSS char text[8193];
    // 注释里常夹零宽字符（U+200B 等），直接画会变成缺字方框；先清洗掉再折行。
    // EPUB notes often carry zero-width characters (U+200B etc.); strip them before wrapping.
    size_t len = 0;
    for (size_t i = 0; i < note->text_len && len + 4 < sizeof(text);) {
        size_t n = 1;
        uint32_t cp = note_utf8_cp(note_src + i, note->text_len - i, &n);
        if (i + n > note->text_len) break;
        i += n;
        if (cp == 0x200b || cp == 0x200c || cp == 0x200d || cp == 0x2060 || cp == 0xfeff || cp == 0x00ad)
            continue;
        if (cp == '\n' || cp == '\r' || cp == '\t') cp = ' ';
        if (cp < 0x20) continue;
        if (cp < 0x80) text[len++] = (char)cp;
        else if (cp < 0x800) {
            text[len++] = (char)(0xc0 | (cp >> 6));
            text[len++] = (char)(0x80 | (cp & 0x3f));
        } else if (cp < 0x10000) {
            text[len++] = (char)(0xe0 | (cp >> 12));
            text[len++] = (char)(0x80 | ((cp >> 6) & 0x3f));
            text[len++] = (char)(0x80 | (cp & 0x3f));
        } else {
            text[len++] = (char)(0xf0 | (cp >> 18));
            text[len++] = (char)(0x80 | ((cp >> 12) & 0x3f));
            text[len++] = (char)(0x80 | ((cp >> 6) & 0x3f));
            text[len++] = (char)(0x80 | (cp & 0x3f));
        }
    }
    text[len] = 0;
    while (len && text[len - 1] == ' ') text[--len] = 0;
    if (!text[0]) return;
    // 若符合「词条］注释」学术体例，拆出浅灰词条行（方案 1）；普通脚注原样显示。
    const char *lemma = NULL;
    char *body_text = text;
    size_t body_len = len;
    {
        const char *split_body = NULL;
        size_t split_len = 0;
        if (footnote_split_lemma(text, len, &lemma, &split_body, &split_len)) {
            body_text = (char *)split_body;
            body_len = split_len;
        }
    }
    // 注释字号比正文小 5px，跟随阅读字体度量并支持长注分页。
    // Notes run 5 px below body size, wrap with the reading face, and paginate instead of clipping.
    int px = s_px - 5;
    if (px < 14) px = 14;
    const int side_pad = body.width > 580 ? 16 : 24;
    const int card_w = body.width - side_pad;
    const int pad_x = 24;
    const int inner_w = card_w - pad_x * 2;
    const int line_h = px + 10;
    // 词条小字换行（最多 2 行，左侧细灰竖线标识）。
    int lemma_px = px - 14;
    if (lemma_px < 18) lemma_px = 18;
    if (lemma_px > 25) lemma_px = 25;
    const int lemma_line_h = lemma_px + 8;
    const int lemma_bar_gap = 13;
    const int lemma_inner_w = inner_w - lemma_bar_gap;
    uint16_t lemma_at[2] = {0};
    uint16_t lemma_len_arr[2] = {0};
    int lemma_lines = 0;
    if (lemma && lemma_inner_w > lemma_px * 2) {
        size_t llen = strlen(lemma);
        size_t cur = 0;
        while (cur < llen && lemma_lines < 2) {
            size_t ls = cur;
            int w = 0;
            size_t last_safe = ls;
            while (cur < llen) {
                size_t n = 1;
                uint32_t cp = note_utf8_cp(lemma + cur, llen - cur, &n);
                char glyph[8];
                if (n >= sizeof(glyph)) break;
                memcpy(glyph, lemma + cur, n);
                glyph[n] = 0;
                int adv = ttf_text_width_px(lemma_px, glyph);
                if (adv <= 0) adv = lemma_px;
                if (w + adv > lemma_inner_w && cur > ls) {
                    if (note_cp_is_closing_punct(cp) && last_safe > ls) cur = last_safe;
                    break;
                }
                if (!note_cp_is_closing_punct(cp)) last_safe = cur;
                w += adv;
                cur += n;
                if (w >= lemma_inner_w) break;
            }
            if (cur == ls) {
                size_t n = 1;
                (void)note_utf8_cp(lemma + ls, llen - ls, &n);
                cur = ls + n;
            }
            lemma_at[lemma_lines] = (uint16_t)ls;
            lemma_len_arr[lemma_lines] = (uint16_t)(cur - ls);
            ++lemma_lines;
            while (cur < llen && lemma[cur] == ' ') ++cur;
        }
    }
    const int lemma_block_h = lemma_lines * lemma_line_h;
    const int lemma_h = lemma_lines ? (lemma_block_h + 10) : 0;

    enum { FOOTNOTE_MAX_LINES = 256 };
    static S31_BOOK_EXT_BSS uint16_t line_at[FOOTNOTE_MAX_LINES];
    static S31_BOOK_EXT_BSS uint16_t line_len[FOOTNOTE_MAX_LINES];
    int lines = 0;
    int cursor = 0;
    while (body_text[cursor] && lines < FOOTNOTE_MAX_LINES) {
        int start_byte = cursor;
        int width = 0;
        int last_safe = start_byte;
        while (body_text[cursor]) {
            size_t n = 1;
            uint32_t cp = note_utf8_cp(body_text + cursor, body_len - (size_t)cursor, &n);
            char glyph[8];
            if (n >= sizeof(glyph)) break;
            memcpy(glyph, body_text + cursor, n);
            glyph[n] = 0;
            int advance = ttf_text_width_px(px, glyph);
            if (advance <= 0) advance = px;
            if (width + advance > inner_w && cursor > start_byte) {
                if (note_cp_is_closing_punct(cp) && last_safe > start_byte) cursor = last_safe;
                break;
            }
            if (!note_cp_is_closing_punct(cp)) last_safe = cursor;
            width += advance;
            cursor += (int)n;
            if (width >= inner_w) break;
        }
        if (cursor == start_byte) {
            size_t n = 1;
            (void)note_utf8_cp(body_text + start_byte, body_len - (size_t)start_byte, &n);
            cursor = start_byte + (int)n;
        }
        line_at[lines] = (uint16_t)start_byte;
        line_len[lines] = (uint16_t)(cursor - start_byte);
        ++lines;
        while (body_text[cursor] == ' ') ++cursor;
    }
    if (!lines) return;
    const int header_h = 66;
    const int body_pad_top = 14;
    const int body_pad_bot = 16;
    int max_h = body.height - 32;
    if (max_h > 470 && lines > 4) max_h = 470;
    if (max_h < 120) max_h = body.height > 120 ? body.height : 120;
    int single_h = header_h + body_pad_top + lemma_h + lines * line_h + body_pad_bot;
    bool paged = single_h > max_h;
    const int footer_h = paged ? 52 : 0;
    int avail_body = max_h - header_h - body_pad_top - lemma_h - body_pad_bot - footer_h;
    int per_page = avail_body > line_h ? avail_body / line_h : 1;
    if (per_page > lines) per_page = lines;
    int pages = paged ? (lines + per_page - 1) / per_page : 1;
    if (s_footnote_page < 0) s_footnote_page = 0;
    if (s_footnote_page >= pages) s_footnote_page = pages - 1;
    s_footnote_pages = pages;
    int start_line = s_footnote_page * per_page;
    int draw_lines = paged ? per_page : lines;
    int cur_lemma_h = (s_footnote_page == 0) ? lemma_h : 0;
    int height = header_h + body_pad_top + cur_lemma_h + draw_lines * line_h + body_pad_bot + footer_h;
    if (height > body.height - 16 && body.height > 120) height = body.height - 16;
    if (height < 120) height = 120;
    // 卡片贴着注号弹出：优先下方，放不下翻到上方，水平夹在正文栏内。
    // Attach the card to the marker: below when it fits, otherwise above, clamped to body.
    const EpdRect marker = s_footnote_marker;
    int card_x = marker.x + marker.width / 2 - card_w / 2;
    const int left_limit = body.x + side_pad / 2;
    const int right_limit = body.x + body.width - card_w - side_pad / 2;
    if (card_x < left_limit) card_x = left_limit;
    if (card_x > right_limit) card_x = right_limit;
    const int top_limit = body.y + 8, bottom_limit = body.y + body.height - height - 8;
    const int gap = 18;
    int card_y = marker.y + marker.height + gap;
    if (card_y > bottom_limit) card_y = marker.y - height - gap;
    // 注号可能因刚打开工具栏而被遮住，短卡片也须同时夹住上下界。
    // Newly shown chrome may cover the marker; clamp both edges even for a short card.
    if (card_y < top_limit) card_y = top_limit;
    if (card_y > bottom_limit) card_y = bottom_limit;
    EpdRect card = {card_x, card_y, card_w, height};

    // 轻偏移阴影（限制在可见区内，不侵入状态栏或底边）。
    int sx = card.x + 5, sy = card.y + 5;
    int sw = card.width, sh = card.height;
    if (sx + sw > body.x + body.width) sw = body.x + body.width - sx;
    if (sy + sh > body.y + body.height) sh = body.y + body.height - sy;
    if (sw > 16 && sh > 16)
        ui_fill_round_rect_aa(fb, (EpdRect){sx, sy, sw, sh}, 18, 0xc8);

    ui_fill_round_rect_aa(fb, card, 18, UI_GRAY_WHITE);
    ui_draw_control_frame(fb, card, 18, 0x2e);

    // 指向注号的无缝三角（仅当注号在卡片正上方/正下方且水平落在圆角内侧时绘制）。
    const int mcx = marker.x + marker.width / 2;
    if (mcx >= card.x + 28 && mcx <= card.x + card.width - 28 && marker.width > 0 && marker.height > 0) {
        if (card.y >= marker.y + marker.height + 6 && card.y - 13 >= visible.y)
            draw_footnote_caret(fb, mcx, card.y - 13, card.y + 1, 13, 0x2e);
        else if (card.y + card.height + 6 <= marker.y && card.y + card.height + 13 < visible.y + visible.height)
            draw_footnote_caret(fb, mcx, card.y + card.height + 13, card.y + card.height - 1, 13, 0x2e);
    }

    // 卡片头部：深色编号角标 + 收起提示 + 细分割线。
    char badge_label[12];
    char header_label[24];
    if (reader_footnote_marker_label(s_footnote_note, badge_label, sizeof(badge_label)) &&
        badge_label[0] >= '0' && badge_label[0] <= '9') {
        int val = atoi(badge_label);
        snprintf(header_label, sizeof(header_label), "注 %02d", val);
    } else {
        snprintf(header_label, sizeof(header_label), "注 %02d", s_footnote_note + 1);
    }
    EpdRect pill = {card.x + pad_x, card.y + 17, 78, 32};
    ui_fill_round_rect_aa(fb, pill, 9, 0x1e);
    ui_text_composite_vc(fb, pill.x + pill.width / 2, pill.y + pill.height / 2,
                         18, header_label, EPD_DRAW_ALIGN_CENTER, UI_GRAY_WHITE);
    ui_text_composite_vc(fb, pill.x + pill.width + 14, pill.y + pill.height / 2,
                         16, "点按空白处收起", EPD_DRAW_ALIGN_LEFT, 0x7a);
    ui_fill_rect_fast((EpdRect){card.x + pad_x, card.y + header_h - 2, card.width - pad_x * 2, 1}, 0xd8, fb);

    // 词条弱化行（方案 1：左细灰竖线 + 浅灰小字）与注释正文。
    int y = card.y + header_h + body_pad_top;
    const int body_end_y = card.y + card.height - footer_h - 4;
    if (cur_lemma_h > 0 && lemma && lemma_lines > 0 && y + lemma_block_h <= body_end_y) {
        int bar_h = lemma_block_h - 10;
        if (bar_h < 14) bar_h = lemma_block_h;
        ui_fill_rect_fast((EpdRect){card.x + pad_x, y + 4, 3, bar_h}, 0x88, fb);
        const int lemma_asc = ttf_ascender_px(lemma_px);
        char *lmut = (char *)lemma;
        for (int i = 0; i < lemma_lines; ++i) {
            char saved = lmut[lemma_at[i] + lemma_len_arr[i]];
            lmut[lemma_at[i] + lemma_len_arr[i]] = 0;
            ttf_draw_text_px(fb, card.x + pad_x + lemma_bar_gap, y + lemma_asc, lemma_px,
                             lmut + lemma_at[i], EPD_DRAW_ALIGN_LEFT, 5, 15);
            lmut[lemma_at[i] + lemma_len_arr[i]] = saved;
            y += lemma_line_h;
        }
        y += 10;
    }
    const int ascender = ttf_ascender_px(px);
    for (int i = start_line; i < lines && i < start_line + draw_lines && y + line_h <= body_end_y; ++i) {
        char saved = body_text[line_at[i] + line_len[i]];
        body_text[line_at[i] + line_len[i]] = 0;
        ttf_draw_text_px(fb, card.x + pad_x, y + ascender, px, body_text + line_at[i],
                         EPD_DRAW_ALIGN_LEFT, 0, 15);
        body_text[line_at[i] + line_len[i]] = saved;
        y += line_h;
    }

    // 多页长注底栏：上一页 / 页码 / 下一页。
    if (paged) {
        int fy = card.y + card.height - footer_h;
        ui_fill_rect_fast((EpdRect){card.x + pad_x, fy, card.width - pad_x * 2, 1}, 0xdc, fb);
        int cy = fy + footer_h / 2;
        bool has_prev = s_footnote_page > 0;
        bool has_next = s_footnote_page + 1 < pages;
        ui_text_composite_vc(fb, card.x + pad_x, cy, 17, "‹  上一页",
                             EPD_DRAW_ALIGN_LEFT, has_prev ? 0x1c : 0x9e);
        char pbuf[24];
        snprintf(pbuf, sizeof(pbuf), "%d / %d", s_footnote_page + 1, pages);
        ui_text_composite_vc(fb, card.x + card.width / 2, cy, 17, pbuf,
                             EPD_DRAW_ALIGN_CENTER, 0x38);
        ui_text_composite_vc(fb, card.x + card.width - pad_x, cy, 17, "下一页  ›",
                             EPD_DRAW_ALIGN_RIGHT, has_next ? 0x1c : 0x9e);
        s_footnote_prev_rect = (EpdRect){card.x, fy, card.width / 2 - 40, footer_h};
        s_footnote_next_rect = (EpdRect){card.x + card.width / 2 + 40, fy, card.width / 2 - 40, footer_h};
    }

    // 激活态圆标覆盖在正文原标之上（确保缓存页也能立刻反黑显示；离屏注号跳过）。
    if (marker.width > 0 && marker.height > 0 &&
        marker.y >= body.y && marker.y + marker.height <= body.y + body.height) {
        if (note->image < 0) {
            draw_reader_footnote_badge(fb, s_footnote_note, marker, body, true);
        } else {
            EpdRect ring = ui_inset_rect(marker, -3);
            ui_draw_control_frame(fb, ring, ring.height / 2, 0x1e);
        }
    }
    (void)page;
}
static void draw_reader_images(uint8_t *fb, size_t page, EpdRect body) {
    (void)body;
    // 位图和布局代次必须匹配；预渲染另一页不能复用当前页插图。
    // Match page and layout generation; a prefetched page must never borrow current-page bitmaps.
    if (!app_settings_reader_hide_images() && page == s_page &&
        s_page_images_for == page && s_page_images_generation == book_layout_generation()) {
        // 缩放只属于缩放时的那一页；换页后回到原始大小与居中位置。
        // The scale belongs to the page it was made on; a page change returns to 1:1 and centre.
        if (s_image_zoom_page != page) {
            // 换页时丢掉还没扫完的相位，别把上一页的点阵带到新页。
            // Drop phases still in flight on a page change so no dots carry over.
            if (s_image_zoom_bw) continuous_du_reset();
            s_image_zoom = READER_IMAGE_ZOOM_MIN;
            s_image_zoom_bw = false;
            s_image_pan_active = false;
            s_zoom_active = false;
            EpdRect reset_band = book_layout_image_rect();
            s_image_zoom_cx = reset_band.x + reset_band.width / 2;
            s_image_zoom_cy = reset_band.y + reset_band.height / 2;
        }
        // 正文插图缩放模式：整块插图区域只画那一张，其他内容不参与。
        // Inline zoom mode: the illustration region shows that one image and nothing else.
        if (s_zoom_active) {
            draw_zoomed_image(fb, book_layout_image_rect(), s_image_zoom,
                              s_image_zoom_cx, s_image_zoom_cy, s_image_zoom_bw);
            return;
        }
        if (s_image_zoom > READER_IMAGE_ZOOM_MIN && reader_single_image_page()) {
            draw_zoomed_image(fb, book_layout_image_rect(), s_image_zoom,
                              s_image_zoom_cx, s_image_zoom_cy, s_image_zoom_bw);
            return;
        }
        // 横向按插图区域居中：通栏时图片铺满整屏，不再留正文边距。
        // Center horizontally in the illustration region: with full bleed the image spans the
        // panel and no longer carries the body margins.
        EpdRect band = book_layout_image_rect();
        for (int i = 0; i < reader_image_slots(page); ++i) {
            int index = -1, raw_x = -1, y, width, height;
            if (!book_layout_page_image_rect(page, i, &index, &raw_x, &y, &width, &height) &&
                !reader_image_slot(page, i, &index, &y, &width, &height)) continue;
            if (raw_x >= 0 && !app_settings_reader_show_footnotes()) continue;
            const reader_image_t *image = s_page_images && i < s_page_image_count ? &s_page_images[i] : NULL;
            if (image && image->gray) {
                // 行内注号图标用排版给的行末 x，块级插图继续水平居中。
                // Inline footnote icons use the layout row-end x; block illustrations stay centred.
                int left = raw_x >= 0 ? raw_x : band.x + (band.width - image->width) / 2;
                int top = band.y + y + (height - image->height) / 2;
                if (raw_x >= 0) top = band.y + y;
                // 页首插图贴到阅读区顶端：正文上方那点呼吸空间只属于正文，不该把插图压下来。
                // A page-start illustration sits at the top of the reading area: the inset above
                // body text belongs to text and must not push the illustration down.
                if (y == 0) top = reader_image_top();

                for (int iy = 0; iy < image->height; ++iy)
                    for (int ix = 0; ix < image->width; ++ix)
                        epd_draw_pixel(left + ix, top + iy,
                            ui_image_dither_gray(inline_ink_gray(image->gray[(size_t)iy * image->width + ix]),
                                                 left + ix, top + iy), fb);
            } else if (height >= UI_PX_CAPTION + 4 && width >= 70) {
                char notice[64]; copy_text(notice, sizeof(notice), "此插图暂无法显示");
                fit_text(notice, UI_PX_CAPTION, width - 8);
                int left = raw_x >= 0 ? raw_x : band.x + (band.width - width) / 2;
                int top = y ? band.y + y : reader_image_top();
                ui_text_vc(fb, left + width / 2, top + height / 2,
                           UI_PX_CAPTION, notice, EPD_DRAW_ALIGN_CENTER, false);
            }
        }
    }
    draw_reader_footnote_badges(fb, page, body);
}
static void reader_footer_progress(char *text,size_t cap,size_t page) {
    // 与本章跳转使用同一份分页；百分比仍表示全书进度。
    // Use the same layout as the chapter jump; percentage still tracks the whole book.
    const size_t pages = book_layout_page_count();
    const unsigned current = pages ? (unsigned)(page < pages ? page + 1 : pages) : 0;
    if (s_part_more || s_part_base) {
        snprintf(text, cap, "%u/%u 段内  %u%%", current, (unsigned)pages, percent(page));
        return;
    }
    snprintf(text,cap,"%u/%u  %u%%",current,(unsigned)pages,percent(page));
}
// 独立绘制信息栏，先清理预读帧中的旧字形；物理刷新仍由正文/空闲局刷各自控制。
// Paint independent metadata over clean cached bounds; body and idle updates control their own physical scans.
// 全局失败队列还可能属于其他书或最近入口；底栏只提示当前书尚未落盘的位置。
// Other books and the resume pointer have separate failures; warn only for this book's unsaved position.
#if !KIIKO_S31_SINGLE_READER
static bool reader_current_progress_unsaved(void) {
    pending_progress_t *pending = pending_find(s_path);
    return pending && pending->dirty && !pending->progress_saved;
}
#endif
void app_book_quick_status(char *chapter, size_t chapter_cap, char *page, size_t page_cap) {
    reader_footer_chapter_name(chapter, chapter_cap);
    if (!chapter[0]) snprintf(chapter, chapter_cap, "%s", s_title);
    reader_footer_progress(page, page_cap, s_page);
}

static void draw_reader_footer(uint8_t *fb,size_t page) {
    ui_text_set_system_scale(false);
    EpdRect footer=progress_rect();
    ui_fill_rect_fast(footer,UI_GRAY_WHITE,fb);
    if (app_settings_book_background_path()[0])
        paint_reader_background(fb, footer, app_settings_book_background_status_mode());
#if KIIKO_S31_SINGLE_READER
    EpdRect track=ui_reader_fullscreen_progress();
    ui_fill_round_rect(fb,track,1,0xcc);
    track.width=track.width*(int)percent(page)/100;
    if(track.width)ui_fill_round_rect(fb,track,1,UI_GRAY_BLACK);
#else
    if (reader_immersive()) {
        EpdRect track=ui_reader_fullscreen_progress();
        ui_fill_round_rect(fb,track,1,0xcc);
        track.width=track.width*(int)percent(page)/100;
        if(track.width)ui_fill_round_rect(fb,track,1,UI_GRAY_BLACK);
    } else {
        char chapter[128];reader_footer_chapter_name(chapter,sizeof(chapter));
        char progress[48];reader_footer_progress(progress,sizeof(progress),page);
        fit_fixed_text(chapter,UI_READER_FOOTER_TEXT_PX,620-ui_text_fixed_width_px(UI_READER_FOOTER_TEXT_PX,progress)-12);
        ui_text_fixed_vc(fb,32,footer.y+UI_READER_FOOTER_TEXT_Y-1168,UI_READER_FOOTER_TEXT_PX,chapter,EPD_DRAW_ALIGN_LEFT,false);
        if (reader_current_progress_unsaved()) {
            const int cy = footer.y + UI_READER_FOOTER_TEXT_Y - 1168;
            ui_draw_control_frame(fb, (EpdRect){8,cy-8,16,16}, 5, UI_GRAY_BLACK);
            ui_fill_rect_fast((EpdRect){15,cy-4,2,6}, UI_GRAY_BLACK, fb);
            ui_fill_rect_fast((EpdRect){15,cy+4,2,2}, UI_GRAY_BLACK, fb);
        }
        ui_text_fixed_vc(fb,652,footer.y+UI_READER_FOOTER_TEXT_Y-1168,UI_READER_FOOTER_TEXT_PX,progress,EPD_DRAW_ALIGN_RIGHT,false);
        EpdRect track=ui_reader_progress();track.y+=footer.y-1168;ui_fill_round_rect(fb,track,3,0x90);
        track.width=track.width*(int)percent(page)/100;
        if(track.width)ui_fill_round_rect(fb,track,3,UI_GRAY_BLACK);
    }
#endif
}
static void reader_status_paint(uint8_t *fb);

static void draw_reader_metadata(uint8_t *fb, size_t page) {
    if (app_book_status_bar_visible()) reader_status_paint(fb);
    else ui_status_mark_visible(NULL);
    if (!reader_tools_visible()) draw_reader_footer(fb, page);
}
static void draw_reader_document(uint8_t *fb, size_t page, EpdRect body, bool background) {
    if (page == 0 && s_chapter_heading_title[0] &&
        (s_chapter_lead_height || s_chapter_lead_width)) {
        EpdRect heading = body;
        heading.y += book_layout_page_top_padding(page);
        heading.height = book_layout_page_content_height(page);
        if (app_settings_book_vertical()) {
            // 竖排题头站在首页预留的那条列里，正文从它左边接着排。
            // The vertical heading stands in the columns the first page reserved; the body
            // continues to its left.
            draw_vertical_heading(fb, heading);
        } else {
            draw_horizontal_heading(fb, heading);
        }
    }
    if (background && app_settings_book_background_path()[0])
        paint_reader_background(fb, (EpdRect){0,0,UI_LOCK_WIDTH,UI_LOCK_HEIGHT},
                                app_settings_book_background_status_mode());
    draw_reader_images(fb, page, body);
}

static void draw_reader_page_content(uint8_t *fb, bool background) {
    ui_text_set_system_scale(false);
    ui_clear_page(fb);
    const EpdRect body = body_rect();
    book_layout_draw_page(fb, s_page, body, s_px);
    draw_reader_document(fb, s_page, body, background);
}

bool app_book_render_lock_background(uint8_t *fb) {
    if (!fb || !app_book_reading_active()) return false;
    lock_draw();
    const bool preview = s_reader_panel == READER_PANEL_BACKGROUND_PREVIEW ||
        (s_reader_panel == READER_PANEL_MARGINS && s_margin_drag.for_background);
    draw_reader_page_content(fb, !preview);
    unlock_draw();
    return true;
}

static void draw_reader_outer_ex(uint8_t *fb, size_t page, bool bg_painted) {
    ui_text_set_system_scale(false);
    const EpdRect body = body_rect();
    draw_reader_document(fb, page, body, !bg_painted);
    draw_reader_footnote_card(fb, page, body);
    // 覆盖层最后绘制，遮住下方的正文、章节题头与插图。
    // Paint chrome last, covering underlying text, chapter headings and illustrations.
    draw_reader_metadata(fb, page);
    if (s_reader_notice[0] && !s_search_preview) {
        EpdRect notice = {218, 160, 248, 48};
        ui_fill_round_rect(fb, notice, 24, UI_SURFACE_SHADE(0xd0));
        ui_draw_round_rect(fb,notice,24,UI_GRAY_BLACK);
        ui_text_vc(fb, 342, 184, 19, s_reader_notice, EPD_DRAW_ALIGN_CENTER, false);
    }
    if (reader_chapter_undo_visible()) {
        EpdRect notice={104,160,476,126};
        ui_fill_round_rect(fb,notice,20,UI_GRAY_WHITE);ui_draw_control_frame(fb,notice,20,0x68);
        ui_text_box(fb,(EpdRect){122,174,440,36},22,"已跳转到本章指定页",EPD_DRAW_ALIGN_CENTER,false);
        EpdRect back=reader_chapter_undo_rect();
        ui_fill_round_rect(fb,back,23,UI_SURFACE_SHADE(0xe0));
        ui_text_box(fb,back,21,"返回跳转前",EPD_DRAW_ALIGN_CENTER,false);
    }
    if (s_search_preview && s_reader_panel == READER_PANEL_NONE) {
        ui_text_set_system_scale(true);
        const int banner_y = app_book_status_bar_visible() ? 86 : 44;
        EpdRect pill = {36, banner_y, 612, 46};
        ui_fill_round_rect(fb, pill, 23, UI_SURFACE_SHADE(0xe8));
        ui_draw_round_rect(fb, pill, 23, 0x40);
        char banner[128];
        copy_text(banner, sizeof(banner), s_search_preview_banner[0] ? s_search_preview_banner : "已定位搜索结果");
        fit_text(banner, 20, 568);
        ui_text_box(fb, (EpdRect){56, banner_y + 4, 572, 38}, 20, banner, EPD_DRAW_ALIGN_CENTER, false);

        EpdRect bar = search_preview_panel_rect();
        ui_fill_round_rect(fb, bar, 22, UI_SURFACE_SHADE(0xe8));
        ui_draw_round_rect(fb, bar, 22, 0x60);
        EpdRect left_btn = search_preview_back_rect();
        ui_fill_round_rect(fb, left_btn, 18, UI_GRAY_WHITE);
        ui_draw_round_rect(fb, left_btn, 18, 0x58);
        ui_text_box(fb, ui_inset_rect(left_btn, 6), 26, "返回搜索", EPD_DRAW_ALIGN_CENTER, false);
        EpdRect right_btn = search_preview_commit_rect();
        ui_fill_round_rect(fb, right_btn, 18, 0x40);
        ui_text_box(fb, ui_inset_rect(right_btn, 6), 26, "跳转到该页", EPD_DRAW_ALIGN_CENTER, true);
        ui_text_set_system_scale(false);
    }
    draw_reader_panel(fb);
}
static void draw_reader_outer(uint8_t *fb, size_t page) {
    draw_reader_outer_ex(fb, page, false);
}
static void draw_reader(uint8_t *fb,size_t page) {
    ui_text_set_system_scale(false);ui_clear_page(fb);
    if (!(s_zoom_active && page == s_page && reader_zoom_image()))
        book_layout_draw_page(fb,page,body_rect(),s_px);
    draw_reader_outer(fb,page);
}
// 预绘只在同步推屏期间借用字体；结束前逐行停止并交还，输入回调不等待整页预绘。
// Prefetch borrows fonts only during synchronous output; stop between rows before returning, never joining a whole page for input.
#define BOOK_PREP_RESERVE (1024u * 1024u)
#define BOOK_PREP_IDLE_US 4000
static int reader_prefetch_step(void) {
    if(!s_next_fb||s_prep_page<0)return -1;
    if(!s_prep_cursor.generation)memset(s_next_fb,0xff,fb_bytes());
    int result=book_layout_draw_slice(s_next_fb,(size_t)s_prep_page,body_rect(),s_px,&s_prep_cursor);
    if(result<0)invalidate_prep();
    else if(result>0){s_next_page=s_prep_page;s_next_generation=book_layout_generation();}
    return result;
}
static bool reader_prefetch_buffer(void) {
    size_t need=fb_bytes();
    if(!s_next_fb&&heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)>need+BOOK_PREP_RESERVE)
        s_next_fb=heap_caps_aligned_alloc(16,need,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    return s_next_fb!=NULL;
}
// 保留页沿用预绘的 1 MB 余量规则；两块都拿到才启用，否则退回原来只预绘下一页。
// Kept pages follow the prefetch 1 MB headroom rule; both must be allocated, else fall back to next-page prefetch only.
static bool reader_keep_buffers(void) {
    if(s_keep_cur.fb&&s_keep_prev.fb)return s_next_fb!=NULL;
    if(!reader_prefetch_buffer())return false;
    size_t need=fb_bytes();
    for(reader_keep_t *k=&s_keep_cur;k;k=k==&s_keep_cur?&s_keep_prev:NULL){
        if(!k->fb&&heap_caps_get_free_size(MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT)>need+BOOK_PREP_RESERVE)
            k->fb=heap_caps_aligned_alloc(16,need,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        k->page=-1;
    }
    if(s_keep_cur.fb&&s_keep_prev.fb)return true;
    reader_keep_free();
    return false;
}
static bool reader_keep_holds(const reader_keep_t *k, int page) {
    return k->fb&&k->page==page&&k->generation==book_layout_generation();
}
#if !KIIKO_BOARD_METALIO47
static void prep_task(void *arg) {
    (void)arg;
    for(;;){
        ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
        lock_draw();
        while(!atomic_load_explicit(&s_prep_stop,memory_order_acquire)){
            if(reader_prefetch_step()!=0)break;
        }
        unlock_draw();
        xSemaphoreGive(s_prep_done);
    }
}
#endif
// 往回翻时预绘上一页，其他时候预绘下一页。图文页也预绘文字，位图由主线程单独预读。
// Prepaint the previous page when paging backward, or the next page otherwise. Prepaint text on mixed
// pages as well. The app loop separately preloads finished illustration bitmaps.
static int reader_prefetch_target(void) {
    const bool back=s_page>0&&s_back_turns>=(s_keep_cur.fb?1:2);
    int target=back?(int)s_page-1:(int)s_page+1;
    if(target>=(int)book_layout_page_count())return -1;
    return target;
}
static bool kick_prep(void) {
    if(s_view!=READING||!s_text||s_toolbar||s_clear_confirm||s_reader_panel!=READER_PANEL_NONE||
       s_search_preview||reader_image_zoomed())return false;
    int target=reader_prefetch_target();
    if(target<0)return false;
    if(s_next_page==target&&s_next_generation==book_layout_generation())return false;
    if(reader_keep_holds(&s_keep_prev,target)||reader_keep_holds(&s_keep_cur,target))return false;
    next_chapter_clear();
    if(s_prep_page!=target||s_prep_cursor.generation!=book_layout_generation()){
        s_next_page=-1;s_next_generation=0;s_prep_page=target;memset(&s_prep_cursor,0,sizeof(s_prep_cursor));
    }
    if(!reader_prefetch_buffer())return false;
#if KIIKO_BOARD_METALIO47
    // S31 phase_prefill uses both cores; running book_prep on Core 1 during scan
    // left HP_SYSTEM_CPU_INT_FROM_CPU_1 pending 2.4-4.1 ms on device, starving
    // epd_prep[1] past the row-209 refill deadline and forcing GC16 recovery.
    // Defer next-page rendering to reader_prefetch_idle() after the scan finishes.
    return false;
#else
    if(!s_draw_lock)s_draw_lock=xSemaphoreCreateMutex();
    if(!s_prep_done)s_prep_done=xSemaphoreCreateBinary();
    if(!s_prep_task&&s_draw_lock&&s_prep_done&&
       xTaskCreatePinnedToCore(prep_task,"book_prep",12*1024,NULL,3,&s_prep_task,1)!=pdPASS)s_prep_task=NULL;
    if(!s_prep_task)return false;
    xSemaphoreTake(s_prep_done,0);
    atomic_store_explicit(&s_prep_stop,false,memory_order_release);
    xTaskNotifyGive(s_prep_task);
    return true;
#endif
}
static void reader_prefetch_end(bool started) {
    if(!started)return;
    atomic_store_explicit(&s_prep_stop,true,memory_order_release);
    // 最多交还当前一行，之后主循环才可改字体、章节或离页，避免竞态。
    // Hand back at the current row boundary before the loop may change fonts, chapters or pages.
    xSemaphoreTake(s_prep_done,portMAX_DELAY);
}
static bool reader_prefetch_resume(size_t page) {
    if(!s_next_fb||s_prep_page!=(int)page||!s_prep_cursor.started||
       s_prep_cursor.generation!=book_layout_generation())return false;
    // 连按到尚未完成的目标时接着画，保留已画文字，不清空重画整页。
    // A rapid turn completes the remaining rows of its target, retaining work already drawn.
    while(reader_prefetch_step()==0){}
    return s_next_page==(int)page&&s_next_generation==book_layout_generation();
}
// 翻页后空闲时写入到期的进度。持显示锁，与后台预绘互斥。
// Write a due progress save once idle after a turn, under the draw lock so it excludes prefetch.
static void reader_save_idle(app_ctx_t *ctx) {
    const bool size_save = s_size_save_after_ms && ctx->now_ms >= s_size_save_after_ms;
    const bool turn_save = s_save_due && !s_toolbar && ctx->now_ms-s_last_turn_ms>=BOOK_SAVE_IDLE_MS;
    if((!size_save&&!turn_save)||s_save_failed||s_view!=READING||!s_text||s_clear_confirm||
       ctx->consumed||ctx->request_app||ctx->request_menu||ctx->request_return||
       (ctx->touch&&ctx->touch->touched)||app_touch_input_pending(ctx))return;
#ifdef KIIKO_TURN_TIMING
    const int64_t start=esp_timer_get_time();
#endif
    lock_draw();
    save_progress();
    unlock_draw();
    // 写失败时交给现有的 15 秒重试，不在空闲里反复写。/ On failure, leave retries to the existing 15 s loop.
    s_save_due=false;
#ifdef KIIKO_TURN_TIMING
    const int64_t us=esp_timer_get_time()-start;
    ESP_LOGI("turn","SAVE idle=%lld.%lld ok=%d",(long long)(us/1000),(long long)((us%1000)/100),!s_save_failed);
#endif
}
static void reader_prefetch_idle(app_ctx_t *ctx) {
    if(s_view!=READING||!s_text||s_toolbar||s_clear_confirm||s_reader_panel!=READER_PANEL_NONE||
       s_search_preview||reader_image_zoomed()||
       ctx->consumed||ctx->request_app||ctx->request_menu||ctx->request_return||
       (ctx->touch&&ctx->touch->touched)||s_prep_page<0||s_prep_page!=reader_prefetch_target())return;
    if(s_next_page==s_prep_page&&s_next_generation==book_layout_generation())return;
    if(reader_keep_holds(&s_keep_prev,s_prep_page)||reader_keep_holds(&s_keep_cur,s_prep_page))return;
    if(!reader_prefetch_buffer())return;
    const int64_t deadline=esp_timer_get_time()+BOOK_PREP_IDLE_US;
    for(unsigned row=0;row<8;++row){
        if(reader_prefetch_step()!=0||esp_timer_get_time()>=deadline)break;
    }
}
static bool toc_jump_uses_body(void) {
    if (!book_chapter_count() || !book_total_bytes()) return false;
    return book_toc_pages(book_navigation_count()) <= 1 || book_navigation_is_fallback();
}
static size_t current_toc_position(void) {
    if(book_kind()==BOOK_KIND_TXT){size_t current=book_navigation_position(s_chapter,reader_page_offset(s_page));if(current!=SIZE_MAX)return current;}
    size_t count = book_navigation_count();
    if (s_selected_toc < count && book_navigation_chapter(s_selected_toc) == s_chapter)
        return s_selected_toc;
    size_t selected = SIZE_MAX;
    size_t best_chapter = 0;
    for (size_t i = 0; i < count; ++i) {
        size_t chapter = book_navigation_chapter(i);
        if (chapter > s_chapter) break;
        if (selected == SIZE_MAX || chapter > best_chapter) { selected = i; best_chapter = chapter; }
    }
    return selected;
}
static void render(app_ctx_t* ctx, uint8_t* fb) {
    s_shelf_ring_drawn = false;
    lock_draw();
    s_reader_overlay_top = UI_LOCK_HEIGHT;
    ui_text_set_system_scale(s_view != READING);
    if((s_view==SHELF&&s_library_setup_pending)||s_rescan_prompt){library_draw_setup(fb);unlock_draw();return;}
    if (s_view == EDIT) { draw_editor(fb); unlock_draw(); return; }
    if (s_view == SEARCH) { draw_search(fb); unlock_draw(); return; }
    if (s_view == SHELF_JUMP) { draw_shelf_jump(fb); unlock_draw(); return; }
    if (s_view == IMPORT) { draw_import(fb); unlock_draw(); return; }
    if (s_view == COVER_LOOKUP) { draw_cover_lookup(fb); unlock_draw(); return; }
    if (s_view == BULK) { draw_bulk(fb, ctx->leaf); unlock_draw(); return; }
    if (s_view == MANAGE) {
        ui_clear_page(fb);
        ui_nav_status(fb);
        ui_nav_back(fb, 36, 79);
        ui_text_vc(fb, 342, 107, 34, "图书详情", EPD_DRAW_ALIGN_CENTER, false);
        ui_hairline(fb, 176, 36, 612, 0x70);
        draw_manage(fb);
        unlock_draw();
        return;
    }
    if (s_view == TOC) {
        book_toc_set_body_jump(toc_jump_uses_body(), (int)percent(s_page), book_chapter_count());
        book_toc_render(fb, s_book_title[0] ? s_book_title : s_title,
                        book_navigation_count(), current_toc_position(), ctx->leaf, s_message);
        if (s_toc_jump_open)
            book_toc_render_jump(fb, book_navigation_count(), s_toc_jump_percent);
        unlock_draw();
        return;
    }
    if (s_view == BOOK_SEARCH) {
        book_toc_render_search(fb, &s_book_search, s_book_search_page);
        unlock_draw();
        return;
    }
    if (s_view == READING && s_text) {
        if (s_reader_panel == READER_PANEL_BACKGROUND_PREVIEW) {
            draw_background_picker(fb);
            unlock_draw();
            return;
        }
        if (s_reader_panel == READER_PANEL_MARGINS) {
            ui_status_mark_visible(NULL);
            if (s_margin_drag.for_background)
                draw_reader_preview_page(fb, reader_margin_body(reader_margin_edges()), s_background_ready);
            else
                draw_reader_page_content(fb, true);
            reader_margin_capture_drag_base(fb);
            draw_reader_margin_guides(fb);
            ui_nav_draw_reader_back_key(fb);
            ui_image_bw_rect(fb, reader_layout_back_rect());
            if (s_margin_drag.editing) draw_reader_margin_editor(fb);
            unlock_draw();
            return;
        }
        if (s_reader_panel == READER_PANEL_TOUCH_SETTINGS || s_reader_panel == READER_PANEL_TOUCH_MORE) {
            // 手势页覆盖状态栏，设置页的差分必须从首行开始。/ The guide covers the status bar, so diff from the first row.
            s_reader_overlay_top = 0;
            rc_draw_current(fb);
            unlock_draw();
            return;
        }
        if (s_reader_panel == READER_PANEL_FONT_RECOVERY) {
            ui_clear_page(fb);
            draw_font_recovery(fb);
            unlock_draw();
            return;
        }
        draw_reader(fb, s_page);
        unlock_draw();
        return;
    }
    ui_clear_page(fb);
    if(shelf_display_style()!=5)ui_root_background(fb);
    ui_nav_status(fb);
    char category_title[BOOK_STORE_PATH_MAX];
    copy_text(category_title,sizeof(category_title),s_category_selected ? shelf_category_name(s_category_selected) : "书架");
    fit_text(category_title,52,244);
    ui_text(fb, 36, 90, 52, category_title, EPD_DRAW_ALIGN_LEFT, false);
    int title_width=ui_text_fixed_width_px(ui_text_effective_px(52),category_title);
    ui_draw_icon(fb,36+title_width+27,120,26,
                 s_category_menu ? UI_ICON_CHEVRON_UP : UI_ICON_CHEVRON_DOWN,UI_GRAY_BLACK);
    draw_shelf_header_button(fb);
    if (shelf_cover_frame_ready()) {
        draw_shelf_page_artwork(ctx,fb);
        if(!s_scan_pending&&s_query[0]&&!s_visible_count&&!s_message[0])
            ui_text_vc(fb,342,410,28,"未找到匹配的书籍",EPD_DRAW_ALIGN_CENTER,false);
        if(s_message[0]||s_shelf_warning[0])
            ui_text(fb,UI_MARGIN,991,17,s_message[0]?s_message:s_shelf_warning,EPD_DRAW_ALIGN_LEFT,false);
        if(app_settings_main_refresh_mode()==APP_MAIN_REFRESH_NORMAL){
            // Settle the artwork area separately from the header and pagination.
            const EpdRect artwork={0,192,UI_LOCK_WIDTH,800};
            display_main_transition_gray_bands(&artwork,1);
        }
    } else if (!s_category_menu && !s_sort_menu) {
        draw_shelf_loading(fb);
        s_shelf_ring_drawn = true;
    }
    draw_shelf_pager(fb, ctx->leaf, leaves());
    ui_nav_draw(fb, 1);
    if(s_category_menu)draw_category_menu(fb);
    if(s_sort_menu)draw_shelf_sort_menu(fb);
    unlock_draw();
}
// 页脚只提交真正变化的像素外接区域；进度不变时不扫空白行。/ Present the exact changed bounds of the footer; skip identical content.
static EpdRect reader_footer_dirty(EpdiyHighlevelState *hl) {
    if (!hl || !hl->front_fb || !hl->back_fb) return (EpdRect){0};
    const EpdRect footer = progress_rect();
    const EpdRect physical = ui_rotate_rect_to_fb(footer);
    const size_t stride = (size_t)epd_width() / 2;
    const uint8_t palette = display_night_active() ? 0xff : 0;
    int left = physical.x + physical.width, right = physical.x;
    int top = physical.y + physical.height, bottom = physical.y;
    for (int y = physical.y; y < physical.y + physical.height; ++y) {
        const size_t row = (size_t)y * stride;
        for (int x = physical.x; x < physical.x + physical.width; ++x) {
            const unsigned shift = (unsigned)(x & 1) * 4;
            if (!(((hl->front_fb[row + x / 2] ^ hl->back_fb[row + x / 2] ^ palette) >> shift) & 15)) continue;
            if (x < left) left = x;
            if (x >= right) right = x + 1;
            if (y < top) top = y;
            if (y >= bottom) bottom = y + 1;
        }
    }
    if (left >= right || top >= bottom) return (EpdRect){0};
    switch (epd_get_rotation()) {
        case EPD_ROT_PORTRAIT: return (EpdRect){top, epd_width() - right, bottom - top, right - left};
        case EPD_ROT_INVERTED_LANDSCAPE: return (EpdRect){epd_width() - right, epd_height() - bottom,
                                                        right - left, bottom - top};
        case EPD_ROT_INVERTED_PORTRAIT: return (EpdRect){epd_height() - bottom, left, bottom - top, right - left};
        default: return (EpdRect){left, top, right - left, bottom - top};
    }
}
// 按当前页重绘页脚，以正常灰阶提交真实变化区域，避免短差分留下旧章名与数字。
// Repaint the footer and present its true changed bounds with calibrated grays instead of short differential pulses.
static bool present_reader_footer(app_ctx_t *ctx) {
    if (reader_tools_visible()) return false;
    lock_draw();
    draw_reader_footer(ctx->fb, s_page);
    unlock_draw();
    const EpdRect dirty = reader_footer_dirty(ctx->hl);
    if (!dirty.width || !dirty.height) {
        s_reader_footer_pending = false;
        return false;
    }
#if KIIKO_BOARD_METALIO47
    const EpdWaveform *footer_wave = app_settings_book_background_path()[0]
        ? display_reader_gray_waveform(DISPLAY_READER_GRAY_BACKGROUND)
        : NULL;
    if (!footer_wave) footer_wave = display_main_gray_waveform();
#else
    const EpdWaveform *footer_wave = display_main_gray_waveform();
#endif
    enum EpdDrawError result = update_display_reader_area(ctx->hl, footer_wave,
                                                         MODE_GL16, dirty, false);
    guard_draw_result(ctx->hl, result);
    s_reader_footer_pending = result != EPD_DRAW_SUCCESS;
    if (s_reader_footer_pending) s_reader_footer_due_ms = esp_timer_get_time() / 1000 + 150;
    return true;
}

// 上下栏均按真实旧帧局刷；失败保留待提交状态，避免补白吞掉新页数。
// Diff both metadata regions against physical history; retry failures without white-only commits swallowing page digits.
static bool present_reader_metadata(app_ctx_t *ctx) {
    const EpdRect header = {0, 0, UI_LOCK_WIDTH, reader_area().y};
    if (header.height > 0) {
        EpdRect status[UI_STATUS_REGION_COUNT];
        ui_nav_status_regions(status);
        enum EpdDrawError result = update_display_ui_rects(ctx->hl, status, UI_STATUS_REGION_COUNT, false);
        guard_draw_result(ctx->hl, result);
        if (result != EPD_DRAW_SUCCESS) {
            s_reader_footer_pending = true;
            s_reader_footer_due_ms = esp_timer_get_time() / 1000 + 150;
            return true;
        }
        s_reader_clock_minute = ui_nav_clock_minute();
    }
    bool footer = present_reader_footer(ctx);
    return footer || header.height > 0;
}

static app_redraw_t reader_metadata_tick(app_ctx_t *ctx) {
    if (s_view != READING || !s_text) {
        s_reader_footer_pending = false;
        return APP_REDRAW_NONE;
    }
    if (!s_reader_footer_pending || s_reader_panel != READER_PANEL_NONE || s_toolbar || s_clear_confirm ||
        ctx->consumed || ctx->request_app || ctx->request_return || ctx->request_menu ||
        (ctx->touch && ctx->touch->touched) || ctx->now_ms < s_reader_footer_due_ms) return APP_REDRAW_NONE;
    return present_reader_metadata(ctx) ? APP_REDRAW_DONE : APP_REDRAW_NONE;
}
static EpdRect reader_status_area(void) { return (EpdRect){0, 0, UI_LOCK_WIDTH, UI_PICO_READER_STATUS_BOTTOM}; }
bool app_book_status_bar_visible(void) {
    return s_view != READING ||
        ((s_reader_panel == READER_PANEL_NONE || reader_tools_visible()) && !reader_immersive());
}
static bool reader_status_visible(void) {
    return s_view == READING && s_text && app_book_status_bar_visible();
}
static void reader_status_strip_active_notes(char *title) {
    if (!title || !title[0]) return;
    if (s_notes && s_note_count && s_text && s_block_count && book_kind() != BOOK_KIND_TXT) {
        const size_t offset = reader_page_offset(s_page);
        size_t first_after = 0, end = s_block_count;
        while (first_after < end) {
            const size_t middle = first_after + (end - first_after) / 2;
            if (s_blocks[middle].offset <= offset) first_after = middle + 1;
            else end = middle;
        }
        while (first_after > 0) {
            const blk_t *block = &s_blocks[--first_after];
            if (!block->chapter_start || !block->len) continue;
            size_t b_end = block->offset + block->len;
            if (first_after + 1 < s_block_count && s_blocks[first_after + 1].heading_subtitle)
                b_end = s_blocks[first_after + 1].offset + s_blocks[first_after + 1].len;
            bool stripped = true;
            while (stripped) {
                stripped = false;
                size_t tlen = strlen(title);
                while (tlen && (title[tlen - 1] == ' ' || title[tlen - 1] == '\t')) --tlen;
                title[tlen] = 0;
                for (size_t i = 0; i < s_note_count; ++i) {
                    const html_note_t *n = &s_notes[i];
                    if (n->image >= 0 || !n->marker_len) continue;
                    if (n->marker_offset < block->offset || n->marker_offset + n->marker_len > b_end) continue;
                    if (n->marker_offset + n->marker_len > s_text_len) continue;
                    if (tlen > n->marker_len &&
                        !memcmp(title + tlen - n->marker_len, s_text + n->marker_offset, n->marker_len)) {
                        tlen -= n->marker_len;
                        while (tlen && (title[tlen - 1] == ' ' || title[tlen - 1] == '\t')) --tlen;
                        title[tlen] = 0;
                        stripped = true;
                        break;
                    }
                }
            }
            break;
        }
    }
    chapter_strip_trailing_footnote(title);
}

static void reader_status_paint(uint8_t *fb) {
    const EpdRect area = reader_status_area();
    ui_fill_rect_fast(area, UI_GRAY_WHITE, fb);
    if (app_settings_reader_status_chapter() && s_view == READING && s_text) {
        char chapter[128];
        reader_current_chapter(chapter, sizeof(chapter));
        reader_status_strip_active_notes(chapter);
        const char *title = chapter;
        while (*title == ' ' || *title == '\t') ++title;
        ui_nav_status_reader(fb, title);
    } else {
        ui_nav_status(fb);
    }
    // 细分割线将状态栏与正文隔开（落在 reader_status_area 内，对齐时钟与底部进度条左右边距）。
    ui_fill_rect_fast((EpdRect){36, UI_PICO_READER_STATUS_BOTTOM - 2, UI_LOCK_WIDTH - 72, 1}, 0xb8, fb);
}
static app_redraw_t reader_clock_tick(app_ctx_t *ctx) {
    if (!reader_status_visible() || (ctx->touch && ctx->touch->touched)) return APP_REDRAW_NONE;
    if (ui_nav_clock_minute() == s_reader_clock_minute && !ui_nav_status_power_changed(ctx->fb))
        return APP_REDRAW_NONE;
    s_reader_clock_painted_minute=ui_nav_clock_minute();
    lock_draw(); reader_status_paint(ctx->fb); unlock_draw();
    s_reader_clock_pending=true;
    return APP_REDRAW_AREA;
}
// Keep the renderer dispatch compact.
#if defined(__XTENSA__) && defined(__GNUC__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif
#ifdef KIIKO_TURN_TIMING
// 推屏路径名在分支前按同一组条件推出，不改动各分支本身。
// Name the output path from the same conditions the branches test, without touching the branches.
static const char* tt_path(bool entry, bool image, app_redraw_t redraw) {
    if (entry) return "entry";
    if (image) return "image";
    if (s_reader_cleanup) return "cleanup";
    if (redraw == APP_REDRAW_FULL) return "full";
    if (redraw != APP_REDRAW_AREA) return "page";
    if (s_water_turn_pending) return "ripple";
    if (s_reader_turn_pending && s_mode == MODE_GL16)
        return "ordinary";
    return s_mode == MODE_DU ? "du" : "diff";
}
static int tt_put(char* buf, int used, int cap, const char* key, int64_t us) {
    if (used < 0 || used >= cap) return used;
    if (us < 0) us = 0;
    return used + snprintf(buf + used, (size_t)(cap - used), " %s=%lld.%lld", key,
                           (long long)(us / 1000), (long long)((us % 1000) / 100));
}
// 时间单位为毫秒，保留 0.1 ms；gap 是翻页返回到推屏入口的主循环耗时，pre 是推屏前的插图/背景准备。
// Times are milliseconds to 0.1 ms; gap is the loop time from the turn to present, pre is image/background
// preparation inside present before drawing.
static void tt_finish(const char* path, bool prefetch, int64_t drawn, int64_t displayed, int64_t done,
                      uint32_t scans0, uint32_t frames0, uint32_t skipped0) {
    if (!s_tt.active) return;
    s_tt.active = false;
    const int64_t turn_end = s_tt.turn_end ? s_tt.turn_end : s_tt.present_in;
    const int64_t present_in = s_tt.present_in ? s_tt.present_in : turn_end;
    const int64_t present_start = s_tt.present_start ? s_tt.present_start : drawn;
    const int64_t push_main = s_tt.push_main ? s_tt.push_main : displayed;
    uint32_t scans, frames, skipped;
    epd_scan_totals(&scans, &frames, &skipped);
    char line[384];
    int used = snprintf(line, sizeof(line), "TURN dir=%+d page=%u/%u hit=%d img=%u path=%s fx=%d lg=%d pf=%d |",
                        s_tt.dir, (unsigned)s_page + 1, (unsigned)book_layout_page_count(), s_tt.hit,
                        (unsigned)book_layout_page_image_count(s_page), path, app_settings_reader_turn_effect(),
                        false, prefetch);
    used = tt_put(line, used, sizeof(line), "load", s_tt.load);
    used = tt_put(line, used, sizeof(line), "save", s_tt.save);
    used = tt_put(line, used, sizeof(line), "prep", s_tt.prep);
    used = tt_put(line, used, sizeof(line), "draw", s_tt.draw);
    used = tt_put(line, used, sizeof(line), "turn", turn_end - s_tt.t0);
    used = tt_put(line, used, sizeof(line), "gap", present_in - turn_end);
    used = tt_put(line, used, sizeof(line), "pre", present_start - present_in);
    used = tt_put(line, used, sizeof(line), "render", drawn - present_start);
    used = tt_put(line, used, sizeof(line), "push", push_main - drawn);
    used = tt_put(line, used, sizeof(line), "meta", displayed - push_main);
    used = tt_put(line, used, sizeof(line), "join", done - displayed);
    used = tt_put(line, used, sizeof(line), "total", done - s_tt.t0);
    used = tt_put(line, used, sizeof(line), "| raster", s_tt.glyph.raster_us);
    used = tt_put(line, used, sizeof(line), "fontread", s_tt.glyph.read_us);
    if (used >= 0 && used < (int)sizeof(line))
        snprintf(line + used, sizeof(line) - (size_t)used, " glyphs=%u miss=%u | scans=%u frames=%u skip=%u",
                 (unsigned)s_tt.glyph.glyphs, (unsigned)s_tt.glyph.misses, (unsigned)(scans - scans0),
                 (unsigned)(frames - frames0), (unsigned)(skipped - skipped0));
    ESP_LOGI("turn", "%s", line);
}
#endif
static int reader_overlay_depth(int panel) {
    switch (panel) {
    case READER_PANEL_NONE: return 0;
    case READER_PANEL_TOOLS: return 1;
    case READER_PANEL_REFRESH_SETTINGS: return 2;
    case READER_PANEL_FONT_PICKER:
    case READER_PANEL_WEIGHT_SETTINGS:
    case READER_PANEL_BACKGROUND:
    case READER_PANEL_TOUCH_MORE:
    case READER_PANEL_KEY_PICKER:
        return 4;
    case READER_PANEL_BACKGROUND_PREVIEW:
        return 5;
    default:
        return 3;
    }
}
static bool reader_settings_panel(int panel) {
    switch (panel) {
    case READER_PANEL_REFRESH_SETTINGS:
    case READER_PANEL_FONT_SETTINGS:
    case READER_PANEL_LAYOUT_SETTINGS:
    case READER_PANEL_LAYOUT_PRESETS:
    case READER_PANEL_MARGINS:
    case READER_PANEL_WEIGHT_SETTINGS:
    case READER_PANEL_RULE_SETTINGS:
    case READER_PANEL_FONT_PICKER:
    case READER_PANEL_BACKGROUND:
    case READER_PANEL_BACKGROUND_PREVIEW:
    case READER_PANEL_TURN_SETTINGS:
    case READER_PANEL_KEY_SETTINGS:
    case READER_PANEL_KEY_PICKER:
    case READER_PANEL_READING_DISPLAY:
    case READER_PANEL_TOUCH_SETTINGS:
    case READER_PANEL_TOUCH_MORE:
        return true;
    default:
        return false;
    }
}

#if KIIKO_BOARD_METALIO47
static EpdRect rc_display_rect(int i);
static EpdRect rc_background_rect(void);
static EpdRect rc_footnotes_rect(void);
static bool reader_panel_needs_clean(int panel) {
    return panel != READER_PANEL_NONE &&
           panel != READER_PANEL_TOOLS &&
           panel != READER_PANEL_BACKGROUND_PREVIEW &&
           panel != READER_PANEL_MARGINS &&
           panel != READER_PANEL_READING_LIGHT;
}

static unsigned reader_panel_clean_rects(int panel, EpdRect *out, unsigned max_count) {
    unsigned n = 0;
    if (panel == READER_PANEL_REFRESH_SETTINGS && max_count >= 2) {
        const int top = rc_root_top();
        out[n++] = (EpdRect){36, top + 96, 612, 54};
        out[n++] = (EpdRect){36, top + 154, 612, 1126 - (top + 154)};
        return n;
    }
    if (panel == READER_PANEL_FONT_SETTINGS && max_count >= 4) {
        out[n++] = reader_slider_refresh_rect(0);
        out[n++] = s_font_card;
        out[n++] = s_weight_card;
        out[n++] = (EpdRect){36, s_layout_card.y, 612, s_layout_card.height};
        return n;
    }
    if (panel == READER_PANEL_LAYOUT_SETTINGS && max_count >= 7) {
        out[n++] = reader_slider_refresh_rect(2);
        out[n++] = reader_slider_refresh_rect(4);
        out[n++] = reader_slider_refresh_rect(3);
        out[n++] = reader_margin_entry;
        out[n++] = reader_preset_entry;
        out[n++] = (EpdRect){214, 970, 424, 64};
        out[n++] = (EpdRect){214, 1044, 424, 72};
        return n;
    }
    if (panel == READER_PANEL_READING_DISPLAY && max_count >= 6) {
        for (int i = 0; i < 4; ++i) out[n++] = rc_display_rect(i);
        out[n++] = rc_background_rect();
        out[n++] = rc_footnotes_rect();
        return n;
    }
    if (max_count >= 1) {
        const int content_top = (s_reader_overlay_top >= 0 && s_reader_overlay_top < UI_LOCK_HEIGHT - 96)
            ? s_reader_overlay_top + 92 : 0;
        out[n++] = (EpdRect){36, content_top, 612, UI_LOCK_HEIGHT - content_top};
    }
    return n;
}
#endif

static bool reader_overlay_opening(void) {
    const int from = reader_overlay_depth(s_presented_panel);
    const int to = reader_overlay_depth(s_reader_panel);
    return from == to ? s_reader_overlay_top < s_presented_overlay_top : to > from;
}

static enum EpdDrawError present_reader_overlay(app_ctx_t *ctx, EpdRect frame, bool opening) {
    // 竖屏水波纹以 16 列为一块，向上取整以覆盖面板顶部阴影。
    // Align the portrait ripple to a 16-column boundary so it covers the sheet's top shadow.
    const int top_padding = frame.y & 15;
    frame.y -= top_padding;
    frame.height += top_padding;
    const bool was_shown = s_presented_panel == READER_PANEL_NONE || s_presented_panel == READER_PANEL_TOOLS;
    const bool now_shown = s_reader_panel == READER_PANEL_NONE || s_reader_panel == READER_PANEL_TOOLS;
    const bool status_changes = !reader_immersive() && (was_shown != now_shown);
    if (status_changes && frame.y >= UI_PICO_READER_STATUS_BOTTOM) {
        const enum EpdDrawError status = update_display_reader_area(
            ctx->hl, display_main_gray_waveform(), MODE_GL16, reader_status_area(), false);
        if (status != EPD_DRAW_SUCCESS) return status;
    }
    return update_display_main_turn(ctx->hl, frame, opening ? E0470_TURN_BTT : E0470_TURN_TTB);
}

static bool present_zoom(app_ctx_t *ctx, app_redraw_t redraw) {
    if (s_zoom_present == ZOOM_PRESENT_NONE) return false;
    const bool motion = s_zoom_present == ZOOM_PRESENT_MOTION;
    s_zoom_present = ZOOM_PRESENT_NONE;
    if (s_view != READING || ctx->request_app ||
        redraw != (motion ? APP_REDRAW_AREA : APP_REDRAW_FULL)) return false;
    // 触摸回调先退栈，缩放绘制和推屏统一走页面呈现。/ Unwind the touch callback before painting and scanning.
    if (motion) {
        lock_draw();
        const bool drawn = draw_zoomed_image(ctx->fb, s_zoom_motion_area, s_image_zoom,
                                              s_image_zoom_cx, s_image_zoom_cy, true);
        unlock_draw();
        if (!drawn) return true;
        s_image_zoom_bw = true;
        s_image_zoom_draw_ms = ctx->now_ms;
        const enum EpdDrawError result = update_display_area_diff_with(
            ctx->hl, &E0470_FOLLOW_WAVEFORM, MODE_DU, s_zoom_motion_area);
        if (result == EPD_DRAW_SUCCESS) zoom_record_presented();
        guard_draw_result(ctx->hl, result);
    } else {
        render(ctx, ctx->fb);
        guard_draw_result(ctx->hl, update_display_area_full_with(
            ctx->hl, &E0470_FULL_WAVEFORM, MODE_GC16, (EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT}));
    }
    return true;
}

static void reader_chapter_presented(enum EpdDrawError result) {
    if (result == EPD_DRAW_SUCCESS && s_view == READING) s_chapter_display_pending = false;
}

static bool present(app_ctx_t* ctx, app_redraw_t redraw) {
    TT_STAMP(present_in);
    if (present_zoom(ctx, redraw)) return true;
    if (s_font_slider_repaint_pending) {
        s_font_slider_repaint_pending = false;
        if (redraw == APP_REDRAW_AREA && s_view == READING &&
            s_reader_panel == READER_PANEL_FONT_SETTINGS && !ctx->request_app) {
#if KIIKO_BOARD_METALIO47
            if (s_reader_slider < 0) s_last_slider_committed = -1;
            guard_draw_result(ctx->hl, s_reader_slider < 0
                ? update_display_reader_rects_clean(ctx->hl, &s_area, 1)
                : update_display_reader_area(ctx->hl,
                    display_main_ui_waveform(), MODE_GL16, s_area, false));
#else
            guard_draw_result(ctx->hl, update_display_reader_area(ctx->hl,
                display_main_ui_waveform(), MODE_GL16, s_area, false));
#endif
            return true;
        }
    }
    if (redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL || ctx->request_app) {
    }
    const bool full_page = redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL;
    if (full_page && s_view == READING && s_presented_panel == READER_PANEL_BACKGROUND_PREVIEW &&
        s_reader_panel != READER_PANEL_BACKGROUND_PREVIEW &&
        !(s_reader_panel == READER_PANEL_MARGINS && s_margin_drag.for_background) && !ctx->request_app)
        (void)reader_background_prepare_safe(app_settings_book_background_path());
    if (s_view == READING && s_reader_panel == READER_PANEL_MARGINS &&
        !ctx->request_app && (full_page || redraw == APP_REDRAW_AREA)) {
        const EpdRect frame = {0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT};
        const EpdRect area = full_page ? frame : s_area;
        if (full_page) {
            render(ctx, ctx->fb);
        }
        display_main_transition_cancel();
        if (full_page || s_margin_drag.editing)
            ui_image_bw_rect(ctx->fb, area);
        const enum EpdDrawError result = update_display_area_diff_with(
            ctx->hl, full_page ? display_main_bw_waveform() : &E0470_FOLLOW_WAVEFORM, MODE_DU, area);
        guard_draw_result(ctx->hl, result);
        s_margin_du_visible = true;
        s_presented_view = READING;
        s_presented_panel = READER_PANEL_MARGINS;
        s_presented_reader_layout = book_layout_generation();
        s_reader_text_frame = false;
        return true;
    }
    if (s_margin_du_visible && full_page && !ctx->request_app) {
        s_margin_du_visible = false;
        if (s_view == READING) {
            display_main_transition_cancel();
            render(ctx, ctx->fb);
            const EpdRect frame = {0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT};
            guard_draw_result(ctx->hl, update_display_pico_reader_gray(ctx->hl, frame, true));
            s_presented_panel = s_reader_panel;
            s_presented_reader_layout = book_layout_generation();
            s_presented_overlay_top = s_reader_overlay_top;
            s_presented_fullscreen = s_reader_fullscreen;
            return true;
        }
    }
    const bool rc_full=s_view==READING&&(s_reader_panel==READER_PANEL_TOUCH_SETTINGS||s_reader_panel==READER_PANEL_TOUCH_MORE);
    const bool rc_transition = rc_full || s_rc_full_was_visible;
    s_rc_full_was_visible = rc_full;
    const bool custom_panel = rc_custom_modal();
    const bool settings_repaint = s_view == READING && s_presented_view == READING &&
        reader_settings_panel(s_presented_panel) && reader_settings_panel(s_reader_panel);
    if ((settings_repaint || rc_transition || custom_panel) &&
        (redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL)) {
        if (redraw == APP_REDRAW_PAGE && s_presented_view == READING && !ctx->request_app) {
            display_main_transition_cancel();
            const int64_t size_start = s_size_present_start_us;
            s_size_present_start_us = 0;
            const int64_t render_start = size_start ? esp_timer_get_time() : 0;
            render(ctx, ctx->fb);
            const int64_t render_end = size_start ? esp_timer_get_time() : 0;
            enum EpdDrawError result;
            if (settings_repaint) {
                // 沿用旧版阅读设置的普通灰阶，精确差分使相同灰阶和正文保持稳定。
                // Use the earlier settings gray waveform with exact differential reads to hold equal grays and text.
                int top = s_presented_overlay_top < s_reader_overlay_top ? s_presented_overlay_top : s_reader_overlay_top;
                const bool body_changed = s_presented_reader_layout != book_layout_generation() ||
                    s_presented_fullscreen != s_reader_fullscreen || top >= UI_LOCK_HEIGHT;
                if (body_changed) top = 0;
                const EpdRect frame = {0, top, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - top};
#if KIIKO_BOARD_METALIO47
                const int committed_slider = s_last_slider_committed;
                s_last_slider_committed = -1;
                const unsigned rc_count = s_rc_clean_count;
                s_rc_clean_count = 0;
                if (committed_slider >= 0 && reader_panel_needs_clean(s_reader_panel)) {
                    const EpdRect track = reader_slider_refresh_rect(committed_slider);
                    const int sheet_top = s_reader_overlay_top > 0 && s_reader_overlay_top < UI_LOCK_HEIGHT
                        ? s_reader_overlay_top : 0;
                    result = EPD_DRAW_SUCCESS;
                    if (body_changed && sheet_top > 0)
                        result = update_display_ui_surface(ctx->hl, (EpdRect){0, 0, UI_LOCK_WIDTH, sheet_top});
                    if (result == EPD_DRAW_SUCCESS)
                        result = update_display_reader_rects_clean(ctx->hl, &track, 1);
                } else if (rc_count > 0 && s_presented_panel == READER_PANEL_REFRESH_SETTINGS &&
                           s_reader_panel == READER_PANEL_REFRESH_SETTINGS &&
                           s_presented_rc_tab == (int)s_rc_tab) {
                    result = update_display_reader_rects_clean(ctx->hl, s_rc_clean_rects, rc_count);
                } else if (reader_panel_needs_clean(s_reader_panel)) {
                    const int sheet_top = s_reader_overlay_top > 0 && s_reader_overlay_top < UI_LOCK_HEIGHT
                        ? s_reader_overlay_top : 0;
                    if (s_presented_panel != (int)s_reader_panel) {
                        // 切换不同二级面板（如 阅读设置⇄排版设置）时新面板底白和留白区域都已变化，
                        // 整张新面板走单趟 0x_0/0xF0 清刷（白底仅 17W 无黑闪），避免残留上一页画面；上方正文不闪。
                        // Distinct sheet switches (e.g. 阅读设置⇄排版设置) clean the full new sheet surface in one pass
                        // (white gets 0xF0 17W only), preventing stale previous-panel pixels while holding text above untouched.
                        result = EPD_DRAW_SUCCESS;
                        if (body_changed && sheet_top > 0)
                            result = update_display_ui_surface(ctx->hl, (EpdRect){0, 0, UI_LOCK_WIDTH, sheet_top});
                        else if (top < sheet_top)
                            result = update_display_ui_surface(ctx->hl, (EpdRect){0, top, UI_LOCK_WIDTH, sheet_top - top});
                        if (result == EPD_DRAW_SUCCESS) {
                            const EpdRect sheet = {0, sheet_top, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - sheet_top};
                            result = update_display_reader_rects_clean(ctx->hl, &sheet, 1);
                        }
                    } else {
                        EpdRect rects[8];
                        const unsigned n = reader_panel_clean_rects(s_reader_panel, rects, 8);
                        int clean_top = UI_LOCK_HEIGHT;
                        for (unsigned i = 0; i < n; ++i)
                            if (rects[i].y < clean_top) clean_top = rects[i].y;
                        result = EPD_DRAW_SUCCESS;
                        if (body_changed && clean_top > 0)
                            result = update_display_ui_surface(ctx->hl, (EpdRect){0, 0, UI_LOCK_WIDTH, clean_top});
                        if (result == EPD_DRAW_SUCCESS)
                            result = update_display_reader_rects_clean(ctx->hl, rects, n);
                    }
                } else {
                    result = update_display_ui_surface(ctx->hl, frame);
                }
#else
                result = update_display_ui_surface(ctx->hl, frame);
#endif
            } else if (s_presented_panel == (int)s_reader_panel) {
                const EpdRect frame = {0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT};
#if KIIKO_BOARD_METALIO47
                s_last_slider_committed = -1;
                s_rc_clean_count = 0;
                if (reader_panel_needs_clean(s_reader_panel)) {
                    if (custom_panel) {
                        result = update_display_reader_rects_clean(ctx->hl, &frame, 1);
                    } else {
                        EpdRect rects[8];
                        const unsigned n = reader_panel_clean_rects(s_reader_panel, rects, 8);
                        result = update_display_reader_rects_clean(ctx->hl, rects, n);
                    }
                } else {
                    result = update_display_ui_surface(ctx->hl, frame);
                }
#else
                result = update_display_ui_surface(ctx->hl, frame);
#endif
            } else {
                int top = 0;
                if (!rc_transition && s_presented_fullscreen == s_reader_fullscreen)
                    top = s_presented_overlay_top < s_reader_overlay_top ? s_presented_overlay_top : s_reader_overlay_top;
                if (top >= UI_LOCK_HEIGHT) top = 0;
                const EpdRect frame = {0, top, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - top};
#if KIIKO_BOARD_METALIO47
                s_last_slider_committed = -1;
                s_rc_clean_count = 0;
#endif
                result = present_reader_overlay(ctx, frame, reader_overlay_opening());
            }
            guard_draw_result(ctx->hl, result);
            if (size_start) {
                const int64_t end = esp_timer_get_time();
                ESP_LOGI(TAG, "reader size face=%d px=%d layout+settings=%lldms draw=%lldms panel=%lldms total=%lldms err=%d",
                         (int)!ttf_font_is_builtin(), s_px, (long long)((render_start-size_start)/1000),
                         (long long)((render_end-render_start)/1000), (long long)((end-render_end)/1000),
                         (long long)((end-size_start)/1000), (int)result);
            }
            if (result == EPD_DRAW_SUCCESS) {
                s_presented_panel = s_reader_panel;
#if KIIKO_BOARD_METALIO47
                s_presented_rc_tab = (int)s_rc_tab;
#endif
                s_presented_reader_layout = book_layout_generation();
                s_presented_overlay_top = s_reader_overlay_top;
                s_presented_fullscreen = s_reader_fullscreen;
            }
            return true;
        }
        return false;
    }

    // 管理页及排序弹层一次完整清理，包含自有操作栏；不经过首页切换裁剪。/ Clean management and sorting once, including their own action bar, outside root-tab crops.
    if(s_view==BULK&&(redraw==APP_REDRAW_PAGE||redraw==APP_REDRAW_FULL)){
        prepare_covers(ctx);display_main_transition_cancel();render(ctx,ctx->fb);
        enum EpdDrawError err=redraw==APP_REDRAW_PAGE&&s_presented_view==SHELF
            ? update_display_ui_surface(ctx->hl, (EpdRect){0,0,UI_LOCK_WIDTH,UI_LOCK_HEIGHT})
            : update_display_full(ctx->hl);
        guard_draw_result(ctx->hl,err);
        if(err==EPD_DRAW_SUCCESS){s_presented_view=s_view;s_cover_dirty_mask=0;}return true;
    }
    if(reader_indent_present(ctx,redraw))return true;
    if (s_reader_clock_pending) {
        s_reader_clock_pending=false;
        if (redraw==APP_REDRAW_AREA && reader_status_visible()) {
            EpdRect status[UI_STATUS_REGION_COUNT];
            ui_nav_status_regions(status);
            const enum EpdDrawError err = update_display_ui_rects(ctx->hl, status, UI_STATUS_REGION_COUNT, false);
            s_reader_clock_minute = err == EPD_DRAW_SUCCESS ? s_reader_clock_painted_minute : -1;
            guard_draw_result(ctx->hl,err);
            return true;
        }
    }
    // 输入不准备封面或正文；候选停顿只整理词栏，不累计整页清屏次数。
    // Input skips cover/body preparation; idle candidate settling affects only its strip and not whole-page cleanup counting.
    if (redraw == APP_REDRAW_AREA && (s_view == EDIT || s_view == SEARCH)) {
        if (!ui_keyboard_update_pending(&s_input_update)) return false;
        ui_keyboard_present(ctx->hl, &s_input_update);
        s_du_count = 0;
        return true;
    }
    if (redraw == APP_REDRAW_NONE || redraw == APP_REDRAW_DONE || ctx->request_app) {
#if KIIKO_BOARD_METALIO47
        reader_tps_prepare_end();
#endif
        return true;
    }
    if ((s_presented_view != (int)s_view ||
         (s_view == READING && (s_search_preview || s_presented_search_preview))) &&
        redraw == APP_REDRAW_AREA) redraw = APP_REDRAW_PAGE;
    if (!read_pico_sd_space_busy() && (s_view == SHELF || s_view == MANAGE || s_view == BULK) &&
        !(redraw == APP_REDRAW_AREA && (s_shelf_feedback_pending || s_cover_batch_present_pending))) {
        prepare_covers(ctx);
    }
    if (ctx->request_app) {
#if KIIKO_BOARD_METALIO47
        reader_tps_prepare_end();
#endif
        return true;
    }
    bool background_ready = false;
    if (s_view == READING && s_text && s_reader_panel != READER_PANEL_BACKGROUND_PREVIEW) {
        if (s_reader_turn_pending) {
            background_ready = s_reader_turn_background_ready;
        } else {
            const char *bg_path = app_settings_book_background_path();
            background_ready = bg_path[0]
                ? (ui_reader_background_matches_loaded(bg_path) || reader_background_prepare_safe(bg_path))
                : (ui_reader_background_release(), false);
        }
        prepare_inline_image();
    }
#if defined(KIIKO_LOCAL_LATENCY) || defined(KIIKO_TURN_TIMING)
    const int64_t start = esp_timer_get_time();
#endif
#ifdef KIIKO_TURN_TIMING
    // 预绘任务随后在另一核画下一页，字形统计须在启动它之前截止。
    // The prefetch task draws the next page on the other core next; close glyph counting before it starts.
    if (s_tt.active && !s_tt.present_start) { ttf_bench_end(&s_tt.glyph); s_tt.present_start = start; }
#endif
    const int64_t frame_minute=ui_nav_clock_minute();
    if (redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL) render(ctx, ctx->fb);
#if KIIKO_S31_SINGLE_READER
    if (s_view == SHELF && s_shelf_page_pending && !shelf_cover_frame_ready()) {
        // 目标还在合成时保留实屏旧页，封面和数字完成后同轮提交。
        // Retain the displayed page until the destination covers and page number can scan together.
        display_copy_visible_canvas(ctx->hl);
        s_shelf_ring_drawn = false;
        return true;
    }
#endif
    bool prep = kick_prep();
#if defined(KIIKO_LOCAL_LATENCY) || defined(KIIKO_TURN_TIMING)
    const int64_t drawn = esp_timer_get_time();
#endif
    const bool shelf_page_turn = s_view == SHELF && s_shelf_page_pending;
    s_shelf_page_pending = false;
    enum EpdDrawError err;
    bool image_gray_refresh = s_reader_image_refresh_pending && s_view == READING &&
        s_reader_panel == READER_PANEL_NONE && !s_toolbar && !s_clear_confirm;
    const bool reader_entry=s_view==READING&&s_text&&s_presented_view!=(int)READING;
    const bool reader_modal = s_view == READING && !reader_entry && !settings_repaint &&
        redraw == APP_REDRAW_PAGE &&
        (s_presented_panel != (int)s_reader_panel || s_presented_clear != s_clear_confirm);
    const bool toolbar_toggle = reader_modal && !s_presented_clear && !s_clear_confirm &&
        ((s_presented_panel == READER_PANEL_NONE && s_reader_panel == READER_PANEL_TOOLS) ||
         (s_presented_panel == READER_PANEL_TOOLS && s_reader_panel == READER_PANEL_NONE));
    const bool keyboard = s_view == EDIT || s_view == SEARCH;
    const bool was_keyboard = s_presented_view == EDIT || s_presented_view == SEARCH;
    const bool keyboard_changed = s_presented_view >= 0 && keyboard != was_keyboard && redraw == APP_REDRAW_PAGE;
    const bool category_changed = s_view == SHELF && s_presented_view == SHELF &&
        s_category_menu != s_presented_category;
    const bool sort_changed = s_view == SHELF && s_presented_view == SHELF &&
        s_sort_menu != s_presented_sort;
    const EpdRect body_area=reader_area();
    const bool separate_metadata=s_view==READING&&s_text&&
        s_reader_panel==READER_PANEL_NONE&&!s_toolbar&&!s_clear_confirm&&
        !reader_entry&&redraw==APP_REDRAW_AREA&&s_area.x==body_area.x&&s_area.y==body_area.y&&
        s_area.width==body_area.width&&s_area.height==body_area.height;
    const bool background_turn = separate_metadata && s_reader_turn_pending && background_ready;
#ifdef KIIKO_TURN_TIMING
    const char* tt_route = tt_path(reader_entry, image_gray_refresh && !background_turn, redraw);
    uint32_t tt_scans0, tt_frames0, tt_skipped0;
    epd_scan_totals(&tt_scans0, &tt_frames0, &tt_skipped0);
#endif
#if KIIKO_S31_SINGLE_READER
    if (s_view == SHELF && redraw == APP_REDRAW_PAGE && display_main_root_switch_active()) {
        ctx->request_back_ripple = false;
        err = update_display_main_root(ctx->hl);
    } else
#endif
    if (s_view == TOC && s_presented_view != (int)TOC) {
        // Clear the previous reader surface and present the already composed directory in one pass.
        const EpdRect frame = {0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT};
        display_main_transition_cancel();
        const int64_t started = esp_timer_get_time();
        err = update_display_area_full_with(ctx->hl, &E0470_FULL_WAVEFORM, MODE_GC16, frame);
        ESP_LOGI(TAG, "toc entry clean: wall=%lld ms err=%d",
                 (long long)((esp_timer_get_time() - started) / 1000), err);
    } else if (reader_entry) {
        const EpdRect frame = {0,0,UI_LOCK_WIDTH,UI_LOCK_HEIGHT};
        // 不要再把首帧压成黑白：抗锯齿正文会被抖动成噪点，进入后要手动全刷才恢复。
        // Do not binarize the entry frame: anti-aliased text turns into dither noise and only a
        // manual full refresh restores it. Present the real frame with the full GC16 waveform.
        err = update_display_area_full_with(ctx->hl, &E0470_FULL_WAVEFORM, MODE_GC16, frame);
    } else if (toolbar_toggle) {
        const EpdRect toolbar = {0, READER_TOOL_SHEET_TOP, UI_LOCK_WIDTH, UI_LOCK_HEIGHT - READER_TOOL_SHEET_TOP};
        err = present_reader_overlay(ctx, toolbar, s_reader_panel == READER_PANEL_TOOLS);
    } else if (background_turn && !s_reader_cleanup) {
#if KIIKO_BOARD_METALIO47
        err = app_settings_reader_turn_effect() == 1
            ? update_display_water_turn(ctx->hl, body_area, s_water_turn_dir)
            : update_display_pico_reader_gray(ctx->hl, body_area, false);
#else
        err = update_display_pico_reader_gray(ctx->hl, body_area, false);
#endif
        TT_STAMP(push_main);
    } else if (image_gray_refresh && redraw == APP_REDRAW_AREA && !s_reader_cleanup && s_presented_view == (int)READING) {
        err = update_display_pico_reader_gray(ctx->hl, separate_metadata ? body_area :
                                                  (EpdRect){0,0,UI_LOCK_WIDTH,UI_LOCK_HEIGHT}, false);
    }
    else if (image_gray_refresh && !s_reader_cleanup) {
        // 图片页整页重绘同样只推变化像素；KEY2 等显式全刷仍走完整 GC16。
        // Whole-page image repaints also drive changed pixels only; explicit full refreshes still run
        // the complete GC16.
        err = update_display_pico_reader_gray(ctx->hl, (EpdRect){0,0,UI_LOCK_WIDTH,UI_LOCK_HEIGHT},
                                             redraw == APP_REDRAW_FULL);
    }
    else if (s_reader_cleanup && redraw != APP_REDRAW_FULL) {
        // 周期清理覆盖正文，页脚走独立差分；S31 默认走 37 相单向归白柔和无黑闪清理，
        // 整页漫画/插图页与手动全刷仍保留完整 GC16。
        // Periodic cleanup covers the body and leaves the footer to its own differential update;
        // S31 defaults to 37p unidirectional-white soft cleanup while full-page comics/manual full keep GC16.
        const EpdRect cleanup_area = separate_metadata ? body_area :
                                     (EpdRect){0,0,UI_LOCK_WIDTH,UI_LOCK_HEIGHT};
#if KIIKO_BOARD_METALIO47
        err = reader_single_image_page()
            ? update_display_pico_reader_gray(ctx->hl, cleanup_area, true)
            : update_display_reader_cleanup(ctx->hl, cleanup_area, background_ready || image_gray_refresh);
#else
        err = update_display_pico_reader_gray(ctx->hl, cleanup_area, true);
#endif
    }
    else if (redraw == APP_REDRAW_FULL && s_view == READING && s_reader_panel == READER_PANEL_NONE)
        err = update_display_pico_reader_gray(ctx->hl, (EpdRect){0,0,UI_LOCK_WIDTH,UI_LOCK_HEIGHT}, true);
    else if (redraw == APP_REDRAW_FULL) err = update_display_full(ctx->hl);
    else if (s_view == SHELF && s_presented_view == SHELF && !s_category_menu && !s_presented_category &&
             !s_sort_menu && !s_presented_sort && !s_clear_confirm && !display_main_root_switch_active() &&
             (shelf_page_turn || (s_shelf_ring_presented && shelf_cover_frame_ready() && redraw == APP_REDRAW_PAGE))) {
#if KIIKO_S31_SINGLE_READER
        err = update_display_shelf_page(ctx->hl);
#else
        EpdRect areas[PICO_UI_RECT_LIMIT];
        const unsigned count = shelf_refresh_rects(areas, (1u << shelf_rows()) - 1, true);
        const int64_t started = esp_timer_get_time();
        err = update_display_ui_rects(ctx->hl, areas, count, false);
        ESP_LOGI(TAG, "shelf crop page=%d ready=%d regions=%u wall=%lld ms err=%d",
                 ctx->leaf + 1, shelf_cover_frame_ready(), count,
                 (long long)((esp_timer_get_time() - started) / 1000), err);
#endif
    }
    else if ((shelf_page_turn || (s_view == SHELF && !display_main_root_switch_active() &&
             (s_presented_view == BULK || s_shelf_ring_drawn || s_shelf_ring_presented))) &&
             redraw == APP_REDRAW_PAGE) {
        display_main_transition_cancel();
        err = update_display_ui_surface(ctx->hl, (EpdRect){0, 0, UI_LOCK_WIDTH,
#if KIIKO_S31_SINGLE_READER
            UI_NAV_REFRESH_END
#else
            UI_LOCK_HEIGHT
#endif
        });
    }
    else if (redraw == APP_REDRAW_PAGE && (s_view == SHELF_JUMP ||
             (s_view == SEARCH && s_presented_view == SHELF_JUMP))) {
        display_main_transition_cancel();
        err = update_display_ui_surface(ctx->hl, (EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT});
    }
    else if (reader_modal || keyboard_changed || category_changed || sort_changed) {
        display_main_transition_cancel();
        int top = 0;
        int bottom = UI_LOCK_HEIGHT;
        bool open_from_bottom = keyboard;
        if (reader_modal) {
            if (s_presented_fullscreen == s_reader_fullscreen) {
                top = s_presented_overlay_top < s_reader_overlay_top ? s_presented_overlay_top : s_reader_overlay_top;
                if (s_clear_confirm || s_presented_clear || top >= UI_LOCK_HEIGHT) top = 0;
            }
            open_from_bottom = s_presented_clear != s_clear_confirm ? s_clear_confirm : reader_overlay_opening();
        }
        if (category_changed || sort_changed) {
            top = 79;
            bottom = UI_NAV_REFRESH_END;
            open_from_bottom = !(s_category_menu || s_sort_menu);
            if (category_changed && redraw == APP_REDRAW_AREA) bottom = s_area.y + s_area.height;
        }
        const EpdRect frame = {0, top, UI_LOCK_WIDTH, bottom - top};
        err = reader_modal ? present_reader_overlay(ctx, frame, open_from_bottom)
                           : update_display_main_turn(ctx->hl, frame, open_from_bottom ? E0470_TURN_BTT : E0470_TURN_TTB);
    }
    else if (redraw == APP_REDRAW_AREA && s_cover_batch_present_pending &&
             (s_view == SHELF || s_view == MANAGE || s_view == BULK)) {
#if KIIKO_S31_SINGLE_READER
        if (s_view == SHELF) {
            err = update_display_shelf_page(ctx->hl);
        } else
#endif
        {
        EpdRect areas[PICO_UI_RECT_LIMIT];
        const unsigned count = shelf_refresh_rects(areas, s_cover_present_mask, false);
        err = update_display_ui_rects(ctx->hl, areas, count, false);
        }
    }
    else if (redraw == APP_REDRAW_AREA && (s_view == TOC || s_view == SHELF_JUMP ||
             (s_view == READING && s_reader_panel != READER_PANEL_NONE))) {
        // Slides retain their existing tracking waveform. Their final pages use the calibrated surface.
        const bool dragging = s_view == TOC ? s_toc_jump_drag : s_view == READING && s_reader_slider >= 0;
        err = dragging
#if KIIKO_BOARD_METALIO47
            ? update_display_capsule_drag(ctx->hl, s_area)
            : (s_view == READING && s_pressed_control < 0 && reader_panel_needs_clean(s_reader_panel)
                ? update_display_reader_rects_clean(ctx->hl, &s_area, 1)
                : update_display_ui_control(ctx->hl, s_area));
#else
            ? update_display_area_diff_with(ctx->hl, display_reader_soft_turn_waveform(), MODE_GL16, s_area)
            : update_display_ui_control(ctx->hl, s_area);
#endif
    }
    else if (redraw == APP_REDRAW_AREA && s_view == SHELF && s_shelf_feedback_pending) {
        // 抽出与复位只驱动发生变化的像素，避免整张封面被反复压黑。
        // Lift and restore only changed pixels, avoiding a dark pulse over the whole cover.
        err = update_display_ui_rects(ctx->hl, &s_area, 1, s_mode == MODE_DU);
    }
    else if (redraw == APP_REDRAW_AREA) {
        // 快档每次显式设置并在推屏后恢复，不能把阅读节拍带入主页水波纹。
        // Explicitly select fast pacing per turn and restore afterward, without leaking reader timing into main-page ripple.
        const int prior_tick = s_water_turn_pending ? e0470_page_turn_tick_us() : 0;
        if (s_water_turn_pending) e0470_page_turn_set_tick_us(E0470_TURN_FAST_TICK_US);
        // 翻页动画与页脚刷新独立：全屏没有页脚，仍使用用户选择的水波纹。
        // The turn effect is independent of the footer: full-screen turns still use the selected water effect.
        const EpdRect turn_area = s_area;
        if (s_reader_turn_pending && !s_reader_text_frame) {
            err = update_display_pico_reader_gray(ctx->hl, turn_area, true);
        } else if (s_water_turn_pending || (s_reader_turn_pending && s_mode == MODE_GL16)) {
            err = update_display_reader_body(ctx->hl, turn_area, s_water_turn_dir,
                                             s_water_turn_pending);
        } else if (separate_metadata) {
            err = update_display_reader_area(ctx->hl,
                s_mode == MODE_DU ? &E0470_FOLLOW_WAVEFORM : display_reader_soft_turn_waveform(),
                s_mode, turn_area, false);
        } else {
            err = update_display_area_diff_with(ctx->hl,
                s_mode == MODE_DU ? &E0470_FOLLOW_WAVEFORM : display_reader_soft_turn_waveform(),
                s_mode, s_area);
        }
        TT_STAMP(push_main);
        if (s_water_turn_pending) e0470_page_turn_set_tick_us(prior_tick);
    }
    else err = s_view == READING || s_view == TOC || s_view == BOOK_SEARCH
        // 面板切换只推最终灰阶目标，不将首次选择水波纹算作周期全刷。
        // Panel transitions present their final grays without counting first ripple selection as periodic cleanup.
#if KIIKO_BOARD_METALIO47
        ? (s_view == READING && reader_panel_needs_clean(s_reader_panel)
            ? ({
                EpdRect rects[8];
                const unsigned n = reader_panel_clean_rects(s_reader_panel, rects, 8);
                update_display_reader_rects_clean(ctx->hl, rects, n);
            })
            : update_display_ui_surface(ctx->hl, (EpdRect){0,0,UI_LOCK_WIDTH,UI_LOCK_HEIGHT}))
#else
        ? update_display_ui_surface(ctx->hl, (EpdRect){0,0,UI_LOCK_WIDTH,UI_LOCK_HEIGHT})
#endif
#if KIIKO_S31_SINGLE_READER
        : s_view == SHELF ? update_display_shelf_page(ctx->hl)
#endif
        : update_display_fast_page(ctx->hl);
#if defined(KIIKO_LOCAL_LATENCY) || defined(KIIKO_TURN_TIMING)
    const int64_t displayed = esp_timer_get_time();
#endif
    reader_prefetch_end(prep);
#ifdef KIIKO_TURN_TIMING
    const int64_t tt_joined = esp_timer_get_time();
#endif
    if (s_txt_opening && s_view == READING && err == EPD_DRAW_SUCCESS) {
        s_txt_opening = false;
        pico_boot_book_end(true);
    }
    if (redraw == APP_REDRAW_AREA && s_mode == MODE_DU &&
        !s_reader_cleanup && !image_gray_refresh && !s_shelf_feedback_pending) {
        s_du_area = s_du_count ? ui_rect_union(s_du_area, s_area) : s_area;
        ++s_du_count;
        s_du_ms = esp_timer_get_time() / 1000;
    } else s_du_count = 0;
#if defined(KIIKO_LOCAL_LATENCY) || defined(KIIKO_TURN_TIMING)
    ESP_LOGI(TAG, "present draw=%lld display=%lld join=%lld ms", (drawn - start) / 1000,
             (displayed - drawn) / 1000, (esp_timer_get_time() - displayed) / 1000);
#endif
#ifdef KIIKO_TURN_TIMING
    if (s_view == READING) tt_finish(tt_route, prep, drawn, displayed, tt_joined, tt_scans0, tt_frames0, tt_skipped0);
    else s_tt.active = false;
#endif
    guard_draw_result(ctx->hl, err);
#if KIIKO_BOARD_METALIO47
    reader_tps_prepare_end();
#endif
    if ((s_view==SHELF || s_view==MANAGE || s_view==BULK) && err==EPD_DRAW_SUCCESS) {
        if ((redraw==APP_REDRAW_PAGE || redraw==APP_REDRAW_FULL || shelf_page_turn) && shelf_cover_frame_ready()) s_cover_dirty_mask=0;
        else if (s_cover_batch_present_pending) s_cover_dirty_mask &= ~s_cover_present_mask;
    }
    s_cover_present_mask=0;
    if (err==EPD_DRAW_SUCCESS && reader_status_visible() &&
        (redraw==APP_REDRAW_PAGE || redraw==APP_REDRAW_FULL || s_reader_cleanup))
        s_reader_clock_minute=frame_minute;
    s_reader_text_frame = err == EPD_DRAW_SUCCESS && s_view == READING && s_text &&
        s_reader_panel == READER_PANEL_NONE && !s_toolbar && !s_clear_confirm && !s_search_preview &&
        reader_image_slots(s_page) == 0;
    s_reader_cleanup = false;
    s_reader_image_refresh_pending = false;
    reader_chapter_presented(err);
    if(err==EPD_DRAW_SUCCESS) {
        if (redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL || shelf_page_turn) {
            s_shelf_ring_presented = s_view == SHELF && s_shelf_ring_drawn;
            if (!s_shelf_ring_presented) s_shelf_ring_animated = false;
        }
        s_presented_view = (int)s_view;
        s_presented_category = s_view == SHELF && s_category_menu;
        s_presented_sort = s_view == SHELF && s_sort_menu;
        if (s_view == READING) {
            s_presented_panel = s_reader_panel;
#if KIIKO_BOARD_METALIO47
            s_presented_rc_tab = (int)s_rc_tab;
#endif
            s_presented_reader_layout = book_layout_generation();
            s_presented_overlay_top = s_reader_overlay_top;
            s_presented_fullscreen = s_reader_fullscreen;
            s_presented_clear = s_clear_confirm;
            s_presented_search_preview = s_search_preview;
        }
        if (reader_entry) {
            s_turns = 0;
            app_home_note_book_opened(s_path, s_file_size, (uint8_t)percent(s_page));
        }
    }
    if (err == EPD_DRAW_SUCCESS) {
        if (separate_metadata) (void)present_reader_metadata(ctx);
        else if (redraw == APP_REDRAW_PAGE || redraw == APP_REDRAW_FULL || reader_entry)
            s_reader_footer_pending = false;
    }
    s_water_turn_pending = false;
    s_shelf_feedback_pending = false;
    s_cover_batch_present_pending = false;
    s_reader_turn_pending = false;
    s_mode = MODE_GL16;
    return true;
}
#if defined(__XTENSA__) && defined(__GNUC__)
#pragma GCC pop_options
#endif
static app_redraw_t paint_reading(app_ctx_t* ctx, enum EpdDrawMode mode) {
    s_water_turn_pending = false;
    s_reader_turn_pending = false;
#if KIIKO_BOARD_METALIO47
    // Overlap TPS65185's 50 ms WAKEUP settle with paint_reading + diff while keeping rails off immediately after scan.
    if (!s_reader_tps_prepared) s_reader_tps_prepared = display_page_prepare_begin();
#endif
    int64_t started = esp_timer_get_time();
    const char *bg_path = app_settings_book_background_path();
    s_reader_turn_background_ready = bg_path[0]
        ? (ui_reader_background_matches_loaded(bg_path) || reader_background_prepare_safe(bg_path))
        : (ui_reader_background_release(), false);
    prepare_inline_image();
    s_reader_image_refresh_pending = !app_settings_reader_hide_images() &&
        reader_image_slots(s_page) > 0 && s_page_images;
#ifdef KIIKO_TURN_TIMING
    const int64_t tt_prepared = esp_timer_get_time();
#endif
    lock_draw();
#ifdef KIIKO_TURN_TIMING
    const bool tt_ready = s_next_fb && s_next_page == (int)s_page && s_next_generation == book_layout_generation();
    int tt_hit = 0;
#endif
    const int page = (int)s_page;
    const uint32_t generation = book_layout_generation();
    const bool keep_page = !s_toolbar && !s_clear_confirm && !s_zoom_active &&
        reader_image_slots(s_page) == 0 && reader_keep_buffers();
    bool cached;
    if (keep_page) {
        // 正文层来源依次为：已保留的当前页或刚离开的页、预绘好的下一页、现画进空闲缓冲。
        // 原当前页随后成为“刚离开的页”，三块缓冲只换指针。
        // Body source, in order: a kept current or just-left page, the prefetched next page, or a fresh
        // draw into the spare buffer. The old current page then becomes the page just left; only pointers rotate.
        if (!reader_keep_holds(&s_keep_cur, page)) {
            const reader_keep_t left = s_keep_cur;
            if (reader_keep_holds(&s_keep_prev, page)) {
                s_keep_cur = s_keep_prev;
#ifdef KIIKO_TURN_TIMING
                tt_hit = 3;
#endif
            } else if ((s_next_page == page && s_next_generation == generation) || reader_prefetch_resume(s_page)) {
                s_keep_cur = (reader_keep_t){s_next_fb, page, generation};
                s_next_fb = s_keep_prev.fb;
                reset_prefetch();
#ifdef KIIKO_TURN_TIMING
                tt_hit = tt_ready ? 1 : 2;
#endif
            } else {
                uint8_t *body = s_keep_prev.fb;
                ui_text_set_system_scale(false);
                memset(body, 0xff, fb_bytes());
                book_layout_draw_page(body, s_page, body_rect(), s_px);
                s_keep_cur = (reader_keep_t){body, page, generation};
            }
            s_keep_prev = left;
        }
#ifdef KIIKO_TURN_TIMING
        else tt_hit = 3;
#endif
        const bool skip_doc_bg = s_reader_turn_background_ready &&
            !(s_page == 0 && s_chapter_heading_title[0] && (s_chapter_lead_height || s_chapter_lead_width));
        const int bg_min_y = reader_immersive() ? 0 : UI_PICO_READER_STATUS_BOTTOM;
        const bool bg_fused = skip_doc_bg &&
            ui_reader_background_copy_blend_fit(ctx->fb, s_keep_cur.fb, fb_bytes(),
                reader_background_fit_top(app_settings_book_background_status_mode()), bg_min_y);
        if (!bg_fused) memcpy(ctx->fb, s_keep_cur.fb, fb_bytes());
        draw_reader_outer_ex(ctx->fb, s_page, bg_fused);
        cached = true;
    } else {
        // 插图页等不保留正文层，但刚离开的文字页仍留作上一页。
        // Image pages and the like keep no body layer, while the text page just left stays as the previous page.
        if (s_keep_cur.fb && s_keep_cur.page != page) {
            const reader_keep_t left = s_keep_cur;
            s_keep_cur = (reader_keep_t){s_keep_prev.fb, -1, 0};
            s_keep_prev = left;
        }
        cached = !s_toolbar && !s_clear_confirm && !s_zoom_active && s_next_fb &&
                 ((s_next_page == page && s_next_generation == generation) || reader_prefetch_resume(s_page));
        if (cached) {
            const bool skip_doc_bg = s_reader_turn_background_ready &&
                !(s_page == 0 && s_chapter_heading_title[0] && (s_chapter_lead_height || s_chapter_lead_width));
            const int bg_min_y = reader_immersive() ? 0 : UI_PICO_READER_STATUS_BOTTOM;
            const bool bg_fused = skip_doc_bg &&
                ui_reader_background_copy_blend_fit(ctx->fb, s_next_fb, fb_bytes(),
                    reader_background_fit_top(app_settings_book_background_status_mode()), bg_min_y);
            if (!bg_fused) memcpy(ctx->fb, s_next_fb, fb_bytes());
            draw_reader_outer_ex(ctx->fb, s_page, bg_fused);
        }
        else draw_reader(ctx->fb, s_page);
#ifdef KIIKO_TURN_TIMING
        tt_hit = cached ? (tt_ready ? 1 : 2) : 0;
#endif
    }
    // 下一页可能预渲染于数分钟前，复制后以当前时间重绘状态栏。
    // A prefetched page can be minutes old; replace its status with the current time.
    if (cached && reader_status_visible()) reader_status_paint(ctx->fb);
    unlock_draw();
#ifdef KIIKO_TURN_TIMING
    if (s_tt.active) {
        s_tt.hit = tt_hit;
        s_tt.prep += tt_prepared - started;
        s_tt.draw += esp_timer_get_time() - tt_prepared;
    }
#endif
    ESP_LOGI(TAG, "paint cached=%d ms=%lld", cached, (esp_timer_get_time() - started) / 1000);
    s_area = reader_area();
    s_reader_footer_pending = false; // 正文成功后提交当前页脚。/ Submit the current footer after a successful body scan.
    s_mode = mode;
    return APP_REDRAW_AREA;
}

/* ---- 文件与进度 / Files and progress ---- */
typedef struct {
    size_t chapter;
    char** images;
    size_t count;
    const html_note_t* notes;
    size_t note_count;
} reader_dims_ctx_t;
static reader_dims_ctx_t s_reader_dims_ctx;

// 排版只探测尺寸；SVG或较晚JPEG帧头由书源保留完整读取回退。
// Probe dimensions for layout; the source retains full extraction for SVG wrappers and late JPEG headers.
static bool reader_image_dims(void* ctx, int image, int* width, int* height) {
    const reader_dims_ctx_t* c = (const reader_dims_ctx_t*)ctx;
    if (!c || image < 0 || (size_t)image >= c->count) return false;
    unsigned w = 0, h = 0;
    if (book_chapter_image_dimensions(c->chapter, c->images[image], &w, &h) != ESP_OK ||
        !w || !h || w > INT_MAX || h > INT_MAX) return false;
    // 书内 CSS 把注号图标限制为 1em 宽；按正文字号缩到一行高，不再用原图 150x220。
    // The book CSS limits the note icon to 1em wide; scale to the body font size instead of 150x220.
    for (size_t i = 0; i < c->note_count; ++i) {
        if (c->notes[i].image != image) continue;
        unsigned box = s_px > 0 ? (unsigned)s_px : 20u;
        unsigned nh = (unsigned)((uint64_t)h * box / w);
        if (nh < 1) nh = 1;
        if (width) *width = (int)box;
        if (height) *height = (int)nh;
        return true;
    }
    if (width) *width = (int)w;
    if (height) *height = (int)h;
    return true;
}
#include "book_ticket_reader.inc"

/* ---- 章末预排下一章首页 / Cross-chapter next-page pre-layout ---- */
#define BOOK_NEXT_CH_RESERVE (1536u * 1024u)
#define BOOK_NEXT_CH_IDLE_US 12000

typedef enum {
    NEXT_CH_IDLE = 0,
    NEXT_CH_PARSED,
    NEXT_CH_LAYOUT,
    NEXT_CH_DRAWING,
    NEXT_CH_READY,
    NEXT_CH_FAILED,
} reader_next_ch_state_t;

typedef struct {
    reader_next_ch_state_t state;
    size_t chapter;
    uint32_t source_generation;
    char path[BOOK_STORE_PATH_MAX];
    html_text_t text;
    book_chapter_map_t txt_map;
    reader_dims_ctx_t dims_ctx;
    char title[128], heading_title[128], heading_label[32];
    size_t lead_skip;
    unsigned lead_row_height, lead_height, lead_width;
    book_layout_stage_t *layout;
    book_layout_draw_cursor_t draw_cursor;
    bool page0_drawn, page0_has_images, uses_next_fb;
#ifdef KIIKO_TURN_TIMING
    int64_t parse_us, layout_us, draw_us;
    bool timing_logged;
#endif
} reader_next_chapter_t;

static S31_BOOK_EXT_BSS reader_next_chapter_t s_next_ch;

static void next_chapter_free_resources(void) {
    book_layout_stage_free(s_next_ch.layout);
    s_next_ch.layout = NULL;
    html_text_free(&s_next_ch.text);
    s_next_ch.txt_map = (book_chapter_map_t){0};
    s_next_ch.dims_ctx = (reader_dims_ctx_t){0};
    s_next_ch.title[0] = s_next_ch.heading_title[0] = s_next_ch.heading_label[0] = 0;
    s_next_ch.path[0] = 0;
    s_next_ch.lead_skip = 0;
    s_next_ch.lead_row_height = s_next_ch.lead_height = s_next_ch.lead_width = 0;
    memset(&s_next_ch.draw_cursor, 0, sizeof(s_next_ch.draw_cursor));
    s_next_ch.page0_drawn = s_next_ch.page0_has_images = s_next_ch.uses_next_fb = false;
#ifdef KIIKO_TURN_TIMING
    s_next_ch.parse_us = s_next_ch.layout_us = s_next_ch.draw_us = 0;
    s_next_ch.timing_logged = false;
#endif
}

static void next_chapter_clear(void) {
    next_chapter_free_resources();
    s_next_ch.state = NEXT_CH_IDLE;
    s_next_ch.chapter = 0;
    s_next_ch.source_generation = 0;
}

static void next_chapter_mark_failed(size_t target, uint32_t generation) {
    next_chapter_free_resources();
    s_next_ch.state = NEXT_CH_FAILED;
    s_next_ch.chapter = target;
    s_next_ch.source_generation = generation;
}

static bool next_chapter_has_headroom(void) {
    return heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) >= BOOK_NEXT_CH_RESERVE;
}

// 仅在章末最后一页且无未完成工具栏、分段流或回翻趋势时预排下一章。
// Pre-layout the next chapter only on the chapter's last page without modals, windows or backward turns.
static int reader_next_chapter_target(void) {
    if (s_view != READING || !s_text || !s_path[0] ||
        s_toolbar || s_clear_confirm || s_reader_panel != READER_PANEL_NONE || reader_image_zoomed() ||
        s_fonts_reload_pending || s_reader_rule_pending ||
        s_part_more || s_back_turns || reader_prefetch_target() >= 0) {
        return -1;
    }
    size_t pages = book_layout_page_count();
    if (!pages || s_page + 1 != pages) return -1;
    if (s_chapter + 1 >= book_chapter_count()) return -1;
    return (int)(s_chapter + 1);
}

static bool next_chapter_begin_layout_locked(void) {
    if (!next_chapter_has_headroom()) return false;
    s_next_ch.lead_skip = 0;
    s_next_ch.lead_row_height = 0;
    s_next_ch.heading_title[0] = s_next_ch.heading_label[0] = 0;
    if (book_kind() == BOOK_KIND_EPUB && !s_next_ch.text.source_begin &&
        s_next_ch.text.len && body_rect().height > 214) {
        s_next_ch.lead_skip = epub_chapter_lead(&s_next_ch.text, s_next_ch.title,
            s_next_ch.heading_title, sizeof(s_next_ch.heading_title),
            s_next_ch.heading_label, sizeof(s_next_ch.heading_label));
        if (s_next_ch.heading_title[0]) s_next_ch.lead_row_height = 214;
    }
    ui_text_set_system_scale(false);
    compute_chapter_lead_metrics(s_next_ch.heading_title, s_next_ch.heading_label,
                                 s_next_ch.lead_row_height, app_settings_book_heading_size(),
                                 &s_next_ch.lead_height, &s_next_ch.lead_width);
    s_next_ch.dims_ctx = (reader_dims_ctx_t){
        s_next_ch.chapter, s_next_ch.text.images, s_next_ch.text.image_count,
        s_next_ch.text.notes, s_next_ch.text.note_count
    };
    const book_layout_stage_params_t params = {
        .utf8 = s_next_ch.text.utf8,
        .len = s_next_ch.text.len,
        .blocks = s_next_ch.text.blocks,
        .block_count = s_next_ch.text.count,
        .runs = s_next_ch.text.runs,
        .run_count = s_next_ch.text.run_count,
        .inline_notes = s_next_ch.text.notes,
        .inline_note_count = s_next_ch.text.note_count,
        .dims_fn = reader_image_dims,
        .dims_ctx = &s_next_ch.dims_ctx,
        .lead_skip = s_next_ch.lead_skip,
        .lead_height = s_next_ch.lead_height,
        .lead_width = s_next_ch.lead_width,
        .rect = body_rect(),
        .px = s_px,
    };
    s_next_ch.layout = book_layout_stage_begin(&params);
    if (!s_next_ch.layout) return false;
    s_next_ch.state = NEXT_CH_LAYOUT;
    return true;
}

static void reader_next_chapter_idle(app_ctx_t *ctx) {
    if (ctx->consumed || ctx->request_app || ctx->request_menu || ctx->request_return ||
        (ctx->touch && ctx->touch->touched) || app_touch_input_pending(ctx)) {
        return;
    }
    int target = reader_next_chapter_target();
    uint32_t gen = book_layout_generation();
    if (target < 0) {
        if (s_next_ch.state != NEXT_CH_IDLE) {
            lock_draw();
            next_chapter_clear();
            unlock_draw();
        }
        return;
    }
    if (s_next_ch.state != NEXT_CH_IDLE &&
        (s_next_ch.chapter != (size_t)target || s_next_ch.source_generation != gen ||
         strcmp(s_next_ch.path, s_path) != 0 || strcmp(s_font_path, ttf_font_path()) != 0 ||
         s_book_fonts_applied != app_settings_book_fonts())) {
        lock_draw();
        next_chapter_clear();
        unlock_draw();
    }
    if (s_next_ch.state == NEXT_CH_READY || s_next_ch.state == NEXT_CH_FAILED) return;

    lock_draw();
    if (s_next_ch.state == NEXT_CH_IDLE) {
        if (!next_chapter_has_headroom()) {
            next_chapter_mark_failed((size_t)target, gen);
            unlock_draw();
            return;
        }
#ifdef KIIKO_TURN_TIMING
        const int64_t t0 = esp_timer_get_time();
#endif
        esp_err_t err = book_chapter_preload((size_t)target, &s_next_ch.text, &s_next_ch.txt_map);
        if (err != ESP_OK) {
            next_chapter_mark_failed((size_t)target, gen);
            unlock_draw();
            return;
        }
        s_next_ch.chapter = (size_t)target;
        s_next_ch.source_generation = gen;
        copy_text(s_next_ch.path, sizeof(s_next_ch.path), s_path);
        if (book_chapter_title((size_t)target, s_next_ch.title, sizeof(s_next_ch.title)) != ESP_OK)
            s_next_ch.title[0] = 0;
        s_next_ch.state = NEXT_CH_PARSED;
#ifdef KIIKO_TURN_TIMING
        s_next_ch.parse_us += esp_timer_get_time() - t0;
#endif
        unlock_draw();
        return;
    }

    const int64_t deadline = esp_timer_get_time() + BOOK_NEXT_CH_IDLE_US;
    if (s_next_ch.state == NEXT_CH_PARSED) {
#ifdef KIIKO_TURN_TIMING
        const int64_t t0 = esp_timer_get_time();
#endif
        if (!next_chapter_begin_layout_locked()) {
            next_chapter_mark_failed((size_t)target, gen);
            unlock_draw();
            return;
        }
#ifdef KIIKO_TURN_TIMING
        s_next_ch.layout_us += esp_timer_get_time() - t0;
#endif
    }

    if (s_next_ch.state == NEXT_CH_LAYOUT) {
        if (!next_chapter_has_headroom()) {
            next_chapter_mark_failed((size_t)target, gen);
            unlock_draw();
            return;
        }
#ifdef KIIKO_TURN_TIMING
        const int64_t t0 = esp_timer_get_time();
#endif
        while (s_next_ch.state == NEXT_CH_LAYOUT &&
               esp_timer_get_time() < deadline && !app_touch_input_pending(ctx)) {
            int res = book_layout_stage_step(s_next_ch.layout, 4);
            if (res < 0) {
#ifdef KIIKO_TURN_TIMING
                s_next_ch.layout_us += esp_timer_get_time() - t0;
#endif
                next_chapter_mark_failed((size_t)target, gen);
                unlock_draw();
                return;
            }
            if (res > 0) {
                s_next_ch.page0_has_images =
                    book_layout_stage_page_image_count(s_next_ch.layout, 0) > 0 ||
                    book_layout_stage_page_image(s_next_ch.layout, 0) >= 0;
                if (!s_next_ch.page0_has_images && !app_settings_book_background_path()[0] &&
                    reader_prefetch_buffer()) {
                    reset_prefetch();
                    s_next_ch.uses_next_fb = true;
                    s_next_ch.page0_drawn = false;
                    memset(&s_next_ch.draw_cursor, 0, sizeof(s_next_ch.draw_cursor));
                    s_next_ch.state = NEXT_CH_DRAWING;
                } else {
                    s_next_ch.state = NEXT_CH_READY;
                }
                break;
            }
        }
#ifdef KIIKO_TURN_TIMING
        s_next_ch.layout_us += esp_timer_get_time() - t0;
#endif
    }

    if (s_next_ch.state == NEXT_CH_DRAWING) {
        if (!s_next_ch.uses_next_fb || !s_next_fb || app_settings_book_background_path()[0]) {
            s_next_ch.uses_next_fb = false;
            s_next_ch.page0_drawn = false;
            memset(&s_next_ch.draw_cursor, 0, sizeof(s_next_ch.draw_cursor));
            s_next_ch.state = NEXT_CH_READY;
        } else {
#ifdef KIIKO_TURN_TIMING
            const int64_t t0 = esp_timer_get_time();
#endif
            while (s_next_ch.state == NEXT_CH_DRAWING &&
                   esp_timer_get_time() < deadline && !app_touch_input_pending(ctx)) {
                if (!s_next_ch.draw_cursor.generation) memset(s_next_fb, 0xff, fb_bytes());
                ui_text_set_system_scale(false);
                int res = book_layout_stage_draw_slice(s_next_ch.layout, s_next_fb, 0,
                                                       body_rect(), s_px, &s_next_ch.draw_cursor);
                if (res < 0) {
                    s_next_ch.uses_next_fb = false;
                    s_next_ch.page0_drawn = false;
                    memset(&s_next_ch.draw_cursor, 0, sizeof(s_next_ch.draw_cursor));
                    s_next_ch.state = NEXT_CH_READY;
                    break;
                }
                if (res > 0) {
                    s_next_ch.page0_drawn = true;
                    s_next_ch.state = NEXT_CH_READY;
                    break;
                }
            }
#ifdef KIIKO_TURN_TIMING
            s_next_ch.draw_us += esp_timer_get_time() - t0;
#endif
        }
    }

#ifdef KIIKO_TURN_TIMING
    if (s_next_ch.state == NEXT_CH_READY && !s_next_ch.timing_logged) {
        s_next_ch.timing_logged = true;
        ESP_LOGI("turn", "PRELOAD ch=%u pages=%u img=%d drawn=%d parse=%lld.%lld layout=%lld.%lld draw=%lld.%lld",
                 (unsigned)s_next_ch.chapter,
                 (unsigned)book_layout_stage_page_count(s_next_ch.layout),
                 (int)s_next_ch.page0_has_images,
                 (int)s_next_ch.page0_drawn,
                 (long long)(s_next_ch.parse_us / 1000), (long long)((s_next_ch.parse_us % 1000) / 100),
                 (long long)(s_next_ch.layout_us / 1000), (long long)((s_next_ch.layout_us % 1000) / 100),
                 (long long)(s_next_ch.draw_us / 1000), (long long)((s_next_ch.draw_us % 1000) / 100));
    }
#endif
    unlock_draw();
}

static bool next_chapter_can_adopt(size_t chapter) {
    return s_next_ch.state != NEXT_CH_IDLE && s_next_ch.state != NEXT_CH_FAILED &&
           s_next_ch.chapter == chapter &&
           s_next_ch.source_generation == book_layout_generation() &&
           strcmp(s_next_ch.path, s_path) == 0 &&
           strcmp(s_font_path, ttf_font_path()) == 0 &&
           s_book_fonts_applied == app_settings_book_fonts();
}

static bool commit_next_chapter(app_ctx_t *ctx, size_t chapter) {
    (void)ctx;
    lock_draw();
    if (!next_chapter_can_adopt(chapter)) {
        next_chapter_clear();
        unlock_draw();
        return false;
    }
    if (s_next_ch.state == NEXT_CH_PARSED) {
        if (!next_chapter_begin_layout_locked()) {
            next_chapter_clear();
            unlock_draw();
            return false;
        }
    }
    while (s_next_ch.state == NEXT_CH_LAYOUT) {
        int res = book_layout_stage_step(s_next_ch.layout, 64);
        if (res < 0) {
            next_chapter_clear();
            unlock_draw();
            return false;
        }
        if (res > 0) {
            s_next_ch.page0_has_images =
                book_layout_stage_page_image_count(s_next_ch.layout, 0) > 0 ||
                book_layout_stage_page_image(s_next_ch.layout, 0) >= 0;
            s_next_ch.state = NEXT_CH_READY;
        }
    }
    const bool adopt_fb = s_next_ch.uses_next_fb && s_next_fb &&
                          !s_next_ch.page0_has_images && !app_settings_book_background_path()[0];
    const bool page0_done = adopt_fb && s_next_ch.page0_drawn;
    const book_layout_draw_cursor_t saved_cursor = s_next_ch.draw_cursor;
    if (!book_layout_stage_commit(s_next_ch.layout, &s_reader_dims_ctx)) {
        next_chapter_clear();
        unlock_draw();
        return false;
    }
    s_next_ch.layout = NULL;
    book_chapter_commit_map(&s_next_ch.txt_map);
    if (!s_next_ch.text.source_begin) book_excerpt_offer(s_path, chapter, &s_next_ch.text);
    free(s_text);
    free(s_blocks);
    free(s_runs);
    html_notes_free(s_notes, s_note_count);
    for (size_t i = 0; i < s_image_count; ++i) free(s_images[i]);
    free(s_images);

    s_notes = s_next_ch.text.notes;
    s_note_count = s_next_ch.text.note_count;
    footnote_reset();
    s_text = s_next_ch.text.utf8;
    s_text_len = s_next_ch.text.len;
    s_part_base = s_next_ch.text.part_base;
    s_part_begin = s_next_ch.text.source_begin;
    s_part_end = s_next_ch.text.source_end;
    s_part_more = s_next_ch.text.part_more;
    s_blocks = s_next_ch.text.blocks;
    s_block_count = s_next_ch.text.count;
    s_runs = s_next_ch.text.runs;
    s_run_count = s_next_ch.text.run_count;
    s_images = s_next_ch.text.images;
    s_image_count = s_next_ch.text.image_count;
    s_reader_dims_ctx = (reader_dims_ctx_t){chapter, s_images, s_image_count, s_notes, s_note_count};
    book_layout_set_image_dims(reader_image_dims, &s_reader_dims_ctx);
    book_layout_set_heading_draw(draw_reader_flow_heading);

    s_chapter = chapter;
    s_page = 0;
    s_chapter_jump_undo.valid = false;
    s_selected_toc = SIZE_MAX;
    s_jump_offset = SIZE_MAX;
    s_jump_page = 0;
    s_chapter_lead_skip = s_next_ch.lead_skip;
    s_chapter_lead_row_height = s_next_ch.lead_row_height;
    s_chapter_lead_height = s_next_ch.lead_height;
    s_chapter_lead_width = s_next_ch.lead_width;
    copy_text(s_chapter_heading_title, sizeof(s_chapter_heading_title), s_next_ch.heading_title);
    copy_text(s_chapter_heading_label, sizeof(s_chapter_heading_label), s_next_ch.heading_label);
    copy_text(s_title, sizeof(s_title), s_next_ch.title);
    copy_text(s_font_path, sizeof(s_font_path), ttf_font_path());
    s_message[0] = 0;

    reset_prefetch();
    s_keep_cur.page = s_keep_prev.page = -1;
    const uint32_t new_gen = book_layout_generation();
    if (page0_done) {
        s_next_page = 0;
        s_prep_page = 0;
        s_next_generation = new_gen;
    } else if (adopt_fb && saved_cursor.started && !saved_cursor.failed) {
        s_prep_page = 0;
        s_prep_cursor = saved_cursor;
        s_prep_cursor.generation = new_gen;
    }
    memset(&s_next_ch, 0, sizeof(s_next_ch));
    s_next_ch.state = NEXT_CH_IDLE;
    // 等目标页真实推屏成功再确认新章阅读位置。
    // Confirm the adopted chapter's saved position only after presentation succeeds.
    s_chapter_display_pending = true;

    release_page_images();
    if (reader_image_slots(0) == 0) {
        s_page_images_for = 0;
        s_page_images_generation = new_gen;
        unlock_draw();
    } else {
        unlock_draw();
        prepare_inline_image();
    }
    ESP_LOGI(TAG, "chapter %u adopted stack free %u psram free %u largest %u", (unsigned)chapter,
             (unsigned)uxTaskGetStackHighWaterMark(NULL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    return true;
}

static void free_book(void) {
    book_search_clear_state();
    reader_image_prefetch_clear();
    s_size_save_after_ms = s_size_present_start_us = 0;
    s_chapter_display_pending = false;
    s_reader_return_after_present = false;
    s_reader_rule_pending = false;
    s_background_apply_pending = false;
    reader_margin_preview_release();
    s_margin_drag.for_background = false;
    s_margin_du_visible = false;
    reader_background_geometry(false);
    ui_reader_background_release();
    if (s_txt_opening) {
        s_txt_opening = false;
        pico_boot_book_end(false);
    }
    reader_font_recovery_reset();
    s_chapter_jump_undo.valid = false;
    s_chapter_jump_digits[0] = 0;
    flush_ticket_stats();
    e0470_page_turn_release();
    s_water_turn_pending = false;
    s_reader_turn_pending = s_reader_text_frame = false;
    pending_progress_t* pending = pending_find(s_path);
    if (pending && !pending->dirty) pending_discard(s_path);
    invalidate_prep();
    book_layout_set_image_dims(NULL, NULL);
    s_reader_dims_ctx = (reader_dims_ctx_t){0};
    book_layout_free();
    book_layout_set_chapter_lead(0, 0);
    book_layout_set_chapter_lead_width(0);
    s_chapter_lead_skip = s_chapter_lead_height = 0;
    s_chapter_lead_width = 0;
    s_chapter_heading_title[0] = s_chapter_heading_label[0] = 0;
    free(s_text);
    free(s_blocks);
    free(s_runs);
    book_layout_set_inline_images(NULL, 0);
    html_notes_free(s_notes, s_note_count); s_notes = NULL; s_note_count = 0; footnote_reset();
    for (size_t i = 0; i < s_image_count; ++i) free(s_images[i]);
    free(s_images);
    s_images = NULL; s_image_count = 0;
    release_page_images();
    s_reader_image_refresh_pending = false;
    s_blocks = NULL;
    s_block_count = 0;
    s_runs = NULL;
    s_run_count = 0;
    book_layout_set_runs(NULL, 0);
    s_text = NULL;
    s_text_len = 0;
    s_part_base = s_part_begin = s_part_end = 0;
    s_part_more = false;
    s_selected_toc = SIZE_MAX;
    s_jump_offset = SIZE_MAX;
    book_close();
    s_path[0] = 0;
    s_book_title[0] = 0;
    app_font_activate_system();
}
// 通栏之后一页位图更大：装不下就按最大空闲块等比缩一档——图小一圈也胜过整页消失。
// A full-bleed page bitmap is larger: when it does not fit, step the aspect-preserving size down
// into the largest free block. A slightly smaller illustration still beats a missing one.
static uint8_t *alloc_page_bitmap(int *width, int *height, size_t *pixels) {
    uint8_t *gray = heap_caps_malloc(*pixels, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (gray) return gray;
    size_t room = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (room == 0) return NULL;
    for (int guard = 0; guard < 24 && *pixels > room; ++guard) {
        *width = *width > 1 ? *width * 7 / 8 : 1;
        *height = *height > 1 ? *height * 7 / 8 : 1;
        *pixels = (size_t)*width * (size_t)*height;
    }
    if (*pixels > room) return NULL;
    gray = heap_caps_malloc(*pixels, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (gray)
        ESP_LOGW(TAG, "inline illustration shrunk to %dx%d, free block %u KB",
                 *width, *height, (unsigned)(room / 1024));
    return gray;
}
static void release_page_images(void) {
    pico_reader_image_save_cancel();
    reader_zoom_reset();
    for (int i = 0; i < s_page_image_count; ++i) free(s_page_images[i].gray);
    free(s_page_images); s_page_images = NULL; s_page_image_count = 0;
    s_page_images_for = SIZE_MAX;
    s_page_image_retry_at = 0;
    s_page_images_ready = 0;
}
// 渐进式插图要 1-3 MB 系数缓冲：解码前把本页用不到的整页预取、书架封面和字形缓存还回去，
// 解完再让各自的按需路径重建。只在 PSRAM 紧张时动手，纯文字页不受影响。
// Progressive illustrations need 1-3 MB of coefficient buffers: before decoding, give back the
// whole-page prefetch, shelf covers and glyph cache that this page does not need; each rebuilds on
// demand afterwards. Only when PSRAM is tight, so plain text pages keep their caches.
static void release_image_headroom(void) {
    if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) >= 3u * 1024u * 1024u) return;
    lock_draw();
    // 候选章最先让出；腾够了就不动保留页、预绘缓冲和字形缓存。
    // Staged next-chapter buffers give way first; if that suffices, keep retained pages and caches.
    next_chapter_clear();
    if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) >= 3u * 1024u * 1024u) { unlock_draw(); return; }
    // 保留页接着让出；腾够了就不动预绘缓冲和字形缓存。
    // Kept pages give way next; if that suffices, keep the prefetch buffer and glyph cache.
    reader_keep_free();
    if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) >= 3u * 1024u * 1024u) { unlock_draw(); return; }
    invalidate_prep();
    free(s_next_fb);
    s_next_fb = NULL;
    unlock_draw();
    invalidate_covers();
    (void)ttf_font_cache_clear_all();
}
static void reader_image_prefetch_clear(void) {
    for (int i = 0; i < READER_IMAGE_PREFETCH_COUNT; ++i) free(s_image_prefetch.slots[i].gray);
    memset(&s_image_prefetch, 0, sizeof(s_image_prefetch));
    s_image_prefetch.page = SIZE_MAX;
}

static uint64_t reader_slot_cache_key(int index, int width, int height) {
    return pico_reader_image_key(s_path, s_file_size, s_image_source_modified, s_chapter,
                                 s_images[index], width, height);
}

static bool reader_src_might_be_png(const char *src) {
    if (!src) return false;
    const char *end = src + strlen(src);
    for (const char *p = src; p < end; ++p) {
        if (*p == '?' || *p == '#') { end = p; break; }
    }
    return (size_t)(end - src) >= 4 && strncasecmp(end - 4, ".png", 4) == 0;
}

static bool reader_decode_image_slot(int index, int slot_w, int slot_h, size_t max_bytes,
                                     bool allow_shrink, bool log_errors, uint64_t cache_key,
                                     reader_image_t *out) {
    uint8_t *encoded = NULL;
    size_t size = 0;
    bool png = false;
    unsigned source_w = 0, source_h = 0;
    const char *src = s_images[index];
    // 仅对 .png 先探流式信息，跳过 JPEG/WebP/GIF 每张图一次无效 ZIP 查找。
    esp_err_t err = reader_src_might_be_png(src)
        ? book_chapter_png_info(s_chapter, src, &size, &source_w, &source_h)
        : ESP_ERR_NOT_SUPPORTED;
    const bool png_stream = err == ESP_OK;
    if (err == ESP_ERR_NOT_SUPPORTED)
        err = book_chapter_image(s_chapter, src, &encoded, &size, &png);
    if (err != ESP_OK) {
        if (log_errors) ESP_LOGW(TAG, "inline %s: read %s", src, esp_err_to_name(err));
        free(encoded);
        return false;
    }
    bool ok = false;
    if ((png_stream || book_image_dimensions(encoded, size, png, &source_w, &source_h)) && source_w && source_h) {
        uint64_t w = source_w, h = source_h;
        if (w > (unsigned)slot_w) { h = h * slot_w / w; w = slot_w; }
        if (h > (unsigned)slot_h) { w = w * slot_h / h; h = slot_h; }
        int width = w ? (int)w : 1, height = h ? (int)h : 1;
        size_t pixels = (size_t)width * height;
        if (pixels <= max_bytes) {
            uint8_t *gray = allow_shrink
                ? alloc_page_bitmap(&width, &height, &pixels)
                : heap_caps_malloc(pixels, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (gray) {
                const bool success = png_stream
                    ? book_chapter_png_grayscale(s_chapter, src, width, height, gray) == ESP_OK
                    : book_image_grayscale(encoded, size, png, width, height, gray);
                if (success) {
                    *out = (reader_image_t){
                        .gray = gray, .width = width, .height = height,
                        .pending_cache_key = (uint64_t)width == w && (uint64_t)height == h ? cache_key : 0,
                    };
                    ok = true;
                } else {
                    if (log_errors) ESP_LOGW(TAG, "inline %s: grayscale decode failed", src);
                    free(gray);
                }
            } else if (log_errors) {
                ESP_LOGW(TAG, "inline %s: no PSRAM for %u px (free %u)", src, (unsigned)pixels,
                         (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            }
        } else if (log_errors) {
            ESP_LOGW(TAG, "inline %s: %ux%u over %u px budget", src,
                     (unsigned)width, (unsigned)height, (unsigned)max_bytes);
        }
    } else if (log_errors) {
        ESP_LOGW(TAG, "inline %s: unknown dimensions (%u bytes, png=%d)", src, (unsigned)size, (int)png);
    }
    free(encoded);
    return ok;
}

static void reader_image_cache_idle(app_ctx_t *ctx) {
    if (s_view != READING || !s_text || s_toolbar || s_clear_confirm || reader_image_zoomed() ||
        s_reader_panel != READER_PANEL_NONE || ctx->consumed || ctx->request_app ||
        ctx->request_menu || ctx->request_return || app_settings_reader_hide_images() ||
        (ctx->touch && ctx->touch->touched)) return;
    const int target = reader_prefetch_target();
    const int slots = target >= 0 ? reader_image_slots((size_t)target) : 0;
    const size_t prefetch_page = slots ? (size_t)target : SIZE_MAX;
    if (!slots && !s_page_image_count && s_image_prefetch.page == SIZE_MAX) return;

    uint32_t media, mount;
    if (!read_pico_sd_cover_identity(&media, &mount)) {
        pico_reader_image_save_cancel();
        reader_image_prefetch_clear();
        return;
    }
    const uint32_t generation = book_layout_generation();
    if (s_image_prefetch.page != prefetch_page || s_image_prefetch.generation != generation ||
        s_image_prefetch.mount != mount) {
        reader_image_prefetch_clear();
        s_image_prefetch.page = prefetch_page;
        s_image_prefetch.generation = generation;
        s_image_prefetch.mount = mount;
    }
    // 先把当前页已完成解码的图分块落盘，再做下一页预取/冷预解，避免抢占 TF 写入。
    for (int i = 0; i < s_page_image_count; ++i) {
        reader_image_t *image = &s_page_images[i];
        if (!image->pending_cache_key) continue;
        if (app_touch_input_pending(ctx)) return;
        if (!pico_reader_image_save_step(image->pending_cache_key, image->gray, image->width, image->height))
            image->pending_cache_key = 0;
        return;
    }
    if (target >= 0 && s_image_prefetch.tried < READER_IMAGE_PREFETCH_COUNT &&
        s_image_prefetch.tried < slots &&
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) >= 2u * 1024u * 1024u) {
        if (app_touch_input_pending(ctx)) return;
        const int slot = s_image_prefetch.tried++;
        int index, width, height;
        if (reader_image_slot((size_t)target, slot, &index, NULL, &width, &height) &&
            index >= 0 && (size_t)index < s_image_count) {
            size_t limit = READER_IMAGE_PREFETCH_BYTES - s_image_prefetch.bytes;
            if (limit > READER_IMAGE_PREFETCH_ITEM) limit = READER_IMAGE_PREFETCH_ITEM;
            const uint64_t key = reader_slot_cache_key(index, width, height);
            int rw = width, rh = height;
            uint8_t *pixels = pico_reader_image_read(key, width, height, limit, &rw, &rh);
            if (pixels) {
                s_image_prefetch.slots[slot] = (reader_image_t){.gray = pixels, .width = rw, .height = rh};
                s_image_prefetch.bytes += (size_t)rw * rh;
            }
#if KIIKO_S31_SINGLE_READER
            else if (s_page_images_ready == s_page_image_count && !app_touch_input_pending(ctx) &&
                     heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) >= 3u * 1024u * 1024u) {
                reader_image_t decoded = {0};
                if (reader_decode_image_slot(index, width, height, limit, false, false, key, &decoded)) {
                    s_image_prefetch.slots[slot] = decoded;
                    s_image_prefetch.bytes += (size_t)decoded.width * decoded.height;
                }
            }
#endif
        }
        return;
    }
}

static void prepare_inline_image(void) {
    if (app_settings_reader_hide_images()) {
        release_page_images();
        reader_image_prefetch_clear();
        return;
    }
    uint32_t generation = book_layout_generation();
    uint32_t media, mount;
    const bool warmed = s_image_prefetch.page == s_page && s_image_prefetch.generation == generation &&
        read_pico_sd_cover_identity(&media, &mount) && s_image_prefetch.mount == mount;
    if (!warmed && s_image_prefetch.page != SIZE_MAX && s_page_images_for != s_page)
        reader_image_prefetch_clear();
    const bool same_page = s_page_images_for == s_page && s_page_images_generation == generation;
    if (same_page && (!s_page_image_retry_at || esp_timer_get_time() / 1000 < s_page_image_retry_at ||
        s_zoom_active || s_image_pan_active || s_image_zoom > READER_IMAGE_ZOOM_MIN)) return;
    s_page_image_retry_at = 0;
    // 预绘只含文字层，独立于插图。布局代次改变时才作废。
    // The prepaint contains only the text layer and is independent of images. Invalidate it across layout generations.
    const bool changed_layout = s_page_images_generation != generation;
    if (!same_page) release_page_images();
    s_page_images_for = s_page; s_page_images_generation = generation;
    // 插图不显示没有别的症状，每条失败路径以前都是静默 continue；这里把结局记下来，
    // 免得继续靠猜。
    // A missing illustration has no other symptom and every failure path used to be a silent
    // continue; record the outcome instead of guessing.
    int count = reader_image_slots(s_page);
    if (changed_layout) reset_prefetch();
    if (!count || count > (int)HTML_TEXT_MAX_BLOCKS) {
        ESP_LOGI(TAG, "inline page %u: %d image slots", (unsigned)s_page, count);
        return;
    }
    if (!s_page_images) s_page_images = heap_caps_calloc((size_t)count, sizeof(*s_page_images), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_page_images) {
        // 分配失败时计数必须跟着归零：release_page_images 会按计数遍历这张表。
        // The count has to follow the table to zero: release_page_images walks it by count.
        s_page_image_count = 0;
        if (!same_page) s_page_image_retry_at = esp_timer_get_time() / 1000 + 500;
        ESP_LOGW(TAG, "inline page %u: no PSRAM for %d slots", (unsigned)s_page, count);
        return;
    }
    s_page_image_count = count;
    size_t psram_before = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    // 逐张解码并立即释放压缩数据；全页灰阶位图的总面积不超过插图区域。
    // Decode serially and release each encoded buffer; the page's bitmap area stays within its
    // illustration region.
    EpdRect band = book_layout_image_rect();
    size_t pixels_left = (size_t)band.width * band.height;
    int decoded = s_page_images_ready;
    unsigned hits = 0, warm_hits = 0;
    bool cold_decode = false;
    const int64_t load_started = esp_timer_get_time();
    for (int i = 0; i < count; ++i)
        if (s_page_images[i].gray) pixels_left -= (size_t)s_page_images[i].width * s_page_images[i].height;
    for (int i = 0; i < count; ++i) {
        if (s_page_images[i].gray) continue;
        int index = -1, width = 0, height = 0;
        if (!reader_image_slot(s_page, i, &index, NULL, &width, &height) ||
            index < 0 || (size_t)index >= s_image_count || width <= 0 || height <= 0) {
            ESP_LOGW(TAG, "inline %d: slot i=%d width=%d height=%d", i, index, width, height);
            continue;
        }
        const uint64_t cache_key = reader_slot_cache_key(index, width, height);
        if (warmed && i < READER_IMAGE_PREFETCH_COUNT && s_image_prefetch.slots[i].gray) {
            reader_image_t *prefetched = &s_image_prefetch.slots[i];
            const size_t bytes = (size_t)prefetched->width * prefetched->height;
            if (bytes <= pixels_left) {
                s_page_images[i] = *prefetched;
                memset(prefetched, 0, sizeof(*prefetched));
                pixels_left -= bytes;
                ++decoded;
                ++warm_hits;
                continue;
            }
        }
        int cached_width, cached_height;
        uint8_t *cached = pico_reader_image_read(cache_key, width, height, pixels_left,
                                                  &cached_width, &cached_height);
        if (cached) {
            s_page_images[i] = (reader_image_t){.gray = cached, .width = cached_width, .height = cached_height};
            pixels_left -= (size_t)cached_width * cached_height;
            ++decoded;
            ++hits;
            continue;
        }
        if (!cold_decode) {
            release_image_headroom();
            cold_decode = true;
        }
        reader_image_t image = {0};
        if (reader_decode_image_slot(index, width, height, pixels_left, true, true, cache_key, &image)) {
            s_page_images[i] = image;
            pixels_left -= (size_t)image.width * image.height;
            ++decoded;
        }
        vTaskDelay(1);
    }
    s_page_images_ready = decoded;
    if (warmed) reader_image_prefetch_clear();
    ESP_LOGI(TAG, "reader image prep: ready=%d/%d ram=%u tf=%u wall=%lld ms",
             decoded, count, warm_hits, hits, (long long)((esp_timer_get_time() - load_started) / 1000));
    if (decoded < count) {
        if (!same_page) s_page_image_retry_at = esp_timer_get_time() / 1000 + 500;
        ESP_LOGW(TAG, "inline page %u: %d/%d decoded, psram %u->%u KB", (unsigned)s_page, decoded, count,
                 (unsigned)(psram_before / 1024),
                 (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) / 1024));
    }
}
static bool load_chapter_at(app_ctx_t* ctx, size_t chapter, size_t offset,
                            bool last_page, const char *anchor, size_t source_offset) {
    bool clear_toc = chapter != s_chapter || (!anchor && source_offset == SIZE_MAX && !s_part_more && !s_part_base);
    html_text_t loaded = {0};
    size_t anchor_offset = 0;
    esp_err_t err = book_chapter_load_part(chapter, offset, last_page, anchor, source_offset,
                                         &anchor_offset, &loaded);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "chapter load failed: %s", esp_err_to_name(err));
        copy_text(s_message, sizeof(s_message), "加载失败，请检查存储卡后重试");
        return false;
    }
    char heading[128] = {0}, label[32] = {0}, toc_title[128] = {0};
    size_t lead_skip = 0;
    unsigned lead_height = 0;
    if (book_kind() == BOOK_KIND_EPUB && !loaded.source_begin && loaded.len && body_rect().height > 214) {
        if (book_chapter_title(chapter, toc_title, sizeof(toc_title)) != ESP_OK) toc_title[0] = 0;
        lead_skip = epub_chapter_lead(&loaded, toc_title, heading, sizeof(heading), label, sizeof(label));
        if (heading[0]) lead_height = 214;
    }
    size_t old_lead_skip = s_chapter_lead_skip;
    unsigned old_lead_height = s_chapter_lead_height;
    unsigned old_lead_width = s_chapter_lead_width;
    reader_dims_ctx_t old_dims_ctx = s_reader_dims_ctx;
    lock_draw();
    invalidate_prep();
    // 题头几何按当前模式重算，横排留顶部行高、竖排留右侧列宽，绘制与预留不会错开。
    // Recompute the heading geometry for the current mode -- rows at the top horizontally,
    // columns at the right vertically -- so drawing and reservation cannot drift apart.
    apply_chapter_lead(heading, label, lead_skip, lead_height);
    s_reader_dims_ctx = (reader_dims_ctx_t){chapter, loaded.images, loaded.image_count, loaded.notes, loaded.note_count};
    book_layout_set_image_dims(reader_image_dims, &s_reader_dims_ctx);
    book_layout_set_heading_draw(draw_reader_flow_heading);
    book_layout_set_runs(loaded.runs, loaded.run_count);
    book_layout_set_show_footnotes(app_settings_reader_show_footnotes());
    book_layout_set_inline_images(loaded.notes, loaded.note_count);
    bool ok = book_layout_build_blocks(loaded.utf8, loaded.len, loaded.blocks, loaded.count, body_rect(), s_px);
    if (!ok) {
        // 回滚前恢复旧章上下文，避免尺寸回调引用已释放的新章图片。/ Restore the previous context before rollback to avoid a freed image list.
        s_reader_dims_ctx = old_dims_ctx;
        book_layout_set_inline_images(s_notes, s_note_count);
        html_text_free(&loaded);
        // 新章尚未接管旧脚注；失败时保留旧章所有权及行内映射。/ Keep old-note ownership and inline mapping until the new chapter succeeds.
        footnote_reset();
        // run 表随 loaded 一起没了，先把排版还回旧章的那份，否则重排会读到已释放的内存。
        // The run table dies with `loaded`, so put the previous chapter's back before the
        // rollback layout reads freed memory.
        book_layout_set_runs(s_runs, s_run_count);
        // 题头几何也跟着回滚，否则这一章的题头参数会留在失败的那次上。
        // Roll the heading geometry back too, or the failed chapter's parameters would stick.
        s_chapter_lead_skip = old_lead_skip;
        s_chapter_lead_height = old_lead_height;
        s_chapter_lead_width = old_lead_width;
        book_layout_set_chapter_lead(old_lead_skip, old_lead_height);
        book_layout_set_chapter_lead_width(old_lead_width);
        bool restored = s_text && book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
        unlock_draw();
        if (!restored) {
            free_book();
            s_view = SHELF;
            ctx->leaf = 0;
        }
        copy_text(s_message, sizeof(s_message), "排版失败：内存不足或章节过长");
        return false;
    }
    if (!loaded.source_begin) book_excerpt_offer(s_path, chapter, &loaded);
    free(s_text);
    free(s_blocks);
    free(s_runs);
    html_notes_free(s_notes, s_note_count);
    s_notes = loaded.notes; s_note_count = loaded.note_count; footnote_reset();
    s_text = loaded.utf8;
    s_text_len = loaded.len;
    s_part_base = loaded.part_base;
    s_part_begin = loaded.source_begin;
    s_part_end = loaded.source_end;
    s_part_more = loaded.part_more;
    s_blocks = loaded.blocks;
    s_block_count = loaded.count;
    s_runs = loaded.runs;
    s_run_count = loaded.run_count;
    for (size_t i = 0; i < s_image_count; ++i) free(s_images[i]);
    free(s_images);
    s_images = loaded.images; s_image_count = loaded.image_count;
    release_page_images();
    s_chapter = chapter;
    s_chapter_jump_undo.valid = false;
    if (clear_toc) s_selected_toc = SIZE_MAX;
    s_chapter_lead_skip = lead_skip;
    s_chapter_lead_row_height = lead_height;
    copy_text(s_chapter_heading_title, sizeof(s_chapter_heading_title), heading);
    copy_text(s_chapter_heading_label, sizeof(s_chapter_heading_label), label);
    s_page = last_page ? book_layout_page_count() - 1 :
             book_layout_page_for_offset(anchor_offset);
    s_jump_offset = anchor || source_offset != SIZE_MAX ? anchor_offset : SIZE_MAX;
    s_jump_page = s_page;
    if (book_chapter_title(chapter, s_title, sizeof(s_title)) != ESP_OK) s_title[0] = 0;
    copy_text(s_font_path, sizeof(s_font_path), ttf_font_path());
    s_message[0] = 0;
    unlock_draw();
    prepare_inline_image();
#ifdef KIIKO_LOCAL_LATENCY
    // 开书这条链上有解析、解压和字体装载，栈曾经在这里溢出过；留一个可观测的水位。
    // 顺带量一下章节排完后的 PSRAM 余量：书内字体的装载预算要靠这个数来定，不能靠估。
    // Parsing, inflate and face loading all ride this chain, and it overflowed once before;
    // keep the headroom observable. The PSRAM left after a chapter is laid out is also the
    // number the face budget should be derived from rather than guessed.
    ESP_LOGI(TAG, "chapter %u stack free %u psram free %u largest %u", (unsigned)chapter,
             (unsigned)uxTaskGetStackHighWaterMark(NULL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#endif
    return true;
}
static bool load_chapter(app_ctx_t* ctx, size_t chapter, size_t offset, bool last_page) {
    if (!offset && !last_page && next_chapter_can_adopt(chapter) && commit_next_chapter(ctx, chapter))
        return true;
    s_chapter_display_pending = false;
    return load_chapter_at(ctx, chapter, offset, last_page, NULL, SIZE_MAX);
}
// 关闭图片时跳过纯插图页，避免出现空白翻页。/ Skip illustration-only pages when images are disabled.
static void skip_hidden_image_pages(app_ctx_t *ctx, int direction) {
    if (!app_settings_reader_hide_images()) return;
    for (int guard = 0; guard < 128 && book_layout_page_image(s_page) >= 0; ++guard) {
        if (direction > 0 && s_page + 1 < book_layout_page_count()) ++s_page;
        else if (direction < 0 && s_page > 0) --s_page;
        else if (direction > 0 && s_part_more) {
            if (!load_chapter(ctx, s_chapter, s_part_base + s_text_len + 1, false)) break;
        } else if (direction < 0 && s_part_base) {
            bool prev_ok = (book_kind() == BOOK_KIND_EPUB && s_part_begin > 0)
                ? load_chapter_at(ctx, s_chapter, 0, true, NULL, s_part_begin - 1)
                : load_chapter(ctx, s_chapter, s_part_base - 1, false);
            if (!prev_ok) break;
        } else if (direction > 0 && s_chapter + 1 < book_chapter_count()) {
            if (!load_chapter(ctx, s_chapter + 1, 0, false)) break;
        } else if (direction < 0 && s_chapter > 0) {
            if (!load_chapter(ctx, s_chapter - 1, 0, true)) break;
        } else break;
    }
}
#if !KIIKO_S31_SINGLE_READER
#include "apps/book_opening_notice.inc"
#endif

static bool open_book_impl(app_ctx_t* ctx, const char* path) {
    if (!book_file_path_supported(path)) {
        copy_text(s_message, sizeof(s_message), "此版本仅支持 TXT 和 EPUB 书籍");
        return false;
    }
    s_reader_return_home = false;
    const bool card_book = !strncmp(path, "/sdcard/", 8);
    uint32_t media = 0, mount = 0;
    if (card_book) {
        read_pico_sd_info_t sd = {0};
        read_pico_sd_get_info(&sd);
        if (!sd.present || !sd.mounted || !read_pico_sd_cover_identity(&media, &mount)) {
            copy_text(s_message, sizeof(s_message), "TF 卡不可用，请重新挂载后打开");
            return false;
        }
    }
    // 自动续读也不能绕过同路径旧文件的清理重试。
    // Automatic resume must also finish cleanup of the old file at this path.
    if (delete_retry_find(path)) {
        copy_text(s_message, sizeof(s_message), "文件已删除，进度清理失败，请重试");
        return false;
    }
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 || (uint64_t)st.st_size > UINT32_MAX) {
        copy_text(s_message, sizeof(s_message), "文件不可读，请检查 TF 卡和书籍文件");
        return false;
    }
    if (strncmp(path, "/flash/", 7) == 0 && st.st_size > BOOK_STORE_FLASH_FILE_MAX) {
        copy_text(s_message, sizeof(s_message), "内置存储单本限 1 MB");
        return false;
    }
    read_pico_transfer_status_t network = {0};
    read_pico_transfer_get_status(&network);
#if KIIKO_BOARD_METALIO47
    const bool psram_ample = !network.network_ready &&
        heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) >= 4u * 1024u * 1024u &&
        heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) >= 2u * 1024u * 1024u;
#else
    const bool psram_ample = false;
#endif
    // Large selected libraries are rebuildable; do not retain their path table during EPUB parsing.
    const bool keep_shelf=s_shelf_cache_valid&&!s_scan_pending&&s_store_revision==book_store_revision();
    const bool library_member=book_library_contains(path);
    if (!psram_ample) book_library_invalidate();
    s_shelf_key_mode=false;s_shelf_key_delta=s_shelf_key_pressed=0;
    // 书架封面和上一本书的预渲染缓冲可以重建；内存充裕时保留，压力下释放再解析 EPUB。
    // Cover and previous-page caches are rebuildable; keep them when PSRAM is ample, release under pressure.
    shelf_cancel_neighbor();
    if (psram_ample) {
        book_shelf_page_pause();
    } else {
        book_shelf_page_release();
        ui_root_raw_release();
        metalio_cover_cache_trim(512u * 1024u);
    }
    invalidate_covers();
    lock_draw();
    invalidate_prep();
    free(s_next_fb);
    s_next_fb = NULL;
    reader_keep_free();
    unlock_draw();
    if (network.network_ready) ttf_font_cache_clear();
    // 开书前把字形缓存全还回去并量一下能腾多少：书内字体要的正是这块 PSRAM，而系统字体
    // 的缓存是里面最容易回收的。字体本身保持装载，翻页时按需重新缓存。
    // Hand every glyph cache back before opening and measure what that was worth: embedded
    // faces need exactly this PSRAM, and the system face's cache is the easiest part to
    // reclaim. The faces stay loaded and re-cache on demand.
#ifdef KIIKO_LOCAL_LATENCY
    size_t psram_before = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t reclaimed = psram_ample ? 0 : ttf_font_cache_clear_all();
    size_t psram_after = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ESP_LOGI(TAG, "open start wifi=%d ample=%d internal=%u/%u psram=%u/%u cache=%uK freed=%uK",
             network.network_ready, psram_ample,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)psram_after,
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT),
             (unsigned)(reclaimed / 1024),
             (unsigned)((psram_after - psram_before) / 1024));
#else
    if (!psram_ample) (void)ttf_font_cache_clear_all();
#endif
    if (!pending_reserve(path)) {
        copy_text(s_message, sizeof(s_message), "内存不足，无法保留待保存进度");
        return false;
    }
    save_progress();
    free_book();
    s_reader_fullscreen = !app_settings_reader_show_status();
    s_requested_resume_mode = false;
    pending_progress_t *older = pending_find(path);
    if (older && older->media_bound && (older->media != media || older->modified != (int64_t)st.st_mtime)) {
        if (older->dirty && !pending_stage(older)) {
            copy_text(s_message, sizeof(s_message), "保存失败，请检查 TF 卡");
            return false;
        }
        pending_discard(path);
    }
    if (!pending_reserve(path)) {
        copy_text(s_message, sizeof(s_message), "内存不足，无法打开图书");
        app_font_activate_system();
        return false;
    }
    esp_err_t err = book_open(path);
    if (err == ESP_ERR_NO_MEM && psram_ample) {
        book_library_invalidate();
        book_shelf_page_release();
        ui_root_raw_release();
        metalio_cover_cache_trim(512u * 1024u);
        (void)ttf_font_cache_clear_all();
        err = book_open(path);
    }
    // 先释放文件字体整表映射再试一次，尽量在不回退内置字体的前提下打开超大书籍。
    // Release mapped font tables first so large books can open without dropping the user's font.
    if (err == ESP_ERR_NO_MEM && ttf_font_release_maps() > 0)
        err = book_open(path);
    // Free the imported system face for one retry if source indexing cannot allocate PSRAM.
    if (err == ESP_ERR_NO_MEM && !ttf_font_is_builtin() && ttf_font_open_builtin() == ESP_OK)
        err = book_open(path);
    if (err == ESP_OK && card_book) {
        uint32_t attached, epoch;
        if (!read_pico_sd_cover_identity(&attached, &epoch) || attached != media || epoch != mount) {
            book_close();
            err = ESP_ERR_INVALID_STATE;
        }
    }
    // 书源打开后再把书内字体开关接上：EPUB 才有效，TXT 是空操作。
    // Wire the embedded-face switch only after the source is open: it only applies to EPUB,
    // and is a no-op for TXT.
    if (err == ESP_OK) {
        s_book_fonts_applied = app_settings_book_fonts();
        book_set_embedded_fonts(s_book_fonts_applied);
        app_font_activate_reading();
    }
    if (err != ESP_OK) {
        pending_progress_t* pending = pending_find(path);
        if (pending && !pending->dirty) pending_discard(path);
        copy_text(s_message, sizeof(s_message),
                  err == ESP_ERR_NOT_SUPPORTED ? "文件格式或压缩方式暂不支持" :
                  err == ESP_ERR_NO_MEM ? "内存不足，无法打开图书" :
                  err == ESP_ERR_INVALID_SIZE ? "图书资源过大或章节过多" :
                  "无法打开图书，请检查文件");
        ESP_LOGW(TAG, "open failed: %s", esp_err_to_name(err));
        app_font_activate_system();
        return false;
    }
    copy_text(s_path, sizeof(s_path), path);
    if (!book_display_name_from_path(path, s_book_title, sizeof(s_book_title), NULL, 0)) {
        const char *base = strrchr(path, '/');
        clean_filename(s_book_title, sizeof(s_book_title), base ? base + 1 : path);
    }
    s_file_size = (uint32_t)st.st_size;
    s_image_source_modified = (int64_t)st.st_mtime;
    pending_progress_t *pending = pending_find(path);
    pending->media_bound = card_book;
    pending->media = media;
    pending->modified = s_image_source_modified;
    book_progress_t p = {0};
    bool resume = pending_restore(path, s_file_size, s_image_source_modified, &p);
    if (!resume) {
        esp_err_t progress = book_progress_load_checked(path, s_file_size, &p);
        book_progress_t staged;
        if (card_book && book_progress_staged(path, media, s_image_source_modified, s_file_size, &staged) &&
            (progress != ESP_OK || staged.last_open_s > p.last_open_s)) {
            p = staged;
            progress = ESP_OK;
        }
        if (progress != ESP_OK && progress != ESP_ERR_NVS_NOT_FOUND) {
            ESP_LOGW(TAG, "resume read failed: %s", esp_err_to_name(progress));
            free_book();
            copy_text(s_message, sizeof(s_message), "读取阅读进度失败，请重试，原进度已保留");
            return false;
        }
        resume = progress == ESP_OK;
    }
    pending->value.last_open_s = p.last_open_s;
    // 排版字号以全局阅读设置为准；旧书进度只决定阅读位置。
    // Use the shared reading size for every book; per-book progress restores position only.
    s_px = app_settings_book_px();
    if (s_px < BOOK_PX_MIN || s_px > BOOK_PX_MAX) s_px = 48;
    const char *background = app_settings_book_background_path();
    reader_background_geometry(*background && reader_background_prepare_safe(background));
    size_t chapter = resume && p.chapter < book_chapter_count() ? p.chapter : 0;
    if (!load_chapter(ctx, chapter, resume && p.chapter == chapter ? p.byte_off : 0, false)) {
        free_book();
        return false;
    }
    skip_hidden_image_pages(ctx, 1);
    if (!s_text) { free_book(); return false; }
    s_view = READING;
    s_reader_image_refresh_pending = !app_settings_reader_hide_images() &&
        reader_image_slots(s_page) > 0 && s_page_images;
    s_stats_activity_ms = ctx->now_ms;
    s_reader_panel = READER_PANEL_NONE;
    s_clear_confirm = s_batch_confirm = false;
    s_session_read_ms = s_session_turns = 0;
    s_reader_notice[0] = 0;
    s_turns = s_unsaved = 0;
    s_save_due = false;
    s_save_due_turns = 0;
    pending_mark_latest(s_path);
    save_progress();
    if(!library_member&&book_library_include(s_path)!=ESP_OK){copy_text(s_reader_notice,sizeof(s_reader_notice),"加入书架失败，请检查存储后重试");s_reader_notice_until=ctx->now_ms+3000;}
    if (!psram_ample) book_library_invalidate();
    if(keep_shelf){s_store_revision=book_store_revision();s_progress_revision=book_progress_revision()-1u;}
    copy_text(s_latest_path,sizeof(s_latest_path),s_path);
    s_library_setup_pending=false;
    s_lock_reader_path[0] = 0; s_lock_reader_reopen = false;
    // 打开即重新上书架：移出书架只隐藏条目，重新读这本书就是它该在架上的信号。
    // Opening puts the book back on the shelf: removal only hides the entry, and reading it
    // again is the signal that it belongs there.
    if (shelf_hidden_load(s_path)&&!shelf_hidden_save(s_path,false)){copy_text(s_reader_notice,sizeof(s_reader_notice),"重新上架失败，请重试");s_reader_notice_until=ctx->now_ms+3000;}
    ESP_LOGI(TAG, "opened kind=%d chapters=%u pages=%u px=%d", book_kind(), (unsigned)book_chapter_count(), (unsigned)book_layout_page_count(), s_px);
    return true;
}
// Keep the opening dispatch within Pico's 4 MiB application slot.
#if defined(__XTENSA__) && defined(__GNUC__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif
static bool open_book(app_ctx_t *ctx, const char *path) {
#if !KIIKO_S31_SINGLE_READER
    show_book_opening(ctx);
#endif
    if (s_txt_opening) {
        s_txt_opening = false;
        pico_boot_book_end(false);
    }
    app_book_shelf_prefetch_cancel();
    (void)book_cover_jobs_quiesce(0);
    invalidate_covers();
    book_progress_prepare();
    esp_err_t checkpoint_error=pico_boot_book_begin(path);
    if (checkpoint_error != ESP_OK) {
        ESP_LOGW("book", "open checkpoint failed: %s", esp_err_to_name(checkpoint_error));
        copy_text(s_message, sizeof(s_message), "启动记录保存失败，请重试");
        return false;
    }
#if KIIKO_S31_SINGLE_READER
    if (ctx->hl) ui_loading_centered_start_labeled(ctx->hl,
        app_setup_english() ? "Opening book" : "正在打开书籍");
#endif
    bool ok = open_book_impl(ctx, path);
#if KIIKO_S31_SINGLE_READER
    if (ctx->hl) {
        ui_loading_centered_stop(ctx->hl);
        display_request_full_refresh();
    }
#endif
    if (ok && s_scan_pending) {
        s_scan_pending = false;
        s_shelf_recheck_on_return = true;
    }
    if (ok && shelf_is_txt(path)) s_txt_opening = true;
    else pico_boot_book_end(ok);
    return ok;
}
// 唤醒卡还在挂载时保留请求，既不回首页，也不把空书架当作恢复结果。
// Keep the resume request while media initializes, rather than admitting an empty shelf as the result.
static bool resume_media_wait(app_ctx_t *ctx) {
    if (!s_requested_resume_mode || strncmp(s_requested_open, "/sdcard/", 8)) return false;
    read_pico_sd_info_t info = {0};
    esp_err_t err = read_pico_sd_get_info(&info);
    if (err == ESP_OK && info.mounted) return false;
    if (!s_resume_media_deadline_ms) s_resume_media_deadline_ms = ctx->now_ms + 15000;
    return (err == ESP_ERR_NOT_FINISHED || info.present) && ctx->now_ms < s_resume_media_deadline_ms;
}
static bool open_requested_book(app_ctx_t* ctx) {
    if (!s_requested_open[0]) return false;
    if (!strncmp(s_requested_open, "/sdcard/", 8) && read_pico_sd_space_busy()) {
        s_shelf_open_queued = true;
        return false;
    }
    if (resume_media_wait(ctx)) {
        s_shelf_open_queued = true;
        s_scan_pending = false;
        copy_text(s_message, sizeof(s_message), "正在恢复阅读，请稍候");
        return false;
    }
    char path[BOOK_STORE_PATH_MAX];
    copy_text(path, sizeof(path), s_requested_open);
    bool from_home = s_requested_open_home;
    s_requested_open[0] = 0;
    s_requested_open_home = false;
    bool opened = open_book(ctx, path);
    s_requested_resume_mode = false;
    if (!opened) return false;
    s_reader_return_home = from_home;
    return true;
}
// Keep EPUB parsing out of the already deep touch-dispatch stack.
static app_redraw_t queue_shelf_open(const char *path) {
    if (app_book_request_open(path)) {
        s_shelf_open_queued = true;
        return APP_REDRAW_NONE;
    }
    copy_text(s_message, sizeof(s_message), "无法打开图书，请检查文件");
    return APP_REDRAW_PAGE;
}

static void cancel_shelf_open(void) {
    if (!s_shelf_open_queued) return;
    s_shelf_open_queued = false;
    s_requested_open[0] = 0;
}

#if defined(__XTENSA__) && defined(__GNUC__)
#pragma GCC pop_options
#endif
/* ---- 书架数据 / Shelf data ---- */
static int shelf_category_add(const char *path) {
    for (int i=2;i<s_category_count;++i) {
        if (!strcmp(s_categories[i].path,path)) { s_categories[i].available=true; return i; }
    }
    if (s_category_count==SHELF_CATEGORY_LIMIT) return -1;
    if (s_category_count==s_category_capacity) {
        int capacity=s_category_capacity ? s_category_capacity*2 : 16;
        if (capacity>SHELF_CATEGORY_LIMIT) capacity=SHELF_CATEGORY_LIMIT;
        shelf_category_t *next=heap_caps_realloc(s_categories,(size_t)capacity*sizeof(*next),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        if (!next) return -1;
        s_categories=next; s_category_capacity=capacity;
    }
    int index=s_category_count++;
    memset(&s_categories[index],0,sizeof(s_categories[index]));
    copy_text(s_categories[index].path,sizeof(s_categories[index].path),path);
    s_categories[index].available=true;
    return index;
}
static void shelf_category_init(void) {
    const char *root=app_settings_books_dir();
    if (strcmp(s_category_root,root)) {
        free(s_categories); s_categories=NULL;
        s_category_count=s_category_capacity=s_category_selected=s_category_menu_page=0;
        copy_text(s_category_root,sizeof(s_category_root),root);
        s_shelf_cache_valid=false;
    }
    if (s_categories) return;
    s_categories=heap_caps_calloc(16,sizeof(*s_categories),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if (!s_categories) return;
    s_category_capacity=16; s_category_count=2;
    s_categories[0].available=s_categories[1].available=true;
}
static const char *shelf_category_name(int index) {
    if (index==1) return "未分类";
    if (!s_categories || index<2 || index>=s_category_count) return "全部书籍";
    const char *slash=strrchr(s_categories[index].path,'/');
    return slash ? slash+1 : s_categories[index].path;
}
static bool shelf_category_matches(const char *path) {
    if (!s_category_selected || !s_categories) return true;
    if (s_category_selected==1) {
        char child[BOOK_STORE_PATH_MAX];
        return !book_shelf_child(s_category_root,path,child,sizeof(child));
    }
    size_t size=strlen(s_categories[s_category_selected].path);
    return !strncmp(path,s_categories[s_category_selected].path,size) && path[size]=='/';
}
static void shelf_category_remember(app_ctx_t *ctx) {
    if (s_categories && s_view==SHELF && !shelf_waiting_for_index())
        s_categories[s_category_selected].pages[shelf_display_style()==5]=ctx->leaf;
}
static void shelf_category_restore(app_ctx_t *ctx) {
    int layout=shelf_display_style()==5;
    int saved=s_categories ? s_categories[s_category_selected].pages[layout] : 0;
    ctx->leaf=book_shelf_saved_page(saved,s_visible_count,shelf_rows());
    if (s_categories) s_categories[s_category_selected].pages[layout]=ctx->leaf;
}
static void shelf_categories_recount(void) {
    if (!s_categories) return;
    for (int i=0;i<s_category_count;++i) s_categories[i].count=0;
    for (int i=0;i<s_count;++i) {
        if (s_shelf[i].removed) continue;
        ++s_categories[0].count;
        char child[BOOK_STORE_PATH_MAX],path[BOOK_STORE_PATH_MAX];
        if (!book_shelf_child(s_category_root,s_shelf[i].path,child,sizeof(child))) {
            ++s_categories[1].count; continue;
        }
        int written=snprintf(path,sizeof(path),"%s/%s",s_category_root,child);
        if (written<0 || (size_t)written>=sizeof(path)) continue;
        int index=shelf_category_add(path);
        if (index>=2) ++s_categories[index].count;
    }
    if (s_category_selected>=s_category_count || !s_categories[s_category_selected].available)
        s_category_selected=0;
}
static int shelf_category_at(int ordinal) {
    for (int i=0;i<s_category_count;++i) {
        if (s_categories[i].available && ordinal--==0) return i;
    }
    return -1;
}
static int shelf_category_available(void) {
    int count=0;
    for (int i=0;i<s_category_count;++i) if (s_categories[i].available) ++count;
    return count;
}
static EpdRect shelf_category_box(void) {
    int count=shelf_category_available()-s_category_menu_page*SHELF_CATEGORY_ROWS;
    if (count>SHELF_CATEGORY_ROWS) count=SHELF_CATEGORY_ROWS;
    if (count<1) count=1;
    return (EpdRect){36,158,400,16+count*83+(shelf_category_available()>SHELF_CATEGORY_ROWS ? 56 : 0)};
}
static void draw_category_menu(uint8_t *fb) {
    EpdRect box=shelf_category_box();
    ui_fill_round_rect(fb, box, 23, UI_SURFACE_SHADE(0xe8));
    ui_fill_round_rect(fb, (EpdRect){box.x + 22, box.y - 12, 126, 32}, 14, UI_SURFACE_SHADE(0xe8));
    for (int row=0;row<SHELF_CATEGORY_ROWS;++row) {
        int index=shelf_category_at(s_category_menu_page*SHELF_CATEGORY_ROWS+row);
        if (index<0) break;
        int y=box.y+8+row*83;
        bool selected=index==s_category_selected;
        if (selected) ui_fill_round_rect(fb,(EpdRect){box.x+8,y,box.width-16,79},16,UI_GRAY_WHITE);
        ui_draw_icon(fb,box.x+35,y+40,27,index<2 ? UI_ICON_LIBRARY_BIG : UI_ICON_FOLDER_OPEN,UI_GRAY_BLACK);
        char name[BOOK_STORE_PATH_MAX],count[24];
        snprintf(count,sizeof(count),"%d",s_categories[index].count);
        int name_width=290-ui_text_fixed_width_px(ui_text_effective_px(22),count);
        if (name_width>228) name_width=228;
        if (name_width<60) name_width=60;
        copy_text(name,sizeof(name),shelf_category_name(index)); fit_text(name,28,name_width);
        ui_text_vc(fb,box.x+62,y+40,28,name,EPD_DRAW_ALIGN_LEFT,false);
        ui_text_vc(fb,box.x+box.width-38,y+40,22,count,EPD_DRAW_ALIGN_RIGHT,false);
        if (selected) epd_fill_circle(box.x+box.width-20,y+40,4,UI_GRAY_BLACK,fb);
    }
    if (shelf_category_available()>SHELF_CATEGORY_ROWS) {
        const int pages = (shelf_category_available() + SHELF_CATEGORY_ROWS - 1) / SHELF_CATEGORY_ROWS;
        const EpdRect pager = ui_number_pager_area(box.x + box.width / 2, box.y + box.height - 54);
        ui_number_pager_draw(fb, pager, s_category_menu_page, pages, -1);
        for (int slot = 0; slot < UI_NUMBER_PAGER_SLOTS; ++slot) {
            const int target = s_category_menu_page + slot - 1;
            if (target >= 0 && target < pages) continue;
            const EpdRect circle = ui_number_pager_rect(pager, slot);
            // 分类弹窗底色为 0xe8/0xd8（4bpp 0xd），空槽位需比底色再深两档才可见。
            // Category menu fill is 0xe8/0xd8 (4bpp 0xd); darken empty slots so they stay visible.
            ui_fill_round_rect_aa(fb, circle, circle.height / 2,
                                  slot == 1 ? UI_GRAY_BLACK : UI_MAIN_SURFACE_GRAY);
        }
    }
}
static bool shelf_matches(const shelf_entry_t* item) {
    return shelf_scope_matches(item) && item->search_match;
}
// Shelf discovery and ordering are cold paths; keep reader turn code at its existing optimization.
#if !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif
static int compare_books(const void* a, const void* b) {
    const shelf_entry_t* x = a;
    const shelf_entry_t* y = b;
    const int mode=s_manage_books||s_import_candidates?0:shelf_order_mode();
    const bool desc=!s_manage_books&&!s_import_candidates&&shelf_order_desc();
    if (shelf_matches(x) != shelf_matches(y)) return shelf_matches(x) ? -1 : 1;
    if((s_manage_books||s_import_candidates)&&(x->is_dir||y->is_dir)){
        if(x->is_dir!=y->is_dir)return x->is_dir?-1:1;
        int order=read_pico_name_compare(x->name,y->name);return order?order:strcmp(x->path,y->path);
    }
    if (mode==1 && x->recent != y->recent) {
        if (!x->recent || !y->recent) return x->recent ? -1 : 1;
        return (x->recent > y->recent ? -1 : 1) * (desc?1:-1);
    }
    if(mode==3){
        unsigned xp=x->has_progress?(x->pct>100?100:x->pct):0,yp=y->has_progress?(y->pct>100?100:y->pct):0;
        if(xp!=yp)return (xp>yp?1:-1)*(desc?-1:1);
    }
    if (mode==2 && x->added != y->added) {
        if (!x->added || !y->added) return x->added ? -1 : 1;
        return (x->added > y->added ? 1 : -1) * (desc?-1:1);
    }
    const char *xn=x->name,*yn=y->name;
    if(s_manage_books||s_import_candidates){
        const char *base=strrchr(x->path,'/');xn=base?base+1:x->path;
        base=strrchr(y->path,'/');yn=base?base+1:y->path;
    }
    int name = read_pico_name_compare(xn,yn);
    return name ? (mode==0&&desc?-name:name) : strcmp(x->path, y->path);
}
static void sort_shelf(app_ctx_t* ctx) {
    invalidate_covers();
    if (s_count > 1) qsort(s_shelf, s_count, sizeof(*s_shelf), compare_books);
    s_visible_count = 0;
    while (s_visible_count < s_count && shelf_matches(&s_shelf[s_visible_count])) ++s_visible_count;
    ctx->leaf = 0;
    if(s_import_candidates)library_restore_import_selection();
}
static bool shelf_order_apply(app_ctx_t*ctx,int mode,bool desc){
    unsigned order=mode==0?(desc?2:0):mode==1?(desc?1:3):mode==2?(desc?5:4):(desc?7:6);
    if(!app_settings_try_shelf_order(order)){
        if(s_view==BULK)copy_text(s_batch_message,sizeof(s_batch_message),"排序保存失败，请重试");
        else copy_text(s_message,sizeof(s_message),"排序保存失败，请重试");
        return false;
    }
    if(s_view==BULK)s_batch_message[0]=0;else s_message[0]=0;
    s_shelf_order=order;s_recent_sort=mode==1;sort_shelf(ctx);shelf_category_remember(ctx);return true;
}

static app_redraw_t shelf_category_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type != UI_GESTURE_TAP && ev->type != UI_GESTURE_SWIPE_L &&
        ev->type != UI_GESTURE_SWIPE_R && ev->type != UI_GESTURE_SWIPE_U &&
        ev->type != UI_GESTURE_SWIPE_D) return APP_REDRAW_NONE;
    EpdRect previous=shelf_category_box();
    if (ev->type==UI_GESTURE_TAP && ui_nav_hit(ev->x0,ev->y0)>=0) {
        s_category_menu=false; ui_nav_request(ctx,ui_nav_hit(ev->x0,ev->y0)); return APP_REDRAW_NONE;
    }
    if (!s_category_menu) {
        if (ev->type!=UI_GESTURE_TAP || !s_categories) return APP_REDRAW_NONE;
        s_category_menu=true; s_category_menu_page=0;
        int ordinal=0;
        for (int i=0;i<s_category_selected;++i) if (s_categories[i].available) ++ordinal;
        s_category_menu_page=ordinal/SHELF_CATEGORY_ROWS;
    } else {
        int pages=(shelf_category_available()+SHELF_CATEGORY_ROWS-1)/SHELF_CATEGORY_ROWS;
        int direction = 0;
        if (ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_L) direction = 1;
        if (ev->type == UI_GESTURE_SWIPE_D || ev->type == UI_GESTURE_SWIPE_R) direction = -1;
        if (!direction && ui_rect_hit(previous,ev->x0,ev->y0)) {
            int row=((int)ev->y0-previous.y-8)/83;
            bool footer=pages>1 && ev->y0>=previous.y+previous.height-56;
            if (footer) {
                EpdRect pager = ui_number_pager_area(previous.x + previous.width / 2,
                                                    previous.y + previous.height - 54);
                int page = ui_number_pager_hit(pager, ev->x0, ev->y0, s_category_menu_page, pages);
                if (page >= 0 && ui_number_pager_hit(pager, ev->x, ev->y, s_category_menu_page, pages) == page)
                    direction = page - s_category_menu_page;
            }
            else {
                int index=ev->y0>=previous.y+8 && row<SHELF_CATEGORY_ROWS
                    ? shelf_category_at(s_category_menu_page*SHELF_CATEGORY_ROWS+row) : -1;
                if (index>=0) {
                    shelf_category_remember(ctx); s_category_selected=index;
                    s_category_menu=false; clear_selection(); sort_shelf(ctx); shelf_category_restore(ctx);
                    return APP_REDRAW_PAGE;
                }
            }
        } else if (!direction) s_category_menu=false;
        if (direction) {
            int next=s_category_menu_page+direction;
            if (next<0 || next>=pages) return APP_REDRAW_NONE;
            s_category_menu_page=next;
        }
    }
    if (s_shelf_ring_presented || !shelf_cover_frame_ready()) return APP_REDRAW_PAGE;
    EpdRect next=shelf_category_box();
    int bottom=previous.y+previous.height>next.y+next.height ? previous.y+previous.height : next.y+next.height;
    s_area=(EpdRect){24,79,424,bottom-79+4}; s_mode=MODE_GL16;
    render(ctx,ctx->fb);
    return APP_REDRAW_AREA;
}
static bool shelf_reserve(void) {
    if ((size_t)s_count < s_shelf_capacity) return true;
    if (s_count == INT_MAX) return false;
    size_t cap = s_shelf_capacity ? (s_shelf_capacity<1024?s_shelf_capacity*2:s_shelf_capacity+128) : 32;
    if (cap > INT_MAX || cap > SIZE_MAX / sizeof(*s_shelf)) return false;
    shelf_entry_t* entries = heap_caps_realloc(s_shelf, cap * sizeof(*entries), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!entries) return false;
    s_shelf = entries;
    s_shelf_capacity = cap;
    return true;
}

// 在删除文件前预留记录，避免删除成功后才遇到内存不足。
// Reserve before unlink so allocation failure never loses a completed deletion's retry.
static delete_retry_t* delete_retry_reserve(const shelf_entry_t* entry) {
    delete_retry_t* existing = delete_retry_find(entry->path);
    if (existing) return existing;
    delete_retry_t* p = heap_caps_malloc(sizeof(*p), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = malloc(sizeof(*p));
    if (!p) return NULL;
    p->entry = *entry;
    p->next = s_delete_retries;
    s_delete_retries = p;
    return p;
}
static void delete_retry_discard(const char* path) {
    delete_retry_t** p = &s_delete_retries;
    while (*p) {
        if (!strcmp((*p)->entry.path, path)) {
            delete_retry_t* old = *p;
            *p = old->next;
            free(old);
            return;
        }
        p = &(*p)->next;
    }
}
// 显式目录栈放在 PSRAM；主任务只有 8 KB 栈，递归进多级 books 会在封面出现前溢出。
// Keep directory frames in PSRAM: recursive books scanning can overflow the 8 KB main-task stack before covers appear.
#define BOOK_SCAN_DEPTH_LIMIT 12
typedef struct {
    DIR *dir;
    char path[BOOK_STORE_PATH_MAX];
} shelf_scan_frame_t;
static bool s_shelf_scan_yield_to_touch, s_shelf_scan_cancelled, s_background_index_scan;
static int64_t s_setup_prefetch_deadline;
static bool shelf_warm_interrupted(app_ctx_t *ctx) {
    return (s_setup_prefetch_deadline && esp_timer_get_time() >= s_setup_prefetch_deadline) ||
        app_touch_input_pending(ctx);
}
static bool shelf_loading_interrupted(void *context) {
    app_ctx_t *ctx = context;
    return app_poll_main_navigation(ctx) || shelf_warm_interrupted(ctx);
}

static bool shelf_cache_interrupted(app_ctx_t *ctx, bool background) {
    if (background) return shelf_warm_interrupted(ctx);
    return s_view == SHELF && shelf_loading_interrupted(ctx);
}

static bool shelf_scan_work_interrupted(void *context) {
    app_ctx_t *ctx = context;
    if (s_background_index_scan) return shelf_warm_interrupted(ctx);
    return s_view == SHELF && shelf_loading_interrupted(ctx);
}

static bool shelf_scan_interrupted(app_ctx_t *ctx) {
    if (s_view != SHELF && s_view!=BULK) return false;
    if (!s_background_index_scan && app_poll_main_navigation(ctx)) return true;
    if (s_shelf_scan_yield_to_touch && shelf_warm_interrupted(ctx)) s_shelf_scan_cancelled = true;
    return s_shelf_scan_cancelled;
}

static void scan_shelf_dir(app_ctx_t *ctx, const char *root, bool is_flash, nvs_handle_t favorites,
                           nvs_handle_t hidden, bool *truncated, bool *unreadable,
                           bool *skipped) {
    if (*truncated) return;
    shelf_scan_frame_t *frames = heap_caps_calloc(BOOK_SCAN_DEPTH_LIMIT + 1, sizeof(*frames),
                                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!frames) { *truncated = true; return; }
    size_t root_len = strnlen(root, sizeof(frames[0].path));
    if (root_len >= sizeof(frames[0].path)) { *skipped = true; free(frames); return; }
    frames[0].dir = opendir(root);
    if (!frames[0].dir) { *unreadable = true; free(frames); return; }
    memcpy(frames[0].path, root, root_len + 1);
    int depth = 0;
    while (depth >= 0 && !*truncated) {
        if (shelf_scan_interrupted(ctx)) break;
        errno = 0;
        struct dirent *ent = readdir(frames[depth].dir);
        if (!ent) {
            if (errno) *unreadable = true;
            closedir(frames[depth].dir);
            frames[depth].dir = NULL;
            --depth;
            continue;
        }
        if (ent->d_name[0] == '.') continue;
        char path[BOOK_STORE_PATH_MAX];
        int len = snprintf(path, sizeof(path), "%s/%s", frames[depth].path, ent->d_name);
        if (len < 0 || (size_t)len >= sizeof(path)) { *skipped = true; continue; }
        // FAT已给出的普通文件类型可先排除非图书；未知类型仍stat，保留子目录遍历。
        // Skip known regular non-books before stat; unknown types still get verified so directories remain visible.
        if (ent->d_type==DT_REG && !book_file_path_supported(path)) continue;
        struct stat st;
#ifdef DT_REG
        if(!s_import_candidates && !s_manage_books && ent->d_type==DT_REG && book_file_path_supported(path) && !book_library_contains(path))continue;
#endif
        if (stat(path, &st) != 0) {
            if(errno!=ENOENT&&errno!=ENOTDIR){*unreadable=true;ESP_LOGW(TAG,"shelf stat failed errno=%d",errno);}
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            if(s_manage_books||s_import_candidates){
                if(!shelf_reserve()){*truncated=true;break;}
                shelf_entry_t *folder=&s_shelf[s_count++];memset(folder,0,sizeof(*folder));folder->is_dir=true;
                copy_text(folder->path,sizeof(folder->path),path);copy_text(folder->name,sizeof(folder->name),ent->d_name);
                folder->search_match=read_pico_search_match(ent->d_name,s_query);continue;
            }
            if (!is_flash && depth==0 && !strcmp(root,app_settings_books_dir())) shelf_category_add(path);
            if (depth == BOOK_SCAN_DEPTH_LIMIT) { *skipped = true; continue; }
            DIR *child = opendir(path);
            if (!child) { *unreadable = true; continue; }
            ++depth;
            frames[depth].dir = child;
            memcpy(frames[depth].path, path, (size_t)len + 1);
            continue;
        }
        if (!S_ISREG(st.st_mode)) continue;
        const char *ext = strrchr(ent->d_name, '.');
        if (!book_file_path_supported(path)) continue;
        // 显式移出书架的书不再列入；文件仍在存储卡上，随时可以重新读回书架。
        // Books the user removed stay off the shelf; the file stays on the card and reading it
        // again puts it back.
        if (!s_import_candidates && !s_manage_books && !book_library_contains(path)) continue;
        if (!s_import_candidates&&!s_manage_books&&hidden && shelf_hidden_read_handle(hidden, path)) continue;
        if (st.st_size < 0 || (uint64_t)st.st_size > UINT32_MAX) { *skipped = true; continue; }
        if (!shelf_reserve()) { *truncated = true; break; }
        shelf_entry_t candidate = {0};
        shelf_entry_t *item = &candidate;
        copy_text(item->path, sizeof(item->path), path);
        if (!(s_import_candidates||s_manage_books?book_name_from_path:book_display_name_from_path)(item->path, item->name, sizeof(item->name),item->author,sizeof(item->author)))
            clean_filename(item->name, sizeof(item->name), ent->d_name);
        if (!s_import_candidates && !strcasecmp(ext, ".epub")) {
            char title[sizeof(item->name)] = {0};
            char author[sizeof(item->author)] = {0};
            // Listing must stay cheap and bounded: never parse every EPUB before
            // the shelf is first painted. Opening a book populates this cache.
            // 首屏列书只读已有元数据缓存，不在封面出现前逐本解析 EPUB。
            if (book_epub_metadata_cached_for_file(item->path,(uint64_t)st.st_size,(int64_t)st.st_mtime,title,sizeof(title),author,sizeof(author)) == ESP_OK && author[0]) {
                bool chinese=book_author_clean_display(author,sizeof(author));
                if(author[0]&&(chinese||!book_author_clean_display(item->author,sizeof(item->author))))
                    copy_text(item->author,sizeof(item->author),author);
            }
        }
        item->search_match = s_manage_books||s_import_candidates ? read_pico_search_match(ent->d_name, s_query)
            : shelf_search_match(item->name, item->author);
        item->size = st.st_size;
        item->modified = st.st_mtime;
        item->cover_identity_known = true;
        item->chapters = 0;item->chapters_checked=false;
        item->is_flash = is_flash;
        // 扫完目录后批量读取进度。/ Read progress in bounded batches after directory enumeration.
        item->favorite = !s_import_candidates && favorites && favorite_read_handle(favorites, item->path);
        item->shelved=book_library_contains_prepared(path)&&!(hidden&&shelf_hidden_read_handle(hidden,path));
        s_shelf[s_count++] = candidate;
    }
    for (int i = 0; i <= depth; ++i)
        if (frames[i].dir) closedir(frames[i].dir);
    free(frames);
}

// 阅读过的书即使不在书根目录内也要上书架：文件管理可以直接打开存储卡任意位置的 TXT/EPUB，
// 这些书以前读完就消失了。文件已删除或内容已被替换的记录不上架，与进度不可恢复的口径一致。
// A book that was read belongs on the shelf even outside the book roots, because the file
// manager can open a TXT or EPUB anywhere on the card. Records whose file is gone, or whose
// contents were replaced, stay off the shelf, matching the rule that changed sizes never resume.
typedef struct {
    nvs_handle_t favorites;
    nvs_handle_t hidden;
    bool truncated;
    app_ctx_t *app;
} shelf_backfill_t;

static bool shelf_backfill_visit(const char* path, const book_progress_t* progress, void* ctx) {
    shelf_backfill_t* scan = ctx;
    if (scan->truncated || (scan->app && shelf_scan_interrupted(scan->app))) return false;
    // 历史可能来自其他固件；只补入当前阅读器支持的真实文件格式。
    // History may come from another firmware; admit only file formats this reader supports.
    if (!book_file_path_supported(path)) return true;
    if (!s_import_candidates && !s_manage_books && !book_library_contains(path)) return true;
    for (int i = 0; i < s_count; ++i)
        if (!strcmp(s_shelf[i].path, path)) return true;   // 书根目录已经收录
    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0 ||
        (uint64_t)st.st_size > UINT32_MAX || (uint32_t)st.st_size != progress->file_size)
        return true;
    if (scan->hidden && shelf_hidden_read_handle(scan->hidden, path)) return true;
    const char* base = strrchr(path, '/');
    base = base ? base + 1 : path;
    if (!shelf_reserve()) { scan->truncated = true; return false; }
    shelf_entry_t candidate = {0};
    shelf_entry_t* item = &candidate;
    copy_text(item->path, sizeof(item->path), path);
    if (!(s_import_candidates||s_manage_books?book_name_from_path:book_display_name_from_path)(item->path, item->name, sizeof(item->name),item->author,sizeof(item->author)))
        clean_filename(item->name, sizeof(item->name), base);
    if (!item->name[0]) return true;
    const char* ext = strrchr(base, '.');
    if (ext && !strcasecmp(ext, ".epub") && pico_boot_asset_allowed(item->path)) {
        char title[sizeof(item->name)] = {0};
        char author[sizeof(item->author)] = {0};
        if (book_epub_metadata_cached(item->path, title, sizeof(title), author, sizeof(author)) == ESP_OK && author[0]) {
            bool chinese=book_author_clean_display(author,sizeof(author));
            if(author[0]&&(chinese||!book_author_clean_display(item->author,sizeof(item->author))))
                copy_text(item->author,sizeof(item->author),author);
        }
    }
    item->size = (uint32_t)st.st_size;
    item->modified = st.st_mtime;
    item->cover_identity_known = true;
    item->chapters = 0;item->chapters_checked=false;
    // 内置书根固定在 /flash 下，与 book_store.c 和 open_book 的前缀判断一致。
    // The internal root lives under /flash, matching the prefix test in book_store.c and open_book.
    item->is_flash = !strncmp(path, "/flash/", 7);
    item->has_progress = true;
    item->pct = progress->pct;
    item->chapter = progress->chapter;
    item->recent = progress->last_open_s;
    item->search_match = shelf_search_match(item->name, item->author);
    item->favorite = scan->favorites && favorite_read_handle(scan->favorites, item->path);
    s_shelf[s_count++] = candidate;
    return true;
}

// 把书根目录之外读过的书补进书架，返回是否新增了条目。
// 阅读只写进度、不动存储版本，所以缓存复用的路径也必须调用它，否则刚读完的书要等手动重扫。
// Backfill books read outside the roots and report whether anything was added. Reading only
// writes progress and never bumps the store revision, so the cached path has to call this too
// or a freshly read book stays invisible until a manual rescan.
static bool shelf_library_visit(const char *path,void *context){
    shelf_backfill_t *scan = context;
    if (scan->app && shelf_scan_interrupted(scan->app)) return false;
    size_t n=strlen(app_settings_books_dir());
    if(!strncmp(path,app_settings_books_dir(),n)&&path[n]=='/'&&strcmp(path,s_latest_path))return true;
    for(int i=0;i<s_count;++i)if(!strcmp(s_shelf[i].path,path))return true;
    struct stat st;if(stat(path,&st)||!S_ISREG(st.st_mode)||st.st_size<0||(uint64_t)st.st_size>UINT32_MAX)return true;
    book_progress_t progress={.file_size=(uint32_t)st.st_size};
    bool read=pending_restore(path,(uint32_t)st.st_size,st.st_mtime,&progress);
    if(!read)read=book_progress_load(path,(uint32_t)st.st_size,&progress);
    int before=s_count;bool more=shelf_backfill_visit(path,&progress,context);
    if(s_count>before){s_shelf[s_count-1].has_progress=read;s_shelf[s_count-1].shelved=true;}
    return more;
}
static bool shelf_backfill_read_books(app_ctx_t *ctx, bool* truncated) {
    nvs_handle_t favorites = 0;
    nvs_handle_t hidden = 0;
    (void)nvs_open("rp_favs", NVS_READONLY, &favorites);
    (void)nvs_open(SHELF_HIDDEN_NS, NVS_READONLY, &hidden);
    const int before = s_count;
    shelf_backfill_t backfill = {.favorites = favorites, .hidden = hidden, .app = ctx};
    (void)book_progress_list(shelf_backfill_visit, &backfill);
    if (!ctx || !shelf_scan_interrupted(ctx)) (void)book_library_list(shelf_library_visit, &backfill);
    if (favorites) nvs_close(favorites);
    if (hidden) nvs_close(hidden);
    if (truncated && backfill.truncated) *truncated = true;
    return s_count != before;
}

// 每64本只打开一次只读进度库；工作区不足或会话失败仍用原逐本路径。
// One read-only progress session per64 books; scratch/OOM/session failures retain per-book fallback.
static bool shelf_progress_load(app_ctx_t *ctx) {
    if (!s_count) return true;
    book_progress_query_t *queries=heap_caps_calloc(BOOK_PROGRESS_BATCH_MAX,sizeof(*queries),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    for (int first=0;first<s_count;first+=BOOK_PROGRESS_BATCH_MAX) {
        if (shelf_scan_interrupted(ctx)) { free(queries); return false; }
        size_t count=(size_t)(s_count-first);if(count>BOOK_PROGRESS_BATCH_MAX)count=BOOK_PROGRESS_BATCH_MAX;
        bool batched=false;
        if (queries) {
            for(size_t j=0;j<count;j++) {
                shelf_entry_t *item=&s_shelf[first+(int)j];
                queries[j].path=item->removed||item->is_dir?NULL:item->path;queries[j].file_size=item->size;
            }
            batched=book_progress_load_batch(queries,count);
        }
        for(size_t j=0;j<count;j++) {
            shelf_entry_t *item=&s_shelf[first+(int)j];if(item->removed||item->is_dir)continue;
            book_progress_t value={0};
            bool found=batched?queries[j].found:book_progress_load(item->path,item->size,&value);
            if(batched && found)value=queries[j].progress;
            item->has_progress=found;item->pct=found?value.pct:0;
            item->chapter=found?value.chapter:0;item->recent=found?value.last_open_s:0;
        }
    }
    free(queries);return true;
}

static bool shelf_added_interrupted(void *context) {
    return shelf_scan_interrupted(context);
}

static void shelf_added_load(app_ctx_t *ctx) {
    if (!s_count) return;
    book_added_item_t *items = heap_caps_malloc((size_t)s_count * sizeof(*items), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!items) return;
    for (int i = 0; i < s_count; ++i)
        items[i] = (book_added_item_t){.path=s_shelf[i].path,.order=&s_shelf[i].added};
    book_added_load_interruptible(items, (size_t)s_count, ctx ? shelf_added_interrupted : NULL, ctx);
    free(items);
}
/* ---- 书架位置索引缓存 / Shelf position index cache ---- */
// 用户2026-11-05：书架缓存统一放 TF 根目录 .kiikoread；启动先读位置索引直接上屏，
// 目录与封面在后台核对，不再每次开机逐本 stat/解析。图片缓存沿用 covers/ 下的成品点阵。
// User2026-11-05: keep shelf caches under TF:/kiikoread. Boot loads the position index for the
// first frame and reconciles the directory/covers in the background; the covers/ folder keeps
// finished rasters so decoding never repeats.
#define SHELF_CACHE_DIR "/sdcard/.kiikoread"
#define SHELF_CACHE_PATH SHELF_CACHE_DIR "/shelf.idx"
#define SHELF_CACHE_PREVIOUS SHELF_CACHE_PATH ".previous"
#define SHELF_CACHE_MAGIC UINT32_C(0x4B534853)
#define SHELF_CACHE_VERSION 1u
#define SHELF_CACHE_MAX_ENTRIES 4096
typedef struct { uint32_t magic, version, count, checksum; } shelf_cache_header_t;
typedef struct {
    char path[BOOK_STORE_PATH_MAX];
    char name[256];
    char author[128];
    uint32_t size, recent;
    uint64_t added;
    uint16_t chapter;
    uint8_t pct, flags;
} shelf_cache_entry_t;
static uint32_t shelf_cache_hash(const void* data, size_t size) {
    const uint8_t* p = data;
    uint32_t hash = UINT32_C(2166136261);
    while (size--) hash = (hash ^ *p++) * UINT32_C(16777619);
    return hash;
}
static void shelf_cache_save(app_ctx_t *ctx) {
    if (shelf_scan_work_interrupted(ctx)) { s_shelf_recheck_on_return = true; return; }
    if (!s_count || s_count > SHELF_CACHE_MAX_ENTRIES) return;
    if (mkdir(SHELF_CACHE_DIR, 0777) && errno != EEXIST) return;
    char temp[64];
    snprintf(temp, sizeof(temp), SHELF_CACHE_PATH ".tmp");
    FILE* file = fopen(temp, "wb");
    if (!file) return;
    shelf_cache_header_t header = {.magic = SHELF_CACHE_MAGIC, .version = SHELF_CACHE_VERSION,
                                   .count = (uint32_t)s_count, .checksum = 0};
    bool ok = fwrite(&header, 1, sizeof(header), file) == sizeof(header);
    uint32_t sum = 0;
    bool interrupted = false;
    for (int i = 0; ok && i < s_count; ++i) {
        if (!(i % 8) && shelf_scan_work_interrupted(ctx)) { interrupted = true; break; }
        shelf_cache_entry_t e;
        memset(&e, 0, sizeof(e));
        copy_text(e.path, sizeof(e.path), s_shelf[i].path);
        copy_text(e.name, sizeof(e.name), s_shelf[i].name);
        copy_text(e.author, sizeof(e.author), s_shelf[i].author);
        e.size = s_shelf[i].size;
        e.recent = s_shelf[i].recent;
        e.added = s_shelf[i].added;
        e.chapter = s_shelf[i].chapter;
        e.pct = s_shelf[i].pct;
        e.flags = (uint8_t)((s_shelf[i].is_flash ? 1u : 0u) | (s_shelf[i].has_progress ? 2u : 0u) |
                            (s_shelf[i].favorite ? 4u : 0u));
        sum = (sum ^ shelf_cache_hash(&e, sizeof(e))) * UINT32_C(16777619);
        ok = ok && fwrite(&e, 1, sizeof(e), file) == sizeof(e);
    }
    if (ok && !interrupted) {
        header.checksum = sum;
        ok = fseek(file, 0, SEEK_SET) == 0 && fwrite(&header, 1, sizeof(header), file) == sizeof(header);
    }
    if (fclose(file) != 0) ok = false;
    interrupted = interrupted || shelf_scan_work_interrupted(ctx);
    if (!ok || interrupted) {
        remove(temp);
        if (interrupted) s_shelf_recheck_on_return = true;
        return;
    }
    // 用户2026-11-23：替换前把现有索引留作上一代；新索引改名失败时放回原位，读取失败时开机改读上一代。
    // FAT 改名不覆盖已存在的目标，所以先移走上上代。
    // User 2026-11-23: keep the current index as the previous generation before replacing it; restore it if
    // the new rename fails, and boot from it when the current index is unreadable. FAT rename never
    // overwrites an existing target, so drop the older generation first.
    remove(SHELF_CACHE_PREVIOUS);
    const bool kept = rename(SHELF_CACHE_PATH, SHELF_CACHE_PREVIOUS) == 0;
    if (rename(temp, SHELF_CACHE_PATH) != 0) {
        remove(temp);
        if (kept) (void)rename(SHELF_CACHE_PREVIOUS, SHELF_CACHE_PATH);
    }
}
static bool shelf_cache_load_file(app_ctx_t* ctx, bool background, const char *path) {
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    shelf_cache_header_t header;
    bool ok = fread(&header, 1, sizeof(header), file) == sizeof(header) &&
              header.magic == SHELF_CACHE_MAGIC && header.version == SHELF_CACHE_VERSION &&
              header.count <= SHELF_CACHE_MAX_ENTRIES;
    uint32_t sum = 0;
    bool stale = false;
    int kept = 0;
    if (ok) {
        s_count = 0;
        for (uint32_t i = 0; ok && i < header.count; ++i) {
            if (!(i % 8) && shelf_cache_interrupted(ctx, background)) { ok = false; break; }
            shelf_cache_entry_t e;
            if (fread(&e, 1, sizeof(e), file) != sizeof(e)) { ok = false; break; }
            sum = (sum ^ shelf_cache_hash(&e, sizeof(e))) * UINT32_C(16777619);
            if (!memchr(e.path, 0, sizeof(e.path)) || !memchr(e.name, 0, sizeof(e.name)) ||
                !memchr(e.author, 0, sizeof(e.author)) || !book_file_path_supported(e.path)) {
                stale = true;
                continue;
            }
            if (!shelf_reserve()) { ok = false; break; }
            shelf_entry_t item;
            memset(&item, 0, sizeof(item));
            copy_text(item.path, sizeof(item.path), e.path);
            copy_text(item.name, sizeof(item.name), e.name);
            copy_text(item.author, sizeof(item.author), e.author);
            item.size = e.size;
            item.chapter = e.chapter;
            item.pct = e.pct;
            item.recent = e.recent;
            item.added = e.added;
            item.is_flash = (e.flags & 1u) != 0;
            item.has_progress = (e.flags & 2u) != 0;
            item.favorite = (e.flags & 4u) != 0;
            item.search_match = shelf_search_match(item.name, item.author);
            s_shelf[s_count++] = item;
            ++kept;
        }
    }
    fclose(file);
    if (!ok || (header.count && sum != header.checksum) || !kept) { s_count = 0; return false; }
    shelf_categories_recount();
    sort_shelf(ctx);
    if (s_view == SHELF) shelf_category_restore(ctx);
    s_latest_path[0] = 0;
    char last[BOOK_STORE_PATH_MAX];
    if (book_progress_last_path(last, sizeof(last))) {
        for (int i = 0; i < s_count; ++i)
            if (!strcmp(s_shelf[i].path, last) && !s_shelf[i].removed) {
                copy_text(s_latest_path, sizeof(s_latest_path), last);
                break;
            }
    }
    read_pico_sd_info_t sd = {0};
    (void)read_pico_sd_get_info(&sd);
    s_cache_sd_present = sd.present;
    s_cache_sd_mounted = sd.mounted;
    s_cache_shelf_style = app_settings_shelf_style();
    s_store_revision = book_store_revision();
    s_progress_revision = book_progress_revision();
    s_shelf_cache_valid = true;
    s_shelf_index_preloaded = background;
    ESP_LOGI(TAG, "shelf cache books=%d stale=%d", s_count, (int)stale);
    return true;
}
// 当前索引缺失或校验失败时读上一代；目录核对仍在后台补正增删。触摸让路的中断不改读旧索引。
// Fall back to the previous generation when the current index is missing or invalid; the background
// reconcile still corrects additions and removals. A touch-yield abort never falls back.
static bool shelf_cache_load(app_ctx_t* ctx, bool background) {
    if (shelf_cache_interrupted(ctx, background)) return false;
    if (shelf_cache_load_file(ctx, background, SHELF_CACHE_PATH)) return true;
    if (shelf_cache_interrupted(ctx, background)) return false;
    if (!shelf_cache_load_file(ctx, background, SHELF_CACHE_PREVIOUS)) return false;
    ESP_LOGW(TAG, "shelf cache restored from previous index");
    return true;
}

void app_book_shelf_prefetch_cancel(void) {
    if (s_first_page_warm.generation) {
        // 首页借用的全书库预热：已完成就收取，否则回退游标，下次空闲重新提交。
        // Home-owned library warming: collect a finished book, otherwise rewind for the next idle pass.
        if (s_library_warm.active && s_library_warm.home &&
            !shelf_library_warm_take(s_first_page_warm.generation)) shelf_library_warm_abort();
        for (int row = 0; row < BOOK_GRID_ROWS && row < s_visible_count && s_first_page_warm.pending; ++row) {
            const unsigned bit = 1u << row;
            if (!(s_first_page_warm.pending & bit)) continue;
            (void)shelf_record_prefetch_result(s_first_page_warm.generation, row, row, false, false);
        }
        book_cover_jobs_cancel(s_first_page_warm.generation);
        s_first_page_warm.generation = 0;
        s_first_page_warm.pending = 0;
    }
}
void app_book_shelf_prefetch_reset(void) {
    book_library_invalidate();
    app_book_shelf_prefetch_cancel();
    ++s_shelf_catalog_epoch;
    invalidate_covers();
    s_first_page_warm.next_ms = 0;
    s_shelf_cache_valid = false;
    s_shelf_index_preloaded = false;
    metalio_cover_cache_clear();
    memset(&s_library_warm, 0, sizeof(s_library_warm));
}
void app_book_shelf_prefetch_first(app_ctx_t *ctx) {
    if(s_manage_books)return;
    if (ctx->now_ms < s_first_page_warm.next_ms || pico_boot_recovery() || shelf_warm_interrupted(ctx)) return;
    if (s_first_page_warm.generation && s_library_warm.active && s_library_warm.home) {
        if (!shelf_library_warm_take(s_first_page_warm.generation)) return;
        app_book_shelf_prefetch_cancel();
        s_first_page_warm.next_ms = ctx->now_ms + 25;
        return;
    }
    if (s_first_page_warm.generation) {
        for (int row = 0; row < BOOK_GRID_ROWS; ++row) {
            const unsigned bit = 1u << row;
            if (!(s_first_page_warm.pending & bit)) continue;
            if (shelf_record_prefetch_result(s_first_page_warm.generation, row, row, true, false))
                s_first_page_warm.pending &= ~bit;
        }
        if (s_first_page_warm.pending) return;
        app_book_shelf_prefetch_cancel();
        s_first_page_warm.next_ms = ctx->now_ms + 2000;
        return;
    }
    if (!book_cover_jobs_idle()) return;

    read_pico_sd_info_t sd = {0};
    if (read_pico_sd_get_info(&sd) == ESP_ERR_NOT_FINISHED) return;
    shelf_category_init();
    const unsigned order = app_settings_shelf_order();
    const unsigned style = app_settings_shelf_style();
    const bool same = s_shelf_cache_valid && s_store_revision == book_store_revision() &&
        sd.present == s_cache_sd_present && sd.mounted == s_cache_sd_mounted;
    app_ctx_t shelf_ctx = *ctx;
    if (!same) {
        s_shelf_cache_valid = false;
        s_shelf_index_preloaded = false;
        if (!sd.mounted || !read_pico_sd_io_ready()) {
            s_first_page_warm.next_ms = ctx->now_ms + 1000;
            return;
        }
        s_shelf_order = order;
        s_recent_sort = order == 1 || order == 3;
        if (shelf_cache_load(&shelf_ctx, true)) {
            // 首次进书架时核对旧索引。/ Reconcile the restored catalog on first shelf entry.
            s_shelf_recheck_on_return = true;
        } else {
            // 新卡可以在主页面建立索引，触摸到达时保留旧目录并退出。
            // Build a catalog for a new card on an idle root, and roll back on input.
            const book_view_t previous_view = s_view;
            s_view = SHELF;
            s_background_index_scan = true;
            scan_shelf(&shelf_ctx);
            s_background_index_scan = false;
            s_view = previous_view;
            if (!s_shelf_cache_valid) {
                s_scan_pending = false;
                s_first_page_warm.next_ms = ctx->now_ms + 3000;
                return;
            }
            s_shelf_recheck_on_return = false;
        }
    } else {
        if (s_shelf_order != order || s_cache_shelf_style != style) {
            s_shelf_order = order;
            s_recent_sort = order == 1 || order == 3;
            s_cache_shelf_style = style;
            sort_shelf(&shelf_ctx);
        }
        refresh_cached_progress(&shelf_ctx);
    }
    const book_view_t previous_view = s_view;
    s_view = SHELF;
    const int rows = shelf_rows();
    const bool list = shelf_display_style() == 5;
    for (int row = 0; row < rows && row < s_visible_count && !shelf_warm_interrupted(ctx); ++row) {
        const shelf_entry_t *item = &s_shelf[row];
        if (item->removed || !pico_boot_asset_allowed(item->path)) continue;
        const bool raster_ready = shelf_cover_ram_hit(row, row, false);
        if (raster_ready && (!list || item->chapters_checked)) continue;
        if (!strncmp(item->path, "/sdcard/", 8) && !read_pico_sd_io_ready()) continue;
        const EpdRect image = shelf_cover_image(row);
        book_cover_job_t request = {
            .list = list, .fast = app_settings_main_fast_refresh(), .artwork_only = !shelf_is_txt(item->path),
            .internal_cover = true,
            .metadata_only = raster_ready,
            .with_chapters = list && !item->chapters_checked,
            .width = image.width, .height = image.height, .stride = SHELF_FAST_COVER_STRIDE,
            .contrast = app_settings_system_contrast(), .phase = (image.x & 3) | ((image.y & 3) << 2),
            .x = image.x, .y = image.y,
        };
        copy_text(request.path, sizeof(request.path), item->path);
        copy_text(request.title, sizeof(request.title), item->name);
        copy_text(request.author, sizeof(request.author), item->author);
        if (!s_first_page_warm.generation) s_first_page_warm.generation = book_cover_jobs_begin();
        if (book_cover_jobs_submit(s_first_page_warm.generation, row, &request))
            s_first_page_warm.pending |= 1u << row;
    }
    if (!s_first_page_warm.pending) {
        app_book_shelf_prefetch_cancel();
        // 首页封面已就绪：主页空闲时继续逐本为整个书库写卡缓存。
        // First-page covers are ready: keep warming the whole library on the card while Home is idle.
        unsigned generation = 0;
        if (!s_setup_prefetch_deadline && !app_touch_input_pending(ctx) && shelf_library_warm_submit(0, rows, &generation)) {
            s_library_warm.home = true;
            s_first_page_warm.generation = generation;
        }
    }
    s_view = previous_view;
    if (!s_first_page_warm.generation) s_first_page_warm.next_ms = ctx->now_ms + 2000;
}

void app_book_shelf_prefetch_after_setup(app_ctx_t *ctx) {
    app_ctx_t warm = *ctx;
    warm.touch = NULL;
    s_first_page_warm.next_ms = 0;
    s_setup_prefetch_deadline = esp_timer_get_time() + 1800000;
    read_pico_sd_info_t media;
    while (read_pico_sd_get_info(&media) == ESP_ERR_NOT_FINISHED && !shelf_warm_interrupted(&warm))
        vTaskDelay(1);
    do {
        if (!read_pico_sd_io_ready()) break;
        warm.now_ms = esp_timer_get_time() / 1000;
        app_book_shelf_prefetch_first(&warm);
        if (s_first_page_warm.pending) vTaskDelay(1);
    } while (s_first_page_warm.pending && !shelf_warm_interrupted(&warm));
    s_setup_prefetch_deadline = 0;
}

static void scan_shelf(app_ctx_t* ctx) {
    if (book_library_prepare(shelf_scan_work_interrupted, ctx) == ESP_ERR_NOT_FINISHED) {
        s_scan_pending = true;
        return;
    }
    book_library_mode_t mode=book_library_mode();
    if(!s_import_candidates && !s_manage_books && mode==BOOK_LIBRARY_UNSET && book_library_error()==ESP_OK){
        s_count=s_visible_count=0;s_scan_pending=false;
        s_library_setup_pending=s_view==SHELF;s_shelf_warning[0]=s_message[0]=0;
        return;
    }
    if(book_library_error()!=ESP_OK){
        copy_text(s_shelf_warning,sizeof(s_shelf_warning),"书架列表暂时无法读取，请在管理页点重新扫描");
        s_scan_pending=false;return;
    }
    const uint32_t progress_revision=book_progress_revision();
    shelf_category_init();
    shelf_entry_t *previous = s_shelf;
    size_t previous_capacity = s_shelf_capacity;
    int previous_count = s_count, previous_visible = s_visible_count;
    const int previous_first = ctx->leaf * shelf_rows();
    int previous_categories = s_category_count;
    bool previous_available[SHELF_CATEGORY_LIMIT];
    char previous_message[sizeof(s_message)];
    char previous_warning[sizeof(s_shelf_warning)];
    s_shelf_scan_cancelled = false;
    // 空书架首扫也可中断，导航不必等待整目录扫描结束。
    // The first scan of an empty shelf yields too: navigation never waits for the whole catalog.
    s_shelf_scan_yield_to_touch = s_background_index_scan || s_view == SHELF;
    if (s_shelf_scan_yield_to_touch) {
        for (int i = 0; i < previous_categories; ++i) previous_available[i] = s_categories[i].available;
        memcpy(previous_message, s_message, sizeof(previous_message));
        memcpy(previous_warning, s_shelf_warning, sizeof(previous_warning));
        s_shelf = NULL;
        s_shelf_capacity = 0;
    }
    for (int i=2;i<s_category_count;++i) s_categories[i].available=false;
    s_count = 0;
    s_visible_count = 0;
    s_message[0] = 0;
    s_shelf_warning[0] = 0;
    // 内置分区每次启动都必须重新挂载；已有文件不会因此格式化。
    // Flash mounts on each boot; existing files are not formatted by that mount.
    book_store_root_t roots[BOOK_STORE_ROOT_MAX];
    int n = 0;
    esp_err_t root_err = book_store_roots(roots, &n);
    unsigned source_errors = book_store_root_errors();
    const bool card_only = s_import_candidates || s_manage_books;
    if (card_only) source_errors &= BOOK_STORE_ROOT_ERROR_CARD;
    bool card_available = false;
    bool truncated = false, unreadable = root_err != ESP_OK, skipped = false;
    nvs_handle_t favorites = 0;
    nvs_handle_t hidden = 0;
    (void)nvs_open("rp_favs", NVS_READONLY, &favorites);
    (void)nvs_open(SHELF_HIDDEN_NS, NVS_READONLY, &hidden);
    for (int i = 0; i < n; ++i) {
        if((s_import_candidates||s_manage_books)&&(roots[i].is_flash||strcmp(roots[i].path,app_settings_books_dir())))continue;
        if (!roots[i].is_flash) card_available = true;
        if (shelf_scan_interrupted(ctx)) break;
        scan_shelf_dir(ctx, (s_manage_books||s_import_candidates)?books_directory_current():roots[i].path, roots[i].is_flash, favorites, hidden,
                       &truncated, &unreadable, &skipped);
    }
    if (card_only && !card_available) source_errors |= BOOK_STORE_ROOT_ERROR_CARD;
    if (ctx->request_app
        && !s_shelf_scan_yield_to_touch
    ) {
        if (favorites) nvs_close(favorites);
        if (hidden) nvs_close(hidden);
        s_shelf_cache_valid = false; s_scan_pending = true;
        return;
    }
    // 同路径重新出现也先完成旧清理，避免新阅读进度被后续重试擦掉。
    // Finish old cleanup even if the path reappears, before new reading can create progress.
    for (delete_retry_t* p = s_delete_retries; p; p = p->next) {
        if(s_manage_books){const char *dir=books_directory_current(),*base=strrchr(p->entry.path,'/');if(!base||(size_t)(base-p->entry.path)!=strlen(dir)||strncmp(p->entry.path,dir,strlen(dir)))continue;}
        int i = 0;
        while (i < s_count && strcmp(s_shelf[i].path, p->entry.path)) ++i;
        if (i == s_count) {
            if (!shelf_reserve()) { truncated = true; continue; }
            ++s_count;
        }
        s_shelf[i] = p->entry;
        s_shelf[i].selected = false;
        s_shelf[i].search_match = s_manage_books ? read_pico_search_match(p->entry.name, s_query)
            : shelf_search_match(p->entry.name, p->entry.author);
    }
    if (favorites) nvs_close(favorites);
    if (hidden) nvs_close(hidden);
    // 补齐书根目录之外读过的书；显式移出书架的除外。
    // Backfill books read outside the roots, minus the ones removed from the shelf.
    const bool progress_loaded = (!shelf_scan_interrupted(ctx) && (s_import_candidates||shelf_progress_load(ctx)));
    bool backfill_truncated = false;
    if (progress_loaded && !s_import_candidates && !s_manage_books) {
        (void)shelf_backfill_read_books(ctx, &backfill_truncated);
        if (!shelf_scan_interrupted(ctx)) shelf_added_load(ctx);
    }
    if (s_shelf_scan_yield_to_touch) {
        bool interrupted = !progress_loaded || shelf_scan_interrupted(ctx) || truncated;
        s_shelf_scan_yield_to_touch = false;
        if (interrupted) {
            free(s_shelf);
            s_shelf = previous;
            s_shelf_capacity = previous_capacity;
            s_count = previous_count;
            s_visible_count = previous_visible;
            s_category_count = previous_categories;
            for (int i = 0; i < previous_categories; ++i) s_categories[i].available = previous_available[i];
            memcpy(s_message, previous_message, sizeof(s_message));
            memcpy(s_shelf_warning, previous_warning, sizeof(s_shelf_warning));
            s_scan_pending = !truncated;
            s_shelf_input_ms = esp_timer_get_time() / 1000;
            if (truncated) copy_text(s_shelf_warning, sizeof(s_shelf_warning), "内存不足，保留已加载书架");
            return;
        }
    }
    else {
        previous = NULL;
        if (!progress_loaded) { s_shelf_cache_valid = false; s_scan_pending = true; return; }
    }
    truncated |= backfill_truncated;
    shelf_categories_recount();
    sort_shelf(ctx);
    if (s_view==SHELF) shelf_category_restore(ctx);
    if (previous) {
        const int rows = shelf_rows();
        for (int row = 0; row < rows && ctx->leaf * rows + row < s_visible_count; ++row) {
            shelf_entry_t *item = &s_shelf[ctx->leaf * rows + row];
            for (int old = previous_first; old < previous_visible && old < previous_first + rows; ++old) {
                const shelf_entry_t *entry = &previous[old];
                if (entry->cover_identity_known && entry->size == item->size &&
                    entry->modified == item->modified && !strcmp(entry->path, item->path)) {
                    item->chapters = entry->chapters;
                    item->chapters_checked = entry->chapters_checked;
                    break;
                }
            }
        }
        free(previous);
    }
    s_latest_path[0] = 0;
    char last_path[BOOK_STORE_PATH_MAX];
    if (book_progress_last_path(last_path, sizeof(last_path))) {
        for (int i = 0; i < s_count; ++i) {
            if (!strcmp(s_shelf[i].path, last_path) && !s_shelf[i].removed) {
                copy_text(s_latest_path, sizeof(s_latest_path), last_path);
                break;
            }
        }
    }
    if (truncated) snprintf(s_shelf_warning, sizeof(s_shelf_warning), "内存不足，仅列 %d 本；释放后重扫", s_count);
    else if (source_errors & BOOK_STORE_ROOT_ERROR_CARD)
        copy_text(s_shelf_warning, sizeof(s_shelf_warning), "TF 书目录暂不可用，请检查存储卡");
    else if (unreadable)
        copy_text(s_shelf_warning, sizeof(s_shelf_warning), "部分图书目录读取失败，请检查存储后重试");
    else if (source_errors & BOOK_STORE_ROOT_ERROR_FLASH)
        copy_text(s_shelf_warning, sizeof(s_shelf_warning), card_available ?
                  "内置存储暂不可用，TF 书籍仍可使用" : "内置存储暂不可用，原数据已保留");
    else if (skipped) copy_text(s_shelf_warning, sizeof(s_shelf_warning), "部分文件过大或名称过长，未列入");
    else if (s_pending_invalidated) copy_text(s_shelf_warning, sizeof(s_shelf_warning), "图书已更新，旧待保存进度已作废");
    if (!s_count && !unreadable && !truncated) copy_text(s_message, sizeof(s_message), "暂无图书，请传入 TXT 或 EPUB");
    read_pico_sd_info_t cache_sd = {0};
    read_pico_sd_get_info(&cache_sd);
    s_cache_sd_present = cache_sd.present;
    s_cache_sd_mounted = cache_sd.mounted;
    s_cache_shelf_style = app_settings_shelf_style();
    s_store_revision = book_store_revision();
    s_progress_revision = progress_revision;
    // 内置来源不可用不否定已扫描的TF目录，但不完整结果不能覆盖原书架名册或磁盘索引。
    // Keep the usable TF catalog in RAM; an incomplete source set must not replace enrollment or the disk index.
    s_shelf_cache_valid = !unreadable && !truncated && !(source_errors & BOOK_STORE_ROOT_ERROR_CARD);
    const bool complete = s_shelf_cache_valid && !source_errors;
    if(complete&&!s_import_candidates&&!s_manage_books&&book_library_mode()==BOOK_LIBRARY_ALL){
        esp_err_t error=book_library_begin_snapshot();
        for (int i = 0; error == ESP_OK && i < s_count; ++i) {
            error = !(i % 8) && shelf_scan_work_interrupted(ctx) ?
                ESP_ERR_NOT_FINISHED : book_library_add(s_shelf[i].path);
        }
        if (error == ESP_OK) error = book_library_commit_interruptible(shelf_scan_work_interrupted, ctx);
        if (error != ESP_OK) {
            book_library_abort();
            if (error == ESP_ERR_NOT_FINISHED) {
                s_shelf_recheck_on_return = true;
                return;
            }
            copy_text(s_shelf_warning, sizeof(s_shelf_warning), "书架列表保存失败，请重新扫描");
        }
    }

    s_shelf_index_preloaded = false;
    // 扫描完成后更新位置索引，下次开机先按索引上屏。
    // Refresh the position index after a complete scan so the next boot can paint from it first.
    if (complete && !s_import_candidates && !s_manage_books) shelf_cache_save(ctx);
    ESP_LOGI(TAG, "shelf books=%d roots=%d source_errors=0x%x directory_error=%d", s_count, n,
             source_errors, (int)unreadable);
}

static book_shelf_page_key_t shelf_visible_frame_key(const app_ctx_t *ctx) {
    book_shelf_page_key_t key;
    book_shelf_page_key_init(&key);
    const int header[] = {ctx->leaf, s_visible_count, s_category_selected};
    book_shelf_page_key_add(&key, header, sizeof(header));
    book_shelf_page_key_add(&key, s_message, strlen(s_message) + 1);
    book_shelf_page_key_add(&key, s_shelf_warning, strlen(s_shelf_warning) + 1);
    const int rows = shelf_rows();
    for (int row = 0; row < rows && ctx->leaf * rows + row < s_visible_count; ++row) {
        const shelf_entry_t *item = &s_shelf[ctx->leaf * rows + row];
        book_shelf_page_key_add(&key, item->path, strlen(item->path) + 1);
        book_shelf_page_key_add(&key, item->name, strlen(item->name) + 1);
        book_shelf_page_key_add(&key, item->author, strlen(item->author) + 1);
        const int64_t fields[] = {item->size, item->modified, item->favorite, item->removed,
            item->has_progress, item->pct, item->chapters, item->chapters_checked};
        book_shelf_page_key_add(&key, fields, sizeof(fields));
    }
    return key;
}

static void refresh_cached_progress(app_ctx_t* ctx) {
    if (read_pico_sd_space_busy()) {
        s_scan_pending = true;
        return;
    }
    const uint32_t revision=book_progress_revision();
    if(s_progress_revision==revision){if(s_view==SHELF)shelf_category_restore(ctx);return;}
    s_progress_revision=revision;
    // 目录没变也要补一次：阅读只写进度，不改存储版本，否则刚读完的书不会出现。
    // Backfill even when the listing is unchanged: reading writes progress and never bumps the
    // store revision, so a freshly read book would otherwise stay invisible until a manual rescan.
    const bool added = shelf_backfill_read_books(NULL, NULL);
    if (added) shelf_added_load(NULL);
    bool recent_changed = false,progress_changed=false;
    char latest[BOOK_STORE_PATH_MAX];
    if (book_progress_last_path(latest, sizeof(latest))) {
        for (int i = 0; i < s_count; ++i) {
            shelf_entry_t *item = &s_shelf[i];
            if (strcmp(item->path, latest) || item->removed) continue;
            book_progress_t progress;
            unsigned prior_pct=item->has_progress?item->pct:0;bool prior_has=item->has_progress;
            item->has_progress = book_progress_load(item->path, item->size, &progress);
            uint32_t next_recent=item->has_progress?progress.last_open_s:0;
            recent_changed=item->recent!=next_recent;
            item->pct = item->has_progress ? progress.pct : 0;
            progress_changed=prior_has!=item->has_progress||prior_pct!=item->pct;
            item->chapter = item->has_progress ? progress.chapter : 0;
            item->chapters_checked=false;s_chapters_started=false;
            item->recent = next_recent;
            copy_text(s_latest_path, sizeof(s_latest_path), latest);
            break;
        }
    }
    // 新增条目重算可见列表；最近阅读和进度排序随对应字段变化重排。
    // Recompute added entries, and re-sort recent/progress orders when their field changes.
    if (added || (s_recent_sort && recent_changed) || (shelf_order_mode()==3&&progress_changed)) { shelf_categories_recount(); sort_shelf(ctx); }
    if (s_view==SHELF) shelf_category_restore(ctx);
}
static void return_to_cached_shelf(app_ctx_t* ctx) {
    if (s_shelf_recheck_on_return) {
        s_shelf_recheck_on_return = false;
        s_scan_pending = true;
        s_shelf_input_ms = s_poll_ms = ctx->now_ms;
    }
    if (s_shelf_cache_valid && s_store_revision == book_store_revision()) refresh_cached_progress(ctx);
    else if (s_visible_count > 0) {
        shelf_category_restore(ctx);
        s_scan_pending = true;
        s_shelf_input_ms = s_poll_ms = ctx->now_ms;
    }
    else scan_shelf(ctx);
}

#if !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
static void manage_apply(app_ctx_t* ctx) {
    if (!strcmp(s_path, s_managed.path)) free_book();
    esp_err_t err;
    if (s_delete_confirm && !s_file_removed) {
        delete_retry_t* retry = delete_retry_reserve(&s_managed);
        if (!retry) {
            copy_text(s_manage_message, sizeof(s_manage_message), "内存不足，无法保留删除重试记录");
            s_clear_confirm = false;
            return;
        }
        bool removed = false;
        if (!strncmp(s_managed.path, "/sdcard/", 8)) app_files_counts_changed();
        err = book_store_delete(s_managed.path, &removed);
        if (removed) {
            retry->entry.removed = true;
            s_file_removed = true;
            pending_discard(s_managed.path);
            book_store_notify_changed();
            s_store_revision = book_store_revision();
            for (int i = 0; i < s_count; ++i) if (!strcmp(s_shelf[i].path, s_managed.path)) s_shelf[i].removed = true;
        } else delete_retry_discard(s_managed.path);
    } else {
        pending_discard(s_managed.path);
        err = book_progress_forget(s_managed.path);
    }
    s_clear_confirm = false;
    if (err != ESP_OK) {
        copy_text(s_manage_message, sizeof(s_manage_message), s_file_removed ?
                  "文件已删除，进度清理失败，请重试" : s_delete_confirm ?
                  "文件删除失败，请检查存储后重试" : "进度清理失败，请重新尝试");
        return;
    }
    delete_retry_discard(s_managed.path);
    s_view = SHELF;
    int write = 0, leaf = ctx->leaf;
    for (int i = 0; i < s_count; ++i) {
        if (!strcmp(s_shelf[i].path, s_managed.path)) {
            if (s_file_removed) continue;
            s_shelf[i].has_progress = false; s_shelf[i].pct = 0; s_shelf[i].chapter = 0; s_shelf[i].recent = 0;
        }
        s_shelf[write++] = s_shelf[i];
    }
    s_count = write;
    sort_shelf(ctx);
    ctx->leaf = leaf < leaves() ? leaf : leaves() - 1;
}

/* ---- 输入与生命周期 / Input and lifecycle ---- */

static bool reader_turn_chrome(app_ctx_t *ctx) {
    (void)ctx;
    bool changed=s_reader_panel!=READER_PANEL_NONE;
    s_reader_panel=READER_PANEL_NONE;s_reader_slider=-1;
    if(changed){invalidate_prep();s_reader_text_frame=false;}
    return changed;
}
static app_redraw_t turn_page(app_ctx_t* ctx, int dir) {
    if(!s_rc_auto_turning)rc_pause_auto();
    if (!s_text || s_clear_confirm) return APP_REDRAW_NONE;
    reader_zoom_reset();
#ifdef KIIKO_TURN_TIMING
    tt_begin(dir);
#endif
    // 页面图片表可能随跨章加载替换，旧页资格以实际成功显示的画面为准。
    // Chapter loads may replace the image table; the old-page eligibility comes from the displayed frame.
    bool from_text_frame = s_reader_text_frame;
    bool changed = true;
    if (dir < 0) { if (s_back_turns < 2) ++s_back_turns; }
    else s_back_turns = 0;
    if (dir > 0 && s_page + 1 < book_layout_page_count()) ++s_page;
    else if (dir < 0 && s_page) --s_page;
    else if ((dir > 0 && s_part_more) || (dir < 0 && s_part_base)) {
        bool part_ok;
        if (dir < 0 && book_kind() == BOOK_KIND_EPUB && s_part_begin > 0) {
            TT_SPAN(load, part_ok = load_chapter_at(ctx, s_chapter, 0, true, NULL, s_part_begin - 1));
        } else {
            size_t destination = dir > 0 ? s_part_base + s_text_len + 1 : s_part_base - 1;
            TT_SPAN(load, part_ok = load_chapter(ctx, s_chapter, destination, false));
        }
        if (!part_ok) {
            copy_text(s_reader_notice, sizeof(s_reader_notice), "本段加载失败，可重试");
            s_reader_notice_until = ctx->now_ms + 2200;
            return APP_REDRAW_PAGE;
        }
    }
    else if (dir > 0 && s_chapter + 1 < book_chapter_count()) {
        TT_SPAN(save, save_progress());
        TT_SPAN(load, changed = load_chapter(ctx, s_chapter + 1, 0, false));
    }
    else if (dir < 0 && s_chapter) {
        TT_SPAN(save, save_progress());
        TT_SPAN(load, changed = load_chapter(ctx, s_chapter - 1, 0, true));
    }
    else return reader_turn_chrome(ctx) ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
    if (!changed) { set_reader_view(s_text ? TOC : SHELF); ctx->leaf = s_text ? book_toc_open(current_toc_position()) : 0; return APP_REDRAW_PAGE; }
    skip_hidden_image_pages(ctx, dir);
    if (!s_text) { s_view = SHELF; return APP_REDRAW_PAGE; }
    // 翻页保留当前模式和目标位置，只有切换沉浸才重排。
    // Turns retain mode and destination; only an explicit immersive toggle reflows text.
    bool chrome_changed = reader_turn_chrome(ctx);
    if (!s_text) return APP_REDRAW_PAGE;
    s_jump_offset = SIZE_MAX;
    s_last_turn_ms = s_stats_activity_ms = ctx->now_ms;
    ticket_count_turn();
    uint8_t full_pages = app_settings_reader_full_pages();
    if (full_pages) ++s_turns;
    else s_turns = 0;
    s_reader_cleanup = full_pages > 0 && s_turns >= full_pages;
    if (s_reader_cleanup) s_turns = 0;
    if (s_unsaved < 8) ++s_unsaved;
    if (s_unsaved >= 8 && !s_save_failed) {
        if (s_save_due && s_save_due_turns >= 8) TT_SPAN(save, save_progress());
        else {
            s_save_due = true;
            if (s_save_due_turns < UINT8_MAX) ++s_save_due_turns;
        }
    }
    ESP_LOGI(TAG, "turn chapter=%u page=%u/%u pct=%u", (unsigned)s_chapter, (unsigned)s_page + 1, (unsigned)book_layout_page_count(), percent(s_page));
    // 预渲染未命中时也使用 GL16；到达设定页数后在本次翻页整屏全刷。
    // A cache miss still uses GL16; the selected turn count triggers a full-screen refresh on this turn.
    app_redraw_t redraw = paint_reading(ctx, MODE_GL16);
    const bool with_background = app_settings_book_background_path()[0] != 0;
    s_reader_turn_pending = !chrome_changed && redraw == APP_REDRAW_AREA &&
        (with_background || reader_image_slots(s_page) == 0);
    s_water_turn_pending = s_reader_turn_pending && !s_reader_cleanup &&
        app_settings_reader_turn_effect() == 1 && (with_background || from_text_frame);
    s_water_turn_dir = dir > 0 ? E0470_TURN_RTL : E0470_TURN_LTR;
    TT_STAMP(turn_end);
    return chrome_changed ? APP_REDRAW_PAGE : redraw;
}
static app_redraw_t resize_text(app_ctx_t* ctx, int dir) {
    int next = s_px + dir * BOOK_PX_STEP;
    if (next < BOOK_PX_MIN || next > BOOK_PX_MAX) return APP_REDRAW_NONE;
    size_t off = book_layout_page_start_offset(s_page);
    lock_draw();
    invalidate_prep();
    int old = s_px;
    if (!book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), next)) {
        bool restored = book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), old);
        unlock_draw();
        if (!restored) {
            free_book();
            s_view = SHELF;
            copy_text(s_message, sizeof(s_message), "排版失败，请重新扫描并打开图书");
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    s_px = next;
    s_page = book_layout_page_for_offset(off);
    unlock_draw();
    app_settings_set_book_px(s_px);
    save_progress();
    return paint_reading(ctx, MODE_DU);
}

static app_redraw_t apply_reader_layout(app_ctx_t* ctx, int next_px, int next_line, int next_para,
                                        uint32_t edges) {
    if (next_px < BOOK_PX_MIN || next_px > BOOK_PX_MAX ||
        next_line < BOOK_READER_LINE_MIN || next_line > BOOK_READER_LINE_MAX ||
        app_settings_book_paragraph_value(app_settings_book_paragraph_level(next_para)) != next_para) return APP_REDRAW_NONE;
    if (next_px == s_px && edges == s_reader_edges && next_line == app_settings_book_line_spacing() &&
        next_para == app_settings_book_paragraph_spacing()) return APP_REDRAW_NONE;
    size_t off = book_layout_page_start_offset(s_page);
    int old_px = s_px;
    const bool size_changed = next_px != old_px;
    const int64_t size_start = size_changed ? esp_timer_get_time() : 0;
    uint32_t old_edges = s_reader_edges;
    int old_line = app_settings_book_line_spacing();
    int old_para = app_settings_book_paragraph_spacing();
    lock_draw();
    invalidate_prep();
    s_px = next_px;
    s_reader_edges = edges;
    s_line_spacing = next_line;
    book_layout_set_spacing(next_line, next_para);
    // 正文带随字号与边距变了，题头的预留跟着重算。
    // The body band moved with the size and margin, so the heading's reservation follows.
    refresh_chapter_lead();
    bool ok = book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    if (ok) ok = app_settings_try_book_layout_edges(next_px, next_line, next_para, edges);
    if (ok) s_page = book_layout_page_for_offset(off);
    else {
        s_px = old_px;
        s_reader_edges = old_edges;
        s_line_spacing = old_line;
        book_layout_set_spacing(old_line, old_para);
        refresh_chapter_lead();
        (void)book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    }
    unlock_draw();
    if (!ok) return APP_REDRAW_NONE;
    if (size_changed || s_reader_panel == READER_PANEL_MARGINS) {
        // 先提交新字号，空闲时再写进度。离开阅读和锁屏仍会立即保存。/ Show the new size first; save on idle or immediately on exit/lock.
        s_size_save_after_ms = esp_timer_get_time() / 1000 + BOOK_SAVE_IDLE_MS;
        if (size_changed && !ctx->request_app && s_reader_panel == READER_PANEL_FONT_SETTINGS &&
            s_presented_view == READING && reader_settings_panel(s_presented_panel)) {
            s_size_present_start_us = size_start;
        }
    } else save_progress();
    return APP_REDRAW_PAGE;
}

static app_redraw_t apply_reader_typography(app_ctx_t* ctx, int tracking_index) {
    (void)ctx;
    if (!s_text || tracking_index < 0 || tracking_index >= APP_BOOK_TRACK_COUNT)
        return APP_REDRAW_NONE;
    int old_index = app_settings_book_tracking();
    if (tracking_index == old_index) return APP_REDRAW_NONE;
    size_t off = book_layout_page_start_offset(s_page);
    lock_draw();
    invalidate_prep();
    book_layout_set_typography((tracking_index + APP_BOOK_TRACK_MIN));
    bool ok = book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count,
                                       body_rect_for_tracking(tracking_index), s_px);
    if (ok) s_page = book_layout_page_for_offset(off);
    else {
        book_layout_set_typography(old_index + APP_BOOK_TRACK_MIN);
        (void)book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    }
    unlock_draw();
    if (!ok) return APP_REDRAW_NONE;
    app_settings_set_book_tracking((uint8_t)tracking_index);
    save_progress();
    return APP_REDRAW_PAGE;
}

static app_redraw_t apply_reader_indent(app_ctx_t* ctx, int em, int adjustment) {
    (void)ctx;
    if (!s_text || em < 0 || em > 3 || adjustment < -100 || adjustment > 100 ||
        (em == app_settings_book_indent() && adjustment == app_settings_book_indent_adjust()))
        return APP_REDRAW_NONE;
    size_t off = book_layout_page_start_offset(s_page);
    uint8_t old_em = app_settings_book_indent();
    int old_adjustment = app_settings_book_indent_adjust();
    lock_draw();
    invalidate_prep();
    book_layout_set_first_line_indent((unsigned)em);
    book_layout_set_first_line_indent_adjust(adjustment);
    bool ok = book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    if (ok) s_page = book_layout_page_for_offset(off);
    else {
        book_layout_set_first_line_indent(old_em);
        book_layout_set_first_line_indent_adjust(old_adjustment);
        (void)book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    }
    unlock_draw();
    if (!ok) return APP_REDRAW_NONE;
    app_settings_set_book_indent((uint8_t)em);
    app_settings_set_book_indent_adjust((int8_t)adjustment);
    save_progress();
    return APP_REDRAW_PAGE;
}

static app_redraw_t reader_indent_finish(app_ctx_t *ctx,bool commit) {
    int value=s_indent_hold.value;
    bool valid=commit&&!s_indent_hold.cancelled;
    reader_indent_hold_cancel();
    if(valid){
        app_redraw_t redraw=apply_reader_indent(ctx,app_settings_book_indent(),value);
        if(redraw!=APP_REDRAW_NONE)return redraw;
    }
    return reader_indent_feedback(ctx);
}
static app_redraw_t reader_indent_gesture(app_ctx_t *ctx,const ui_gesture_event_t *ev,bool *handled) {
    *handled=false;
    if(s_view!=READING||s_reader_panel!=READER_PANEL_LAYOUT_SETTINGS||s_clear_confirm){reader_indent_hold_cancel();return APP_REDRAW_NONE;}
    if(ev->type==UI_GESTURE_PRESS){
        reader_indent_hold_cancel();int control=indent_adjust_hit(ev->x0,ev->y0);
        if(control<0||ctx->consumed||ctx->now_ms<0)return APP_REDRAW_NONE;
        s_indent_hold.active=true;s_indent_hold.control=control;s_indent_hold.value=app_settings_book_indent_adjust();
        s_indent_hold.last_ms=ctx->now_ms;s_indent_hold.next_ms=ctx->now_ms+UI_LONG_PRESS_MS;
        s_reader_tap.pending=false;s_pressed_control=-1;*handled=true;
        return reader_indent_feedback(ctx);
    }
    if(!s_indent_hold.active)return APP_REDRAW_NONE;
    *handled=true;
    bool inside=indent_adjust_hit(ev->x,ev->y)==s_indent_hold.control;
    if(ctx->consumed||!inside||ctx->now_ms<s_indent_hold.last_ms){
        s_indent_hold.cancelled=true;
        if(ev->type==UI_GESTURE_TAP||ev->type==UI_GESTURE_CANCEL||ctx->released)return reader_indent_finish(ctx,false);
        return reader_indent_feedback(ctx);
    }
    if(ev->type==UI_GESTURE_TAP){
        if(!s_indent_hold.repeated){
            int next=s_indent_hold.control==1?0:s_indent_hold.value+(s_indent_hold.control==0?-1:1);
            s_indent_hold.value=next<-100?-100:next>100?100:next;
        }
        return reader_indent_finish(ctx,true);
    }
    if(ev->type==UI_GESTURE_CANCEL){
        bool released=ctx->released&&ctx->touch&&!ctx->touch->touched;
        return reader_indent_finish(ctx,released);
    }
    if(ev->type==UI_GESTURE_SWIPE_L||ev->type==UI_GESTURE_SWIPE_R||ev->type==UI_GESTURE_SWIPE_U||ev->type==UI_GESTURE_SWIPE_D)return reader_indent_finish(ctx,false);
    return APP_REDRAW_NONE;
}
static app_redraw_t reader_indent_hold_tick(app_ctx_t *ctx) {
    if(!s_indent_hold.active)return APP_REDRAW_NONE;
    if(s_view!=READING||s_reader_panel!=READER_PANEL_LAYOUT_SETTINGS||s_clear_confirm||ctx->request_app||ctx->request_menu||ctx->request_return){reader_indent_hold_cancel();return APP_REDRAW_NONE;}
    if(s_indent_hold.cancelled)return APP_REDRAW_NONE;
    bool held=!ctx->released&&ctx->touch&&ctx->touch->touched&&ctx->touch->count==1;
    if(!held||ctx->now_ms<s_indent_hold.last_ms||indent_adjust_hit(ctx->touch->x,ctx->touch->y)!=s_indent_hold.control){
        s_indent_hold.cancelled=true;return reader_indent_feedback(ctx);
    }
    if(ctx->consumed)return APP_REDRAW_NONE;
    s_indent_hold.last_ms=ctx->now_ms;
    if(s_indent_hold.control==1||ctx->now_ms<s_indent_hold.next_ms)return APP_REDRAW_NONE;
    // 推屏慢时不补发跳变，每次仍只改1px；重排和NVS写入留到松手。
    // Never catch up after slow output: retain 1px steps and defer reflow/NVS writes until release.
    s_indent_hold.next_ms=ctx->now_ms+120;s_indent_hold.repeated=true;
    int next=s_indent_hold.value+(s_indent_hold.control==0?-1:1);
    if(next<-100||next>100)return APP_REDRAW_NONE;
    s_indent_hold.value=next;ctx->user_activity=true;
    return reader_indent_feedback(ctx);
}

static app_redraw_t apply_reader_layout_preset(app_ctx_t *ctx, const app_book_layout_preset_t *p) {
    if (!s_text || !p || !p->valid) return APP_REDRAW_NONE;
    const size_t off = book_layout_page_start_offset(s_page);
    const int old_px = s_px, old_line = s_line_spacing;
    const int old_para = app_settings_book_paragraph_spacing();
    const uint32_t old_edges = s_reader_edges;
    const int old_track = (int)app_settings_book_tracking();
    const unsigned old_indent = app_settings_book_indent();
    const int old_indent_adj = app_settings_book_indent_adjust();
    const unsigned old_rule = app_settings_book_reading_line();
    const bool old_rule_full = app_settings_book_reading_line_full();
    const int old_rule_off = app_settings_book_reading_line_offset();
    const app_book_theme_t old_theme = app_settings_book_theme();
    if (!app_settings_apply_book_layout_values(p)) {
        copy_text(s_reader_notice, sizeof(s_reader_notice), "预设应用失败，请重试");
        s_reader_notice_until = ctx->now_ms + 1800;
        return APP_REDRAW_PAGE;
    }
    lock_draw();
    invalidate_prep();
    s_px = p->px;
    s_reader_edges = p->edges;
    s_line_spacing = p->line;
    reader_background_geometry(app_settings_book_background_path()[0] != 0);
    if (!app_settings_book_background_path()[0]) ui_reader_background_release();
    book_layout_set_spacing(p->line, p->para);
    book_layout_set_typography((int)p->tracking + APP_BOOK_TRACK_MIN);
    book_layout_set_first_line_indent(p->indent);
    book_layout_set_first_line_indent_adjust(p->indent_adjust);
    book_layout_set_reading_line(p->reading_line);
    book_layout_set_reading_line_full(p->reading_line_full != 0);
    book_layout_set_reading_line_offset(p->reading_line_offset);
    refresh_chapter_lead();
    bool ok = book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    if (ok) {
        s_page = book_layout_page_for_offset(off);
    } else {
        s_px = old_px; s_reader_edges = old_edges; s_line_spacing = old_line;
        (void)app_settings_try_book_layout_edges((uint8_t)old_px, old_line, old_para, old_edges);
        app_settings_set_book_tracking((uint8_t)old_track);
        app_settings_set_book_indent((uint8_t)old_indent);
        app_settings_set_book_indent_adjust((int8_t)old_indent_adj);
        app_settings_set_book_reading_line((uint8_t)old_rule);
        (void)app_settings_set_book_reading_line_full(old_rule_full);
        app_settings_set_book_reading_line_offset((int8_t)old_rule_off);
        (void)app_settings_set_book_theme(old_theme);
        book_layout_set_spacing(old_line, old_para);
        book_layout_set_typography(old_track + APP_BOOK_TRACK_MIN);
        book_layout_set_first_line_indent(old_indent);
        book_layout_set_first_line_indent_adjust(old_indent_adj);
        book_layout_set_reading_line(old_rule);
        book_layout_set_reading_line_full(old_rule_full);
        book_layout_set_reading_line_offset(old_rule_off);
        refresh_chapter_lead();
        (void)book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    }
    unlock_draw();
    if (!ok) {
        copy_text(s_reader_notice, sizeof(s_reader_notice), "排版失败，已保留原设置");
        s_reader_notice_until = ctx->now_ms + 1800;
        return APP_REDRAW_PAGE;
    }
    save_progress();
    s_preset_confirm_slot = -1;
    s_preset_confirm_kind = 0;
    return APP_REDRAW_FULL;
}

static app_redraw_t reader_manual_refresh(app_ctx_t* ctx) {
    (void)ctx;
    if (!s_text) return APP_REDRAW_NONE;
    s_reader_panel = READER_PANEL_NONE;
    s_reader_slider = -1;
    s_reader_footer_pending = s_reader_image_refresh_pending = false;
    s_water_turn_pending = s_reader_cleanup = false;
    s_du_count = s_turns = 0;
    invalidate_prep();
    return APP_REDRAW_FULL;
}

static app_redraw_t apply_reader_option(app_ctx_t* ctx, int kind) {
    (void)ctx;
    if (kind == 0) {
        app_settings_set_reader_power_turn(!app_settings_reader_power_turn());
#if KIIKO_S31_SINGLE_READER
        ui_s31_switch_feedback(app_settings_reader_power_turn());
#endif
        return APP_REDRAW_PAGE;
    }
    if (!s_text || kind < 2 || kind > 4) return APP_REDRAW_NONE;
    const bool immersive_before = reader_immersive();
    const bool previous = kind == 2 ? app_settings_reader_hide_images() :
        kind == 3 ? app_settings_book_vertical() : s_reader_fullscreen;
    // 沉浸样式决定固定正文区域，工具栏显示期间修改也须重排并保留锚点。
    // Immersion defines the stable body, so changing it with tools visible also reflows at the anchor.
    // 重新开启插图时，先补齐尺寸；文件读取必须在绘制锁外。
    // Probe missing dimensions before re-enabling images, outside the drawing lock.
    if (kind == 2 && previous) for (size_t i = 0; i < s_block_count; ++i) {
        blk_t *block = &s_blocks[i];
        if (block->image < 0 || (size_t)block->image >= s_image_count ||
            (block->image_width && block->image_height)) continue;
        unsigned width = 0, height = 0;
        if (book_chapter_image_dimensions(s_chapter, s_images[block->image], &width, &height) == ESP_OK) {
            block->image_width = width; block->image_height = height;
        }
        vTaskDelay(1);
    }
    lock_draw();
    size_t off = book_layout_page_start_offset(s_page);
    invalidate_prep();
    if (kind == 2) {
        app_settings_set_reader_hide_images(!previous);
        book_layout_set_images_visible(previous);
    } else if (kind == 4) {
#if !KIIKO_S31_SINGLE_READER
        s_reader_fullscreen = !previous;
#endif
    } else {
        // 竖排要重排整章：列序自右向左，页界和插图分页都跟着变。
        // Vertical setting re-typesets the chapter: column order runs right to left and both the
        // page boundaries and illustration pagination follow it.
        app_settings_set_book_vertical(!previous);
        if (app_settings_book_vertical() == previous) {
            unlock_draw();
            return APP_REDRAW_NONE;
        }
        book_layout_set_vertical(!previous);
    }
    // 模式变了，题头预留也跟着换轴：竖排留右侧列宽、横排留顶部行高。
    // The mode changed, so the heading's reservation changes axis too: columns to the right
    // vertically, rows at the top horizontally.
    apply_chapter_lead(s_chapter_heading_title, s_chapter_heading_label, s_chapter_lead_skip,
                       s_chapter_lead_row_height);
    bool ok = book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    bool restored = true;
    if (ok) s_page = book_layout_page_for_offset(off);
    else {
        if (kind == 2) {
            app_settings_set_reader_hide_images(previous);
            book_layout_set_images_visible(!previous);
        } else if (kind == 4) {
#if !KIIKO_S31_SINGLE_READER
            s_reader_fullscreen = previous;
#endif
        } else {
            app_settings_set_book_vertical(previous);
            book_layout_set_vertical(previous);
        }
        apply_chapter_lead(s_chapter_heading_title, s_chapter_heading_label, s_chapter_lead_skip,
                       s_chapter_lead_row_height);
        restored = book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
        copy_text(s_reader_notice, sizeof(s_reader_notice), "排版失败，请重试");
        s_reader_notice_until = esp_timer_get_time() / 1000 + 1800;
    }
    unlock_draw();
    if (!restored) {
        free_book();
        s_view = SHELF;
        copy_text(s_message, sizeof(s_message), "排版失败，请重新扫描并打开图书");
        return APP_REDRAW_PAGE;
    }
    if (ok) {
        release_page_images();
        prepare_inline_image();
        s_jump_offset = SIZE_MAX;
        save_progress();
#if KIIKO_S31_SINGLE_READER
        if (kind == 2) ui_s31_switch_feedback(!app_settings_reader_hide_images());
        else if (kind == 3) ui_s31_switch_feedback(app_settings_book_vertical());
#endif
    }
    s_reader_footer_pending = s_reader_image_refresh_pending = false;
    s_water_turn_pending = false;
    return ok && immersive_before != reader_immersive() ? APP_REDRAW_FULL : APP_REDRAW_PAGE;
}

// 返回主页以本次开书来源为准；分类页码已在书架开书前记忆，不被目录/工具栏覆盖。
// Return to this opening's origin; shelf category/page were saved before opening, independently of TOC/tools.
static app_redraw_t reader_return(app_ctx_t *ctx) {
    if (s_chapter_display_pending) {
        s_reader_return_after_present = true;
        return APP_REDRAW_FULL;
    }
    app_book_ticket_sample(ctx->now_ms, false);
    if (s_text && !save_progress()) {
        copy_text(s_reader_notice, sizeof(s_reader_notice), "保存失败，请检查 TF 卡");
        s_reader_notice_until = ctx->now_ms + 3000;
        return APP_REDRAW_PAGE;
    }
    const pending_progress_t *pending = pending_find(s_path);
    book_progress_t staged;
    if (s_text && pending && pending->internally_saved &&
        book_progress_staged(s_path, pending->media, pending->modified, s_file_size, &staged))
        ui_nav_show_staged_progress(ctx->now_ms);
    save_ticket_excerpt();
    if (s_reader_return_home) {
        ui_nav_request(ctx, 0);
        return APP_REDRAW_NONE;
    }
    free_book();
    s_view = SHELF;
    s_reader_panel = READER_PANEL_NONE;
    return_to_cached_shelf(ctx);
    return APP_REDRAW_FULL;
}


static app_redraw_t toggle_reader_fullscreen(app_ctx_t* ctx) {
    rc_pause_auto();
    if (!s_text) return APP_REDRAW_NONE;
    s_reader_tap.pending = false;
    s_reader_panel = READER_PANEL_NONE;
#if KIIKO_S31_SINGLE_READER
    return rc_open(ctx, READER_PANEL_TOOLS);
#else
    return apply_reader_option(ctx, 4);
#endif
}

static app_redraw_t select_reading_font_item(app_ctx_t* ctx, const ttf_font_item_t* item) {
    if (item && ttf_font_path_is_builtin(item->path)) reader_font_choice_begin(item->path);
    if (!item || !strcmp(ttf_font_path(), item->path)) return APP_REDRAW_NONE;
    reader_font_choice_begin(item->path);
    char previous[TTF_FONT_PATH_MAX];
    copy_text(previous, sizeof(previous), ttf_font_path());
    lock_draw();
    invalidate_prep();
    if (ttf_font_open(item->path) != ESP_OK) {
        unlock_draw();
        reader_font_choice_finish();
        return APP_REDRAW_PAGE;
    }
    size_t off = book_layout_page_start_offset(s_page);
    bool ok = book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    if (ok) s_page = book_layout_page_for_offset(off);
    else if (previous[0]) {
        (void)ttf_font_open(previous);
        (void)book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    }
    unlock_draw();
    if (!ok) { reader_font_choice_finish(); return APP_REDRAW_PAGE; }
    app_settings_set_font_path(item->path);
    copy_text(s_font_path, sizeof(s_font_path), item->path);
    save_progress();
    return APP_REDRAW_PAGE;
}

static int slider_index(EpdRect rect, int x, int count) {
    const int inset = reader_slider_inset(rect);
    int span = rect.width - 2 * inset;
    int pos = x - rect.x - inset;
    int index = span > 0 && count > 1 ? (pos * (count - 1) + span / 2) / span : 0;
    if (index < 0) index = 0;
    if (index >= count) index = count - 1;
    return index;
}
static EpdRect reader_slider_rect(int slider) {
    // 字号滑杆在双列字体卡片上方，绘制与拖动共用位置。/ The size rail sits above the paired cards; paint and drag share its position.
    if (slider == 0) return (EpdRect){36,784-reader_ui_extra(112),612,76};
    if (slider == 2) return (EpdRect){36, 548, 294, 66};
    if (slider == 3) return (EpdRect){36, 698, 612, 66};
    return (EpdRect){354, 548, 294, 66};
}

static int reader_slider_at(uint16_t x, uint16_t y) {
    int first = s_reader_panel == READER_PANEL_FONT_SETTINGS ? 0 : 2;
    int end = s_reader_panel == READER_PANEL_FONT_SETTINGS ? 1 : 5;
    for (int i = first; i < end; ++i) if (ui_rect_hit(reader_slider_rect(i), x, y)) return i;
    return -1;
}

static void reader_slider_map(int slider, int x) {
    if (slider == 0) s_reader_preview_px = BOOK_PX_MIN + slider_index(reader_slider_rect(0), x, BOOK_PX_MAX - BOOK_PX_MIN + 1);
    else if (slider == 2) s_reader_preview_line = BOOK_READER_LINE_MIN + slider_index(reader_slider_rect(2), x, BOOK_READER_LINE_COUNT);
    else if (slider == 3) s_reader_preview_para = app_settings_book_paragraph_value((uint8_t)slider_index(reader_slider_rect(3), x, APP_BOOK_PARAGRAPH_COUNT));
    else if (slider == 4) s_reader_preview_tracking = slider_index(reader_slider_rect(4), x, APP_BOOK_TRACK_COUNT);
}

static void reader_slider_begin(int slider, int x) {
    s_reader_slider = slider;
    s_reader_preview_px = s_px;
    s_reader_preview_line = app_settings_book_line_spacing();
    s_reader_preview_para = app_settings_book_paragraph_spacing();
    s_reader_preview_tracking = app_settings_book_tracking();
    EpdRect rect = reader_slider_rect(slider);
    const int inset = reader_slider_inset(rect);
    const bool left = x < rect.x + inset;
    const bool right = x >= rect.x + rect.width - inset;
    int *value = slider == 0 ? &s_reader_preview_px : slider == 2 ? &s_reader_preview_line :
                 slider == 3 ? &s_reader_preview_para : &s_reader_preview_tracking;
    s_reader_slider_endpoint = left || right;
    if (slider == 3) {
        int level = app_settings_book_paragraph_level(*value);
        if (left) --level;
        else if (right) ++level;
        else level = slider_index(rect, x, APP_BOOK_PARAGRAPH_COUNT);
        if (level < 0) level = 0;
        if (level >= APP_BOOK_PARAGRAPH_COUNT) level = APP_BOOK_PARAGRAPH_COUNT - 1;
        *value = app_settings_book_paragraph_value((uint8_t)level);
        return;
    }
    int min = slider == 0 ? BOOK_PX_MIN : slider == 2 ? BOOK_READER_LINE_MIN : 0;
    int max = slider == 0 ? BOOK_PX_MAX : slider == 2 ? BOOK_READER_LINE_MAX : APP_BOOK_TRACK_COUNT - 1;
    if (left) --*value;
    else if (right) ++*value;
    else reader_slider_map(slider, x);
    if (*value < min) *value = min;
    if (*value > max) *value = max;
}

static void reader_slider_move(int x) {
    int slider = s_reader_slider;
    if (slider < 0) return;
    s_reader_slider_endpoint = false;
    reader_slider_map(slider, x);
}

static app_redraw_t reader_slider_feedback(app_ctx_t *ctx, int slider) {
    const EpdRect area = reader_slider_refresh_rect(slider);
    if (slider != 0 || s_presented_view != READING ||
        s_presented_panel != READER_PANEL_FONT_SETTINGS || s_presented_clear || s_clear_confirm) {
        render(ctx, ctx->fb);
    } else {
        lock_draw();
        ui_text_set_system_scale(true);
        const bool prior_aa = ttf_get_antialias();
        ttf_set_antialias(true);
        ui_fill_rect_fast(area, UI_GRAY_WHITE, ctx->fb);
        draw_font_size_slider(ctx->fb);
        ttf_set_antialias(prior_aa);
        ui_text_set_system_scale(false);
        unlock_draw();
        s_font_slider_repaint_pending = true;
    }
    s_area = area;
    s_mode = MODE_GL16;
    return APP_REDRAW_AREA;
}

static app_redraw_t reader_slider_commit(app_ctx_t* ctx) {
    if (s_reader_slider < 0) return APP_REDRAW_NONE;
    int slider = s_reader_slider;
    s_reader_slider = -1;
    app_redraw_t result = slider == 4 ? apply_reader_typography(ctx, s_reader_preview_tracking)
        : apply_reader_layout(ctx, s_reader_preview_px, s_reader_preview_line,
                              s_reader_preview_para, s_reader_edges);
    if (result == APP_REDRAW_NONE && slider == 0) return reader_slider_feedback(ctx, slider);
#if KIIKO_BOARD_METALIO47
    s_last_slider_committed = slider;
#endif
    return result == APP_REDRAW_NONE ? APP_REDRAW_PAGE : result;
}

static void reader_margin_capture_bits(uint8_t *bits, const uint8_t *fb, size_t stride, EpdRect area) {
    const size_t bit_stride = (area.width + 7) / 8;
    const bool odd = area.x & 1;
    const int groups = area.width / 8;
    for (int row = 0; row < area.height; ++row) {
        const uint8_t *source = fb + (size_t)(area.y + row) * stride + area.x / 2;
        uint8_t *target = bits + (size_t)row * bit_stride;
        for (int group = 0; group < groups; ++group, source += 4) {
            // Bit 3 of each nibble distinguishes light from dark. Pack four byte pairs.
            unsigned pair0 = source[0], pair1 = source[1], pair2 = source[2], pair3 = source[3];
            if (odd) {
                pair0 = (pair0 >> 4) | (pair1 << 4);
                pair1 = (pair1 >> 4) | (pair2 << 4);
                pair2 = (pair2 >> 4) | (pair3 << 4);
                pair3 = (pair3 >> 4) | (source[4] << 4);
            }
            const unsigned light = ((pair0 & 0x08) << 4) | ((pair0 & 0x80) >> 1) |
                                   ((pair1 & 0x08) << 2) | ((pair1 & 0x80) >> 3) |
                                    (pair2 & 0x08)       | ((pair2 & 0x80) >> 5) |
                                   ((pair3 & 0x08) >> 2) | ((pair3 & 0x80) >> 7);
            target[group] = (uint8_t)~light;
        }
        if (area.width & 7) {
            uint8_t last = 0;
            for (int col = 0; col < (area.width & 7); ++col) {
                const int x = odd + col;
                const unsigned mask = x & 1 ? 0x80u : 0x08u;
                if (!(source[x / 2] & mask)) last |= 0x80u >> col;
            }
            target[groups] = last;
        }
    }
}

static void reader_margin_preview_capture(const uint8_t *fb, EpdRect body) {
    s_margin_drag.preview_tried = true;
    s_margin_drag.preview_generation = book_layout_generation();
    s_margin_drag.preview_page = s_page;
    const EpdRect source = ui_rotate_rect_to_fb(body);
    if (source.width <= 0 || source.height <= 0) return;
    const size_t size = (size_t)((source.width + 7) / 8) * source.height;
    const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    if (heap_caps_get_free_size(caps) < size + BOOK_PREP_RESERVE) return;
    uint8_t *bits = heap_caps_malloc(size, caps);
    if (!bits) return;
    reader_margin_capture_bits(bits, fb, epd_width() / 2, source);
    s_margin_drag.preview_bits = bits;
    s_margin_drag.preview_source = source;
}

// Resample the captured page in physical scan order. The destination has already been cleared to white.
static void reader_margin_preview_blit(uint8_t *fb, size_t stride, EpdRect dest,
                                      const uint8_t *bits, EpdRect source) {
    if (dest.width <= 0 || dest.height <= 0) return;
    const size_t bit_stride = (source.width + 7) / 8;
    const uint32_t step_x = ((uint32_t)source.width << 16) / dest.width;
    const uint32_t step_y = ((uint32_t)source.height << 16) / dest.height;
    // Map each packed source byte to its destination interval once; white intervals need no writes.
    uint16_t ends[(UI_LOCK_HEIGHT + 7) / 8];
    if (bit_stride > sizeof(ends) / sizeof(*ends)) return;
    const uint32_t start_x = step_x / 2;
    int covered = 0;
    uint32_t sx = start_x;
    for (size_t group = 0; group < bit_stride; ++group) {
        while (covered < dest.width && (sx >> 19) == group) {
            ++covered;
            sx += step_x;
        }
        ends[group] = covered;
    }
    uint32_t sy = step_y / 2;
    for (int y = dest.y; y < dest.y + dest.height; ++y, sy += step_y) {
        const uint8_t *input = bits + (size_t)(sy >> 16) * bit_stride;
        uint8_t *output = fb + (size_t)y * stride;
        int from = 0;
        for (size_t group = 0; group < bit_stride; ++group) {
            const int end = ends[group];
            const unsigned ink = input[group];
            if (ink) {
                uint32_t pos = start_x + (uint32_t)from * step_x;
                for (int col = from; col < end; ++col, pos += step_x) {
                    if (ink & (0x80u >> ((pos >> 16) & 7))) {
                        const int x = dest.x + col;
                        output[x / 2] &= x & 1 ? 0x0f : 0xf0;
                    }
                }
            }
            from = end;
        }
    }
}

static void reader_margin_preview_release(void) {
    free(s_margin_drag.preview_bits);
    s_margin_drag.preview_bits = NULL;
    s_margin_drag.preview_tried = false;
    free(s_margin_drag.drag_base);
    s_margin_drag.drag_base = NULL;
}

static void reader_margin_capture_drag_base(uint8_t *fb) {
    if (s_margin_drag.editing) return;
    const EpdRect physical = {0, 0, epd_width(), epd_height()};
    if (!s_margin_drag.drag_base) {
        const size_t bytes = (size_t)((physical.width + 7) / 8) * physical.height;
        const uint32_t caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
        if (heap_caps_get_free_size(caps) < bytes + BOOK_PREP_RESERVE) return;
        s_margin_drag.drag_base = heap_caps_malloc(bytes, caps);
        if (!s_margin_drag.drag_base) return;
    }
    ui_image_bw_rect(fb, (EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT});
    reader_margin_capture_bits(s_margin_drag.drag_base, fb, physical.width / 2, physical);
}

static void reader_margin_restore_drag_area(uint8_t *fb, EpdRect area) {
    const EpdRect physical = ui_rotate_rect_to_fb(area);
    const int right = physical.x + physical.width;
    const size_t stride = epd_width() / 2, bit_stride = (epd_width() + 7) / 8;
    static const uint8_t pair_gray[] = {0xff, 0x0f, 0xf0, 0x00};
    // Restore only the old/new guide strip from the frozen BW page, preserving adjacent nibbles.
    for (int y = physical.y; y < physical.y + physical.height; ++y) {
        const uint8_t *ink = s_margin_drag.drag_base + (size_t)y * bit_stride;
        uint8_t *row = fb + (size_t)y * stride;
        for (int x = physical.x & ~1; x < right; x += 2) {
            uint8_t next = pair_gray[(ink[x / 8] >> (6 - (x & 7))) & 3];
            if (x < physical.x) next = (next & 0xf0) | (row[x / 2] & 0x0f);
            if (x + 1 >= right) next = (next & 0x0f) | (row[x / 2] & 0xf0);
            row[x / 2] = next;
        }
    }
}

static void draw_reader_preview_page(uint8_t *fb, EpdRect body, bool background) {
    const EpdRect current = body_rect();
    const bool resized = body.x != current.x || body.y != current.y ||
        body.width != current.width || body.height != current.height;
    if (s_margin_drag.preview_generation != book_layout_generation() ||
        s_margin_drag.preview_page != s_page) reader_margin_preview_release();
    const bool used_content = !resized || !s_margin_drag.preview_bits;
    if (used_content) {
        draw_reader_page_content(fb, false);
        if (!s_margin_drag.preview_tried) reader_margin_preview_capture(fb, current);
    }
    if (!used_content) {
        ui_clear_page(fb);
        reader_margin_preview_blit(fb, epd_width() / 2, ui_rotate_rect_to_fb(body),
                                   s_margin_drag.preview_bits, s_margin_drag.preview_source);
    }
    if (background) {
        const bool previewing_bg = s_margin_drag.for_background ||
                                   s_reader_panel == READER_PANEL_BACKGROUND_PREVIEW;
        const uint8_t bg_mode = previewing_bg ?
            s_background_preview_status_mode : app_settings_book_background_status_mode();
        paint_reader_background(fb, (EpdRect){0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT}, bg_mode);
        // 与正式阅读保持一致：背景叠加后再重绘插图，避免预览把插图压暗。
        if (used_content) draw_reader_images(fb, s_page, current);
    }
}

static app_redraw_t reader_margin_open(bool for_background) {
    if (!for_background) reader_margin_preview_release();
    s_margin_drag.side = -1;
    s_margin_drag.moved = false;
    s_margin_drag.for_background = for_background;
    s_margin_drag.drawn = reader_margin_edges();
    s_margin_drag.editing = false;
    s_reader_panel = READER_PANEL_MARGINS;
    invalidate_prep();
    return APP_REDRAW_PAGE;
}

static app_redraw_t reader_margin_back(void) {
    if (!s_margin_drag.editing) {
        reader_margin_preview_release();
        if (s_margin_drag.for_background) {
            s_background_show_frame = true;
            s_reader_panel = READER_PANEL_BACKGROUND_PREVIEW;
        } else {
            s_reader_panel = READER_PANEL_NONE;
        }
        s_margin_drag.for_background = false;
    }
    s_margin_drag.editing = false;
    s_margin_drag.side = -1;
    s_margin_drag.moved = false;
    s_margin_drag.drawn = reader_margin_edges();
    return APP_REDRAW_PAGE;
}

static bool reader_margin_commit(app_ctx_t *ctx, uint32_t edges) {
    if (edges == reader_margin_edges()) return true;
    if (s_margin_drag.for_background) {
        s_background_preview_edges = edges;
        return true;
    }
    return apply_reader_layout(ctx, s_px, app_settings_book_line_spacing(),
                               app_settings_book_paragraph_spacing(), edges) != APP_REDRAW_NONE;
}

static app_redraw_t reader_margin_edit_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    if (ui_rect_hit(reader_layout_back_rect(), ev->x0, ev->y0) &&
        ui_rect_hit(reader_layout_back_rect(), ev->x, ev->y)) return reader_margin_back();
    if (ui_rect_hit(reader_margin_confirm, ev->x0, ev->y0) &&
        ui_rect_hit(reader_margin_confirm, ev->x, ev->y)) {
        const char *digits = s_margin_drag.digits;
        const int side = s_margin_drag.side;
        const unsigned limit = reader_edge_limit(side);
        unsigned value = 0;
        for (const char *p = digits; *p; ++p) value = value * 10 + (unsigned)(*p - '0');
        if (!digits[0] || value > limit) {
            s_margin_drag.error = "数值超出范围";
        } else {
            const uint32_t edges = reader_edges_set(reader_margin_edges(), side, value);
            if (reader_margin_commit(ctx, edges)) {
                s_margin_drag.editing = false;
                s_margin_drag.side = -1;
                s_margin_drag.drawn = reader_margin_edges();
                return APP_REDRAW_PAGE;
            }
            s_margin_drag.error = "调整失败，请重试";
        }
    } else {
        int key;
        for (key = 0; key < 12; ++key) {
            const EpdRect rect = reader_numeric_key_rect(key);
            if (ui_rect_hit(rect, ev->x0, ev->y0) && ui_rect_hit(rect, ev->x, ev->y)) break;
        }
        if (key == 12) return APP_REDRAW_NONE;
        size_t len = strlen(s_margin_drag.digits);
        if (key == 9) {
            s_margin_drag.digits[0] = 0;
        } else if (key == 11) {
            if (len) s_margin_drag.digits[len - 1] = 0;
        } else {
            if (s_margin_drag.replace) len = 0;
            if (len + 1 >= sizeof(s_margin_drag.digits)) return APP_REDRAW_NONE;
            s_margin_drag.digits[len] = (char)('0' + (key == 10 ? 0 : key + 1));
            s_margin_drag.digits[len + 1] = 0;
        }
        s_margin_drag.replace = false;
        s_margin_drag.error = NULL;
    }
    s_area = ui_rect_union(reader_margin_input, reader_margin_input_hint);
    render(ctx, ctx->fb);
    return APP_REDRAW_AREA;
}

static app_redraw_t reader_margin_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    if (s_margin_drag.editing) return reader_margin_edit_gesture(ctx, ev);
    const uint32_t committed = reader_margin_edges();
    if (ev->type == UI_GESTURE_PRESS) {
        s_margin_drag.side = -1;
        s_margin_drag.moved = false;
        const EpdRect body = reader_margin_body(committed);
        for (int side = 0; side < 4; ++side) {
            EpdRect target = reader_margin_handle(body, side);
            target.x -= 18; target.width += 36;
            target.y -= 14; target.height += 28;
            if (ui_rect_hit(target, ev->x0, ev->y0)) {
                s_margin_drag.side = side;
                s_margin_drag.shown_ms = ctx->now_ms - 16;
                break;
            }
        }
        return APP_REDRAW_NONE;
    }
    int side = s_margin_drag.side;
    if (side < 0) {
        if (ev->type == UI_GESTURE_TAP && ui_rect_hit(reader_layout_back_rect(), ev->x0, ev->y0) &&
            ui_rect_hit(reader_layout_back_rect(), ev->x, ev->y)) return reader_margin_back();
        return APP_REDRAW_NONE;
    }
    if (ev->type == UI_GESTURE_TAP && !s_margin_drag.moved) {
        s_margin_drag.editing = true;
        s_margin_drag.replace = true;
        s_margin_drag.error = NULL;
        snprintf(s_margin_drag.digits, sizeof(s_margin_drag.digits), "%u",
                 reader_edge(committed, side));
        return APP_REDRAW_PAGE;
    }
    if (ev->type == UI_GESTURE_LONG_PRESS) return APP_REDRAW_NONE;
    if (ev->type == UI_GESTURE_CANCEL &&
        (!ctx->released || ctx->consumed || !ctx->touch || ctx->touch->count > 1)) {
        s_margin_drag.side = -1;
        if (s_margin_drag.drawn == committed) return APP_REDRAW_NONE;
        s_margin_drag.drawn = committed;
        return APP_REDRAW_PAGE;
    }
    int delta = side < READER_EDGE_TOP ? (int)ev->x - ev->x0 : (int)ev->y - ev->y0;
    if (side & 1) delta = -delta;
    int edge = (int)reader_edge(committed, side) + delta;
    const int limit = reader_edge_limit(side);
    if (edge > limit) edge = limit;
    if (edge < 0) edge = 0;
    const uint32_t edges = reader_edges_set(committed, side, (unsigned)edge);
    if (ev->type == UI_GESTURE_MOVE) {
        if (delta) s_margin_drag.moved = true;
        if (!s_margin_drag.drag_base || edges == s_margin_drag.drawn ||
            ctx->now_ms - s_margin_drag.shown_ms < 16) return APP_REDRAW_NONE;
        const EpdRect prior = reader_margin_body(s_margin_drag.drawn);
        const EpdRect next = reader_margin_body(edges);
        s_margin_drag.drawn = edges;
        s_margin_drag.shown_ms = ctx->now_ms;
        s_area = ui_rect_union(ui_rect_union(reader_margin_border(prior, side), reader_margin_border(next, side)),
                              ui_rect_union(reader_margin_handle(prior, side), reader_margin_handle(next, side)));
        reader_margin_restore_drag_area(ctx->fb, s_area);
        for (int edge_side = 0; edge_side < 4; ++edge_side)
            ui_fill_rect_fast(reader_margin_border(next, edge_side), UI_GRAY_BLACK, ctx->fb);
        draw_reader_margin_handle(ctx->fb, next, side);
        const EpdRect back = reader_layout_back_rect();
        if (s_area.y + s_area.height > back.y && s_area.x < back.x + back.width &&
            s_area.x + s_area.width > back.x) {
            ui_nav_draw_reader_back_key(ctx->fb);
            ui_image_bw_rect(ctx->fb, back);
        }
        return APP_REDRAW_AREA;
    }
    s_margin_drag.side = -1;
    if (edges == committed && s_margin_drag.drawn == edges)
        return APP_REDRAW_NONE;
    (void)reader_margin_commit(ctx, edges);
    s_margin_drag.drawn = reader_margin_edges();
    return APP_REDRAW_PAGE;
}


// Size-optimize the cold settings dispatcher; every setting operation is unchanged.
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
static app_redraw_t reading_settings_action(app_ctx_t*ctx,uint16_t x,uint16_t y){bool handled;return rc_panel_action(ctx,x,y,&handled);}
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif


static void reader_chapter_jump_begin(void) {
    size_t count=book_layout_page_count();
    s_chapter_jump_page=count ? (s_page<count?s_page:count-1) : 0;
    s_chapter_jump_error=false;
    s_reader_panel=READER_PANEL_STATS;
}
static bool reader_chapter_jump_parse(size_t *page) {
    if(!s_chapter_jump_digits[0])return false;
    size_t value=0;
    for(const char *p=s_chapter_jump_digits;*p;++p){
        if(*p<'0'||*p>'9')return false;
        unsigned digit=(unsigned)(*p-'0');
        if(value>(SIZE_MAX-digit)/10)return false;
        value=value*10+digit;
    }
    if(!value||value>book_layout_page_count())return false;
    *page=value-1;
    return true;
}
static app_redraw_t reader_chapter_jump_commit(app_ctx_t *ctx,size_t page,bool restore) {
    if(!s_text||s_view!=READING||!book_layout_page_count())return APP_REDRAW_NONE;
    size_t offset=SIZE_MAX;
    if(restore){
        if(!s_chapter_jump_undo.valid||s_chapter_jump_undo.chapter!=s_chapter||ctx->now_ms>=s_chapter_jump_undo.until_ms)
            return APP_REDRAW_NONE;
        offset=s_chapter_jump_undo.offset;
        page=book_layout_page_for_offset(offset);
    }
    if(page>=book_layout_page_count())return APP_REDRAW_NONE;
    lock_draw();
    invalidate_prep();
    size_t before=reader_page_offset(s_page);
    size_t destination=offset==SIZE_MAX?book_layout_page_start_offset(page):offset;
    bool changed=page!=s_page||destination!=before;
    s_chapter_jump_undo.valid=!restore&&changed;
    s_chapter_jump_undo.chapter=s_chapter;s_chapter_jump_undo.offset=before;
    s_chapter_jump_undo.until_ms=ctx->now_ms+7000;
    s_page=page;s_jump_page=page;s_jump_offset=offset;
    s_reader_panel=READER_PANEL_NONE;s_reader_slider=-1;
    s_reader_tap.pending=false;
    s_water_turn_pending=s_reader_turn_pending=s_reader_text_frame=false;
    s_reader_footer_pending=s_reader_image_refresh_pending=s_reader_cleanup=false;
    unlock_draw();
    release_page_images();prepare_inline_image();
    if(changed)save_progress();
    s_stats_activity_ms=ctx->now_ms;ctx->user_activity=true;
    return APP_REDRAW_PAGE;
}
static app_redraw_t reader_chapter_jump_action(app_ctx_t *ctx,uint16_t x,uint16_t y) {
    int control=reader_chapter_jump_hit(x,y);
    size_t count=book_layout_page_count();
    if(s_reader_panel==READER_PANEL_STATS){
        if(control==0||control==1){s_reader_panel=READER_PANEL_NONE;invalidate_prep();return APP_REDRAW_PAGE;}
        if(control==6){
            s_bookmark_page=0;s_bookmark_edit=s_bookmark_delete_confirm=s_bookmark_delete_error=false;
            s_bookmark_selected=0;s_reader_panel=READER_PANEL_BOOKMARKS;return APP_REDRAW_PAGE;
        }
        if(control==7){
            flush_ticket_stats();s_recent_days_valid=book_ticket_recent_days(s_recent_days);
            s_reader_panel=READER_PANEL_STATS_RECENT;return APP_REDRAW_PAGE;
        }
        if(!count)return APP_REDRAW_NONE;
        if(s_chapter_jump_page>=count)s_chapter_jump_page=count-1;
        if(control==2||control==4){
            if((control==2&&!s_chapter_jump_page)||(control==4&&s_chapter_jump_page+1>=count))return APP_REDRAW_NONE;
            if(control==2)--s_chapter_jump_page;else ++s_chapter_jump_page;
            return APP_REDRAW_PAGE;
        }
        if(control==3){
            snprintf(s_chapter_jump_digits,sizeof(s_chapter_jump_digits),"%u",(unsigned)s_chapter_jump_page+1);
            s_chapter_jump_replace=true;s_chapter_jump_error=false;s_reader_panel=READER_PANEL_CHAPTER_JUMP;
            return APP_REDRAW_PAGE;
        }
        if(control==5)return reader_chapter_jump_commit(ctx,s_chapter_jump_page,false);
        return APP_REDRAW_NONE;
    }
    if(s_reader_panel!=READER_PANEL_CHAPTER_JUMP)return APP_REDRAW_NONE;
    if(control==32){s_reader_panel=READER_PANEL_STATS;return APP_REDRAW_PAGE;}
    if(control==33){
        size_t page=0;
        if(reader_chapter_jump_parse(&page))return reader_chapter_jump_commit(ctx,page,false);
        s_chapter_jump_error=true;return APP_REDRAW_PAGE;
    }
    if(control<20||control>31)return APP_REDRAW_NONE;
    size_t len=strlen(s_chapter_jump_digits);
    int key=control-20;
    if(key==9)s_chapter_jump_digits[0]=0;
    else if(key==11){if(len)s_chapter_jump_digits[len-1]=0;}
    else{
        if(s_chapter_jump_replace)len=0;
        if(len+1>=sizeof(s_chapter_jump_digits))return APP_REDRAW_NONE;
        s_chapter_jump_digits[len]=(char)('0'+(key==10?0:key+1));s_chapter_jump_digits[len+1]=0;
    }
    s_chapter_jump_replace=false;s_chapter_jump_error=false;
    return APP_REDRAW_PAGE;
}
// 冷路径控件分派按体积编译，保留原4MiB槽；正文分页与波形保持。
// Size-optimize cold control dispatch within the original4MiB slot, retaining pagination and waveforms.
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
#include "apps/book_reader_rule.inc"

#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("Os")))
#endif
static app_redraw_t reader_panel_action(app_ctx_t* ctx, uint16_t x, uint16_t y, bool touch) {
    bool rc_handled=false;app_redraw_t rc_result=rc_panel_action(ctx,x,y,&rc_handled);if(rc_handled)return rc_result;
    if (s_reader_panel == READER_PANEL_BACKGROUND || s_reader_panel == READER_PANEL_BACKGROUND_PREVIEW)
        return reader_background_action(x, y);
    if (s_reader_panel == READER_PANEL_STATS || s_reader_panel == READER_PANEL_CHAPTER_JUMP)
        return reader_chapter_jump_action(ctx, x, y);
    if (reader_tools_visible()) {
        for (int i = 0; i < BOOK_TOOL_COUNT; ++i) if (ui_rect_hit(tool_rect(i), x, y)) {
#if !KIIKO_BOARD_METALIO47
            if (touch && app_settings_sound_feedback())
                read_pico_buzzer_feedback_play(READ_PICO_BUZZER_BUTTON);
#endif
            invalidate_prep();
            if (i == 0) {
                save_progress();
                set_reader_view(TOC);
                s_message[0] = 0;
                s_toc_jump_open = s_toc_jump_drag = false;
                s_reader_panel = READER_PANEL_NONE;
                size_t toc = current_toc_position();
                ctx->leaf = book_toc_open(toc);
            } else if (i == 1) {
                (void)bookmark_toggle();
            } else if (i == 2) {
                reader_chapter_jump_begin();
            } else if (i == 3) {
                s_reader_panel = READER_PANEL_REFRESH_SETTINGS;
            } else {
                s_reader_return_home = true;
                return reader_return(ctx);
            }
            return APP_REDRAW_PAGE;
        }
        s_reader_panel = READER_PANEL_NONE;
        invalidate_prep();
        return APP_REDRAW_PAGE;
    }
    if (s_reader_panel == READER_PANEL_BOOKMARKS) {
        const int top = 560;
        if (s_bookmark_delete_confirm) {
            if (y >= top + 348 && y < top + 412) {
                if (x < 342) s_bookmark_delete_confirm = s_bookmark_delete_error = false;
                else if (bookmark_delete_selected()) s_bookmark_delete_confirm = s_bookmark_delete_error = false;
                else s_bookmark_delete_error = true;
            }
        } else if (y < top) s_reader_panel = READER_PANEL_NONE;
        else if (y < top + 86) {
            if (x >= 544 && bookmark_count()) {
                s_bookmark_edit = !s_bookmark_edit;
                s_bookmark_selected = 0;
                s_bookmark_page = 0;
            } else reader_chapter_jump_begin();
        } else {
            reader_bookmarks_t marks = {0};
            bool valid = bookmark_load(&marks);
            int pages = bookmark_pages(valid ? marks.count : 0);
            if (s_bookmark_edit && y >= top + 520 && y < top + 584) {
                if (x < 303) {
                    int first = s_bookmark_page * bookmark_rows();
                    for (int row = 0; row < bookmark_rows() && first + row < marks.count; ++row)
                        s_bookmark_selected |= UINT32_C(1) << (marks.count - 1 - (first + row));
                } else if (s_bookmark_selected) s_bookmark_delete_confirm = true;
            } else if (y >= top + (s_bookmark_edit ? 590 : 570)) {
                if (x < UI_LOCK_WIDTH / 2 && s_bookmark_page > 0) --s_bookmark_page;
                else if (x >= UI_LOCK_WIDTH / 2 && s_bookmark_page + 1 < pages) ++s_bookmark_page;
            } else if (valid && y >= top + 96) {
                int row = ((int)y - (top + 96)) / bookmark_row_step();
                int position = s_bookmark_page * bookmark_rows() + row;
                if (row >= 0 && row < bookmark_rows() && position < marks.count &&
                    ui_rect_hit(bookmark_row_rect(row),x,y)) {
                    int newest = (int)marks.count - 1 - position;
                    reader_bookmark_entry_t mark = marks.entries[newest];
                    if (s_bookmark_edit) s_bookmark_selected ^= UINT32_C(1) << newest;
                    else if (mark.chapter < book_chapter_count() && load_chapter(ctx, mark.chapter, mark.byte_off, false)) {
                        s_reader_panel = READER_PANEL_NONE;
                        save_progress();
                    }
                }
            }
        }
        invalidate_prep();
        return APP_REDRAW_PAGE;
    }
    if (s_reader_panel == READER_PANEL_STATS_RECENT) {
        int top = 584;
        if (y < top) s_reader_panel = READER_PANEL_NONE;
        else if (y < top + 112) reader_chapter_jump_begin();
        invalidate_prep();
        return APP_REDRAW_PAGE;
    }
    if (s_reader_panel == READER_PANEL_REFRESH_SETTINGS)
        return reading_settings_action(ctx, x, y);
    if (s_reader_panel == READER_PANEL_KEY_SETTINGS || s_reader_panel == READER_PANEL_KEY_PICKER) {
        bool picker = s_reader_panel == READER_PANEL_KEY_PICKER;
        if (y < 270) s_reader_panel = READER_PANEL_NONE;
        else if (ui_rect_hit((EpdRect){36, 299, 56, 56}, x, y) || ui_rect_hit(ui_nav_reader_back_rect(), x, y))
            s_reader_panel = picker ? READER_PANEL_KEY_SETTINGS : READER_PANEL_REFRESH_SETTINGS;
        else if (picker) {
            int row = 0;
            for (int i = 0; i < APP_READER_KEY_COUNT; ++i) {
                if (!app_settings_reader_key_action_allowed(s_reader_key_pick, i)) continue;
                if (!ui_rect_hit((EpdRect){36, 390 + row++ * 94, 612, 78}, x, y)) continue;
                bool saved = s_reader_key_pick == 3 ? app_settings_set_reader_hold_action(i)
                    : app_settings_set_reader_key_action(s_reader_key_pick, i);
                if (!saved) {
                    copy_text(s_reader_key_error, sizeof(s_reader_key_error), "保存失败，请重试");
                    return APP_REDRAW_PAGE;
                }
                s_reader_panel = READER_PANEL_KEY_SETTINGS;
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        } else {
            for (unsigned i = 0; i < 3; ++i) if (ui_rect_hit(reader_key_card(i), x, y)) {
                s_reader_key_pick = i;
                s_reader_key_error[0] = 0;
                s_reader_panel = READER_PANEL_KEY_PICKER;
                return APP_REDRAW_PAGE;
            }
            if (ui_rect_hit((EpdRect){36, 646, 612, 96}, x, y)) {
                s_reader_key_pick = 3;
                s_reader_key_error[0] = 0;
                s_reader_panel = READER_PANEL_KEY_PICKER;
                return APP_REDRAW_PAGE;
            }
            for (unsigned i = 1; i <= 2; ++i) if (ui_rect_hit(reader_key_preset_card(i), x, y)) {
                app_settings_set_reader_key_preset(i);
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        }
        invalidate_prep();
        return APP_REDRAW_PAGE;
    }
    if (s_reader_panel == READER_PANEL_TURN_SETTINGS) {
        if (y < 270) s_reader_panel = READER_PANEL_NONE;
        else if (ui_rect_hit((EpdRect){36, 299, 56, 56}, x, y)) s_reader_panel = READER_PANEL_REFRESH_SETTINGS;
        else if (ui_rect_hit(ui_nav_reader_back_rect(), x, y)) s_reader_panel = READER_PANEL_REFRESH_SETTINGS;
        else {
            for (int i = 0; i < 2; ++i) {
                if (!ui_rect_hit((EpdRect){36, 370 + i * 322, 612, 292}, x, y)) continue;
                app_settings_set_reader_vertical_turn(i != 0);
                invalidate_prep();
                return APP_REDRAW_PAGE;
            }
            return APP_REDRAW_NONE;
        }
        invalidate_prep();
        return APP_REDRAW_PAGE;
    }
    if (s_reader_panel == READER_PANEL_WEIGHT_SETTINGS) {
        if (y < 690 || ui_rect_hit(ui_nav_reader_back_rect(), x, y)) {
            s_reader_panel = y < 580 ? READER_PANEL_NONE : READER_PANEL_FONT_SETTINGS;
            return APP_REDRAW_PAGE;
        }
        int step=reader_weight_step(x,y),weight=app_settings_book_weight_fine();
        if(step) {
            int next=weight+step;if(next < -APP_BOOK_WEIGHT_FINE_MAX || next > APP_BOOK_WEIGHT_FINE_MAX)return APP_REDRAW_NONE;
            lock_draw();
            invalidate_prep();
            bool ok = app_settings_set_book_weight_fine(next);
            if (ok) ttf_set_stroke_adjust_fine(next);
            unlock_draw();
            if (!ok) {
                copy_text(s_reader_notice, sizeof(s_reader_notice), "保存失败，请重试");
                s_reader_notice_until = esp_timer_get_time() / 1000 + 1800;
            }
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_reader_panel == READER_PANEL_FONT_SETTINGS) {
        const int top = reader_font_top();
        EpdRect size = reader_slider_rect(0);
        EpdRect font = s_font_card;
        if (ui_rect_hit(ui_nav_reader_back_rect(), x, y)) {
            s_reader_panel = READER_PANEL_NONE;
            invalidate_prep(); return APP_REDRAW_PAGE;
        }
        if (ui_rect_hit(size, x, y)) {
            int px = BOOK_PX_MIN + slider_index(size, x, BOOK_PX_MAX - BOOK_PX_MIN + 1);
            return apply_reader_layout(ctx, px, app_settings_book_line_spacing(),
                                       app_settings_book_paragraph_spacing(), s_reader_edges);
        }
        if (ui_rect_hit(font, x, y)) {
            ttf_font_scan();
            s_font_page = 0;
            int count = ttf_font_count();
            const char* active = ttf_font_path();
            for (int i = 0; i < count; ++i) {
                const ttf_font_item_t* item = ttf_font_item(i);
                if (item && !strcmp(active, item->path)) { s_font_page = i / BOOK_FONT_PAGE; break; }
            }
            s_reader_panel = READER_PANEL_FONT_PICKER;
            return APP_REDRAW_PAGE;
        }
        if (ui_rect_hit(s_weight_card, x, y)) {
            s_reader_panel = READER_PANEL_WEIGHT_SETTINGS;
            return APP_REDRAW_PAGE;
        }
        if (ui_rect_hit((EpdRect){36, s_layout_card.y, 612, s_layout_card.height}, x, y)) {
            lock_draw();
            invalidate_prep();
            bool on = !app_settings_book_antialias();
            bool ok = app_settings_set_book_antialias(on);
            if (ok) ttf_set_antialias(on);
            unlock_draw();
            if (!ok) {
                copy_text(s_reader_notice, sizeof(s_reader_notice), "保存失败，请重试");
                s_reader_notice_until = esp_timer_get_time() / 1000 + 1800;
            }
            return APP_REDRAW_PAGE;
        }
        s_reader_panel = y < top ? READER_PANEL_NONE : READER_PANEL_TOOLS;
        invalidate_prep();
        return APP_REDRAW_PAGE;
    }
    if (s_reader_panel == READER_PANEL_LAYOUT_SETTINGS) {
        const int top = READER_LAYOUT_TOP;
        EpdRect back_icon = {36, top + 29, 56, 56};
        EpdRect back_button = reader_layout_back_rect();
        if (ui_rect_hit(back_icon, x, y) || ui_rect_hit(back_button, x, y)) {
            s_reader_slider = -1;
            s_reader_panel = READER_PANEL_FONT_SETTINGS;
            return APP_REDRAW_PAGE;
        }
        if (ui_rect_hit(reader_margin_entry, x, y)) return reader_margin_open(false);
        if (ui_rect_hit(reader_preset_entry, x, y)) {
            s_reader_slider = -1;
            s_preset_confirm_slot = -1;
            s_preset_confirm_kind = 0;
            s_reader_panel = READER_PANEL_LAYOUT_PRESETS;
            return APP_REDRAW_PAGE;
        }
        int slider = reader_slider_at(x, y);
        if (slider >= 0) {
            reader_slider_begin(slider, x);
            return reader_slider_commit(ctx);
        }
        for (int i = 0; i < 4; ++i) {
            EpdRect choice = {214 + i * 108, 970, 100, 64};
            if (ui_rect_hit(choice, x, y)) return apply_reader_indent(ctx, i, app_settings_book_indent_adjust());
        }
        for (int i = 0; i < 3; ++i) {
            if (indent_adjust_hit(x,y)!=i) continue;
            int adjustment = i == 1 ? 0 : app_settings_book_indent_adjust() + (i == 0 ? -1 : 1);
            if (adjustment < -100) adjustment = -100;
            if (adjustment > 100) adjustment = 100;
            return apply_reader_indent(ctx, app_settings_book_indent(), adjustment);
        }
        if(y<top){s_reader_panel=READER_PANEL_NONE;invalidate_prep();return APP_REDRAW_PAGE;}
        return APP_REDRAW_NONE;
    }
    if (s_reader_panel == READER_PANEL_LAYOUT_PRESETS) {
        const int top = READER_PRESET_TOP;
        EpdRect back_icon = {36, top + 29, 56, 56};
        EpdRect back_button = reader_layout_back_rect();
        if (ui_rect_hit(back_icon, x, y) || ui_rect_hit(back_button, x, y)) {
            s_preset_confirm_slot = -1; s_preset_confirm_kind = 0;
            s_reader_panel = READER_PANEL_LAYOUT_SETTINGS;
            return APP_REDRAW_PAGE;
        }
        if (ui_rect_hit(reader_preset_bookfont_rect(), x, y)) {
            bool on = !app_settings_book_fonts();
            app_settings_set_book_fonts(on);
            s_book_fonts_applied = on;
            book_set_embedded_fonts(on);
            s_fonts_reload_pending = true;
            invalidate_prep();
            return APP_REDRAW_PAGE;
        }
        static const app_book_theme_t order[4] = {
            APP_BOOK_THEME_NONE, APP_BOOK_THEME_GRIDNOTE,
            APP_BOOK_THEME_JOURNAL, APP_BOOK_THEME_MODERNIST
        };
        for (int i = 0; i < 4; ++i) {
            if (!ui_rect_hit(reader_preset_builtin_rect(i), x, y)) continue;
            app_book_layout_preset_t bp;
            app_settings_book_builtin_preset(order[i], &bp);
            return apply_reader_layout_preset(ctx, &bp);
        }
        for (int slot = 0; slot < APP_BOOK_CUSTOM_PRESET_COUNT; ++slot) {
            const EpdRect card = reader_preset_custom_rect(slot);
            if (!ui_rect_hit(card, x, y)) continue;
            const app_book_layout_preset_t *cp = app_settings_book_custom_preset((unsigned)slot);
            if (!cp || !cp->valid) {
                bool saved = app_settings_save_book_custom_preset((unsigned)slot);
                copy_text(s_reader_notice, sizeof(s_reader_notice), saved ? "已保存到自定义预设" : "保存失败，请重试");
                s_reader_notice_until = ctx->now_ms + 1800;
                return APP_REDRAW_PAGE;
            }
            if (ui_rect_hit(reader_preset_custom_btn(slot, 0), x, y)) {
                if (s_preset_confirm_slot == slot && s_preset_confirm_kind == 1) {
                    bool saved = app_settings_save_book_custom_preset((unsigned)slot);
                    s_preset_confirm_slot = -1; s_preset_confirm_kind = 0;
                    copy_text(s_reader_notice, sizeof(s_reader_notice), saved ? "已覆盖自定义预设" : "保存失败，请重试");
                    s_reader_notice_until = ctx->now_ms + 1800;
                } else {
                    s_preset_confirm_slot = slot; s_preset_confirm_kind = 1;
                }
                return APP_REDRAW_PAGE;
            }
            if (ui_rect_hit(reader_preset_custom_btn(slot, 1), x, y)) {
                if (s_preset_confirm_slot == slot && s_preset_confirm_kind == 2) {
                    bool cleared = app_settings_clear_book_custom_preset((unsigned)slot);
                    s_preset_confirm_slot = -1; s_preset_confirm_kind = 0;
                    copy_text(s_reader_notice, sizeof(s_reader_notice), cleared ? "已清除自定义预设" : "清除失败，请重试");
                    s_reader_notice_until = ctx->now_ms + 1800;
                } else {
                    s_preset_confirm_slot = slot; s_preset_confirm_kind = 2;
                }
                return APP_REDRAW_PAGE;
            }
            return apply_reader_layout_preset(ctx, cp);
        }
        if (y < top) {
            s_preset_confirm_slot = -1; s_preset_confirm_kind = 0;
            s_reader_panel = READER_PANEL_NONE;
            invalidate_prep();
            return APP_REDRAW_PAGE;
        }
        s_preset_confirm_slot = -1; s_preset_confirm_kind = 0;
        return APP_REDRAW_PAGE;
    }
    if (s_reader_panel == READER_PANEL_RULE_SETTINGS) {
        if (y < 580 || ui_rect_hit(rule_back_rect(), x, y)) {
            s_reader_panel = READER_PANEL_FONT_SETTINGS;
            return APP_REDRAW_PAGE;
        }
        for (int i = 0; i < 3; ++i) {
            if (!ui_rect_hit(rule_style_rect(i), x, y)) continue;
            app_settings_set_book_reading_line((uint8_t)i);
            return apply_reader_rule(ctx);
        }
        for (int i = 0; i < 2; ++i) {
            if (!ui_rect_hit(rule_span_rect(i), x, y)) continue;
            if (!app_settings_set_book_reading_line_full(i != 0)) return APP_REDRAW_NONE;
            return apply_reader_rule(ctx);
        }
        return APP_REDRAW_NONE;
    }
    if (s_reader_panel == READER_PANEL_FONT_PICKER) {
        const int top = reader_font_picker_top();
        const int key = ui_nav_page_key_hit(x, y);
        if (key >= 0 || y < top + 112) return reader_font_page_key(key >= 0 ? key : UI_KEY_2);
        int count = ttf_font_count(), start = s_font_page * BOOK_FONT_PAGE;
        for (int slot = 0; slot < BOOK_FONT_PAGE && start + slot < count; ++slot) {
            EpdRect card = reader_font_pick_rect(slot);
            if (ui_rect_hit(card, x, y)) return select_reading_font_item(ctx, ttf_font_item(start + slot));
        }
        return APP_REDRAW_NONE;
    }
    return APP_REDRAW_NONE;
}
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
static app_redraw_t adjust_spacing(app_ctx_t* ctx, int control) {
    int old_line = app_settings_book_line_spacing();
    int old_para = app_settings_book_paragraph_spacing();
    int line = old_line; int para = old_para;
    if (control == 3) line = line > BOOK_READER_LINE_MIN+30 ? line-30 : BOOK_READER_LINE_MIN;
    if (control == 4) line = line < BOOK_READER_LINE_MAX-30 ? line+30 : BOOK_READER_LINE_MAX;
    uint8_t para_level=app_settings_book_paragraph_level(para);
    if (control == 5 && para_level > 0) para=app_settings_book_paragraph_value(para_level-1);
    if (control == 6 && para_level+1 < APP_BOOK_PARAGRAPH_COUNT) para=app_settings_book_paragraph_value(para_level+1);
    if (control == 17) { line = 150; para = 50; }
    return apply_reader_layout(ctx,s_px,line,para,s_reader_edges);
}
static app_redraw_t select_reading_font(app_ctx_t* ctx, int style) {
    static const char* filenames[] = {
        "Song.ttf", "Hei.ttf", "Kai.ttf", "WenKai.ttf", "FangSong.ttf", "KingHwa.ttf",
        "CangErYunHei05.ttf", "ChillKai.ttf"
    };
    static const char* names[] = {"宋体", "黑体", "楷体", "文楷", "仿宋", "京华老宋", "仓耳云黑05", "寒蝉正楷"};
    char path[160];
    if (snprintf(path, sizeof(path), "%s/%s", app_settings_fonts_dir(), filenames[style]) >= sizeof(path)) return APP_REDRAW_NONE;
    if (!strcmp(ttf_font_path(), path)) return APP_REDRAW_NONE;
    struct stat font_stat;
    if (stat(path, &font_stat) != 0) {
        snprintf(s_message, sizeof(s_message), "请将 %s 字体放入所选字体目录", names[style]);
        return APP_REDRAW_PAGE;
    }
    if (ttf_font_open(path) != ESP_OK) {
        snprintf(s_message, sizeof(s_message), "请将 %s 字体放入所选字体目录", names[style]);
        return APP_REDRAW_PAGE;
    }
    app_settings_set_font_path(path);
    s_message[0] = 0;
    size_t off = book_layout_page_start_offset(s_page);
    save_progress();
    lock_draw();
    invalidate_prep();
    bool ok = book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
    if (ok) s_page = book_layout_page_for_offset(off);
    copy_text(s_font_path, sizeof(s_font_path), ttf_font_path());
    unlock_draw();
    if (!ok) {
        free_book(); s_view = SHELF;
        copy_text(s_message, sizeof(s_message), "字体重排失败，请重新打开图书");
        return APP_REDRAW_PAGE;
    }
    save_progress();
    return paint_reading(ctx, MODE_GL16);
}
static app_redraw_t manage_action(app_ctx_t* ctx, uint16_t x, uint16_t y) {
    if (ui_rect_hit(manage_back_rect(), x, y)) {
        if (s_clear_confirm) s_clear_confirm = false;
        else s_view = SHELF;
        return APP_REDRAW_PAGE;
    }
    if (!s_clear_confirm && !s_file_removed && ui_rect_hit((EpdRect){UI_MARGIN, manage_panel().y + manage_panel().height - 190, ui_content_width(), 68}, x, y)) {
        extern void app_files_request_folder(int folder);
        app_files_request_folder(0);
        ui_nav_request(ctx, 2);
        return APP_REDRAW_NONE;
    }
    int count = s_clear_confirm || s_file_removed ? 2 : 3;
    for (int i = 0; i < count; ++i) if (ui_rect_hit(manage_rect(i, count), x, y)) {
        if (s_clear_confirm) { if (!i) s_clear_confirm = false; else manage_apply(ctx); }
        else if (!i) s_view = SHELF;
        else if (s_file_removed) manage_apply(ctx);
        else { s_clear_confirm = true; s_delete_confirm = i == 2; s_manage_message[0] = 0; }
        break;
    }
    return APP_REDRAW_PAGE;
}
// Management, rename and import event handlers are outside reader drawing/turn paths.
#if !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif
static app_redraw_t editor_save(app_ctx_t* ctx) {
    if (ui_keyboard_pending()) {
        copy_text(s_editor_notice, sizeof(s_editor_notice), "请先选择候选字");
        return APP_REDRAW_PAGE;
    }
    char *start = s_editor_title;
    while (*start == ' ') ++start;
    if (start != s_editor_title) memmove(s_editor_title, start, strlen(start) + 1);
    size_t len = strlen(s_editor_title);
    while (len && s_editor_title[len - 1] == ' ') s_editor_title[--len] = 0;
    if (!s_editor_title[0]) {
        copy_text(s_editor_notice, sizeof(s_editor_notice), "书名不能为空");
        return APP_REDRAW_PAGE;
    }
    esp_err_t err = book_title_set(s_managed.path, s_editor_title);
    if (err != ESP_OK) {
        copy_text(s_editor_notice, sizeof(s_editor_notice), "保存失败，请检查书名或存储");
        return APP_REDRAW_PAGE;
    }
    for (int i = 0; i < s_count; ++i)
        if (!strcmp(s_shelf[i].path, s_managed.path)) copy_text(s_shelf[i].name, sizeof(s_shelf[i].name), s_editor_title);
    free(s_editor_cover); s_editor_cover = NULL;
    ui_keyboard_end();
    s_view = s_editor_from_bulk?BULK:SHELF;s_editor_from_bulk=false;s_shelf_cache_valid=false;
    sort_shelf(ctx);
    return APP_REDRAW_PAGE;
}
static app_redraw_t editor_paint(app_ctx_t* ctx, bool field) {
    bool search = s_view == SEARCH;
    ui_keyboard_update_t update = ui_keyboard_update(ctx->fb, UI_SYSTEM_KEYBOARD_TOP,
        search ? (EpdRect){UI_MARGIN, 200, ui_content_width(), 88} : (EpdRect){36, 424, 612, 83},
        search ? UI_PX_BODY : 31, false, NULL, field);
    s_input_update = update;
    return ui_keyboard_update_pending(&update) ? APP_REDRAW_AREA : APP_REDRAW_NONE;
}
static app_redraw_t editor_action(app_ctx_t* ctx, uint16_t x, uint16_t y) {
    if (y < 134) {
        if (x < 160) { ui_keyboard_end(); free(s_editor_cover); s_editor_cover = NULL; s_view=s_editor_from_bulk?BULK:SHELF;s_editor_from_bulk=false;return APP_REDRAW_PAGE; }
        if (x > 510) return editor_save(ctx);
        return APP_REDRAW_NONE;
    }
    if (ui_keyboard_field_tap(&s_editor_input, (EpdRect){36, 424, 612, 83}, 31,
                          false, NULL, x, y)) return editor_paint(ctx, true);
    ui_keyboard_result_t result = ui_keyboard_tap(x, y, UI_SYSTEM_KEYBOARD_TOP, ctx->now_ms);
    if (result == UI_KEYBOARD_DONE) return editor_save(ctx);
    return result == UI_KEYBOARD_CHANGED ? editor_paint(ctx, false) : APP_REDRAW_NONE;
}
// 成功项退出选择，已删文件的失败项仅重试元数据。/ Deselect successes; removed-file failures retry metadata only.
static void batch_apply(app_ctx_t* ctx) {
    unsigned done = 0, failed = 0;
    int write = 0;
    const bool unshelf = s_batch_kind == BATCH_UNSHELF;
    const bool complete_before=s_shelf_cache_valid;
    if(unshelf&&!library_remove_selected()){s_batch_confirm=false;return;}
    for (int i = 0; i < s_count; ++i) {
        shelf_entry_t item = s_shelf[i];
        bool discard = false;
        if (item.selected) {
            esp_err_t err = ESP_OK;
            if (unshelf) {
                // One checked library-file transaction removes the entire selection, without per-book NVS growth.
                // 文件和进度保持；重新主动打开仍会自动上架。/ Files and progress stay; opening enrolls again.
                discard=true;
            } else {
                if (!strcmp(s_path, item.path)) free_book();
                if (s_batch_kind == BATCH_DELETE && !item.removed) {
                    delete_retry_t* retry = delete_retry_reserve(&item);
                    if (!retry) { ++failed; s_shelf[write++] = item; continue; }
                    bool removed = false;
                    if (!strncmp(item.path, "/sdcard/", 8)) app_files_counts_changed();
                    err = book_store_delete(item.path, &removed);
                    if (removed) {
                        retry->entry.removed = true;
                        item.removed = true; pending_discard(item.path);
                        book_store_notify_changed(); s_store_revision = book_store_revision();
                    } else delete_retry_discard(item.path);
                } else { pending_discard(item.path); err = book_progress_forget(item.path); }
            }
            if (err == ESP_OK) {
                delete_retry_discard(item.path);
                ++done; item.selected = false;
                if (!unshelf) {
                    item.has_progress = false; item.pct = 0;
                    item.chapter = 0; item.recent = 0;
                }
                discard = discard || item.removed;
            } else ++failed;
        }
        if (!discard) s_shelf[write++] = item;
    }
    s_count = write;
    if(unshelf){s_shelf_cache_valid=complete_before;s_store_revision=book_store_revision();}
    int leaf = ctx->leaf;
    sort_shelf(ctx);
    ctx->leaf = leaf < leaves() ? leaf : leaves() - 1;
    s_batch_confirm = false;
    if (unshelf)
        snprintf(s_batch_message, sizeof(s_batch_message), "已移出书架 %u 本，失败 %u 本%s",
                 done, failed, failed ? "；所选可重试" : "");
    else
        snprintf(s_batch_message, sizeof(s_batch_message), "成功 %u 本，失败 %u 本%s",
                 done, failed, failed ? "；所选可重试" : "");
}
static app_redraw_t batch_action(app_ctx_t* ctx,uint16_t x,uint16_t y) {
    if(s_batch_confirm){
        if(ui_rect_hit(ui_row_rect(0,2,620,UI_BTN_H),x,y)){s_batch_confirm=false;return APP_REDRAW_PAGE;}
        if(ui_rect_hit(ui_row_rect(1,2,620,UI_BTN_H),x,y)){batch_apply(ctx);return APP_REDRAW_PAGE;}
        return APP_REDRAW_NONE;
    }
    if(!s_bulk_selecting)return APP_REDRAW_NONE;
    for(int i=3;i<7;++i)if(ui_rect_hit(batch_rect(i),x,y)){
        s_batch_message[0]=0;
        if(i==6){s_bulk_selecting=false;clear_selection();return APP_REDRAW_PAGE;}
        if(selected_count()){
            s_batch_kind=i==3?BATCH_DELETE:i==4?BATCH_CLEAR:BATCH_UNSHELF;
            s_batch_confirm=true;
        }else copy_text(s_batch_message,sizeof(s_batch_message),"请先选择图书");
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
static app_redraw_t bulk_turn_page(app_ctx_t* ctx,int direction) {
    int next=ctx->leaf+direction;
    if(s_scan_pending||s_sort_menu||s_batch_confirm||next==ctx->leaf||next<0||next>=leaves())return APP_REDRAW_NONE;
    ctx->leaf=next;return APP_REDRAW_PAGE;
}
// The bottom circle leaves management in one action, including selections, folders and import cancellation.
static app_redraw_t bulk_return_shelf(app_ctx_t *ctx){
    bool directory=s_manage_books;
    if(s_import_candidates)(void)library_cancel_candidates(ctx);
    clear_selection();s_bulk_selecting=false;s_sort_menu=s_batch_confirm=s_rescan_prompt=false;
    s_query[0]=s_batch_message[0]=0;s_manage_books=false;s_view=SHELF;
    if(directory){s_count=s_visible_count=0;library_scan_again(ctx);}
    else{refresh_search_matches();sort_shelf(ctx);}
    ctx->leaf=0;return APP_REDRAW_PAGE;
}
static app_redraw_t bulk_finish(app_ctx_t* ctx) {
    if(s_manage_books&&!books_directory_is_root())return books_directory_up(ctx);
    if(s_import_candidates)return library_cancel_candidates(ctx);
    if(s_manage_books){s_manage_books=false;s_query[0]=0;s_count=s_visible_count=0;s_view=SHELF;library_scan_again(ctx);copy_text(s_message,sizeof(s_message),"正在加载书架…");return APP_REDRAW_PAGE;}
    int first=ctx->leaf*shelf_rows();
    clear_selection();s_bulk_selecting=false;s_sort_menu=false;
    s_batch_message[0]=0;s_batch_confirm=false;s_view=SHELF;
    ctx->leaf=first/shelf_rows();if(ctx->leaf>=leaves())ctx->leaf=leaves()-1;
    return APP_REDRAW_FULL;
}
// 批量管理单独路由，不复用带示例菜单的旧底栏。
// Route batch management independently of the legacy bar and demo menu.
// 长按只进入选择并选中目标；分页、排序和视图切换按书籍身份保留选择。
// Holds enter selection and select the target; paging, sorting and view changes retain book identities.
static app_redraw_t bulk_select_row(app_ctx_t *ctx,int row){
    if(s_import_candidates&&book_import_running())return APP_REDRAW_NONE;
    if(s_import_candidates){int index=ctx->leaf*shelf_rows()+row;if(index>=0&&index<s_visible_count){toggle_selection(index);return APP_REDRAW_PAGE;}return APP_REDRAW_NONE;}
    int index=ctx->leaf*shelf_rows()+row;
    if(s_view!=BULK||s_scan_pending||s_batch_confirm||s_sort_menu||row<0||row>=shelf_rows()||index>=s_visible_count)return APP_REDRAW_NONE;
    if(s_shelf[index].is_dir)return books_directory_open(ctx,s_shelf[index].path);
    s_bulk_selecting=true;s_shelf[index].selected=true;s_batch_message[0]=0;return APP_REDRAW_PAGE;
}
static app_redraw_t bulk_action(app_ctx_t* ctx,uint16_t x,uint16_t y) {
    if(s_sort_menu){
        if(!ui_rect_hit((EpdRect){36,230,612,770},x,y)||ui_rect_hit(bulk_sort_rect(6),x,y))s_sort_menu=false;
        else for(int i=0;i<6;++i)if(ui_rect_hit(bulk_sort_rect(i),x,y)){
            int mode=i<4?i:shelf_order_mode();bool desc=i<4?(mode==shelf_order_mode()?shelf_order_desc():mode!=0):i==5;
            (void)shelf_order_apply(ctx,mode,desc);break;
        }
        return APP_REDRAW_PAGE;
    }
    if(s_batch_confirm)return batch_action(ctx,x,y);
    if(s_import_candidates){
        if(book_import_running()){
            if(ui_rect_hit((EpdRect){36,1124,196,64},x,y)||ui_rect_hit((EpdRect){30,74,70,70},x,y))return library_cancel_candidates(ctx);
            return APP_REDRAW_NONE;
        }
        if(ui_rect_hit(ui_book_import_parent(),x,y)&&!books_directory_is_root())return books_directory_up(ctx);
        if(ui_rect_hit(ui_book_import_layout(),x,y)){int first=ctx->leaf*shelf_rows();s_bulk_grid=!s_bulk_grid;invalidate_covers();ctx->leaf=first/shelf_rows();return APP_REDRAW_PAGE;}
        if(ui_rect_hit((EpdRect){36,1124,196,64},x,y)||ui_rect_hit((EpdRect){30,74,70,70},x,y))return library_cancel_candidates(ctx);
        if(ui_rect_hit((EpdRect){250,1124,398,64},x,y)){if(s_scan_pending)return APP_REDRAW_NONE;return library_import_selected(ctx);}
    }else{
        for(int i=0;i<2;++i)if(ui_rect_hit(ui_book_manage_tab(i),x,y)){
            if(s_manage_books==(i==0))return APP_REDRAW_NONE;
            s_manage_books=i==0;s_sort_menu=false;if(s_manage_books)s_manage_dir[0]=0;s_filter=0;s_category_selected=0;s_query[0]=0;clear_selection();s_bulk_selecting=false;s_count=s_visible_count=0;library_scan_again(ctx);return APP_REDRAW_PAGE;
        }
        if(s_manage_books&&!books_directory_is_root()&&ui_rect_hit(ui_book_manage_parent(),x,y))return books_directory_up(ctx);
        if(ui_rect_hit(ui_book_manage_get_cover(),x,y)){if(s_scan_pending)return APP_REDRAW_NONE;return bulk_cover_start(ctx);}
        if(ui_rect_hit(ui_book_manage_layout(),x,y)){
            int first=ctx->leaf*shelf_rows();s_bulk_grid=!s_bulk_grid;invalidate_covers();ctx->leaf=first/shelf_rows();return APP_REDRAW_PAGE;
        }
        if(!s_manage_books&&ui_rect_hit(ui_book_manage_sort(),x,y)){s_sort_menu=true;return APP_REDRAW_PAGE;}
    }
    EpdRect search=s_import_candidates?ui_book_import_search():ui_book_manage_search();
    if(ui_rect_hit(search,x,y)){
        search_begin();
        return APP_REDRAW_PAGE;
    }
    if(!s_import_candidates&&!s_manage_books&&ui_rect_hit(batch_rect(6),x,y))return library_restart_import(ctx);
    if(s_scan_pending)return APP_REDRAW_NONE;
    EpdRect all=s_import_candidates?ui_book_import_select():ui_book_manage_select();
    EpdRect cancel=s_import_candidates?ui_book_import_cancel():ui_book_manage_cancel();
    if(ui_rect_hit(all,x,y)){s_batch_message[0]=0;library_page_selection(ctx,true);s_bulk_selecting=true;return APP_REDRAW_PAGE;}
    if(ui_rect_hit(cancel,x,y)){s_batch_message[0]=0;library_page_selection(ctx,false);return APP_REDRAW_PAGE;}
    if(!s_import_candidates)for(int i=0;i<4;++i)if(ui_rect_hit(batch_rect(i+3),x,y)){
        unsigned count=selected_count();if(!count){copy_text(s_batch_message,sizeof(s_batch_message),"请先选择书籍");return APP_REDRAW_PAGE;}
        if(i==0||(s_manage_books&&i==2)){
            if(count!=1){copy_text(s_batch_message,sizeof(s_batch_message),i==0?"重命名时请选择一本书":"移动时请选择一本书");return APP_REDRAW_PAGE;}
            for(int j=0;j<s_count;++j)if(s_shelf[j].selected){s_managed=s_shelf[j];break;}
            if(s_manage_books){
                if(!app_files_request_book_action(s_managed.path,i==2)){copy_text(s_batch_message,sizeof(s_batch_message),"文件不可用，请重新扫描");return APP_REDRAW_PAGE;}
                extern const app_desc_t app_files;s_manage_files_return=true;ctx->request_app=&app_files;return APP_REDRAW_NONE;
            }
            s_editor_from_bulk=true;editor_start();return APP_REDRAW_PAGE;
        }
        if(s_manage_books&&i==3)return library_import_selected(ctx);
        s_batch_kind=s_manage_books?BATCH_DELETE:i==1?BATCH_UNSHELF:BATCH_CLEAR;
        s_batch_confirm=true;return APP_REDRAW_PAGE;
    }
    int page = ui_number_pager_hit(bulk_pager_area(), x, y, ctx->leaf, leaves());
    if (page >= 0) return bulk_turn_page(ctx, page - ctx->leaf);
    for(int row=0;row<shelf_rows();++row){int index=ctx->leaf*shelf_rows()+row;
        if(index<s_visible_count&&ui_rect_hit(row_rect(row),x,y)){
            if(s_shelf[index].is_dir){
                EpdRect row_box=row_rect(row);bool marker=s_bulk_grid?(x>=row_box.x+109&&x<=row_box.x+149&&y<=row_box.y+36):x<=70;
                if(s_manage_books||(s_import_candidates&&!marker))return books_directory_open(ctx,s_shelf[index].path);
            }
            toggle_selection(index);s_bulk_selecting=true;s_batch_message[0]=0;return APP_REDRAW_PAGE;}}
    return APP_REDRAW_NONE;
}
static int bulk_control_at(app_ctx_t* ctx,uint16_t x,uint16_t y,EpdRect* rect) {
    if(s_sort_menu){for(int i=0;i<7;++i){*rect=bulk_sort_rect(i);if(ui_rect_hit(*rect,x,y))return 760+i;}return -1;}
    if(s_batch_confirm){for(int i=0;i<2;++i){*rect=ui_row_rect(i,2,620,UI_BTN_H);if(ui_rect_hit(*rect,x,y))return 600+i;}return -1;}
    if(s_import_candidates){
        const EpdRect boxes[]={{30,74,70,70},ui_book_import_search(),ui_book_import_layout(),ui_book_import_select(),ui_book_import_cancel(),ui_book_import_parent(),{36,1124,196,64},{250,1124,398,64}};
        for(int i=0;i<(int)(sizeof(boxes)/sizeof(boxes[0]));++i){*rect=boxes[i];if(ui_rect_hit(*rect,x,y))return 780+i;}
    }else{
        if(s_manage_books&&!books_directory_is_root()){*rect=ui_book_manage_parent();if(ui_rect_hit(*rect,x,y))return 797;}
        for(int i=0;i<2;++i){*rect=ui_book_manage_tab(i);if(ui_rect_hit(*rect,x,y))return 788+i;}
        const EpdRect boxes[]={ui_book_manage_search(),ui_book_manage_select(),ui_book_manage_cancel(),ui_book_manage_layout(),ui_book_manage_sort(),ui_book_manage_get_cover()};
        for(int i=0;i<(int)(sizeof(boxes)/sizeof(boxes[0]));++i){if(s_manage_books&&i==4)continue;*rect=boxes[i];if(ui_rect_hit(*rect,x,y))return 790+i;}
        for(int i=3;i<7;++i){*rect=batch_rect(i);if(ui_rect_hit(*rect,x,y))return 610+i;}
    }
    const EpdRect pager = bulk_pager_area();
    if (ui_number_pager_hit(pager, x, y, ctx->leaf, leaves()) >= 0)
        for (int i = 0; i < UI_NUMBER_PAGER_SLOTS; ++i) {
            *rect = ui_number_pager_rect(pager, i);
            if (ui_rect_hit(*rect, x, y)) return 100 + i;
        }
    for(int row=0;row<shelf_rows();++row){if(ctx->leaf*shelf_rows()+row>=s_visible_count)break;*rect=row_rect(row);if(ui_rect_hit(*rect,x,y))return row;}
    return -1;
}
// 整页插图的定点缩放：把点到的那一点当作锚，直接跳到目标倍率并整屏刷灰度。
// Point-anchored jump zoom for a whole-page illustration: the tapped point stays under the
// finger, the target scale is applied at once, and the panel is fully refreshed in grayscale.
static app_redraw_t zoom_jump(int scale, int fx, int fy) {
    EpdRect band = book_layout_image_rect();
    int base_w = 0, base_h = 0;
    reader_image_base_size(&base_w, &base_h);
    s_image_zoom_page = s_page;
    s_image_zoom_start_distance = 0;
    s_image_pan_active = false;
    s_image_zoom_bw = false;
    continuous_du_reset();
    if (scale > READER_IMAGE_ZOOM_MIN) {
        const int cx0 = band.x + band.width / 2, cy0 = band.y + band.height / 2;
        int cx = fx - (int)((int64_t)(fx - cx0) * scale / READER_IMAGE_ZOOM_MIN);
        int cy = fy - (int)((int64_t)(fy - cy0) * scale / READER_IMAGE_ZOOM_MIN);
        int w = (int)((int64_t)base_w * scale / READER_IMAGE_ZOOM_MIN);
        int h = (int)((int64_t)base_h * scale / READER_IMAGE_ZOOM_MIN);
        reader_image_clamp_center(&cx, &cy, w, h, band);
        s_image_zoom = scale;
        s_image_zoom_cx = cx;
        s_image_zoom_cy = cy;
    } else {
        s_image_zoom = READER_IMAGE_ZOOM_MIN;
        s_image_zoom_cx = band.x + band.width / 2;
        s_image_zoom_cy = band.y + band.height / 2;
    }
    s_image_zoom_draw_ms = 0;
    zoom_record_presented();
    s_zoom_present = ZOOM_PRESENT_GRAY;
    return APP_REDRAW_FULL;
}

// 双击正文里的插图：进入缩放模式并以点到的位置为锚放大到 2 倍；再双击退出回到正文。
// Double tap on an inline illustration enters zoom mode at 2x anchored on the tap; another
// double tap leaves zoom mode and returns to the text.
static app_redraw_t inline_zoom_toggle(uint16_t x, uint16_t y) {
    if (s_zoom_active) {
        reader_zoom_reset();
        continuous_du_reset();
        s_zoom_present = ZOOM_PRESENT_GRAY;
        return APP_REDRAW_FULL;
    }
    int slot = -1;
    if (!reader_inline_image_at(x, y, &slot)) return APP_REDRAW_NONE;
    s_zoom_active = true;
    s_zoom_slot = slot;
    return zoom_jump(2000, x, y);
}

static app_redraw_t import_finish(app_ctx_t *ctx) {
    s_view=BULK;ctx->leaf=book_shelf_saved_page(s_import_leaf,s_visible_count,shelf_rows());
    return APP_REDRAW_PAGE;
}
// 点击只分派至原有子操作，按体积编译以容纳已选图标，保留原分区。
// Size-optimize tap dispatch for the selected icon within the existing slot; child operations stay unchanged.
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("Os")
#endif
#if !KIIKO_BOARD_METALIO47 && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
static bool book_seek_percent(app_ctx_t *ctx, int pct);
static app_redraw_t toc_jump_preview(app_ctx_t *ctx) {
    s_toc_jump_drag = false;
    if (!toc_jump_uses_body())
        (void)book_toc_jump_to_percent(book_navigation_count(), s_toc_jump_percent, &ctx->leaf);
    return APP_REDRAW_PAGE;
}
static app_redraw_t toc_jump_return(app_ctx_t *ctx) {
    s_toc_jump_open = s_toc_jump_drag = false;
    if (!toc_jump_uses_body() && book_navigation_count()) {
        size_t cur = current_toc_position();
        if (cur != SIZE_MAX) ctx->leaf = book_toc_open(cur);
        else ctx->leaf = s_toc_jump_origin_leaf;
    }
    return APP_REDRAW_PAGE;
}
static app_redraw_t toc_jump_commit(app_ctx_t *ctx) {
    s_toc_jump_open = s_toc_jump_drag = false;
    if (toc_jump_uses_body()) {
        s_search_preview = false;
        s_search_origin.valid = false;
        s_search_preview_banner[0] = 0;
        (void)book_seek_percent(ctx, s_toc_jump_percent);
        return APP_REDRAW_PAGE;
    }
    (void)book_toc_jump_to_percent(book_navigation_count(), s_toc_jump_percent, &ctx->leaf);
    return APP_REDRAW_PAGE;
}
static app_redraw_t toc_jump_key(app_ctx_t *ctx, int key) {
    if (key == UI_KEY_2) return toc_jump_return(ctx);
    if (key == UI_KEY_1 || key == UI_KEY_3) {
        s_toc_jump_percent += key == UI_KEY_1 ? -5 : 5;
        if (s_toc_jump_percent < 0) s_toc_jump_percent = 0;
        if (s_toc_jump_percent > 100) s_toc_jump_percent = 100;
        return toc_jump_preview(ctx);
    }
    return APP_REDRAW_NONE;
}

static bool book_seek_percent(app_ctx_t *ctx, int pct) {
    size_t chapters = book_chapter_count();
    uint32_t total = book_total_bytes();
    if (!chapters || !total) return false;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    save_progress();
    set_reader_view(READING);
    bool ok;
    if (pct == 0) {
        ok = load_chapter(ctx, 0, 0, false);
    } else if (pct == 100) {
        ok = load_chapter(ctx, chapters - 1, 0, true);
    } else {
        uint32_t target = (uint32_t)(((uint64_t)total * (uint32_t)pct) / 100u);
        size_t lo = 0, hi = chapters;
        while (lo + 1 < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (book_chapter_byte_offset(mid) <= target) lo = mid;
            else hi = mid;
        }
        uint32_t start = book_chapter_byte_offset(lo);
        uint32_t end = lo + 1 < chapters ? book_chapter_byte_offset(lo + 1) : total;
        size_t rel = target > start ? (size_t)(target - start) : 0;
        if (end > start && rel > (size_t)(end - start)) rel = (size_t)(end - start);
        ok = load_chapter_at(ctx, lo, 0, false, NULL, rel);
    }
    if (ok) {
        s_selected_toc = SIZE_MAX;
        s_view = READING;
        s_reader_panel = READER_PANEL_NONE;
        s_message[0] = 0;
        save_progress();
    } else {
        set_reader_view(s_text ? TOC : SHELF);
    }
    return ok;
}

static void book_search_restore_origin(app_ctx_t *ctx) {
    if (!s_search_origin.valid) return;
    const size_t ch = s_search_origin.chapter;
    const size_t off = s_search_origin.offset;
    s_search_origin.valid = false;
    s_search_preview = false;
    s_search_preview_banner[0] = 0;
    if (ch < book_chapter_count()) (void)load_chapter(ctx, ch, off, false);
}
static app_redraw_t book_search_preview_hit(app_ctx_t *ctx, size_t idx) {
    const book_search_hit_t *hit = book_search_hit(&s_book_search, idx);
    if (!hit || hit->chapter >= book_chapter_count()) return APP_REDRAW_NONE;
    const size_t ch = hit->chapter;
    const size_t off = hit->offset;
    const uint32_t src_off = hit->source_offset;
    char hit_title[BOOK_SEARCH_TITLE_CAP];
    copy_text(hit_title, sizeof(hit_title), hit->title);
    if (!s_search_origin.valid && s_text) {
        save_progress();
        s_search_origin.valid = true;
        s_search_origin.chapter = s_chapter;
        s_search_origin.offset = reader_saved_offset(s_page);
    }
    s_search_preview = true;
    set_reader_view(READING);
    bool ok = (src_off != UINT32_MAX)
        ? load_chapter_at(ctx, ch, 0, false, NULL, (size_t)src_off)
        : load_chapter(ctx, ch, off, false);
    if (ok) {
        if (hit_title[0]) copy_text(s_title, sizeof(s_title), hit_title);
        snprintf(s_search_preview_banner, sizeof(s_search_preview_banner),
                 "已定位「%s」· %s", s_book_search.query,
                 hit_title[0] ? hit_title : s_title);
        s_view = READING;
        s_reader_panel = READER_PANEL_NONE;
        s_reader_tap.pending = false;
        invalidate_prep();
    } else {
        s_search_preview = false;
        s_search_preview_banner[0] = 0;
        set_reader_view(BOOK_SEARCH);
    }
    return APP_REDRAW_PAGE;
}
static app_redraw_t book_search_preview_commit(void) {
    s_search_preview = false;
    s_search_origin.valid = false;
    s_search_preview_banner[0] = 0;
    s_reader_tap.pending = false;
    save_progress();
    save_ticket_excerpt();
    invalidate_prep();
    return APP_REDRAW_PAGE;
}
static app_redraw_t book_search_preview_back(void) {
    s_search_preview = false;
    s_search_preview_banner[0] = 0;
    s_reader_tap.pending = false;
    set_reader_view(BOOK_SEARCH);
    return APP_REDRAW_PAGE;
}

static app_redraw_t action_at(app_ctx_t* ctx, uint16_t x, uint16_t y) {
    if((s_view==SHELF&&s_library_setup_pending)||s_rescan_prompt)return library_setup_action(ctx,x,y);
    EpdRect rc_body=body_rect();if(y<rc_body.y||y>=rc_body.y+rc_body.height)rc_pause_auto();
    if (s_view == BULK) return bulk_action(ctx, x, y);
    if (s_view == IMPORT) {
        if(y<160&&x<120)return import_finish(ctx);
        int tab = ui_nav_hit(x, y);
        if (tab == 1) { s_view = SHELF; return APP_REDRAW_PAGE; }
        if (tab >= 0) { ui_nav_request(ctx, tab); return APP_REDRAW_NONE; }
        for (int i = 0; i < 6; ++i) if (ui_rect_hit(import_rect(i), x, y)) {
            if(i==0)return library_open_candidates(ctx);
            if (i == 1) {
                extern const app_desc_t app_files;
                ctx->request_app = &app_files;
            } else if (i == 5) {
                extern const app_desc_t app_cloud_sync;
                ctx->request_app = &app_cloud_sync;
            } else {
                extern const app_desc_t app_transfer;
                if (i == 2) app_transfer_request_wifi_upload();
                else if (i == 3) app_transfer_request_hotspot_start();
                else app_transfer_request_usb_start();
                ctx->request_app = &app_transfer;
            }
            return APP_REDRAW_NONE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_view == TOC) {
        if (s_toc_jump_open) {
#if KIIKO_S31_SINGLE_READER
            const int key = ui_nav_page_key_hit(x, y);
            if (key >= 0) return toc_jump_key(ctx, key);
#endif
            int choice = book_toc_jump_hit(x, y);
            if (choice == BOOK_TOC_JUMP_TRACK) {
                s_toc_jump_percent = book_toc_jump_percent(x);
                return toc_jump_preview(ctx);
            }
            if (choice == BOOK_TOC_JUMP_CONFIRM) return toc_jump_commit(ctx);
            if (choice == BOOK_TOC_JUMP_CANCEL) return toc_jump_return(ctx);
            if (x >= 44 && x < 640 && y >= 356 && y < 928) return APP_REDRAW_NONE;
            return toc_jump_return(ctx);
        }
        int target = book_toc_hit(x, y, ctx->leaf, book_navigation_count());
        if (target == BOOK_TOC_BACK) {
            if (book_toc_picker_close(&ctx->leaf)) return APP_REDRAW_PAGE;
            s_message[0] = 0;
            set_reader_view(READING);
            s_reader_panel = READER_PANEL_NONE;
            book_search_restore_origin(ctx);
            return APP_REDRAW_PAGE;
        }
        if (target == BOOK_TOC_PREV || target == BOOK_TOC_NEXT ||
            target == BOOK_TOC_PREV_TWO || target == BOOK_TOC_NEXT_TWO) {
            const int step = target == BOOK_TOC_PREV_TWO || target == BOOK_TOC_NEXT_TWO ? 2 : 1;
            int next = ctx->leaf + (target == BOOK_TOC_PREV || target == BOOK_TOC_PREV_TWO ? -step : step);
            if (next < 0) next = 0;
            if (next >= leaves()) next = leaves() - 1;
            if (next != ctx->leaf) { ctx->leaf = next; return APP_REDRAW_PAGE; }
            return APP_REDRAW_NONE;
        }
        if (target == BOOK_TOC_SELECT_VOLUME && !s_message[0])
            return book_toc_picker_toggle(&ctx->leaf) ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
        if (target == BOOK_TOC_SEARCH && !s_message[0]) {
            book_search_open_input(TOC);
            return APP_REDRAW_PAGE;
        }
        if (target == BOOK_TOC_JUMP && (toc_jump_uses_body() || book_navigation_count())) {
            s_toc_jump_open = true;
            s_toc_jump_drag = false;
            s_toc_jump_origin_leaf = ctx->leaf;
            s_toc_jump_percent = toc_jump_uses_body()
                ? (int)percent(s_page)
                : book_toc_percent_for_page(ctx->leaf, book_navigation_count());
            return APP_REDRAW_PAGE;
        }
        if (!s_message[0] && book_toc_toggle(target, &ctx->leaf)) return APP_REDRAW_PAGE;
        if (target >= 0 && !s_message[0]) {
            size_t chapter = book_navigation_chapter((size_t)target);
            if (chapter >= book_chapter_count()) return APP_REDRAW_NONE;
            s_search_preview = false;
            s_search_origin.valid = false;
            s_search_preview_banner[0] = 0;
            save_progress();
            set_reader_view(READING);
            if (load_chapter_at(ctx, chapter, 0, false, book_navigation_anchor((size_t)target),
                                book_navigation_source_offset((size_t)target))) {
                s_selected_toc = (size_t)target;
                s_selected_toc_offset = reader_page_offset(s_page);
                char entry_title[sizeof(s_title)];
                if (book_navigation_title((size_t)target, entry_title, sizeof(entry_title)) == ESP_OK)
                    copy_text(s_title, sizeof(s_title), entry_title);
                s_view = READING;
                s_reader_panel = READER_PANEL_NONE;
                save_progress();
            } else set_reader_view(s_text ? TOC : SHELF);
            return APP_REDRAW_PAGE;
        }
        return APP_REDRAW_NONE;
    }
    if (s_view == BOOK_SEARCH) {
        int target = book_toc_search_hit(x, y, s_book_search_page, &s_book_search);
        if (target == BOOK_TOC_SEARCH_STOP) {
            book_search_stop(&s_book_search);
            s_book_search_page = 0;
            return APP_REDRAW_PAGE;
        }
        if (target == BOOK_TOC_SEARCH_BACK) {
            book_search_stop(&s_book_search);
            set_reader_view(TOC);
            return APP_REDRAW_PAGE;
        }
        if (target == BOOK_TOC_SEARCH_REINPUT) {
            book_search_open_input(BOOK_SEARCH);
            return APP_REDRAW_PAGE;
        }
        if (target == BOOK_TOC_SEARCH_PREV || target == BOOK_TOC_SEARCH_NEXT ||
            target == BOOK_TOC_SEARCH_PREV_TWO || target == BOOK_TOC_SEARCH_NEXT_TWO) {
            const int step = (target == BOOK_TOC_SEARCH_PREV_TWO || target == BOOK_TOC_SEARCH_NEXT_TWO) ? 2 : 1;
            const int pages = book_search_pages(&s_book_search, BOOK_TOC_SEARCH_ROWS);
            int next = s_book_search_page + ((target == BOOK_TOC_SEARCH_PREV || target == BOOK_TOC_SEARCH_PREV_TWO) ? -step : step);
            if (next < 0) next = 0;
            if (next >= pages) next = pages - 1;
            if (next != s_book_search_page) { s_book_search_page = next; return APP_REDRAW_PAGE; }
            return APP_REDRAW_NONE;
        }
        if (target >= 0) return book_search_preview_hit(ctx, (size_t)target);
        return APP_REDRAW_NONE;
    }
    if (s_view == MANAGE) return manage_action(ctx, x, y);
    if (s_view == SEARCH) {
        if (y < 160 && x < 160) { search_finish(ctx, false); return APP_REDRAW_PAGE; }
        if (s_search_parent == SHELF && ui_rect_hit(s_search_jump_button, x, y))
            return ui_keyboard_pending() ? APP_REDRAW_NONE : shelf_search_jump_begin();
        if (search_is_book_mode() && ui_rect_hit(s_search_jump_button, x, y)) {
            if (ui_keyboard_pending()) return APP_REDRAW_NONE;
            search_finish(ctx, true);
            return APP_REDRAW_PAGE;
        }
        if (ui_keyboard_field_tap(&s_search_input, (EpdRect){UI_MARGIN, 200, ui_content_width(), 88},
                              UI_PX_BODY, false, NULL, x, y)) return editor_paint(ctx, true);
        if (ui_rect_hit((EpdRect){36, 392, 180, 66}, x, y)) { ui_keyboard_clear(); return editor_paint(ctx, true); }
        ui_keyboard_result_t result = ui_keyboard_tap(x, y, UI_SYSTEM_KEYBOARD_TOP, ctx->now_ms);
        if (result == UI_KEYBOARD_DONE || (y < 160 && x > 510 && !ui_keyboard_pending())) { search_finish(ctx, true); return APP_REDRAW_PAGE; }
        if (result == UI_KEYBOARD_CHANGED) return editor_paint(ctx, false);
        return APP_REDRAW_NONE;
    }
    if (s_view == READING) {
        // 已有脚注时先处理卡片翻页，其余任意点击收起（含题头/工具栏）；下次点击才执行对应操作。
        // An open note handles its pager buttons first; any other tap closes it before chrome actions.
        if (s_footnote_note >= 0) {
            if (s_footnote_pages > 1) {
                if (ui_rect_hit(s_footnote_prev_rect, x, y)) {
                    if (s_footnote_page > 0) --s_footnote_page;
                    s_reader_tap.pending = false;
                    return APP_REDRAW_PAGE;
                }
                if (ui_rect_hit(s_footnote_next_rect, x, y)) {
                    if (s_footnote_page + 1 < s_footnote_pages) ++s_footnote_page;
                    s_reader_tap.pending = false;
                    return APP_REDRAW_PAGE;
                }
            }
            footnote_reset();
            s_reader_tap.pending = false;
            return APP_REDRAW_PAGE;
        }
        if (reader_tools_visible() && y >= UI_READER_TOOLS_TOP) {
            s_reader_tap.pending = false;
            return reader_panel_action(ctx, x, y, true);
        }
        if (!ui_rect_hit(reader_area(), x, y) &&
            (s_reader_panel == READER_PANEL_NONE || reader_tools_visible()))
            return APP_REDRAW_NONE;
        if (app_settings_reader_show_footnotes() && !s_clear_confirm &&
            (s_reader_panel == READER_PANEL_NONE || s_reader_panel == READER_PANEL_TOOLS)) {
            int note = reader_footnote_hit(x, y, &s_footnote_marker);
            if (note >= 0) {
                s_footnote_note = note;
                s_footnote_page = 0;
                return APP_REDRAW_PAGE;
            }
        }
        const bool image_hit = reader_page_image_hit(x, y);
        bool rc_handled=false;app_redraw_t rc_result=rc_body_tap(ctx,x,y,image_hit,&rc_handled);if(rc_handled)return rc_result;
        if (s_toolbar && !(reader_tools_visible() && y < READER_TOOL_SHEET_TOP && ui_rect_hit(body_rect(), x, y)))
            return reader_panel_action(ctx, x, y, true);
        // 翻页按用户选择的左右/上下分区；整页插图的边条也保持可点按。
        // Use the chosen left/right or top/bottom turn regions, including full-page image side strips.
        EpdRect tap_area = body_rect();
        if (reader_image_slots(s_page)) tap_area = ui_rect_union(tap_area, book_layout_image_rect());
        if (!ui_rect_hit(tap_area, x, y)) return APP_REDRAW_NONE;
        const bool zoomed = reader_image_zoomed();
        int target = (reader_zoom_mode() || image_hit)
            ? book_reader_tap_feed_any(&s_reader_tap, tap_area, x, y,
                                       app_settings_reader_vertical_turn(),
                                       app_settings_book_vertical(), ctx->now_ms)
            : book_reader_tap_feed(&s_reader_tap, tap_area, x, y,
                                   app_settings_reader_vertical_turn(),
                                   app_settings_book_vertical(), ctx->now_ms);
        // 放大后的单击不翻页；普通图片仍可通过双击缩放。
        // Zoomed taps do not turn; double tapping an image still zooms it.
        if (s_reader_tap.pending && zoomed) s_reader_tap.direction = 0;
        if (target == BOOK_READER_TAP_FULLSCREEN) {
            if (s_zoom_active) return inline_zoom_toggle(x, y);
            if (reader_single_image_page())
                return zoom_jump(zoomed ? READER_IMAGE_ZOOM_MIN : 2000, x, y);
            return inline_zoom_toggle(x, y);
        }
        if (target) return turn_page(ctx, target);
        return APP_REDRAW_NONE;
    }

    if (s_view == SHELF) {
        if (s_view == SHELF) {
            int tab = ui_nav_hit(x, y);
            if (tab >= 0) { ui_nav_request(ctx, tab); return APP_REDRAW_NONE; }
            if (s_query[0] && shelf_pager_circle_hit(shelf_search_clear_rect(), x, y))
                return shelf_search_clear(ctx);
            if (shelf_pager_circle_hit(shelf_search_rect(), x, y)) {
                search_begin();
                return APP_REDRAW_PAGE;
            }
        }
        if (s_view == SHELF && ui_rect_hit(shelf_manage_rect(), x, y)) {
            clear_selection();
            s_batch_confirm = false;
            s_batch_message[0] = 0;
            s_view = BULK;s_manage_books=false;
            s_bulk_selecting=false;s_bulk_grid=true;s_filter=0;sort_shelf(ctx);
            ctx->leaf = 0;
            return APP_REDRAW_PAGE;
        }
        if (s_view == SHELF && s_save_failed && y >= UI_CONTENT_BOTTOM - UI_PX_CAPTION && y < UI_CONTENT_BOTTOM) {
            retry_progress();
            return APP_REDRAW_PAGE;
        }
    }
    if (s_message[0] && !((s_view == SHELF || s_view == BULK) && s_visible_count)) return APP_REDRAW_NONE;
    int rows = shelf_rows();
    for (int row = 0; row < rows; ++row) if (ui_rect_hit(row_rect(row), x, y)) {
        int i = ctx->leaf * rows + row;
        if (s_view == SHELF && i < s_visible_count) {
            shelf_category_remember(ctx);
            if (s_shelf[i].removed) {
                s_managed = s_shelf[i]; s_view = MANAGE; s_file_removed = s_delete_confirm = true; s_clear_confirm = false;
                copy_text(s_manage_message, sizeof(s_manage_message), "文件已删除，进度清理失败，请重试");
            } else return queue_shelf_open(s_shelf[i].path);
        }
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
static void on_enter(app_ctx_t* ctx) {
    const bool from_files=s_manage_files_return&&!s_requested_open[0];
    s_manage_files_return=false;

    if (cover_lookup_resume()) return;
    if(s_manage_style_restore){
        s_manage_style_restore=false;read_pico_sd_info_t sd={0};
        if(s_view==BULK&&s_shelf_cache_valid&&read_pico_sd_get_info(&sd)==ESP_OK&&
           sd.present==s_cache_sd_present&&sd.mounted==s_cache_sd_mounted&&s_store_revision==book_store_revision()){
            s_pressed_control=-1;s_sort_menu=false;s_scan_pending=false;s_presented_view=-1;
            s_cache_shelf_style=app_settings_shelf_style();invalidate_covers();return;
        }
        s_requested_manage=true;
    }else{
        if(s_manage_books){s_shelf_cache_valid=false;s_count=s_visible_count=0;}
        s_manage_books=from_files;s_requested_manage|=from_files;
    }

    reader_indent_hold_cancel();
    s_shelf_key_mode=false;s_shelf_key_delta=s_shelf_key_pressed=0;
    shelf_category_init();
    s_category_menu=false;
    s_reader_tap.pending = false;
    s_shelf_page_pending = false;
    s_shelf_prepare_pending = s_shelf_read_index = false;
    // 设置页试按的旧事件不得在开书后翻页。/ Discard remote tests from earlier pages before opening a book.
    ble_pt_event_t old_key;
    ble_pt_raw_t old_raw;
    while (ble_pt_pop_key(&old_key)) {}
    while (ble_pt_pop_raw(&old_raw)) {}
    book_layout_set_spacing(app_settings_book_line_spacing(), app_settings_book_paragraph_spacing());
    book_layout_set_vertical_balance(true);
    book_layout_set_vertical_justify(true);
    book_layout_set_images_visible(!app_settings_reader_hide_images());
    // 插图通栏：整屏宽是面板常量，进入阅读页说一次，之后每次重排都沿用同一条带。
    // Full-bleed illustrations: the panel width is a constant, so publish it once per entry and
    // every later re-layout reuses the same band.
    book_layout_set_image_bleed_width(s_reader_has_background ? 0 : UI_LOCK_WIDTH);
    // 竖排是阅读设置里的手动开关，进页时同步给排版；关着就是原来的横排。
    // Vertical setting is a manual reader switch, published to the layout on entry; off is the
    // original horizontal setting.
    book_layout_set_vertical(app_settings_book_vertical());
    book_layout_set_typography(((int)app_settings_book_tracking() + APP_BOOK_TRACK_MIN));
    book_layout_set_first_line_indent(app_settings_book_indent());
    book_layout_set_first_line_indent_adjust(app_settings_book_indent_adjust());
    book_layout_set_reading_line(app_settings_book_reading_line());
    book_layout_set_reading_line_full(app_settings_book_reading_line_full());
    // 字体页可能刚改过书内字体开关；回正文时重排当前章，别让用户对着旧排版猜。
    // The font page may have just changed the embedded-face switch; re-typeset this chapter
    // so the reader is not left guessing at stale type.
    bool book_fonts = app_settings_book_fonts();
    if (book_fonts != s_book_fonts_applied) {
        s_book_fonts_applied = book_fonts;
        book_set_embedded_fonts(book_fonts);
        if (s_text && book_kind_is_structured(book_kind()))
            (void)load_chapter(ctx, s_chapter, reader_saved_offset(s_page), false);
    }
    s_reader_fullscreen = !app_settings_reader_show_status();
    s_bookmark_edit = s_bookmark_delete_confirm = s_bookmark_delete_error = false;
    s_bookmark_selected = 0;
    clear_selection();
    s_view = s_requested_manage ? BULK : SHELF;
    s_bulk_selecting=false;s_filter=0;
    s_reader_return_home = false;
    s_requested_manage = false;
    s_presented_view = -1;
    ctx->leaf = s_view==SHELF && s_categories ? s_categories[s_category_selected].pages[shelf_display_style()==5] : 0;
    s_px = app_settings_book_px();
    s_shelf_order = app_settings_shelf_order();
    s_recent_sort = s_shelf_order == 1 || s_shelf_order == 3;
    s_sort_menu = false;
    s_reader_edges = app_settings_book_edges();
    s_line_spacing = app_settings_book_line_spacing();
    // 传书页已停止并 join HTTP，安全注销且只丢弃对应路径的旧进度。
    // Transfer has stopped and joined HTTP; safely unregister only invalidated paths.
    pending_drop_invalidated();
    s_reader_panel = READER_PANEL_NONE;
    s_reader_slider = -1;
    s_clear_confirm = s_batch_confirm = false;
    s_pressed_control = -1;
    s_du_count = 0;
    s_shelf_feedback_pending = false;
    s_cover_batch_present_pending = false;
    s_reader_cleanup = false;
    s_poll_ms = 0;
    read_pico_sd_info_t sd = {0};
    esp_err_t media_err = read_pico_sd_get_info(&sd);
    bool reconcile=s_count>0&&(!s_shelf_cache_valid||s_store_revision!=book_store_revision());
    if(reconcile)s_count=s_visible_count=0;
    bool reuse = s_shelf_cache_valid && media_err != ESP_ERR_NOT_FINISHED &&
                 sd.present == s_cache_sd_present && sd.mounted == s_cache_sd_mounted &&
                 s_cache_shelf_style == app_settings_shelf_style() &&
                 s_store_revision == book_store_revision();
    if (reuse && s_shelf_recheck_on_return) {
        s_scan_pending = true;
        s_shelf_input_ms = s_poll_ms = ctx->now_ms;
    }
    s_shelf_recheck_on_return = false;
    if (reuse) {
        // 先用已预热的目录出首帧，完整扫描会补齐添加时间和阅读进度。
        // Paint from the warmed catalog first; the full scan will reconcile added dates and progress.
        if (s_shelf_index_preloaded) shelf_category_restore(ctx);
        else
        refresh_cached_progress(ctx);
        (void)open_requested_book(ctx);
    } else {
        // 已指定文件可直接打开；书架目录留到真正进入书架时再扫描。
        // Open a requested file directly; scan the shelf only when it is actually shown.
        if (open_requested_book(ctx)) {
            s_scan_pending = false;
            return;
        }
        if(s_shelf_open_queued && s_requested_resume_mode)return;
        s_scan_pending = true;
        s_poll_ms = ctx->now_ms;
        s_message[0] = 0;
        invalidate_covers();
        read_pico_sd_start_probe();
        if (s_view == SHELF) {
            s_count = s_visible_count = 0;
            s_shelf_cache_valid = false;
            s_shelf_read_index = !s_manage_books && !reconcile;
        } else if (!s_manage_books && !reconcile && shelf_cache_load(ctx, false)) {
            s_shelf_input_ms = ctx->now_ms;
        } else {
            s_count = s_visible_count = 0;
        }
    }

    // 先显示可以切页的书架框架，下一拍再读取名册和索引。
    s_shelf_prepare_pending = s_view == SHELF && !s_requested_open[0];

}
static void book_on_exit(app_ctx_t* ctx) {
    reader_margin_preview_release();
    s_shelf_ring_presented = s_shelf_ring_animated = false;
    s_shelf_prepare_pending = s_shelf_read_index = false;
    s_editor_from_bulk=false;
    s_rescan_prompt=s_import_all_pending=false;
    if(s_import_candidates){book_import_reset();s_import_candidates=false;s_shelf_cache_valid=false;}
    s_library_setup_pending=false;
    s_lock_reader_path[0] = 0; s_lock_reader_reopen = false;
    cancel_shelf_open();
    app_book_ticket_sample(ctx->now_ms, false);
    cover_lookup_cleanup();
    if (s_view == SHELF && s_scan_pending) s_shelf_recheck_on_return = true;
    invalidate_covers();
    rc_stop_auto();rc_cancel_side();s_rc_double_pending=false;
    book_shelf_page_pause();
    s_shelf_page_key_valid=s_shelf_page_loading=s_shelf_page_cached=false;
    reader_indent_hold_cancel();
    // 离开阅读页时丢掉未扫完的连续 DU 相位并还原缩放状态。
    // Leaving the reader drops unfinished continuous-DU phases and the zoom state.
    if (s_image_zoom_bw) continuous_du_reset();
    s_zoom_active = false;
    s_image_zoom = READER_IMAGE_ZOOM_MIN;
    s_image_zoom_bw = false;
    s_image_pan_active = false;
    s_image_zoom_page = SIZE_MAX;
    s_shelf_key_mode=false;s_shelf_key_delta=s_shelf_key_pressed=0;
    book_cover_jobs_cancel(s_cover_generation);s_cover_generation=0;
    shelf_category_remember(ctx);
    s_category_menu=false;
    s_reader_tap.pending = false;
    s_shelf_page_pending = false;
    ui_keyboard_end();
    s_presented_view = -1;
    free(s_editor_cover); s_editor_cover = NULL;
    s_pressed_control = -1;
    s_reader_slider = -1;
    save_progress();
    save_ticket_excerpt();
    s_reader_return_home = false;
    free(s_backgrounds); s_backgrounds = NULL; s_background_count = 0;
    free_book();
    free(s_next_fb);
    s_next_fb = NULL;
    reader_keep_free();
    if(s_prep_task){vTaskDelete(s_prep_task);s_prep_task=NULL;}
    if(s_prep_done){vSemaphoreDelete(s_prep_done);s_prep_done=NULL;}
    if (s_draw_lock) { vSemaphoreDelete(s_draw_lock); s_draw_lock = NULL; }
}
// 先停止使用旧卡句柄与字体预渲染，主循环随后切换内置字体。
// Stop old-card handles and font preparation before the loop switches to the builtin font.
static void book_on_media_lost(app_ctx_t* ctx) {
    book_library_invalidate();
    if (s_lock_reader_path[0] && !strcmp(s_lock_reader_path, s_path)) s_lock_reader_reopen = true;
    cancel_shelf_open();
    cover_lookup_cleanup();
    if (s_view == COVER_LOOKUP) s_view = BULK;
    rc_stop_auto();rc_cancel_side();s_rc_double_pending=false;
    shelf_cancel_neighbor();
    book_shelf_page_release();
    s_shelf_page_key_valid=s_shelf_page_loading=s_shelf_page_cached=false;
    reader_indent_hold_cancel();
    s_shelf_key_mode=false;s_shelf_key_delta=s_shelf_key_pressed=0;
    shelf_category_remember(ctx);
    s_category_menu=false;
    s_reader_tap.pending = false;
    lock_draw();
    save_progress();
    free_book();
    unlock_draw();
    free(s_editor_cover); s_editor_cover = NULL;
    s_view = SHELF;
    s_count = s_visible_count = 0;
    s_shelf_cache_valid = false;
    ++s_shelf_catalog_epoch;
    s_shelf_recheck_on_return = false;
    s_shelf_index_preloaded = false;
    free(s_shelf); s_shelf = NULL; s_shelf_capacity = 0;
    invalidate_covers();
    ctx->leaf = 0;
    s_reader_panel = READER_PANEL_NONE;
    s_reader_slider = -1;
    s_clear_confirm = s_batch_confirm = false;
    s_pressed_control = -1;
    s_scan_pending = true;
    s_du_count = 0;
    copy_text(s_message, sizeof(s_message), "TF 卡已移除");
}
static void book_on_media_ready(app_ctx_t* ctx) {
    (void)ctx;
    if (s_lock_reader_reopen) {
        s_lock_reader_reopen = false;
        if (pico_boot_asset_allowed(s_lock_reader_path) &&
            app_book_request_resume(s_lock_reader_path, s_lock_reader_fullscreen)) s_shelf_open_queued = true;
    }
    book_library_invalidate();
    s_shelf_cache_valid = false;
    if (s_view == SHELF) {
        s_shelf_prepare_pending = !s_requested_open[0];
        s_shelf_read_index = s_shelf_prepare_pending && !s_visible_count;
        s_scan_pending = true;
        ++s_shelf_catalog_epoch;
        invalidate_covers();
    }
}
// 控件编号仅用于保持按下与抬起命中同一个目标。/ IDs pair a press with release on the same control.
static int control_at(app_ctx_t* ctx, uint16_t x, uint16_t y, EpdRect* rect) {
    if((s_view==SHELF&&s_library_setup_pending)||s_rescan_prompt){
        for(unsigned i=0;i<2;++i){*rect=library_setup_choice(i);if(ui_rect_hit(*rect,x,y))return 750+(int)i;}
        *rect=(EpdRect){570,430,62,62};if(ui_rect_hit(*rect,x,y))return 758;
        return -1;
    }
    if (s_view==SHELF && (s_category_menu || ui_rect_hit((EpdRect){24,79,326,74},x,y))) return -1;
    if (s_view == BULK) return bulk_control_at(ctx, x, y, rect);
    if (s_view == MANAGE) {
        *rect = manage_back_rect();
        if (ui_rect_hit(*rect, x, y)) return 711;
    }
    if (s_view == IMPORT) {
        *rect = (EpdRect){36, 79, 58, 58};
        if (ui_rect_hit(*rect, x, y)) return 700;
        for (int i = 0; i < 6; ++i) {
            *rect = import_rect(i);
            if (ui_rect_hit(*rect, x, y)) return 701 + i;
        }
        int tab = ui_nav_hit(x, y);
        if (tab >= 0) { *rect = (EpdRect){tab * 171, UI_NAV_TOP, 171, 120}; return 707 + tab; }
        return -1;
    }
    if (s_view == SEARCH) {
        for (int i = 0; i < 45; ++i) { *rect = search_rect(i); if (ui_rect_hit(*rect, x, y)) return 500 + i; }
        return -1;
    }
    if (s_view == MANAGE) {
        if (!s_clear_confirm && !s_file_removed) {
            *rect = (EpdRect){UI_MARGIN, manage_panel().y + manage_panel().height - 274, ui_content_width(), 68};
            if (ui_rect_hit(*rect, x, y)) return 405;
            *rect = (EpdRect){UI_MARGIN, manage_panel().y + manage_panel().height - 190, ui_content_width(), 68};
            if (ui_rect_hit(*rect, x, y)) return 404;
        }
        int count = s_clear_confirm || s_file_removed ? 2 : 3;
        for (int i = 0; i < count; ++i) {
            *rect = manage_rect(i, count);
            if (ui_rect_hit(*rect, x, y)) return s_clear_confirm ? 300 + i : s_file_removed && i == 1 ? 403 : 400 + i;
        }
        return -1;
    }
    if (s_clear_confirm) {
        for (int i = 0; i < 2; ++i) {
            *rect = ui_row_rect(i, 2, 610, UI_BTN_H);
            if (ui_rect_hit(*rect, x, y)) return 300 + i;
        }
        return -1;
    }
    if (s_view == READING) {
        if (reader_tools_visible()) for (int i = 0; i < BOOK_TOOL_COUNT; ++i) {
            *rect = tool_rect(i);
            if (ui_rect_hit(*rect, x, y)) return 200 + i;
        }
        return -1;
    }
    if (s_view != SHELF) for (int i = 0; i < 3; ++i) {
        *rect = ui_bar_rect(i, 3);
        if (ui_rect_hit(*rect, x, y)) return 100 + i;
    }
    if (s_view == SHELF && ui_rect_hit(shelf_manage_rect(), x, y)) { *rect = shelf_manage_rect(); return 114; }
    if(s_view==SHELF&&s_query[0]&&shelf_pager_circle_hit(shelf_search_clear_rect(),x,y)){*rect=shelf_search_clear_rect();return 113;}
    if(s_view==SHELF&&shelf_pager_circle_hit(shelf_search_rect(),x,y)){*rect=shelf_search_rect();return 112;}
    if (s_view == SHELF && (s_shelf_ring_presented || !shelf_cover_frame_ready())) return -1;
    if (s_message[0] && !((s_view == SHELF || s_view == BULK) && s_visible_count)) return -1;
    int rows = shelf_rows();
    int count = s_visible_count;
    for (int row = 0; row < rows && ctx->leaf * rows + row < count; ++row) {
        *rect = row_rect(row);
        if (ui_rect_hit(*rect, x, y)) return row;
    }
    return -1;
}
static app_redraw_t paint_control(app_ctx_t* ctx, EpdRect rect) {
    if (s_view == SHELF && shelf_display_style() == 5) {
        for (int row = 0; row < shelf_rows(); ++row) {
            EpdRect target = row_rect(row);
            if (memcmp(&rect, &target, sizeof(rect))) continue;
            s_area = paint_list_cover_feedback(ctx, row);
            s_mode = app_settings_main_fast_refresh() ? MODE_DU : MODE_GL16;
            s_shelf_feedback_pending = true;
            return APP_REDRAW_AREA;
        }
    }
    render(ctx, ctx->fb);
    s_mode = MODE_DU;
    s_shelf_feedback_pending = false;
    if (s_view == SHELF) {
        for (int row = 0; row < shelf_rows(); ++row) {
            EpdRect target = row_rect(row);
            if (rect.x != target.x || rect.y != target.y ||
                rect.width != target.width || rect.height != target.height) continue;
            // 覆盖抽出前后的并集，释放或取消时也擦净上方的旧封面。
            // Refresh both book positions so release or cancellation clears the lifted edge.
            rect.y -= SHELF_BOOK_LIFT_PX;
            rect.height += SHELF_BOOK_LIFT_PX;
            s_mode = MODE_GL16;
            s_shelf_feedback_pending = true;
            break;
        }
    }
    s_area = rect;
    return APP_REDRAW_AREA;
}
// 底部手势在当前排版上显示或收起工具栏；模态页保留自己的手势。
// Bottom gestures toggle tools over the current layout; modal pages retain their gestures.
static app_redraw_t reader_tools_swipe(app_ctx_t*ctx,const ui_gesture_event_t*ev,bool*handled){return rc_bottom_swipe(ctx,ev,handled);}
// 左右滑动始终可用；上下点按模式另外保留上下滑动。
// Horizontal swipes work in both tap modes; vertical mode also keeps vertical swipes.
static int reader_swipe_direction(ui_gesture_type_t type, bool vertical) {
    int direction = 0;
    if (type == UI_GESTURE_SWIPE_L || (vertical && type == UI_GESTURE_SWIPE_U)) direction = 1;
    else if (type == UI_GESTURE_SWIPE_R || (vertical && type == UI_GESTURE_SWIPE_D)) direction = -1;
    if (direction && !vertical && app_settings_book_vertical()) direction = -direction;
    return direction;
}

static int shelf_search_jump_key_at(int x, int y) {
    if (ui_rect_hit(s_shelf_jump_back, x, y)) return 12;
    for (int key = 0; key < 14; ++key) {
        if (ui_rect_hit(page_number_key_rect(SHELF_JUMP_TOP, key), x, y)) return key;
    }
    return -1;
}

static app_redraw_t shelf_search_jump_commit(app_ctx_t *ctx) {
    const int page = shelf_jump_parse(s_shelf_jump_digits, s_shelf_jump_pages);
    if (!page) {
        s_shelf_jump_error = true;
        return APP_REDRAW_AREA;
    }
    search_finish(ctx, strcmp(s_search_draft, s_query) != 0);
    if (shelf_turn_page(ctx, page - 1 - ctx->leaf) == APP_REDRAW_NONE) shelf_category_remember(ctx);
    return APP_REDRAW_PAGE;
}

static app_redraw_t shelf_search_jump_gesture(app_ctx_t *ctx, const ui_gesture_event_t *event) {
    if (event->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    const int key = shelf_search_jump_key_at(event->x0, event->y0);
    if (key < 0 || key != shelf_search_jump_key_at(event->x, event->y)) return APP_REDRAW_NONE;
    if (key == 12) return shelf_search_jump_back();
    if (key == 13) {
        const app_redraw_t redraw = shelf_search_jump_commit(ctx);
        if (redraw != APP_REDRAW_AREA) return redraw;
    } else {
        const size_t len = strlen(s_shelf_jump_digits);
        if (key == 9) s_shelf_jump_digits[0] = 0;
        else if (key == 11) {
            if (len) s_shelf_jump_digits[len - 1] = 0;
        } else if (len + 1 < sizeof(s_shelf_jump_digits)) {
            s_shelf_jump_digits[len] = (char)('0' + (key == 10 ? 0 : key + 1));
            s_shelf_jump_digits[len + 1] = 0;
        }
        s_shelf_jump_error = false;
    }
    draw_shelf_jump_value(ctx->fb);
    s_area = ui_rect_union(s_shelf_jump_value, s_shelf_jump_hint);
    return APP_REDRAW_AREA;
}

static app_redraw_t reader_chapter_jump_gesture(app_ctx_t *ctx,const ui_gesture_event_t *ev,bool *handled) {
    *handled=false;
    // 数字键必须按下和抬起落在同一控件；拖离、滑动与取消不提交页码。
    // A digit requires matching start/end controls; movement, swipes and cancellation never commit.
    if (s_view == READING && (s_reader_panel == READER_PANEL_STATS || s_reader_panel == READER_PANEL_CHAPTER_JUMP)) {
        *handled=true;
        if(ev->type==UI_GESTURE_TAP){
            int start=reader_chapter_jump_hit(ev->x0,ev->y0);
            if(start>=0&&start==reader_chapter_jump_hit(ev->x,ev->y))
                return reader_chapter_jump_action(ctx,ev->x0,ev->y0);
        }
        return APP_REDRAW_NONE;
    }
    if(reader_chapter_undo_visible()&&ev->type==UI_GESTURE_TAP&&
       ui_rect_hit(reader_chapter_undo_rect(),ev->x0,ev->y0)&&ui_rect_hit(reader_chapter_undo_rect(),ev->x,ev->y)){
        *handled=true;return reader_chapter_jump_commit(ctx,0,true);
    }
    return APP_REDRAW_NONE;
}
// 跟手帧直接写入现有帧缓冲，沿用局部 DU。松手后再做一次灰阶定稿。
// Motion writes directly into the existing framebuffer and uses area DU. Grayscale settles on release.
static app_redraw_t __attribute__((optimize("Os"))) zoom_frame(app_ctx_t* ctx) {
    if (ctx->now_ms - s_image_zoom_draw_ms < 32) return APP_REDRAW_NONE;
    const int motion = abs(s_image_zoom_cx - s_image_zoom_presented.cx) +
                       abs(s_image_zoom_cy - s_image_zoom_presented.cy);
    if (motion < 3 && abs(s_image_zoom - s_image_zoom_presented.scale) < 12)
        return APP_REDRAW_NONE;
    EpdRect band = book_layout_image_rect();
    const EpdRect visible = reader_area();
    int bottom = band.y + band.height;
    if (band.y < visible.y) band.y = visible.y;
    if (bottom > visible.y + visible.height) bottom = visible.y + visible.height;
    band.height = bottom - band.y;
    if (band.height <= 0) return APP_REDRAW_NONE;
    s_zoom_motion_area = band;
    s_zoom_present = ZOOM_PRESENT_MOTION;
    return APP_REDRAW_AREA;
}

// 松手才把跟手帧换回灰阶；缩回原尺寸时仍保持同一次手势。
// Restore grayscale on release; reaching original size stays within the same gesture.
static app_redraw_t zoom_settle(void) {
    s_image_zoom_start_distance = 0;
    s_image_pan_active = false;
    if (s_image_zoom_page != s_page || !reader_zoom_image()) return APP_REDRAW_NONE;
    if (!s_image_zoom_bw && s_image_zoom == s_image_zoom_presented.scale &&
        s_image_zoom_cx == s_image_zoom_presented.cx && s_image_zoom_cy == s_image_zoom_presented.cy)
        return APP_REDRAW_NONE;
    s_image_zoom_bw = false;
    s_image_zoom_draw_ms = 0;
    zoom_record_presented();
    continuous_du_reset();
    s_zoom_present = ZOOM_PRESENT_GRAY;
    return APP_REDRAW_FULL;
}

static bool wants_pinch(app_ctx_t* ctx) {
    (void)ctx;
    return reader_zoom_mode();
}

// 双指缩放与平移：两指中点是缩放锚点，中点移动连同单指拖动都直接平移图片。
// Two-finger zoom and pan: the contact midpoint anchors the scale, and moving that midpoint --
// or dragging with one finger -- pans the image.
static app_redraw_t on_pinch(app_ctx_t* ctx, const app_pinch_t* pinch) {
    if (s_reader_panel == READER_PANEL_FONT_RECOVERY) return APP_REDRAW_NONE;
    if (!pinch || !reader_zoom_mode()) return APP_REDRAW_NONE;
    EpdRect band = book_layout_image_rect();
    if (!pinch->active) return zoom_settle();
    const EpdRect screen = {0, 0, UI_LOCK_WIDTH, UI_LOCK_HEIGHT};
    if (!ui_rect_hit(screen, pinch->ax, pinch->ay) || !ui_rect_hit(screen, pinch->bx, pinch->by))
        return APP_REDRAW_NONE;
    if (!s_image_zoom_start_distance &&
        (!ui_rect_hit(reader_area(),pinch->ax,pinch->ay) ||
         !ui_rect_hit(reader_area(),pinch->bx,pinch->by))) return APP_REDRAW_NONE;
    int dx = (int)pinch->bx - (int)pinch->ax, dy = (int)pinch->by - (int)pinch->ay;
    uint32_t distance = reader_sqrt((uint32_t)(dx * dx + dy * dy));
    int mx = ((int)pinch->ax + (int)pinch->bx) / 2;
    int my = ((int)pinch->ay + (int)pinch->by) / 2;
    if (s_image_zoom_page != s_page) {
        s_image_zoom_page = s_page;
        s_image_zoom = READER_IMAGE_ZOOM_MIN;
        s_image_zoom_cx = band.x + band.width / 2;
        s_image_zoom_cy = band.y + band.height / 2;
        s_image_zoom_start_distance = 0;
        s_image_zoom_draw_ms = 0;
        zoom_record_presented();
    }
    // 起点太近时比值不可靠，等两指张开一点再记基准；锚点存成 1:1 基准像素下的偏移。
    // A too-near start makes the ratio unreliable, so wait for the fingers to spread; the
    // anchor is stored as an offset in 1:1 base pixels.
    if (!s_image_zoom_start_distance) {
        if (distance < 24) return APP_REDRAW_NONE;
        s_image_zoom_start_distance = distance;
        s_image_zoom_start_scale = s_image_zoom;
        s_image_zoom_anchor_dx = (mx - s_image_zoom_cx) * READER_IMAGE_ZOOM_MIN / s_image_zoom;
        s_image_zoom_anchor_dy = (my - s_image_zoom_cy) * READER_IMAGE_ZOOM_MIN / s_image_zoom;
        return APP_REDRAW_NONE;
    }
    int scale = (int)((int64_t)s_image_zoom_start_scale * distance / s_image_zoom_start_distance);
    if (scale < READER_IMAGE_ZOOM_MIN) scale = READER_IMAGE_ZOOM_MIN;
    if (scale > READER_IMAGE_ZOOM_MAX) scale = READER_IMAGE_ZOOM_MAX;
    int cx = mx - (int)((int64_t)s_image_zoom_anchor_dx * scale / READER_IMAGE_ZOOM_MIN);
    int cy = my - (int)((int64_t)s_image_zoom_anchor_dy * scale / READER_IMAGE_ZOOM_MIN);
    int base_w = 0, base_h = 0;
    reader_image_base_size(&base_w, &base_h);
    int w = (int)((int64_t)base_w * scale / READER_IMAGE_ZOOM_MIN);
    int h = (int)((int64_t)base_h * scale / READER_IMAGE_ZOOM_MIN);
    reader_image_clamp_center(&cx, &cy, w, h, band);
    s_image_zoom = scale;
    s_image_zoom_cx = cx;
    s_image_zoom_cy = cy;
    return zoom_frame(ctx);
}

// 缩放后单指拖动平移；拖动结束吃掉这次滑动，不翻页也不切工具栏。
// One-finger pan while zoomed; the ending swipe is swallowed so it neither turns the page nor
// toggles the toolbar.
static app_redraw_t image_zoom_gesture(app_ctx_t* ctx, const ui_gesture_event_t* ev, bool* handled) {
    *handled = false;
    if (!ui_rect_hit(reader_area(), ev->x0, ev->y0) ||
        !reader_zoom_mode() || s_image_zoom_page != s_page ||
        s_image_zoom <= READER_IMAGE_ZOOM_MIN) {
        s_image_pan_active = false;
        return APP_REDRAW_NONE;
    }
    if (ev->type == UI_GESTURE_PRESS) {
        s_image_pan_active = false;
        s_image_pan_x = ev->x; s_image_pan_y = ev->y;
        return APP_REDRAW_NONE;
    }
    if (ev->type == UI_GESTURE_MOVE) {
        int dx = (int)ev->x - (int)s_image_pan_x, dy = (int)ev->y - (int)s_image_pan_y;
        int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
        if (!s_image_pan_active && ax + ay < 8) return APP_REDRAW_NONE;
        s_image_pan_active = true;
        s_image_pan_x = ev->x; s_image_pan_y = ev->y;
        EpdRect band = book_layout_image_rect();
        int base_w = 0, base_h = 0;
        reader_image_base_size(&base_w, &base_h);
        int cx = s_image_zoom_cx + dx, cy = s_image_zoom_cy + dy;
        reader_image_clamp_center(&cx, &cy,
            (int)((int64_t)base_w * s_image_zoom / READER_IMAGE_ZOOM_MIN),
            (int)((int64_t)base_h * s_image_zoom / READER_IMAGE_ZOOM_MIN), band);
        *handled = true;
        s_image_zoom_cx = cx; s_image_zoom_cy = cy;
        return zoom_frame(ctx);
    }
    if (s_image_pan_active) {
        s_image_pan_active = false;
        *handled = true;
        return zoom_settle();
    }
    return APP_REDRAW_NONE;
}

static app_redraw_t reader_font_recovery_gesture(app_ctx_t *ctx, const ui_gesture_event_t *ev) {
    (void)ctx;
    if (ev->type != UI_GESTURE_TAP) return APP_REDRAW_NONE;
    for (int i = 0; i < 2; ++i) {
        EpdRect button = reader_font_recovery_button(i);
        if (!ui_rect_hit(button, ev->x0, ev->y0) || !ui_rect_hit(button, ev->x, ev->y)) continue;
        if (i) s_font_restart_pending = true;
        else { reader_font_recovery_reset(); s_reader_panel = READER_PANEL_FONT_PICKER; }
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
static app_redraw_t shelf_sort_gesture(app_ctx_t*ctx,const ui_gesture_event_t*ev){
    if(ev->type!=UI_GESTURE_TAP)return APP_REDRAW_NONE;
    const int modes[]={1,2,0,3};
    for(int i=0;i<4;++i){EpdRect r=shelf_sort_menu_rect(i);
        if(ui_rect_hit(r,ev->x0,ev->y0)&&ui_rect_hit(r,ev->x,ev->y)){
            int mode=modes[i];(void)shelf_order_apply(ctx,mode,mode==shelf_order_mode()?shelf_order_desc():mode!=0);return APP_REDRAW_PAGE;}}
    for(int i=0;i<2;++i){EpdRect r={390+i*124,482,122,46};
        if(ui_rect_hit(r,ev->x0,ev->y0)&&ui_rect_hit(r,ev->x,ev->y)){(void)shelf_order_apply(ctx,shelf_order_mode(),i==1);return APP_REDRAW_PAGE;}}
    s_sort_menu=false;return APP_REDRAW_PAGE;
}
#if defined(ESP_PLATFORM) && defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("Os")))
#endif
static app_redraw_t gesture_event(app_ctx_t* ctx, const ui_gesture_event_t* ev) {
    if((s_view==SHELF&&s_library_setup_pending)||s_rescan_prompt){
        if(ev->type==UI_GESTURE_TAP)return library_setup_action(ctx,ev->x0,ev->y0);
        return APP_REDRAW_NONE;
    }
    if (s_view == COVER_LOOKUP) return cover_lookup_gesture(ev);
    if (s_view == SHELF_JUMP) return shelf_search_jump_gesture(ctx, ev);
    if (s_view == SHELF) s_shelf_input_ms = ctx->now_ms;
    if(s_view==SHELF&&s_sort_menu)return shelf_sort_gesture(ctx,ev);
    app_redraw_t pager_redraw;
    if (shelf_pager_event(ctx, ev, &pager_redraw)) return pager_redraw;
    if (s_view == READING && s_search_preview && s_reader_panel == READER_PANEL_NONE) {
        if (ev->type == UI_GESTURE_TAP) {
            if (ui_rect_hit(search_preview_back_rect(), ev->x0, ev->y0) &&
                ui_rect_hit(search_preview_back_rect(), ev->x, ev->y))
                return book_search_preview_back();
            if (ui_rect_hit(search_preview_commit_rect(), ev->x0, ev->y0) &&
                ui_rect_hit(search_preview_commit_rect(), ev->x, ev->y))
                return book_search_preview_commit();
            if (ui_rect_hit(search_preview_panel_rect(), ev->x0, ev->y0)) return APP_REDRAW_NONE;
            EpdRect tap_area = body_rect();
            if (ui_rect_hit(tap_area, ev->x0, ev->y0) && !book_reader_center(tap_area, ev->x0, ev->y0)) {
                int target = book_reader_tap_feed(&s_reader_tap, tap_area, ev->x0, ev->y0,
                                                  app_settings_reader_vertical_turn(),
                                                  app_settings_book_vertical(), ctx->now_ms);
                if (target == -1 || target == 1) return turn_page(ctx, target);
            }
            return APP_REDRAW_NONE;
        }
        if (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R ||
            ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_D) {
            int direction = reader_swipe_direction(ev->type, app_settings_reader_vertical_turn());
            if (direction) { ctx->user_activity = true; return turn_page(ctx, direction); }
        }
        return APP_REDRAW_NONE;
    }
    if (s_view == READING && s_reader_panel == READER_PANEL_FONT_RECOVERY)
        return reader_font_recovery_gesture(ctx, ev);
    if (s_view == READING && s_reader_panel == READER_PANEL_MARGINS)
        return reader_margin_gesture(ctx, ev);
    bool tools_handled = false;
    app_redraw_t tools_redraw = reader_tools_swipe(ctx, ev, &tools_handled);
    if (tools_handled) return tools_redraw;
    bool zoom_handled = false;
    app_redraw_t zoom_redraw = image_zoom_gesture(ctx, ev, &zoom_handled);
    if(zoom_handled){rc_pause_auto();return zoom_redraw;}
    bool rc_handled=false;app_redraw_t rc_result=rc_gesture(ctx,ev,&rc_handled);if(rc_handled)return rc_result;
    bool indent_handled=false;
    app_redraw_t indent_redraw=reader_indent_gesture(ctx,ev,&indent_handled);
    if(indent_handled)return indent_redraw;
    if (s_view==SHELF && (s_category_menu || ui_rect_hit((EpdRect){24,79,326,74},ev->x0,ev->y0)))
        return shelf_category_gesture(ctx,ev);
    if (s_view == READING && (s_reader_panel == READER_PANEL_BACKGROUND ||
        s_reader_panel == READER_PANEL_BACKGROUND_PREVIEW) &&
        (ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_D)) {
        return reader_background_step(ev->type == UI_GESTURE_SWIPE_U ? 1 : -1);
    }
    if (ev->type == UI_GESTURE_CANCEL || ev->type == UI_GESTURE_LONG_PRESS ||
        ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R ||
        ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_D ||
        (ev->type == UI_GESTURE_PRESS && !reader_zoom_mode() &&
         !reader_page_image_hit(ev->x0, ev->y0) &&
         !book_reader_center(body_rect(), ev->x0, ev->y0)))
        s_reader_tap.pending = false;
    bool jump_handled=false;
    app_redraw_t jump_redraw=reader_chapter_jump_gesture(ctx,ev,&jump_handled);
    if(jump_handled)return jump_redraw;
    bool input_feedback = false;
    if (s_view == SEARCH || s_view == EDIT) {
        if (ev->type == UI_GESTURE_PRESS)
            return ui_keyboard_press(ev->x0, ev->y0, UI_SYSTEM_KEYBOARD_TOP, ctx->now_ms) ? editor_paint(ctx, false) : APP_REDRAW_NONE;
        input_feedback = ev->type != UI_GESTURE_LONG_PRESS && ui_keyboard_release();
    }
    if (s_view == SEARCH) {
        if (ev->type == UI_GESTURE_TAP) return action_at(ctx, ev->x0, ev->y0);
        if (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R) {
            if (!ui_keyboard_page(ev->type == UI_GESTURE_SWIPE_L ? 1 : -1) && !input_feedback) return APP_REDRAW_NONE;
            return editor_paint(ctx, false);
        }
        return input_feedback ? editor_paint(ctx, false) : APP_REDRAW_NONE;
    }
    if (s_view == TOC) {
        if (s_toc_jump_open) {
            if (ev->type == UI_GESTURE_PRESS &&
                book_toc_jump_hit(ev->x0, ev->y0) == BOOK_TOC_JUMP_TRACK) {
                s_toc_jump_drag = true;
                s_toc_jump_percent = book_toc_jump_percent(ev->x0);
                if (!ctx->fb) return APP_REDRAW_PAGE;
                render(ctx, ctx->fb);
                s_area = (EpdRect){44, 356, 596, 572};
                s_mode = MODE_GL16;
                return APP_REDRAW_AREA;
            }
            if (s_toc_jump_drag && ev->type == UI_GESTURE_MOVE) {
                int next = book_toc_jump_percent(ev->x);
                if (next == s_toc_jump_percent) return APP_REDRAW_NONE;
                s_toc_jump_percent = next;
                if (!ctx->fb) return APP_REDRAW_PAGE;
                render(ctx, ctx->fb);
                s_area = (EpdRect){44, 356, 596, 572};
                s_mode = MODE_GL16;
                return APP_REDRAW_AREA;
            }
            if (s_toc_jump_drag && ev->type != UI_GESTURE_PRESS) {
                const bool committed = ev->type != UI_GESTURE_CANCEL || ctx->released;
                s_toc_jump_drag = false;
                if (committed) {
                    s_toc_jump_percent = book_toc_jump_percent(ev->x);
                    return toc_jump_preview(ctx);
                }
                return APP_REDRAW_PAGE;
            }
            if (ev->type == UI_GESTURE_TAP) return action_at(ctx, ev->x0, ev->y0);
            return APP_REDRAW_NONE;
        }
        if (ev->type == UI_GESTURE_TAP) {
            int start = book_toc_hit(ev->x0, ev->y0, ctx->leaf, book_navigation_count());
            int end = book_toc_hit(ev->x, ev->y, ctx->leaf, book_navigation_count());
            if (start != -1 && start == end) return action_at(ctx, ev->x0, ev->y0);
        }
        if (ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_D) {
            int next = ctx->leaf + (ev->type == UI_GESTURE_SWIPE_U ? 1 : -1);
            if (next >= 0 && next < leaves()) { ctx->leaf = next; return APP_REDRAW_PAGE; }
        }
        return APP_REDRAW_NONE;
    }
    if (s_view == BOOK_SEARCH) {
        if (ev->type == UI_GESTURE_TAP) {
            int start = book_toc_search_hit(ev->x0, ev->y0, s_book_search_page, &s_book_search);
            int end = book_toc_search_hit(ev->x, ev->y, s_book_search_page, &s_book_search);
            if (start != -1 && start == end) return action_at(ctx, ev->x0, ev->y0);
        }
        if (!book_search_active(&s_book_search) &&
            (ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_D)) {
            const int pages = book_search_pages(&s_book_search, BOOK_TOC_SEARCH_ROWS);
            int next = s_book_search_page + (ev->type == UI_GESTURE_SWIPE_U ? 1 : -1);
            if (next >= 0 && next < pages) { s_book_search_page = next; return APP_REDRAW_PAGE; }
        }
        return APP_REDRAW_NONE;
    }
    if (s_view == EDIT) {
        if (ev->type == UI_GESTURE_TAP) return editor_action(ctx, ev->x0, ev->y0);
        if (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R)
            return (ui_keyboard_page(ev->type == UI_GESTURE_SWIPE_L ? 1 : -1) || input_feedback) ? editor_paint(ctx, false) : APP_REDRAW_NONE;
        return input_feedback ? editor_paint(ctx, false) : APP_REDRAW_NONE;
    }
    if (s_view == SHELF && ev->type == UI_GESTURE_TAP && ui_nav_hit(ev->x0, ev->y0) >= 0) {
        ui_nav_request(ctx, ui_nav_hit(ev->x0, ev->y0));
        return APP_REDRAW_NONE;
    }
    if (s_view == READING && ev->type != UI_GESTURE_PRESS) s_stats_activity_ms = ctx->now_ms;
    if (s_view == READING &&
        (s_reader_panel == READER_PANEL_FONT_SETTINGS || s_reader_panel == READER_PANEL_LAYOUT_SETTINGS)) {
        if (ev->type == UI_GESTURE_PRESS) {
            int slider = reader_slider_at(ev->x0, ev->y0);
            if (slider >= 0) {
                reader_slider_begin(slider, ev->x0);
                if (slider == 0 && s_reader_preview_px == s_px) return APP_REDRAW_NONE;
                return reader_slider_feedback(ctx, slider);
            }
        } else if (s_reader_slider >= 0) {
            if (ev->type == UI_GESTURE_MOVE) {
                int slider = s_reader_slider;
                int previous_px = s_reader_preview_px;
                reader_slider_move(ev->x);
                if (slider == 0 && s_reader_preview_px == previous_px) return APP_REDRAW_NONE;
                return reader_slider_feedback(ctx, slider);
            }
            if (ev->type == UI_GESTURE_TAP || ev->type == UI_GESTURE_SWIPE_L ||
                ev->type == UI_GESTURE_SWIPE_R || ev->type == UI_GESTURE_SWIPE_U ||
                ev->type == UI_GESTURE_SWIPE_D || ev->type == UI_GESTURE_LONG_PRESS) {
                if (!s_reader_slider_endpoint) reader_slider_move(ev->x);
                return reader_slider_commit(ctx);
            }
            if (ev->type == UI_GESTURE_CANCEL) {
                const int slider = s_reader_slider;
                s_reader_slider = -1;
                return slider == 0 ? reader_slider_feedback(ctx, slider) : APP_REDRAW_PAGE;
            }
        }
    }
    if (s_view == READING && s_reader_panel == READER_PANEL_FONT_PICKER &&
        (ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_D)) {
        return reader_font_page_key(ev->type == UI_GESTURE_SWIPE_U ? UI_KEY_3 : UI_KEY_1);
    }
    EpdRect start_rect = {0}, end_rect = {0};
    int start = control_at(ctx, ev->x0, ev->y0, &start_rect);
    int end = control_at(ctx, ev->x, ev->y, &end_rect);
    if (ev->type == UI_GESTURE_PRESS) {
        if ((s_view == SHELF && ((start >= 0 && start < shelf_rows()) || (start >= 112 && start <= 114))) ||
            (s_view == READING && reader_tools_visible() && !s_clear_confirm)) {
            s_pressed_control = -1;
            return APP_REDRAW_NONE;
        }
        s_pressed_control = start;
        return start >= 0 ? paint_control(ctx, start_rect) : APP_REDRAW_NONE;
    }
    bool decorated = s_pressed_control >= 0;
    s_pressed_control = -1;
    if (ev->type == UI_GESTURE_LONG_PRESS && start == end) {
        if(s_view==BULK)return bulk_select_row(ctx,start);
        if (s_view == SHELF && start >= 0 && start < shelf_rows() && !s_clear_confirm) {
            s_managed = s_shelf[ctx->leaf * shelf_rows() + start];
            manage_load_excerpt();
            s_view = MANAGE;
            s_clear_confirm = false;
            s_delete_confirm = s_file_removed = s_managed.removed;
            copy_text(s_manage_message, sizeof(s_manage_message), s_file_removed ? "文件已删除，进度清理失败，请重试" : "");
            return APP_REDRAW_PAGE;
        }
        if (s_view == READING && !s_toolbar && !s_clear_confirm &&
            ui_rect_hit(reader_area(), ev->x0, ev->y0) && ui_rect_hit(body_rect(), ev->x0, ev->y0)) {
            save_progress();
            set_reader_view(TOC);
            s_message[0] = 0;
            size_t toc = current_toc_position();
            ctx->leaf = book_toc_open(toc);
            return APP_REDRAW_PAGE;
        }
    }
    if (ev->type == UI_GESTURE_TAP && !shelf_waiting_for_index()) {
        if (start >= 0 && start == end) {
            // 确认点开后只推封面上移，开书再释放缓存。/ Lift only on a confirmed tap, before opening releases the cover.
            if (s_view == SHELF && s_presented_view == SHELF && !s_shelf_page_pending &&
                start < shelf_rows() && !s_shelf[ctx->leaf * shelf_rows() + start].removed) {
                s_pressed_control = start;
                (void)present(ctx, paint_control(ctx, start_rect));
                s_pressed_control = -1;
            }
            app_redraw_t result = action_at(ctx, ev->x0, ev->y0);
            if (s_shelf_open_queued || ctx->request_app || ctx->request_menu || ctx->request_return) return result;
            return result != APP_REDRAW_NONE ? result : paint_control(ctx, start_rect);
        }
        if (start < 0 && end < 0 && s_view == READING && !s_clear_confirm)
            return action_at(ctx, ev->x0, ev->y0);
    }
    if (!s_clear_confirm && !shelf_waiting_for_index()) {
        if (s_view == READING && (!s_toolbar || (s_reader_panel == READER_PANEL_TOOLS && ev->y0 < READER_TOOL_SHEET_TOP)) &&
            ui_rect_hit(reader_area(), ev->x0, ev->y0) && ui_rect_hit(body_rect(), ev->x0, ev->y0)) {
            int direction = reader_swipe_direction(ev->type, app_settings_reader_vertical_turn());
            if (direction) { ctx->user_activity = true; return turn_page(ctx, direction); }
        } else if (s_view == SHELF && (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R)) {
            app_redraw_t result = shelf_turn_page(ctx, ev->type == UI_GESTURE_SWIPE_L ? 1 : -1);
            if (result != APP_REDRAW_NONE) return result;
        } else if ((s_view == BULK && !s_batch_confirm && !s_sort_menu) &&
                   (ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_D ||
                    ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R)) {
            return bulk_turn_page(ctx,
                (ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_L) ? 1 : -1);
        }
    }
    return decorated ? paint_control(ctx, start_rect) : APP_REDRAW_NONE;
}
static app_redraw_t __attribute__((optimize("Os"))) reader_key_action(app_ctx_t *ctx, app_reader_key_action_t action) {
    s_reader_tap.pending = false;
    switch (action) {
        case APP_READER_KEY_PREV: case APP_READER_KEY_NEXT:
            s_stats_activity_ms = ctx->now_ms;
            return turn_page(ctx, action == APP_READER_KEY_PREV ? -1 : 1);
        case APP_READER_KEY_HOME: return reader_return(ctx);
        case APP_READER_KEY_FULLSCREEN: return toggle_reader_fullscreen(ctx);
        case APP_READER_KEY_REFRESH: return reader_manual_refresh(ctx);
        case APP_READER_KEY_TOOLS:
            return rc_open(ctx, reader_tools_visible() ? READER_PANEL_NONE : READER_PANEL_TOOLS);
        default: return APP_REDRAW_NONE;
    }
}
static app_redraw_t on_key(app_ctx_t* ctx, int key) {
    if (s_view == SHELF_JUMP)
        return key == UI_KEY_2 || key == UI_KEY_3 ? shelf_search_jump_back() : APP_REDRAW_NONE;
    if(key==UI_KEY_2&&(s_view==BULK||s_rescan_prompt))return bulk_return_shelf(ctx);
    if((s_view==SHELF&&s_library_setup_pending)||s_rescan_prompt){return key==UI_KEY_1?library_setup_action(ctx,601,460):APP_REDRAW_NONE;}
    if (s_view == COVER_LOOKUP) {
        if (key == UI_KEY_2) return cover_lookup_back();
        if (key == UI_KEY_1) return cover_lookup_page(-1);
        if (key == UI_KEY_3) return cover_lookup_page(1);
        return APP_REDRAW_NONE;
    }
    rc_pause_auto();rc_cancel_side();s_rc_double_pending=false;
    if (s_reader_panel == READER_PANEL_FONT_RECOVERY) {
        reader_font_recovery_reset(); s_reader_panel = READER_PANEL_FONT_PICKER;
        return APP_REDRAW_PAGE;
    }
    reader_indent_hold_cancel();
    s_reader_tap.pending = false;
    s_pressed_control = -1;
    if((s_view==SHELF||s_view==BULK)&&s_sort_menu){s_sort_menu=false;return APP_REDRAW_PAGE;}
    if (s_view == TOC && s_toc_jump_open) return toc_jump_key(ctx, key);
    if (s_view == TOC) {
        if (key == UI_KEY_2) return action_at(ctx, ui_nav_key_center_x(UI_KEY_2), UI_NAV_KEY_CENTER_Y);
        const int next = ui_nav_page_key_step(key, ctx->leaf, leaves());
        if (next == ctx->leaf) return APP_REDRAW_NONE;
        ctx->leaf = next;
        return APP_REDRAW_PAGE;
    }
    if (s_view == BOOK_SEARCH) {
        if (key == UI_KEY_2) {
            if (book_search_active(&s_book_search)) {
                book_search_stop(&s_book_search);
                s_book_search_page = 0;
                return APP_REDRAW_PAGE;
            }
            set_reader_view(TOC);
            return APP_REDRAW_PAGE;
        }
        if (!book_search_active(&s_book_search)) {
            const int pages = book_search_pages(&s_book_search, BOOK_TOC_SEARCH_ROWS);
            const int next = ui_nav_page_key_step(key, s_book_search_page, pages);
            if (next != s_book_search_page) { s_book_search_page = next; return APP_REDRAW_PAGE; }
        }
        return APP_REDRAW_NONE;
    }
    if (s_view == SEARCH && search_is_book_mode()) {
        if (key == UI_KEY_2) { search_finish(ctx, false); return APP_REDRAW_PAGE; }
        return APP_REDRAW_NONE;
    }
    if (s_view == READING && s_search_preview && s_reader_panel == READER_PANEL_NONE) {
        if (key == UI_KEY_2) return book_search_preview_back();
        if (key == UI_KEY_1 || key == UI_KEY_3) return turn_page(ctx, key == UI_KEY_1 ? -1 : 1);
        return APP_REDRAW_NONE;
    }
    if (s_view != READING && s_view != TOC) {
        if (key == UI_KEY_2) { ui_nav_request(ctx, 0); return APP_REDRAW_NONE; }
        if (s_view == EDIT) { ui_keyboard_end(); free(s_editor_cover); s_editor_cover = NULL;s_view=s_editor_from_bulk?BULK:MANAGE;s_editor_from_bulk=false;return APP_REDRAW_PAGE; }
        if (s_view == SEARCH) { search_finish(ctx, false); return APP_REDRAW_PAGE; }
        if (s_batch_confirm) { s_batch_confirm = false; return APP_REDRAW_PAGE; }
        if(s_view==IMPORT)return import_finish(ctx);
        if (s_view == MANAGE || s_view == BULK) {
            if (s_view == BULK) {
                if(s_import_candidates)return library_cancel_candidates(ctx);
                if(selected_count()){s_bulk_selecting=false;clear_selection();s_batch_message[0]=0;return APP_REDRAW_PAGE;}
                return bulk_finish(ctx);
            }
            s_view = SHELF; return APP_REDRAW_PAGE;
        }
        if (s_view == SHELF) { ui_nav_request(ctx, 0); return APP_REDRAW_NONE; }
    }
    if (s_scan_pending || s_clear_confirm) return APP_REDRAW_NONE;
    if (s_view == READING && s_reader_panel == READER_PANEL_FONT_PICKER) return reader_font_page_key(key);
    if (s_view == READING &&
        (s_reader_panel == READER_PANEL_BACKGROUND || s_reader_panel == READER_PANEL_BACKGROUND_PREVIEW)) {
        if (key == UI_KEY_2) return reader_background_action(ui_nav_key_center_x(UI_KEY_2), UI_NAV_KEY_CENTER_Y);
        if (key == UI_KEY_1 || key == UI_KEY_3) return reader_background_step(key == UI_KEY_1 ? -1 : 1);
        return APP_REDRAW_NONE;
    }
    if (s_view == READING && s_reader_panel == READER_PANEL_MARGINS) {
        return key == UI_KEY_3 ? reader_margin_back() : APP_REDRAW_NONE;
    }
#if KIIKO_S31_SINGLE_READER
    if (s_view == READING && key == UI_KEY_2 && ui_nav_back_hint_contains(UI_NAV_S31_CIRCLE_X, UI_NAV_KEY_CENTER_Y)) {
#else
    if (s_view == READING && key == UI_KEY_3 && ui_nav_back_hint_contains(570, 1191)) {
#endif
        uint16_t x, y;
        if (ui_nav_back_target(&x, &y)) return reader_panel_action(ctx, x, y, false);
    }
    if (s_view == READING && (key == UI_KEY_1 || key == UI_KEY_2 || key == UI_KEY_3))
        return reader_key_action(ctx, app_settings_reader_key_action(key == UI_KEY_1 ? 0 : key == UI_KEY_2 ? 1 : 2));
    if (key == UI_KEY_2) {
        if (s_view == BULK) return bulk_finish(ctx);
        else if (s_view == SHELF) { ui_nav_request(ctx, 3); return APP_REDRAW_NONE; }
        else if (s_view == READING) {
            s_reader_slider = -1;
            s_reader_panel = s_reader_panel == READER_PANEL_TOOLS ? READER_PANEL_NONE : READER_PANEL_TOOLS;
            invalidate_prep();
        } else {
            ui_nav_request(ctx, 0);
            return APP_REDRAW_NONE;
        }
        return APP_REDRAW_PAGE;
    }
    if (key != UI_KEY_1 && key != UI_KEY_3) return APP_REDRAW_NONE;
    int dir = key == UI_KEY_1 ? -1 : 1;
    if (s_view == READING) { s_stats_activity_ms = ctx->now_ms; return turn_page(ctx, dir); }
    int next = ctx->leaf + dir;
    if (next < 0 || next >= leaves()) return APP_REDRAW_NONE;
    ctx->leaf = next;
    return APP_REDRAW_PAGE;
}
static app_redraw_t on_power_short(app_ctx_t* ctx) {
    rc_pause_auto();rc_cancel_side();s_rc_double_pending=false;
    s_reader_tap.pending = false;
    if (s_view != READING || !s_text || s_clear_confirm ||
        s_reader_panel == READER_PANEL_FONT_RECOVERY || !app_settings_reader_power_turn()) return APP_REDRAW_NONE;
    s_stats_activity_ms = ctx->now_ms;
    app_redraw_t result = turn_page(ctx, 1);
    return result == APP_REDRAW_NONE ? APP_REDRAW_DONE : result;
}
static app_redraw_t on_key_long(app_ctx_t* ctx, int key) {
    rc_pause_auto();rc_cancel_side();s_rc_double_pending=false;
    if (s_reader_panel == READER_PANEL_FONT_RECOVERY) return APP_REDRAW_NONE;
    reader_indent_hold_cancel();
    s_reader_tap.pending = false;
    if (key != UI_KEY_2) return APP_REDRAW_NONE;
    if (s_view == TOC || s_view == BOOK_SEARCH || (s_view == READING &&
        (s_search_preview || s_reader_panel == READER_PANEL_FONT_PICKER || s_reader_panel == READER_PANEL_BACKGROUND ||
         s_reader_panel == READER_PANEL_BACKGROUND_PREVIEW))) return on_key(ctx, key);
    if (s_view != READING) { ui_nav_request(ctx, 0); return APP_REDRAW_NONE; }
    return reader_key_action(ctx, app_settings_reader_hold_action());
}
static bool menu_handle_enabled(app_ctx_t* ctx) {
    (void)ctx;
    // 图书所有视图只使用产品导航，旧菜单不能抢占右侧分页按钮。
    // All book views use product navigation; the legacy menu must never steal the right pager.
    return false;
}
static app_redraw_t shelf_turn_page(app_ctx_t *ctx, int direction) {
    int next = ctx->leaf + direction;
    if (s_view != SHELF || s_sort_menu || shelf_waiting_for_index() || s_clear_confirm || next == ctx->leaf || next < 0 || next >= leaves())
        return APP_REDRAW_NONE;
    ctx->leaf = next;
    s_shelf_input_ms = ctx->now_ms;
    shelf_category_remember(ctx);
    s_category_menu=false;
    s_shelf_page_pending = true;
    s_pressed_control = -1;
    return APP_REDRAW_PAGE;
}

static app_redraw_t shelf_key_tick(app_ctx_t *ctx) {
    if(s_view!=SHELF || ctx->request_app){
        s_shelf_key_mode=false;s_shelf_key_delta=s_shelf_key_pressed=0;
        return APP_REDRAW_NONE;
    }
    if(!s_shelf_key_mode || !s_shelf_key_pressed || ctx->now_ms<s_shelf_key_until || ctx->consumed)
        return APP_REDRAW_NONE;
    int dir=(s_shelf_key_delta>0)-(s_shelf_key_delta<0);
    if(dir)s_shelf_key_delta-=dir;
    s_shelf_key_pressed=0;
    app_redraw_t redraw=dir?shelf_turn_page(ctx,dir):APP_REDRAW_NONE;
    if(s_shelf_key_delta){s_shelf_key_pressed=s_shelf_key_delta<0?-1:1;s_shelf_key_until=ctx->now_ms+35;}
    return redraw;
}

// 键事件与原始边沿可能属于同一份报告，每轮最多执行一次；其他子页只清理旧输入。
// Keys and raw edges may come from the same report: apply one turn per tick, discard on other subpages.
static int book_remote_direction(void) {
    int direction = 0;
    ble_pt_event_t event;
    while (ble_pt_pop_key(&event)) {
        ble_pt_action_t action = ble_pt_action_for_usage(event.usage, event.mods);
        if (action == BLE_PT_ACTION_PREV) direction = -1;
        else if (action == BLE_PT_ACTION_NEXT) direction = 1;
    }
    ble_pt_raw_t raw;
    while (ble_pt_pop_raw(&raw)) {
        if (!raw.pressed) continue;
        ble_pt_action_t action = ble_pt_action_for_frame(&raw.frame);
        if (action == BLE_PT_ACTION_PREV) direction = -1;
        else if (action == BLE_PT_ACTION_NEXT) direction = 1;
    }
    if (s_view == READING && (s_toolbar || s_reader_panel != READER_PANEL_NONE || s_clear_confirm)) return 0;
    return app_settings_ble_reverse() ? -direction : direction;
}
static app_redraw_t reader_font_recovery_tick(app_ctx_t *ctx) {
    if (s_view != READING || !s_text) return APP_REDRAW_NONE;
    if (s_font_recovery_pending) {
        s_font_recovery_pending = false;
        s_font_recovery_save_failed = false;
        s_reader_panel = READER_PANEL_FONT_RECOVERY;
        s_reader_tap.pending = false;
        s_reader_slider = s_pressed_control = -1;
        invalidate_prep();
        return APP_REDRAW_PAGE;
    }
    if (s_reader_panel != READER_PANEL_FONT_RECOVERY || !s_font_restart_pending || ctx->consumed)
        return APP_REDRAW_NONE;
    s_font_restart_pending = false;
    // 使用已有保存/预绘制退出入口；存储失败时留在提示框，不能静默丢失进度。
    // Reuse checkpoint/prefetch teardown; keep the dialog on storage failure rather than lose progress silently.
    before_lock(ctx);
    retry_progress();
    if (s_save_failed) {
        s_font_recovery_save_failed = true;
        return APP_REDRAW_PAGE;
    }
#if KIIKO_S31_SINGLE_READER
    (void)ui_loading_centered_show(ctx->hl, app_setup_english() ? "Restarting" : "正在重启");
#endif
    app_restart_host();
    return APP_REDRAW_DONE;
}
static app_redraw_t shelf_cover_tick(app_ctx_t *ctx) {
    if (ctx->consumed || ctx->request_app || ctx->request_menu || ctx->request_return ||
        (s_view == SHELF && app_touch_input_pending(ctx))) return APP_REDRAW_NONE;
    if(s_import_candidates&&(!s_bulk_grid||book_import_running()))return APP_REDRAW_NONE;
    if ((s_view != SHELF && s_view != MANAGE && s_view != BULK) ||
        (ctx->touch && ctx->touch->touched)) return APP_REDRAW_NONE;
    if (s_view == SHELF && (s_category_menu || s_sort_menu || s_clear_confirm))
        return APP_REDRAW_NONE;
    (void)prepare_cover_batch(ctx, false);
    if (ctx->request_app) return APP_REDRAW_NONE;
    if (s_view == SHELF && app_touch_input_pending(ctx)) return APP_REDRAW_NONE;
#if KIIKO_S31_SINGLE_READER
    if (s_view == SHELF && s_shelf_page_pending)
        return shelf_cover_frame_ready() ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
#endif
    if (!shelf_cover_frame_ready()) return s_shelf_ring_presented ? APP_REDRAW_NONE : APP_REDRAW_PAGE;
    if (s_view == SHELF && s_shelf_ring_presented) return APP_REDRAW_PAGE;
    const unsigned changed = s_cover_dirty_mask;
    const int rows_now = shelf_rows();
    EpdRect area = {0};
    for (int row = 0; row < rows_now; ++row) {
        if (!(changed & (1u << row))) continue;
        EpdRect r = s_view == SHELF ? shelf_cover_refresh_rect(row) : row_rect(row);
        area = area.width ? ui_rect_union(area, r) : r;
    }
    if (!area.width) return APP_REDRAW_NONE;
    render(ctx, ctx->fb);
    if (s_view == SHELF && app_touch_input_pending(ctx)) return APP_REDRAW_NONE;
    s_area = area;
    s_mode = s_view == SHELF && app_settings_main_fast_refresh() ? MODE_DU : MODE_GL16;
    s_shelf_feedback_pending = s_view == SHELF;
    s_cover_batch_present_pending = true;
    s_cover_present_mask = changed;
    return APP_REDRAW_AREA;
}

static bool shelf_filter_prepared(app_ctx_t *ctx) {
    nvs_handle_t hidden = 0;
    (void)nvs_open(SHELF_HIDDEN_NS, NVS_READONLY, &hidden);
    bool interrupted = false;
    for (int i = 0; i < s_count; ++i) {
        if (!(i % 8) && shelf_loading_interrupted(ctx)) { interrupted = true; break; }
        shelf_entry_t *item = &s_shelf[i];
        item->shelved = book_library_contains_prepared(item->path) &&
                        !(hidden && shelf_hidden_read_handle(hidden, item->path));
    }
    if (hidden) nvs_close(hidden);
    if (interrupted) return false;

    int kept = 0;
    for (int i = 0; i < s_count; ++i) {
        if (!s_shelf[i].shelved) continue;
        s_shelf[i].selected = false;
        s_shelf[kept++] = s_shelf[i];
    }
    if (kept != s_count) {
        s_count = kept;
        sort_shelf(ctx);
        invalidate_covers();
    }
    return true;
}

static app_redraw_t shelf_prepare_tick(app_ctx_t *ctx) {
    if (ctx->consumed || shelf_loading_interrupted(ctx)) return APP_REDRAW_NONE;
    read_pico_sd_info_t media = {0};
    if (read_pico_sd_get_info(&media) == ESP_ERR_NOT_FINISHED) return APP_REDRAW_NONE;
    esp_err_t status = book_library_prepare(shelf_loading_interrupted, ctx);
    if (status == ESP_ERR_NOT_FINISHED) return APP_REDRAW_NONE;
    if (shelf_loading_interrupted(ctx)) return APP_REDRAW_NONE;
    const int before = s_count;
    bool loaded = false;
    if (status == ESP_OK && s_shelf_read_index) {
        loaded = shelf_cache_load(ctx, false);
        if (!loaded && shelf_loading_interrupted(ctx)) return APP_REDRAW_NONE;
        if (loaded) s_shelf_input_ms = s_poll_ms = ctx->now_ms;
    }
    if (status == ESP_OK && book_library_mode() == BOOK_LIBRARY_UNSET) {
        s_shelf_prepare_pending = s_shelf_read_index = false;
        s_library_setup_pending = true;
        s_scan_pending = false;
        return APP_REDRAW_PAGE;
    }
    if (status == ESP_OK && !shelf_filter_prepared(ctx)) return APP_REDRAW_NONE;
    s_shelf_prepare_pending = s_shelf_read_index = false;
    if (ctx->request_app) return APP_REDRAW_NONE;
    return loaded || before != s_count ? APP_REDRAW_PAGE : APP_REDRAW_NONE;
}

static app_redraw_t on_tick(app_ctx_t* ctx) {
    if (s_view == SHELF && read_pico_sd_space_busy()) return APP_REDRAW_NONE;
    if (s_reader_return_after_present) {
        s_reader_return_after_present = false;
        if (s_view == READING && !s_chapter_display_pending) return reader_return(ctx);
    }
    if (s_view == READING && (s_image_zoom_start_distance || s_image_pan_active) &&
        ctx->touch && ctx->touch->touched) return APP_REDRAW_NONE;
    if (s_view == SHELF && s_shelf_ring_presented && !s_shelf_ring_animated) {
        // Animate the already displayed track before card work. Touch shortens the
        // sweep, and the main loop handles navigation before starting any shelf I/O.
        if (ctx->consumed || shelf_loading_interrupted(ctx)) return APP_REDRAW_NONE;
        s_shelf_ring_animated = true;
        guard_draw_result(ctx->hl, ui_loading_ring_present(ctx->hl, SHELF_RING_X, SHELF_RING_Y,
                          UI_LOADING_RING_RADIUS, shelf_loading_has_input, ctx));
        return APP_REDRAW_NONE;
    }
    if (s_view == SHELF && s_shelf_prepare_pending) return shelf_prepare_tick(ctx);
    if (s_view == SHELF_JUMP) return APP_REDRAW_NONE;
    app_redraw_t rescan_notice=library_rescan_notice_tick();
    if(rescan_notice!=APP_REDRAW_NONE)return rescan_notice;
    if(s_import_candidates&&book_import_running())return library_import_tick(ctx);
    if((s_view==SHELF&&s_library_setup_pending)||s_rescan_prompt)return APP_REDRAW_NONE;
    if (s_shelf_open_queued && resume_media_wait(ctx)) return APP_REDRAW_NONE;
    if (s_shelf_open_queued) {
        if (!ctx->request_app && (s_view == SHELF || s_view == BULK)) {
            s_shelf_open_queued = false;
            (void)open_requested_book(ctx);
            return APP_REDRAW_PAGE;
        }
        cancel_shelf_open();
    }
    const app_redraw_t cover_lookup = bulk_cover_tick(ctx);
    if (cover_lookup != APP_REDRAW_NONE || s_view == COVER_LOOKUP) return cover_lookup;
    if (ctx->consumed || (ctx->touch && ctx->touch->touched)) s_shelf_input_ms = ctx->now_ms;
    app_redraw_t recovery = reader_font_recovery_tick(ctx);
    if (recovery != APP_REDRAW_NONE) return recovery;
    if (s_reader_panel == READER_PANEL_FONT_RECOVERY) return APP_REDRAW_NONE;

    if (s_reader_rule_pending) return reader_rule_tick(ctx);
    app_redraw_t rc_result=rc_tick(ctx);if(rc_result!=APP_REDRAW_NONE)return rc_result;
    app_redraw_t indent=reader_indent_hold_tick(ctx);
    if(indent!=APP_REDRAW_NONE)return indent;
    app_redraw_t keys=shelf_key_tick(ctx);
    if(keys!=APP_REDRAW_NONE || ctx->request_app)return keys;
    // 字体开关留下的重排在这里做：触摸回调的栈太深，一章排下来会把主任务栈顶穿（实测溢出过）。
    // The font switch's re-typeset happens here: the touch callback runs too deep, and laying out a
    // chapter from there overran the main task stack (measured).
    if (s_fonts_reload_pending) {
        s_fonts_reload_pending = false;
        if (s_text && book_kind() == BOOK_KIND_EPUB)
            (void)load_chapter(ctx, s_chapter, reader_saved_offset(s_page), false);
        return APP_REDRAW_PAGE;
    }
    if (s_view != READING || (s_toolbar && s_reader_panel != READER_PANEL_TOOLS) || s_clear_confirm || ctx->consumed) s_reader_tap.pending = false;
    else {
        int tap = book_reader_tap_tick(&s_reader_tap, ctx->now_ms, ctx->touch && ctx->touch->touched);
        if (tap) return turn_page(ctx, tap);
    }
    if (s_view == BOOK_SEARCH) {
        if (book_search_active(&s_book_search)) {
            if (ctx->consumed || (ctx->touch && ctx->touch->touched)) return APP_REDRAW_NONE;
            ctx->user_activity = true;
            bool more = book_search_step(&s_book_search, 120000);
            if (!more || ctx->now_ms - s_book_search_paint_ms >= 450) {
                s_book_search_paint_ms = ctx->now_ms;
                return APP_REDRAW_PAGE;
            }
        }
        return APP_REDRAW_NONE;
    }
    if (s_view == SEARCH || s_view == EDIT) {
        if (ctx->consumed) return APP_REDRAW_NONE;
        bool held = !ctx->released && ctx->touch && ctx->touch->touched && ctx->touch->count == 1;
        if (ui_keyboard_hold_tick(held, ctx->touch ? ctx->touch->x : 0,
            ctx->touch ? ctx->touch->y : 0, ctx->now_ms) == UI_KEYBOARD_CHANGED) return editor_paint(ctx, false);
        return ui_keyboard_idle_tick(ctx->touch && ctx->touch->touched, ctx->now_ms) == UI_KEYBOARD_CHANGED
            ? editor_paint(ctx, false) : APP_REDRAW_NONE;
    }
    if (ctx->consumed) return APP_REDRAW_NONE;
    // 上/左为上一页，下/右为下一页；书架复用滑动的局部刷新，不闪动题头和底栏。
    // Up/left turn back, down/right turn forward; the shelf reuses swipe refresh without flashing chrome.
    if (app_settings_ble_turner()) {
        int ble_dir = book_remote_direction();
        if (ble_dir && s_view == SHELF) {
            app_redraw_t redraw = shelf_turn_page(ctx, ble_dir);
            if (redraw != APP_REDRAW_NONE) return redraw;
        } else if (ble_dir && s_view == READING) {
            s_stats_activity_ms = ctx->now_ms;
            return turn_page(ctx, ble_dir);
        }
    }
    if (s_chapter_jump_undo.valid && ctx->now_ms >= s_chapter_jump_undo.until_ms) {
        bool visible=reader_chapter_undo_visible();s_chapter_jump_undo.valid=false;
        invalidate_prep();
        if(visible){
            render(ctx,ctx->fb);s_area=(EpdRect){96,152,492,142};s_mode=MODE_GL16;
            return APP_REDRAW_AREA;
        }
    }
    if (s_reader_notice[0] && ctx->now_ms >= s_reader_notice_until) {
        s_reader_notice[0] = 0;
        if (s_view == READING) {
            // 区域刷新不会自动重绘帧缓冲；先移除提示，再只更新提示所在区域。
            // Area refreshes do not rerender the framebuffer; erase the toast before updating its region.
            render(ctx, ctx->fb);
            s_area = (EpdRect){208, 150, 268, 68};
            s_mode = MODE_GL16;
            return APP_REDRAW_AREA;
        }
    }
    if (s_view == READING && !s_toolbar && s_reader_panel == READER_PANEL_NONE && !reader_image_zoomed() &&
        !(ctx->touch && ctx->touch->touched) && s_page_image_retry_at &&
        ctx->now_ms >= s_page_image_retry_at) {
        int before = s_page_images_ready;
        prepare_inline_image();
        if (s_page_images_ready > before) return APP_REDRAW_PAGE;
    }
    if (s_save_failed && ctx->now_ms - s_save_retry_ms >= 15000) {
        s_save_retry_ms = ctx->now_ms;
        bool failed = s_save_failed;
        retry_progress();
        if (failed != s_save_failed) { invalidate_prep(); return APP_REDRAW_PAGE; }
    }
    if (s_background_apply_pending) return reader_background_commit();
    app_redraw_t background = reader_background_tick();
    if (background != APP_REDRAW_NONE) return background;
    // Let visible cover jobs use the card before the background catalog check, up to 8 seconds.
    app_redraw_t cover_redraw = shelf_cover_tick(ctx);
    if (cover_redraw != APP_REDRAW_NONE || ctx->request_app) return cover_redraw;
    const bool cover_busy = s_view == SHELF && (s_cover_pending_mask != 0
                                                || s_cover_dirty_mask != 0
                                                );
    if (s_scan_pending && ctx->now_ms - s_poll_ms >= 500 &&
        (s_view != READING && s_view != TOC && s_view != BOOK_SEARCH &&
         !(s_view == SEARCH && search_is_book_mode())) &&
        !app_touch_input_pending(ctx) &&
        (!s_visible_count || ctx->now_ms - s_shelf_input_ms >= 2000) &&
        (!cover_busy || ctx->now_ms - s_poll_ms >= 8000)) {
        s_poll_ms = ctx->now_ms;
        read_pico_sd_info_t info = {0};
        if (read_pico_sd_get_info(&info) == ESP_ERR_NOT_FINISHED) return APP_REDRAW_NONE;
        const bool visible_shelf = s_view == SHELF && s_visible_count > 0 && !cover_busy &&
            !s_category_menu && !s_sort_menu && !s_clear_confirm && !s_batch_confirm;
        const book_shelf_page_key_t before = visible_shelf ?
            shelf_visible_frame_key(ctx) : (book_shelf_page_key_t){0};
        const bool had_shelf_request = s_requested_open[0] != '\0';
        s_scan_pending = false;
        scan_shelf(ctx);
        if (ctx->request_app || s_scan_pending) return APP_REDRAW_NONE;
        (void)open_requested_book(ctx);
        if (visible_shelf && !had_shelf_request && s_view == SHELF) {
            const book_shelf_page_key_t after = shelf_visible_frame_key(ctx);
            if (!memcmp(&before, &after, sizeof(before))) {
                prepare_covers(ctx);
                if (!s_cover_pending_mask) s_cover_dirty_mask = 0;
                return APP_REDRAW_NONE;
            }
        }
        return APP_REDRAW_PAGE;
    }
    if(s_view==SHELF&&!ctx->consumed&&!ctx->request_app&&!ctx->request_menu&&!ctx->request_return&&!(ctx->touch&&ctx->touch->touched)){
        if (!shelf_cover_frame_ready()) return APP_REDRAW_NONE;
        if (app_touch_input_pending(ctx)) return APP_REDRAW_NONE;
        if(shelf_chapters_tick(ctx)){
            render(ctx,ctx->fb);s_area=(EpdRect){120,184,528,768};s_mode=MODE_GL16;
            s_shelf_feedback_pending=true;return APP_REDRAW_AREA;
        }
        shelf_prefetch_tick(ctx);
    }
    if (ctx->request_app) return APP_REDRAW_NONE;
    if (s_view == READING && s_text &&
        (!ttf_font_slot_ready(TTF_FONT_SLOT_SYSTEM) || strcmp(s_font_path, ttf_font_path()))) {
        size_t off = book_layout_page_start_offset(s_page);
        save_progress();
        lock_draw();
        invalidate_prep();
        app_font_activate_reading();
        bool ok = book_layout_build_blocks(s_text, s_text_len, s_blocks, s_block_count, body_rect(), s_px);
        if (ok) s_page = book_layout_page_for_offset(off);
        copy_text(s_font_path, sizeof(s_font_path), ttf_font_path());
        unlock_draw();
        if (!ok) { free_book(); s_view = SHELF; copy_text(s_message, sizeof(s_message), "字体重排失败，请重新打开图书"); }
        return APP_REDRAW_PAGE;
    }
    app_redraw_t metadata=reader_metadata_tick(ctx);
    if(metadata!=APP_REDRAW_NONE)return metadata;
    app_redraw_t clock=reader_clock_tick(ctx);
    if (clock == APP_REDRAW_NONE) {
        reader_save_idle(ctx);
        reader_prefetch_idle(ctx);
        reader_image_cache_idle(ctx);
        reader_next_chapter_idle(ctx);
    }
    return clock;
}
static void before_lock(app_ctx_t* ctx) {
    book_search_stop(&s_book_search);
    reader_margin_preview_release();
    s_margin_drag.side = -1;
    s_margin_drag.drawn = reader_margin_edges();
    pico_reader_image_save_cancel();
    reader_image_prefetch_clear();
    if(s_import_candidates&&book_import_running()){book_import_cancel();copy_text(s_batch_message,sizeof(s_batch_message),"导入已取消，原书架已保留");}
    cancel_shelf_open();
    book_weread_cover_cancel();
    rc_stop_auto();rc_cancel_side();s_rc_double_pending=false;
    shelf_cancel_neighbor();
    book_shelf_page_release();
    s_shelf_page_key_valid=s_shelf_page_loading=s_shelf_page_cached=false;
    reader_indent_hold_cancel();
    s_shelf_key_mode=false;s_shelf_key_delta=s_shelf_key_pressed=0;
    shelf_category_remember(ctx);
    s_category_menu=false;
    s_reader_tap.pending = false;
    app_book_ticket_sample(ctx->now_ms, false);
    save_progress();
    save_ticket_excerpt();
    s_lock_reader_path[0] = 0;
    s_lock_reader_reopen = false;
    (void)app_book_resume_context(s_lock_reader_path, sizeof(s_lock_reader_path), &s_lock_reader_fullscreen);
    // 锁屏前丢弃分行预绘，后续只按当前字体重建。/ Discard idle prefetch before lock; rebuild only with the current face.
    lock_draw();
    invalidate_prep();
    unlock_draw();
    // 锁屏票根始终以当前正在阅读的书为准；不要依赖书架最近项是否已经同步。
    pending_progress_t *pending = pending_find(s_path);
    if (s_text && pending && pending->progress_saved && pending_card_matches(pending))
        book_progress_set_last_path(s_path);
    flush_ticket_stats();
}
static EpdRect area_hint(app_ctx_t* ctx) { (void)ctx; return s_area; }
static bool main_page_visible(app_ctx_t* ctx) {
    (void)ctx;
    return s_view == SHELF && !s_clear_confirm && !s_batch_confirm&&!s_library_setup_pending&&!s_rescan_prompt;
}


#if defined(__XTENSA__) && defined(__GNUC__)
#pragma GCC push_options
#pragma GCC optimize("Os")
#endif
#include "apps/book_reader_controls_ui.inc"
#define RC_APPLY_READER_LAYOUT(ctx, px, line) \
    apply_reader_layout(ctx, px, line, app_settings_book_paragraph_spacing(), s_reader_edges)
#include "apps/book_reader_controls_runtime.inc"
#undef RC_APPLY_READER_LAYOUT
#if defined(__XTENSA__) && defined(__GNUC__)
#pragma GCC pop_options
#endif

const app_desc_t app_book = {
    .title = "图书 Books", .detail = "TF 卡 txt / epub 阅读", .enter_full = false, .owns_keys = true,
    .defer_middle_short = true,
    .menu_handle_enabled = menu_handle_enabled,
    .main_page_visible = main_page_visible,
    .render = render, .present = present, .on_enter = on_enter, .on_exit = book_on_exit,
    .on_media_lost = book_on_media_lost, .on_media_ready = book_on_media_ready,
    .on_before_lock = before_lock, .on_main_key = shelf_main_key,
    .on_gesture = gesture_event, .on_key = on_key, .on_key_long = on_key_long,
    .wants_pinch = wants_pinch, .on_pinch = on_pinch,
    .on_power_short = on_power_short,
    .on_tick = on_tick, .area_hint = area_hint,
};

#if KIIKO_S31_SINGLE_READER
bool app_book_volume_key(app_ctx_t *ctx, int direction, app_redraw_t *redraw) {
    if (s_view != READING) return false;
    *redraw = APP_REDRAW_NONE;
    if ((direction != -1 && direction != 1) || !s_text || s_scan_pending || s_clear_confirm ||
        (s_reader_panel != READER_PANEL_NONE && s_reader_panel != READER_PANEL_TOOLS)) return true;
    reader_indent_hold_cancel();
    rc_pause_auto();
    s_reader_tap.pending = false;
    s_pressed_control = -1;
    *redraw = turn_page(ctx, direction);
    return true;
}

bool app_book_ai_bookmark(void) {
    rc_pause_auto();
    return app_book_reader_body_visible() && !s_search_preview && bookmark_toggle();
}

void app_book_wake_file_failed(app_ctx_t *ctx) {
    if (s_view != READING && s_view != TOC && s_view != BOOK_SEARCH &&
        !(s_view == SEARCH && search_is_book_mode())) return;
    if (s_view == SEARCH) ui_keyboard_end();
    rc_stop_auto();
    free_book();
    s_view = SHELF;
    s_reader_panel = READER_PANEL_NONE;
    return_to_cached_shelf(ctx);
    copy_text(s_message, sizeof(s_message), "图书未能恢复，请重新打开");
    app_font_activate_system();
}
#endif
