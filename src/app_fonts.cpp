#include "app_impl.h"

#include "font_catalog.h"
#include "font_prefs.h"
#include "platform.h"

#include <algorithm>
#include <string>
#include <utility>

namespace {

std::string filenameOf(const std::string& path)
{
    const size_t slash = path.find_last_of('/');
    const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    return name.empty() ? path : name;
}

constexpr float kFontFamilyRowPitch = 48.0f;

} // namespace

void AppImpl::openFontDialog()
{
    if (login_open || font_dialog_open)
        return;
    font_draft = font_prefs;
    font_dialog_page = FontDialogPage::Slots;
    font_dialog_error.clear();
    pending_font_file = {};
    pending_font_families.clear();
    pending_font_family_index = -1;
    pending_font_scroll = 0.0f;
    refreshFontDraftLabels();
    font_dialog_open = true;
}

void AppImpl::closeFontDialog()
{
    font_dialog_open = false;
    font_dialog_page = FontDialogPage::Slots;
    font_dialog_error.clear();
    pending_font_file = {};
    pending_font_families.clear();
    pending_font_family_index = -1;
    pending_font_scroll = 0.0f;
}

void AppImpl::refreshFontDraftLabels()
{
    if (!font_draft.hasCustom()) {
        font_draft.family.clear();
        font_draft_family_label = "系统默认字体";
        font_draft_style_label = "苹方 Regular / Semibold";
        font_draft_source_label = "系统默认";
        return;
    }

    const FontFileInfo info = inspectFontFile(font_draft.path, 128);
    const ResolvedFont resolved = info.error.empty()
        ? resolveFontFamily(info, font_draft.family) : ResolvedFont{};
    font_draft_source_label = filenameOf(font_draft.path);
    if (!resolved.valid) {
        font_draft_family_label = "字体不可用";
        font_draft_style_label = "请重新选择字体文件";
        return;
    }
    font_draft.family = resolved.family;
    font_draft_family_label = resolved.family;
    font_draft_style_label = resolved.regular_style + " / " + resolved.bold_style;
}

void AppImpl::resetFontDraft()
{
    font_draft = {};
    font_dialog_error.clear();
    refreshFontDraftLabels();
}

void AppImpl::openFontPicker()
{
    font_dialog_error.clear();
    const std::string path = platform::chooseFontFile();
    if (path.empty())
        return;
    stageFontFile(path);
}

bool AppImpl::stageFontFile(const std::string& path)
{
    font_dialog_error.clear();
    FontFileInfo info = inspectFontFile(path, 128);
    if (!info.error.empty() || info.faces.empty()) {
        font_dialog_error = info.error.empty() ? "无法读取字体文件" : info.error;
        return false;
    }

    std::vector<FontFamilyInfo> families = listFontFamilies(info);
    if (families.empty()) {
        font_dialog_error = "字体文件里没有可用家族";
        return false;
    }

    if (families.size() == 1) {
        font_draft.path = path;
        font_draft.family = families.front().name;
        refreshFontDraftLabels();
        return true;
    }

    const ResolvedFont preferred = resolveFontFamily(info, "");
    pending_font_file = std::move(info);
    pending_font_families = std::move(families);
    pending_font_family_index = 0;
    for (size_t i = 0; i < pending_font_families.size(); ++i) {
        if (pending_font_families[i].name == preferred.family) {
            pending_font_family_index = static_cast<int>(i);
            break;
        }
    }
    pending_font_scroll = std::max(0.0f, static_cast<float>(pending_font_family_index) * kFontFamilyRowPitch - 96.0f);
    font_dialog_page = FontDialogPage::Faces;
    return true;
}

void AppImpl::selectFontFamily(int family_index)
{
    if (family_index < 0 || static_cast<size_t>(family_index) >= pending_font_families.size())
        return;
    font_draft.path = pending_font_file.path;
    font_draft.family = pending_font_families[static_cast<size_t>(family_index)].name;
    refreshFontDraftLabels();
    font_dialog_page = FontDialogPage::Slots;
    font_dialog_error.clear();
    pending_font_file = {};
    pending_font_families.clear();
    pending_font_family_index = -1;
    pending_font_scroll = 0.0f;
}

void AppImpl::applyFontDraft()
{
    const FontPreferences draft = font_draft;
    const bool changed = draft != font_prefs;
    closeFontDialog();
    if (!changed)
        return;

    font_prefs = draft;
    font_save_failed = !saveFontPreferences(data_dir, font_prefs);
    font_reload_requested = true;
}

void AppImpl::applyFontFamilyName(const std::string& family)
{
    if (family.empty())
        return;
    const std::string path = platform::fontFilePathForFamily(family);
    if (path.empty()) {
        showToast("找不到字体：" + family, ui::color::DangerOnDark);
        return;
    }
    const FontFileInfo info = inspectFontFile(path, 128);
    const ResolvedFont resolved = info.error.empty()
        ? resolveFontFamily(info, family) : ResolvedFont{};
    if (!resolved.valid || resolved.family != family) {
        showToast("无法使用字体：" + family, ui::color::DangerOnDark);
        return;
    }
    if (!fontFaceSupportsChineseUI(path, resolved.regular_face)) {
        showToast(family + " 不含中文字形，请选择含中文的字体", ui::color::Amber);
        return;
    }

    FontPreferences next;
    next.path = path;
    next.family = resolved.family;
    if (next == font_prefs)
        return;
    font_prefs = std::move(next);
    font_save_failed = !saveFontPreferences(data_dir, font_prefs);
    font_reload_requested = true;
}

void AppImpl::resetFontFamily()
{
    if (!font_prefs.hasCustom())
        return;
    font_prefs = {};
    font_save_failed = !saveFontPreferences(data_dir, font_prefs);
    font_reload_requested = true;
}

bool AppImpl::takeFontReload(FontPreferences& out)
{
    if (!font_reload_requested)
        return false;
    font_reload_requested = false;
    out = font_prefs;
    return true;
}

void AppImpl::applyFonts(const ui::Fonts& new_fonts)
{
    fonts = new_fonts;
    if (!fonts.notice.empty()) {
        showToast(fonts.notice, ui::color::Amber);
    } else if (font_save_failed) {
        showToast("字体已更新，但设置未能保存", ui::color::Amber);
    } else {
        showToast("字体已更新", ui::color::Green);
    }
    font_save_failed = false;
}
