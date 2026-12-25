#include "app_impl.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace {

constexpr float kFontDialogWidth = 780.0f;
constexpr float kFontDialogHeight = 556.0f;
constexpr float kFontDialogPaddingX = 40.0f;
constexpr float kFaceRowPitch = 48.0f;
constexpr float kFaceRowHeight = 44.0f;

std::string filenameOf(const std::string& path)
{
    const size_t slash = path.find_last_of('/');
    const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    return name.empty() ? path : name;
}

} // namespace

void AppImpl::drawFontOverlay(ImVec2 display, double now)
{
    // 遮罩：点击弹窗外区域等同于取消。
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(display);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    const ImGuiWindowFlags scrim_flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings
        | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground;
    ImGui::Begin("##font_scrim", nullptr, scrim_flags);
    ImDrawList* scrim_dl = ImGui::GetWindowDrawList();
    scrim_dl->AddRectFilled(ImVec2(0, 0), display, IM_COL32(7, 11, 18, 168));
    const ui::ButtonState scrim_state = ui::hitButton("##font_scrim_click", ImVec2(0, 0), display, true);
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    if (scrim_state.pressed) {
        closeFontDialog();
        return;
    }

    const float card_w = std::min(kFontDialogWidth, display.x - 44.0f);
    const float card_h = std::min(kFontDialogHeight, display.y - 52.0f);
    const ImVec2 card_min(std::floor((display.x - card_w) * 0.5f), std::floor((display.y - card_h) * 0.5f));
    const ImVec2 card_max(card_min.x + card_w, card_min.y + card_h);

    const float margin = 20.0f;
    ImGui::SetNextWindowPos(ImVec2(card_min.x - margin, card_min.y - margin));
    ImGui::SetNextWindowSize(ImVec2(card_w + margin * 2.0f, card_h + margin * 2.0f));
    ImGui::Begin("##font_card", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
                     | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings
                     | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse
                     | ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    for (int i = 6; i >= 1; --i) {
        const float expand = static_cast<float>(i) * 2.2f;
        dl->AddRectFilled(ImVec2(card_min.x - expand, card_min.y - expand + 8.0f),
                          ImVec2(card_max.x + expand, card_max.y + expand + 8.0f),
                          IM_COL32(0, 0, 0, 10 + (6 - i) * 4), 24.0f + expand);
    }
    dl->AddRectFilled(card_min, card_max, ui::color::ModalPanel, 24.0f);

    const float inner_x = card_min.x + kFontDialogPaddingX;
    const float inner_right = card_max.x - kFontDialogPaddingX;
    ui::textMid(dl, fonts, ui::type::ModalTitle, inner_x, card_min.y + 54.0f, ui::color::RailText, "自定义字体");

    ui::ButtonSpec close_spec;
    close_spec.leading_icon = ui::Icon::Close;
    close_spec.style = ui::ButtonStyle::GhostDark;
    close_spec.width = 32.0f;
    close_spec.height = 32.0f;
    close_spec.radius = 16.0f;
    close_spec.tooltip = "关闭  Esc";
    if (ui::button(fonts, "##font_close", ImVec2(card_max.x - 48.0f, card_min.y + 22.0f), close_spec).pressed) {
        closeFontDialog();
        ImGui::End();
        return;
    }

    if (font_dialog_page == FontDialogPage::Slots)
        drawFontSlots(dl, card_min, card_max, now);
    else
        drawFontFacePicker(dl, card_min, card_max, now);

    (void)inner_right;
    ImGui::End();
}

void AppImpl::drawFontSlots(ImDrawList* dl, ImVec2 card_min, ImVec2 card_max, double now)
{
    const float inner_x = card_min.x + kFontDialogPaddingX;
    const float inner_right = card_max.x - kFontDialogPaddingX;
    const float inner_w = inner_right - inner_x;

    ui::textMid(dl, fonts, ui::type::Body, inner_x, card_min.y + 96.0f, ui::color::ModalMuted,
                "正文与加粗字重可分别设置");

    const float gap = 16.0f;
    const float card_w = (inner_w - gap) * 0.5f;
    const float card_h = 232.0f;
    const float card_top = card_min.y + 126.0f;

    for (int index = 0; index < 2; ++index) {
        const bool for_bold = index == 1;
        const FontFaceRef& ref = for_bold ? font_draft.bold : font_draft.regular;
        const std::string& font_label = for_bold ? font_draft_bold_label : font_draft_regular_label;
        const ImVec2 c0(inner_x + static_cast<float>(index) * (card_w + gap), card_top);
        const ImVec2 c1(c0.x + card_w, c0.y + card_h);
        dl->AddRectFilled(c0, c1, ui::color::ModalPanelAlt, 18.0f);
        dl->AddRect(c0, c1, IM_COL32(255, 255, 255, 16), 18.0f, 0, 1.0f);

        ui::textMid(dl, fonts, ui::type::Meta, c0.x + 20.0f, c0.y + 32.0f, ui::color::ModalMuted,
                    for_bold ? "加粗字重" : "正文字重");
        ui::textMid(dl, fonts, ui::type::Heading, c0.x + 20.0f, c0.y + 68.0f, ui::color::RailText,
                    ui::ellipsize(fonts, ui::type::Heading, font_label, card_w - 40.0f));
        const std::string source = ref.valid() ? filenameOf(ref.path) : "系统默认";
        ui::textMid(dl, fonts, ui::type::Footnote, c0.x + 20.0f, c0.y + 98.0f, ui::color::ModalMuted,
                    ui::ellipsize(fonts, ui::type::Footnote, source, card_w - 40.0f));

        ui::ButtonSpec choose_spec;
        choose_spec.label = "选择字体文件";
        choose_spec.leading_icon = ui::Icon::Type;
        choose_spec.style = ui::ButtonStyle::OutlineDark;
        choose_spec.width = card_w - 40.0f;
        choose_spec.height = 38.0f;
        choose_spec.radius = 11.0f;
        choose_spec.tooltip = "从本机选择 TTF / OTF / TTC";
        const std::string choose_id = for_bold ? "##font_choose_bold" : "##font_choose_regular";
        if (ui::button(fonts, choose_id.c_str(), ImVec2(c0.x + 20.0f, c0.y + 122.0f), choose_spec, now).pressed)
            openFontPicker(for_bold);

        ui::ButtonSpec reset_spec;
        reset_spec.label = "恢复默认";
        reset_spec.style = ui::ButtonStyle::GhostDark;
        reset_spec.width = card_w - 40.0f;
        reset_spec.height = 34.0f;
        reset_spec.radius = 10.0f;
        reset_spec.enabled = ref.valid();
        const std::string reset_id = for_bold ? "##font_reset_bold" : "##font_reset_regular";
        if (ui::button(fonts, reset_id.c_str(), ImVec2(c0.x + 20.0f, c0.y + 170.0f), reset_spec, now).pressed)
            resetFontSlot(for_bold);
    }

    const float notice_y = card_min.y + 388.0f;
    const bool has_error = !font_dialog_error.empty();
    const std::string notice = has_error ? font_dialog_error : "缺少的中文字形会用苹方补齐。";
    ui::textMid(dl, fonts, ui::type::Caption, inner_x, notice_y,
                has_error ? ui::color::Danger : ui::color::ModalMuted,
                ui::ellipsize(fonts, ui::type::Caption, notice, inner_w));

    const float divider_y = card_min.y + 420.0f;
    dl->AddLine(ImVec2(inner_x, divider_y), ImVec2(inner_right, divider_y), IM_COL32(255, 255, 255, 24), 1.0f);
    const float footer_y = card_max.y - 66.0f;
    const float footer_center = footer_y + 20.0f;
    ui::textMid(dl, fonts, ui::type::Caption, inner_x, footer_center, ui::color::ModalMuted,
                "更改会立即应用到整个界面");

    ui::ButtonSpec cancel_spec;
    cancel_spec.label = "取消";
    cancel_spec.style = ui::ButtonStyle::GhostDark;
    cancel_spec.width = 88.0f;
    cancel_spec.height = 40.0f;
    if (ui::button(fonts, "##font_cancel", ImVec2(inner_right - 88.0f - 12.0f - 128.0f, footer_y), cancel_spec, now).pressed)
        closeFontDialog();

    ui::ButtonSpec apply_spec;
    apply_spec.label = "应用字体";
    apply_spec.style = ui::ButtonStyle::Accent;
    apply_spec.width = 128.0f;
    apply_spec.height = 40.0f;
    if (ui::button(fonts, "##font_apply", ImVec2(inner_right - 128.0f, footer_y), apply_spec, now).pressed)
        applyFontDraft();
}

void AppImpl::drawFontFacePicker(ImDrawList* dl, ImVec2 card_min, ImVec2 card_max, double now)
{
    const float inner_x = card_min.x + kFontDialogPaddingX;
    const float inner_right = card_max.x - kFontDialogPaddingX;
    const float inner_w = inner_right - inner_x;

    const std::string subtitle = "选择要使用的字重";
    ui::textMid(dl, fonts, ui::type::Body, inner_x, card_min.y + 96.0f, ui::color::ModalMuted, subtitle);

    const ImVec2 list_min(inner_x, card_min.y + 126.0f);
    const ImVec2 list_max(inner_right, list_min.y + 282.0f);
    dl->AddRectFilled(list_min, list_max, ui::color::ModalPanelAlt, 16.0f);
    dl->AddRect(list_min, list_max, IM_COL32(255, 255, 255, 16), 16.0f, 0, 1.0f);

    const ImVec2 view_min(list_min.x + 8.0f, list_min.y + 8.0f);
    const ImVec2 view_max(list_max.x - 18.0f, list_max.y - 8.0f);
    const float view_h = view_max.y - view_min.y;
    const float count = static_cast<float>(pending_font_file.faces.size());
    const float content_h = std::max(0.0f, count * kFaceRowPitch - (kFaceRowPitch - kFaceRowHeight));
    const float max_scroll = std::max(0.0f, content_h - view_h);

    if (ImGui::IsMouseHoveringRect(list_min, list_max) && ImGui::GetIO().MouseWheel != 0.0f)
        pending_font_scroll -= ImGui::GetIO().MouseWheel * 48.0f;
    pending_font_scroll = std::clamp(pending_font_scroll, 0.0f, max_scroll);

    if (pending_font_file.faces.empty()) {
        ui::textCenter(dl, fonts, ui::type::Meta, ImVec2((list_min.x + list_max.x) * 0.5f, (list_min.y + list_max.y) * 0.5f),
                       ui::color::ModalMuted, "没有可用字重");
    } else {
        const float row_w = view_max.x - view_min.x;
        dl->PushClipRect(view_min, view_max, true);
        for (size_t i = 0; i < pending_font_file.faces.size(); ++i) {
            const FontFaceInfo& face = pending_font_file.faces[i];
            const float row_y = view_min.y + static_cast<float>(i) * kFaceRowPitch - pending_font_scroll;
            if (row_y + kFaceRowHeight < view_min.y - 1.0f || row_y > view_max.y + 1.0f)
                continue;
            const ImVec2 row_pos(view_min.x, row_y);
            const ImVec2 row_size(row_w, kFaceRowHeight);
            const std::string row_id = "##face_row_" + std::to_string(face.index);
            const ui::ButtonState row = ui::hitButton(row_id.c_str(), row_pos, row_size, true);
            const bool selected = pending_font_face == face.index;
            if (selected) {
                dl->AddRectFilled(row_pos, row_pos + row_size, ui::withAlpha(ui::color::Cyan, 0.16f), 11.0f);
                dl->AddRect(row_pos, row_pos + row_size, ui::withAlpha(ui::color::Cyan, 0.62f), 11.0f, 0, 1.0f);
            } else if (row.hovered) {
                dl->AddRectFilled(row_pos, row_pos + row_size, IM_COL32(255, 255, 255, 14), 11.0f);
            }

            const float cy = row_y + kFaceRowHeight * 0.5f;
            const float style_w = face.style.empty() ? 0.0f
                : ui::measureWidth(fonts, ui::type::Meta, face.style);
            if (!face.style.empty()) {
                ui::textMid(dl, fonts, ui::type::Meta, row_w + row_pos.x - 16.0f - style_w, cy,
                            selected ? ui::color::Cyan : ui::color::ModalMuted, face.style);
            }
            const float family_x = row_pos.x + 18.0f;
            const float family_max = row_w - 36.0f - (face.style.empty() ? 0.0f : style_w + 12.0f);
            ui::textMid(dl, fonts, ui::type::Button, family_x, cy, ui::color::RailText,
                        ui::ellipsize(fonts, ui::type::Button, face.family, family_max));
            ui::focusRing(dl, row_pos, row_pos + row_size, 11.0f, row.focused, ui::color::Cyan);
            if (row.pressed) {
                pending_font_face = face.index;
                font_dialog_error.clear();
            }
        }
        dl->PopClipRect();

        if (max_scroll > 0.0f) {
            const float track_x = list_max.x - 10.0f;
            const float thumb_h = std::max(36.0f, view_h * (view_h / content_h));
            const float thumb_y = view_min.y + (pending_font_scroll / max_scroll) * (view_h - thumb_h);
            dl->AddRectFilled(ImVec2(track_x, view_min.y), ImVec2(track_x + 4.0f, view_max.y), IM_COL32(255, 255, 255, 22), 2.0f);
            dl->AddRectFilled(ImVec2(track_x, thumb_y), ImVec2(track_x + 4.0f, thumb_y + thumb_h),
                              ui::withAlpha(ui::color::Cyan, 0.68f), 2.0f);
        }
    }

    const float divider_y = card_min.y + 426.0f;
    dl->AddLine(ImVec2(inner_x, divider_y), ImVec2(inner_right, divider_y), IM_COL32(255, 255, 255, 24), 1.0f);
    const float footer_y = card_max.y - 66.0f;
    const float footer_center = footer_y + 20.0f;
    const std::string count_label = "共 " + std::to_string(pending_font_file.faces.size()) + " 个可用字重";
    ui::textMid(dl, fonts, ui::type::Meta, inner_x, footer_center, ui::color::ModalMuted,
                ui::ellipsize(fonts, ui::type::Meta, count_label, inner_w - 88.0f - 12.0f - 136.0f - 20.0f));

    ui::ButtonSpec back_spec;
    back_spec.label = "返回";
    back_spec.style = ui::ButtonStyle::GhostDark;
    back_spec.width = 88.0f;
    back_spec.height = 40.0f;
    if (ui::button(fonts, "##font_back", ImVec2(inner_right - 88.0f - 12.0f - 136.0f, footer_y), back_spec, now).pressed) {
        font_dialog_page = FontDialogPage::Slots;
        font_dialog_error.clear();
        pending_font_scroll = 0.0f;
    }

    const bool has_selection = pending_font_face >= 0;
    ui::ButtonSpec use_spec;
    use_spec.label = "使用这个字重";
    use_spec.style = ui::ButtonStyle::Accent;
    use_spec.width = 136.0f;
    use_spec.height = 40.0f;
    use_spec.enabled = has_selection;
    if (ui::button(fonts, "##font_use_face", ImVec2(inner_right - 136.0f, footer_y), use_spec, now).pressed && has_selection) {
        const FontFaceRef ref{pending_font_file.path, pending_font_face};
        const std::string label = fontFaceDisplayLabel(pending_font_file, pending_font_face,
                                                       filenameOf(pending_font_file.path));
        if (pending_font_for_bold) {
            font_draft.bold = ref;
            font_draft_bold_label = label;
        } else {
            font_draft.regular = ref;
            font_draft_regular_label = label;
        }
        font_dialog_page = FontDialogPage::Slots;
        font_dialog_error.clear();
        pending_font_file = {};
        pending_font_face = -1;
        pending_font_scroll = 0.0f;
    }
}
