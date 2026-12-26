#include "app_impl.h"
#include "accessibility.h"
#include "qrcodegen.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

bool AppImpl::drawQrCode(ImDrawList* dl, ImVec2 box_min, float box_size, const std::string& url, float alpha) const
{
    if (url.empty())
        return false;
    try {
        const qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText(url.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
        const int size = qr.getSize();
        const int border = 4;
        const int total = size + border * 2;
        int cell = static_cast<int>(std::floor(box_size / static_cast<float>(total)));
        if (cell < 2)
            cell = 2;
        const float used = static_cast<float>(cell * total);
        const ImVec2 origin(std::floor(box_min.x + (box_size - used) * 0.5f),
                            std::floor(box_min.y + (box_size - used) * 0.5f));
        const ImU32 ink = ui::withAlpha(ui::color::RailBg, alpha);
        const float module = static_cast<float>(cell);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                if (!qr.getModule(x, y))
                    continue;
                const ImVec2 a(origin.x + static_cast<float>(x + border) * module,
                               origin.y + static_cast<float>(y + border) * module);
                dl->AddRectFilled(a, ImVec2(a.x + module + 0.25f, a.y + module + 0.25f), ink,
                                  std::max(0.4f, module * 0.10f));
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

void AppImpl::drawLoginOverlay(ImVec2 display, double now)
{
    // 第一层：全屏遮罩 + 点击遮罩关闭。它在独立窗口里，先于卡片窗口提交，卡片区域会优先捕获鼠标。
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(display);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
    const ImGuiWindowFlags scrim_flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings
        | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground;
    ImGui::Begin("##login_scrim", nullptr, scrim_flags);
    ImDrawList* scrim_dl = ImGui::GetWindowDrawList();
    scrim_dl->AddRectFilled(ImVec2(0, 0), display, ui::color::Scrim);
    const ui::ButtonState scrim_state = ui::hitButton("##login_scrim_click", ImVec2(0, 0), display, true);
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    if (scrim_state.pressed) {
        closeLogin();
        return;
    }

    // 卡片几何
    const float card_w = std::min(820.0f, display.x - 44.0f);
    const float card_h = std::min(492.0f, display.y - 52.0f);
    const ImVec2 card_min(std::floor((display.x - card_w) * 0.5f), std::floor((display.y - card_h) * 0.5f));
    const ImVec2 card_max(card_min.x + card_w, card_min.y + card_h);
    ui::a11y::GroupScope login_group("login_dialog", "扫码登录", {card_min.x, card_min.y, card_w, card_h}, true);
    const float left_w = std::clamp(card_w * 0.405f, 300.0f, 344.0f);
    const float right_x = card_min.x + left_w + 42.0f;
    const float right_w = card_w - left_w - 84.0f;

    // 第二层：卡片窗口（含阴影留白）。窗口矩形本身阻止点击穿透到遮罩。
    const float margin = 20.0f;
    ImGui::SetNextWindowPos(ImVec2(card_min.x - margin, card_min.y - margin));
    ImGui::SetNextWindowSize(ImVec2(card_w + margin * 2.0f, card_h + margin * 2.0f));
    ImGui::Begin("##login_card", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove
                     | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings
                     | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse
                     | ImGuiWindowFlags_NoBackground);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // 阴影
    for (int i = 6; i >= 1; --i) {
        const float expand = static_cast<float>(i) * 2.2f;
        dl->AddRectFilled(ImVec2(card_min.x - expand, card_min.y - expand + 8.0f),
                          ImVec2(card_max.x + expand, card_max.y + expand + 8.0f),
                          IM_COL32(0, 0, 0, 10 + (6 - i) * 4), 24.0f + expand);
    }

    // 卡片底色：左浅右深
    dl->AddRectFilled(card_min, card_max, ui::color::ModalPanel, 24.0f);
    dl->AddRectFilled(card_min, ImVec2(card_min.x + left_w, card_max.y), ui::color::PaperAlt, 24.0f,
                      ImDrawFlags_RoundCornersLeft);
    dl->AddLine(ImVec2(card_min.x + left_w, card_min.y), ImVec2(card_min.x + left_w, card_max.y),
                ui::withAlpha(IM_COL32(255, 255, 255, 255), 0.06f), 1.0f);

    // 左侧二维码白卡
    const float qr_card_size = 258.0f;
    const ImVec2 q0(card_min.x + (left_w - qr_card_size) * 0.5f, card_min.y + 46.0f);
    const ImVec2 q1(q0.x + qr_card_size, q0.y + qr_card_size);
    dl->AddRectFilled(ImVec2(q0.x + 1.0f, q0.y + 5.0f), ImVec2(q1.x + 1.0f, q1.y + 5.0f), IM_COL32(0, 0, 0, 22), 21.0f);
    dl->AddRectFilled(q0, q1, ui::color::Paper, 21.0f);
    dl->AddRect(q0, q1, ui::color::PaperLine, 21.0f, 0, 1.0f);
    const float qr_inner = 228.0f;
    const ImVec2 qr_box(q0.x + (qr_card_size - qr_inner) * 0.5f, q0.y + (qr_card_size - qr_inner) * 0.5f);
    const float qr_center_x = card_min.x + left_w * 0.5f;
    const float qr_center_y = q0.y + qr_card_size * 0.5f;

    const bool has_qr = !qr_url.empty();
    const bool dimmed = qr_state == QrUiState::Expired || qr_state == QrUiState::Failed;
    bool drawn_qr = false;
    if (has_qr) {
        if (dimmed) {
            drawQrCode(dl, qr_box, qr_inner, qr_url, 0.22f);
            dl->AddRectFilled(ImVec2(q0.x + 10.0f, q0.y + 10.0f), ImVec2(q1.x - 10.0f, q1.y - 10.0f),
                              ui::withAlpha(ui::color::Paper, 0.82f), 15.0f);
        } else if (qr_state == QrUiState::Waiting || qr_state == QrUiState::Scanned) {
            drawn_qr = drawQrCode(dl, qr_box, qr_inner, qr_url, 1.0f);
        }
    }
    if (!drawn_qr && (!dimmed || !has_qr)) {
        // 生成中 / 生成失败 / 二维码编码失败：白卡内显示状态图标
        if (qr_state == QrUiState::Generating || qr_state == QrUiState::Idle) {
            ui::spinner(fonts, dl, ImVec2(qr_center_x, qr_center_y - 10.0f), 13.0f, ui::color::Cyan, static_cast<float>(now));
            ui::textCenter(dl, fonts, ui::type::BodySmall, ImVec2(qr_center_x, qr_center_y + 30.0f), ui::color::PaperMuted,
                           "正在生成二维码");
            ui::a11y::addStaticText("login_qr_status", "正在生成二维码", {qr_center_x - 90.0f, qr_center_y + 18.0f, 180.0f, 24.0f});
        } else {
            dl->AddCircleFilled(ImVec2(qr_center_x, qr_center_y - 14.0f), 24.0f, ui::color::PaperDangerSoft);
            ui::icon(dl, fonts, ui::Icon::Alert, ImVec2(qr_center_x, qr_center_y - 14.0f), 22.0f, ui::color::PaperDanger);
            ui::textCenter(dl, fonts, ui::type::BodySmall, ImVec2(qr_center_x, qr_center_y + 30.0f), ui::color::PaperMuted,
                           "二维码不可用");
            ui::a11y::addStaticText("login_qr_status", "二维码不可用", {qr_center_x - 90.0f, qr_center_y + 18.0f, 180.0f, 24.0f});
        }
    }

    // 过期/失败的二维码白卡上叠一个“刷新二维码”按钮
    if (dimmed) {
        ui::ButtonSpec refresh;
        refresh.label = "刷新二维码";
        refresh.leading_icon = ui::Icon::Refresh;
        refresh.style = ui::ButtonStyle::Primary;
        refresh.width = 136.0f;
        refresh.height = 40.0f;
        refresh.radius = 12.0f;
        if (ui::button(fonts, "##qr_refresh_overlay", ImVec2(qr_center_x - 68.0f, qr_center_y - 20.0f), refresh).pressed)
            startQrGeneration();
    }

    // 左侧状态行
    struct QrCopy {
        const char* title;
        const char* subtitle;
        ImU32 accent;
    };
    QrCopy copy{"准备中", "正在连接 B 站登录服务", ui::color::PaperSubtle};
    switch (qr_state) {
    case QrUiState::Idle:
    case QrUiState::Generating:
        copy = {"准备中", "正在连接 B 站登录服务", ui::color::Cyan};
        break;
    case QrUiState::Waiting:
        copy = {"等待扫码", "打开哔哩哔哩 App 扫一扫", ui::color::Cyan};
        break;
    case QrUiState::Scanned:
        copy = {"请在手机上确认", "已扫码，确认后会自动登录", ui::color::Pink};
        break;
    case QrUiState::Expired:
        copy = {"二维码已过期", "点击刷新二维码后重新扫码", ui::color::PaperDanger};
        break;
    case QrUiState::Failed:
        copy = {"二维码生成失败", qr_error.empty() ? "请刷新后重试" : qr_error.c_str(), ui::color::PaperDanger};
        break;
    }
    const float status_center_y = q1.y + 33.0f;
    const float title_w = ui::measureWidth(fonts, ui::type::Heading, copy.title);
    const float title_center_x = qr_center_x + 5.0f;
    const ImU32 title_color = qr_state == QrUiState::Failed || qr_state == QrUiState::Expired ? ui::color::PaperDanger : ui::color::PaperInk;
    const float pulse = qr_state == QrUiState::Waiting ? (0.55f + 0.45f * (0.5f + 0.5f * std::sin(static_cast<float>(now) * 4.2f))) : 1.0f;
    const float dot_x = title_center_x - title_w * 0.5f - 11.0f;
    if (qr_state == QrUiState::Waiting)
        dl->AddCircleFilled(ImVec2(dot_x, status_center_y), 7.0f, ui::withAlpha(copy.accent, 0.16f * pulse));
    dl->AddCircleFilled(ImVec2(dot_x, status_center_y), 3.6f, ui::withAlpha(copy.accent, pulse));
    ui::textCenter(dl, fonts, ui::type::Heading, ImVec2(title_center_x, status_center_y), title_color, copy.title);
    ui::a11y::addStaticText("login_status_title", copy.title, {title_center_x - 130.0f, status_center_y - 15.0f, 260.0f, 30.0f});
    ui::a11y::addStaticText("login_status_detail", copy.subtitle, {qr_center_x - (left_w - 52.0f) * 0.5f, q1.y + 45.0f, left_w - 52.0f, 44.0f});

    const std::vector<std::string> sub_lines = ui::wrapText(fonts, ui::type::Meta, copy.subtitle, left_w - 52.0f, 2);
    for (size_t i = 0; i < sub_lines.size(); ++i) {
        ui::textCenter(dl, fonts, ui::type::Meta, ImVec2(qr_center_x, q1.y + 57.0f + static_cast<float>(i) * 22.0f),
                       ui::color::PaperMuted, sub_lines[i]);
    }

    ui::textCenter(dl, fonts, ui::type::Footnote, ImVec2(qr_center_x, card_max.y - 27.0f), ui::color::PaperMuted,
                   "会话只保存在这台 Mac 上");

    // 右侧深色面板
    ui::textMid(dl, fonts, ui::type::ModalTitle, right_x, card_min.y + 79.0f, ui::color::RailText, "扫码登录");
    ui::textMid(dl, fonts, ui::type::Body, right_x, card_min.y + 114.0f, ui::color::ModalMuted, "用哔哩哔哩 App 扫一扫");
    ui::a11y::addStaticText("login_heading", "扫码登录", {right_x, card_min.y + 55.0f, 240.0f, ui::type::ModalTitle.size});
    ui::a11y::addStaticText("login_instruction", "用哔哩哔哩 App 扫一扫", {right_x, card_min.y + 102.0f, 300.0f, ui::type::Body.size});

    const char* steps[] = {
        "打开哔哩哔哩 App",
        "点击右上角的「扫一扫」",
        "在手机上确认登录",
    };
    const float steps_y = card_min.y + 164.0f;
    // 步骤连线
    dl->AddLine(ImVec2(right_x + 12.0f, steps_y + 28.0f), ImVec2(right_x + 12.0f, steps_y + 2 * 48.0f + 14.0f),
                IM_COL32(255, 255, 255, 20), 1.0f);
    for (int i = 0; i < 3; ++i) {
        const float y = steps_y + static_cast<float>(i) * 48.0f;
        const ImVec2 circle_center(right_x + 12.0f, y + 13.0f);
        dl->AddCircleFilled(circle_center, 12.0f, i == 0 ? ui::withAlpha(ui::color::Cyan, 0.22f) : ui::color::ModalPanelAlt, 28);
        dl->AddCircle(circle_center, 12.0f, i == 0 ? ui::withAlpha(ui::color::Cyan, 0.7f) : IM_COL32(255, 255, 255, 26), 28, 1.0f);
        ui::textCenter(dl, fonts, ui::type::BadgeStrong, circle_center, i == 0 ? ui::color::Cyan : ui::color::ModalMuted,
                       std::to_string(i + 1));
        ui::textMid(dl, fonts, ui::type::Body, right_x + 36.0f, circle_center.y, ui::color::RailText, steps[i]);
    }

    // 分隔线与登录说明
    dl->AddLine(ImVec2(right_x, card_min.y + 326.0f), ImVec2(card_min.x + card_w - 42.0f, card_min.y + 326.0f),
                IM_COL32(255, 255, 255, 22), 1.0f);
    ui::textMid(dl, fonts, ui::type::BodySmall, right_x, card_min.y + 357.0f, ui::color::RailMuted,
                "登录后，推荐会更贴近你的兴趣。");
    ui::textMid(dl, fonts, ui::type::Caption, right_x, card_min.y + 381.0f, ui::color::ModalMuted,
                "不会读取或保存你的密码。");

    // 换一个二维码（非错误态可用）
    const bool can_regen = qr_state == QrUiState::Waiting || qr_state == QrUiState::Scanned;
    if (can_regen) {
        ui::ButtonSpec regenerate;
        regenerate.label = "换一个二维码";
        regenerate.style = ui::ButtonStyle::OutlineDark;
        regenerate.width = 126.0f;
        regenerate.height = 34.0f;
        regenerate.radius = 10.0f;
        if (ui::button(fonts, "##qr_regenerate", ImVec2(right_x, card_max.y - 62.0f), regenerate).pressed)
            startQrGeneration();
    }

    // 关闭按钮
    {
        ui::ButtonSpec close_spec;
        close_spec.leading_icon = ui::Icon::Close;
        close_spec.style = ui::ButtonStyle::GhostDark;
        close_spec.width = 32.0f;
        close_spec.height = 32.0f;
        close_spec.radius = 16.0f;
        close_spec.tooltip.label = "关闭";
        close_spec.tooltip.shortcut = "Esc";
        close_spec.tooltip.icon = ui::Icon::Close;
        if (ui::button(fonts, "##login_close", ImVec2(card_max.x - 48.0f, card_min.y + 21.0f), close_spec).pressed)
            closeLogin();
    }

    ImGui::End();
    (void)right_w;
}
