#pragma once
// ═══════════════════════════════════════════════════════════════════
// lopperelay_installer/wizard_lui.h — LoppeRelay 安装向导的整份界面
//
// ProductHooks::wizardLui 注入：整棵页面树 + 样式全部自定义（不走通用模板）。
// 视觉沿用 LoppeRelay 桌面端的品牌色（#287ab4 / #f2f7fb / 卡片圆角）。
// 页面 id / class 名与 wizard.cpp 约定一致：
//   pg_eula / pg_folder / pg_progress / pg_done / pg_confirm
//   wiz_title / wiz_sub / ver_label / 进度页（含收尾「虚拟麦克风驱动」子进度条）
// 进度页说明：
//   prog_bar   → 安装总进度（解压 80% + 集成 + 收尾）
//   post_row   → 收尾子步骤卡片：进入驱动安装时显示，有独立进度条与阶段文案
// ═══════════════════════════════════════════════════════════════════

namespace loppe_install {

inline constexpr const char* kWizardLuiLoppeRelay = R"lui(@style {
    .wiz-root   { width:100%; height:100%; background-color:#f2f7fb; }
    .wiz-head   { width:100%; background-color:#ffffff; padding:16px 22px 14px;
                  border-width-bottom:1px; border-color:#e0eaf2; }
    .brand-row  { }
    .brand-mark { width:34px; height:34px; border-radius:10px; background-color:#287ab4;
                  margin-right:12px; }
    .brand-dot  { width:12px; height:12px; border-radius:6px; background-color:#ffffff; }
    .brand-text { }
    .wiz-title  { font-size:17px; font-weight:bold; color:#132433; }
    .wiz-sub    { font-size:12px; color:#5f7385; margin-top:3px; }
    .wiz-body   { padding:16px 22px 12px; overflow:hidden; }
    .wiz-foot   { padding:12px 22px; background-color:#ffffff;
                  border-width-top:1px; border-color:#e0eaf2; }
    .page       { }

    .card       { background-color:#ffffff; border-width:1px; border-color:#d9e6f0;
                  border-radius:10px; padding:14px 16px; }
    .eula-box   { background-color:#ffffff; border-width:1px; border-color:#d9e6f0;
                  border-radius:10px; padding:10px; overflow-y:auto; }
    .eula-text  { font-size:12px; color:#1a2b3a; }
    .wiz-hint   { font-size:12px; color:#33475a; }
    .wiz-note   { font-size:12px; color:#5f7385; }
    .field-label{ font-size:13px; font-weight:bold; color:#1a2b3a; }

    .dir-row    { }
    .dir-input  { background-color:#f7fafc; border-width:1px; border-color:#cfdde9;
                  border-radius:8px; padding:8px 10px; font-size:13px; color:#132433; }
    .btn        { padding:7px 16px; border-radius:8px; font-size:13px; text-align:center;
                  background-color:#ffffff; color:#33475a;
                  border-width:1px; border-color:#cfdde9; }
    .btn:hover  { background-color:#eef5fa; color:#132433; }
    .btn-small  { padding:7px 12px; }
    .btn-primary{ background-color:#287ab4; color:#ffffff; border-color:#287ab4; }
    .btn-primary:hover { background-color:#1f6698; color:#ffffff; }
    .btn-busy   { background-color:#b9c6dc; color:#ffffff; }
    .chk-row    { }
    .chk-label  { font-size:13px; color:#33475a; }
    .chk-radio  { width:18px; height:18px; }

    .prog-head  { }
    .prog-label { font-size:13px; font-weight:bold; color:#132433; }
    .prog-pct   { font-size:12px; font-weight:bold; color:#287ab4; text-align:right; }
    .bar        { width:100%; height:12px; background-color:#e0ebf4; border-radius:6px; }
    .prog-file  { font-size:12px; color:#5f7385; }

    .post-card  { background-color:#ffffff; border-width:1px; border-color:#d9e6f0;
                  border-radius:10px; padding:12px 14px; }
    .post-head  { }
    .post-mark  { width:8px; height:8px; border-radius:4px; background-color:#287ab4;
                  margin-right:8px; }
    .post-label { font-size:12px; font-weight:bold; color:#1a2b3a; }
    .post-bar   { width:100%; height:8px; background-color:#e0ebf4; border-radius:4px; }
    .post-file  { font-size:12px; color:#5f7385; }

    .done-text  { font-size:13px; color:#1a2b3a; }
    .ver-label  { font-size:11px; color:#8a9aab; }
}
@layout {
    .wiz-root   { display:flex; flex-direction:column; }
    .wiz-head   { display:flex; flex-direction:column; flex-shrink:0; }
    .brand-row  { display:flex; flex-direction:row; align-items:center; }
    .brand-mark { display:flex; flex-direction:row; align-items:center; justify-content:center;
                  flex-shrink:0; }
    .brand-text { display:flex; flex-direction:column; flex-grow:1; flex-shrink:1; }
    .wiz-body   { display:flex; flex-direction:column; flex-grow:1; flex-shrink:1; }
    .wiz-foot   { display:flex; flex-direction:row; align-items:center; gap:10px;
                  flex-shrink:0; }
    .page       { display:flex; flex-direction:column; flex-grow:1; flex-shrink:1; gap:12px; }
    .card       { display:flex; flex-direction:column; gap:10px; flex-shrink:0; }
    .eula-box   { flex-grow:1; flex-shrink:1; }
    .chk-row    { display:flex; flex-direction:row; align-items:center; gap:8px; }
    .dir-row    { display:flex; flex-direction:row; align-items:center; gap:8px; }
    .dir-input  { flex-grow:1; flex-shrink:1; }
    .wiz-grow   { flex-grow:1; flex-shrink:1; }
    .wiz-foot-right { display:flex; flex-direction:row; gap:10px; justify-content:flex-end;
                      flex-grow:1; }

    .eula-text  { display:block; flex-shrink:0; }
    .done-text  { display:block; flex-shrink:0; }
    .prog-file  { display:block; flex-shrink:0; }
    .post-file  { display:block; flex-shrink:0; }

    .prog-head  { display:flex; flex-direction:row; align-items:center; gap:8px; }
    .prog-bar   { flex-shrink:0; }
    .post-card  { display:flex; flex-direction:column; gap:8px; flex-shrink:0; }
    .post-head  { display:flex; flex-direction:row; align-items:center; }
    .post-bar   { flex-shrink:0; }

    /* 显隐唯一机制 = 宿主切 .none（wizard.cpp ShowPage）；必须排在所有会设置 display
       的规则（.page / .chk-row / .card / .post-card …）之后 */
    .none       { display:none; }
}

panel:wiz(class="wiz-root") {
    panel:wiz_head(class="wiz-head") {
        panel:brand_row(class="brand-row") {
            panel:brand_mark(class="brand-mark") { panel:brand_dot(class="brand-dot") },
            panel:brand_text(class="brand-text") {
                text:wiz_title(class="wiz-title", value=""),
                text:wiz_sub(class="wiz-sub", value="")
            }
        }
    },
    panel:wiz_body(class="wiz-body") {

        /* ① 许可协议（install.cfg 没配 eula 时不会出现） */
        panel:pg_eula(class="page none") {
            text:eula_hint(class="wiz-hint", value=""),
            panel:eula_box(class="eula-box") {
                text:eula_text(class="eula-text", value="")
            },
            text:eula_note(class="wiz-note", value="")
        },

        /* ② 安装位置 */
        panel:pg_folder(class="page none") {
            panel:folder_card(class="card") {
                text:folder_label(class="field-label", value=""),
                panel:dir_row(class="dir-row") {
                    input:dir_input(class="dir-input", placeholder=""),
                    button:btn_browse(class="btn btn-small") { text:btn_browse_lb(value="") }
                }
            },
            panel:opts_card(class="card") {
                panel:chk_desktop_row(class="chk-row") {
                    radio:chk_desktop(class="chk-radio", group="desktop", checked=true),
                    text:chk_desktop_lb(class="chk-label", value="")
                },
                panel:chk_assoc_row(class="chk-row none") {
                    radio:chk_assoc(class="chk-radio", group="assoc", checked=true),
                    text:chk_assoc_lb(class="chk-label", value="")
                }
            }
        },

        /* ③ 正在安装：总进度 + 收尾子步骤（虚拟麦克风驱动）独立进度条 */
        panel:pg_progress(class="page none") {
            panel:prog_card(class="card") {
                panel:prog_head(class="prog-head") {
                    text:prog_label(class="prog-label", value=""),
                    panel:prog_spacer(class="wiz-grow") { },
                    text:prog_pct(class="prog-pct", value="")
                },
                progress:prog_bar(class="bar prog-bar") { },
                text:prog_file(class="prog-file", value="")
            },
            panel:post_row(class="post-card none") {
                panel:post_head(class="post-head") {
                    panel:post_mark(class="post-mark") { },
                    text:post_label(class="post-label", value=""),
                    panel:post_spacer(class="wiz-grow") { },
                    text:post_pct(class="prog-pct", value="")
                },
                progress:post_bar(class="post-bar") { },
                text:post_file(class="post-file", value="")
            }
        },

        /* ④ 完成 */
        panel:pg_done(class="page none") {
            panel:done_box(class="card eula-box") {
                text:done_text(class="done-text", value="")
            },
            panel:chk_reboot_row(class="chk-row none") {
                checkbox:chk_reboot(class="chk-radio", checked=true),
                text:chk_reboot_lb(class="chk-label", value="")
            }
        },

        /* ⑤ 确认（卸载前 / 安装中途取消） */
        panel:pg_confirm(class="page none") {
            panel:confirm_box(class="card eula-box") {
                text:confirm_text(class="done-text", value="")
            }
        }
    },
    panel:wiz_foot(class="wiz-foot") {
        text:ver_label(class="ver-label", value=""),
        panel:wiz_spacer(class="wiz-grow") { },
        panel:wiz_foot_right(class="wiz-foot-right") {
            button:btn_back(class="btn none") { text:btn_back_lb(value="") },
            button:btn_next(class="btn btn-primary") { text:btn_next_lb(value="") },
            button:btn_cancel(class="btn") { text:btn_cancel_lb(value="") },
            button:btn_finish(class="btn btn-primary none") { text:btn_finish_lb(value="") }
        }
    }
})lui";

}  // namespace loppe_install
