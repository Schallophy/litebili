#include "app_impl.h"

#include "font_catalog.h"
#include "font_prefs.h"
#include "platform.h"

#include <algorithm>
#include <string>
#include <utility>

void AppImpl::openFontDialog()
{
    if (login_open || font_dialog_open)
        return;
    font_draft = font_prefs;
    font_draft_regular_label = fonts.regular_label.empty() ? "系统默认 · Regular" : fonts.regular_label;
    font_draft_bold_label = fonts.bold_label.empty() ? "系统默认 · Semibold" : fonts.bold_label;
    font_dialog_page = FontDialogPage::Slots;
    font_dialog_error.clear();
    pending_font_file = {};
    pending_font_for_bold = false;
    pending_font_face = -1;
    pending_font_scroll = 0.0f;
    font_dialog_open = true;
}

void AppImpl::closeFontDialog()
{
    font_dialog_open = false;
    font_dialog_page = FontDialogPage::Slots;
    font_dialog_error.clear();
    pending_font_file = {};
    pending_font_face = -1;
    pending_font_scroll = 0.0f;
}

void AppImpl::resetFontSlot(bool for_bold)
{
    if (for_bold) {
        font_draft.bold = {};
        font_draft_bold_label = "系统默认 · Semibold";
    } else {
        font_draft.regular = {};
        font_draft_regular_label = "系统默认 · Regular";
    }
    font_dialog_error.clear();
}

void AppImpl::openFontPicker(bool for_bold)
{
    font_dialog_error.clear();
    const std::string path = platform::chooseFontFile();
    if (path.empty())
        return;
    stageFontFile(path, for_bold);
}

bool AppImpl::stageFontFile(const std::string& path, bool for_bold)
{
    font_dialog_error.clear();
    FontFileInfo info = inspectFontFile(path);
    if (!info.error.empty() || info.faces.empty()) {
        font_dialog_error = info.error.empty() ? "无法读取字体文件" : info.error;
        return false;
    }

    if (info.faces.size() == 1) {
        const FontFaceInfo& face = info.faces.front();
        const FontFaceRef ref{path, face.index};
        const std::string label = fontFaceDisplayLabel(info, face.index, path);
        if (for_bold) {
            font_draft.bold = ref;
            font_draft_bold_label = label;
        } else {
            font_draft.regular = ref;
            font_draft_regular_label = label;
        }
        return true;
    }

    pending_font_file = std::move(info);
    pending_font_for_bold = for_bold;
    pending_font_face = preferredFontFaceIndex(pending_font_file, for_bold);
    pending_font_scroll = 0.0f;
    for (size_t i = 0; i < pending_font_file.faces.size(); ++i) {
        if (pending_font_file.faces[i].index == pending_font_face) {
            pending_font_scroll = std::max(0.0f, static_cast<float>(i) * 48.0f - 96.0f);
            break;
        }
    }
    font_dialog_page = FontDialogPage::Faces;
    return true;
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
