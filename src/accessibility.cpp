#include "accessibility.h"

#include <algorithm>
#include <mutex>
#include <optional>
#include <utility>

namespace ui::a11y {

namespace {

std::string canonicalId(std::string_view raw)
{
    size_t start = 0;
    while (start < raw.size() && raw[start] == '#')
        ++start;
    return std::string(raw.substr(start));
}

struct Pending {
    std::mutex mutex;
    std::string press;
    std::string value_id;
    std::string value;
};

std::vector<Node> gFrame;
std::vector<Node> gPublished;
std::vector<std::string> gGroups;
std::string gModalRoot;
Pending gPending;

bool belongsToModal(const Node& node, const std::vector<Node>& all, const std::string& modal)
{
    if (modal.empty())
        return true;
    std::string current = node.id;
    // 节点数量很小；沿着 parent 链向上找 modal，顺带防御环。
    for (size_t guard = 0; guard <= all.size() && !current.empty(); ++guard) {
        if (current == modal)
            return true;
        const auto it = std::find_if(all.begin(), all.end(), [&](const Node& candidate) {
            return candidate.id == current;
        });
        if (it == all.end())
            return false;
        current = it->parent;
    }
    return false;
}

} // namespace

void beginFrame()
{
    gFrame.clear();
    gPublished.clear();
    gGroups.clear();
    gModalRoot.clear();
}

void endFrame()
{
    gPublished.clear();
    gPublished.reserve(gFrame.size());
    for (const Node& node : gFrame) {
        if (belongsToModal(node, gFrame, gModalRoot))
            gPublished.push_back(node);
    }

    // 未被消费的原生动作只对当前这一帧有效，避免状态变化后误触。
    std::lock_guard<std::mutex> lock(gPending.mutex);
    gPending.press.clear();
    gPending.value_id.clear();
    gPending.value.clear();
}

const std::vector<Node>& nodes()
{
    return gPublished;
}

void pushGroup(std::string_view id, std::string label, Rect frame, bool modal)
{
    Node node;
    node.id = canonicalId(id);
    node.parent = gGroups.empty() ? std::string() : gGroups.back();
    node.role = Role::Group;
    node.label = std::move(label);
    node.frame = frame;
    gFrame.push_back(node);
    gGroups.push_back(node.id);
    if (modal)
        gModalRoot = node.id;
}

void popGroup()
{
    if (!gGroups.empty())
        gGroups.pop_back();
}

void addButton(std::string_view id, std::string_view label, Rect frame, bool enabled, bool selected,
               std::string_view help)
{
    Node node;
    node.id = canonicalId(id);
    node.parent = gGroups.empty() ? std::string() : gGroups.back();
    node.role = Role::Button;
    node.label = std::string(label);
    node.help = std::string(help);
    node.frame = frame;
    node.enabled = enabled;
    node.selected = selected;
    gFrame.push_back(std::move(node));
}

void addLink(std::string_view id, std::string_view label, std::string_view value, Rect frame, bool enabled)
{
    Node node;
    node.id = canonicalId(id);
    node.parent = gGroups.empty() ? std::string() : gGroups.back();
    node.role = Role::Link;
    node.label = std::string(label);
    node.value = std::string(value);
    node.frame = frame;
    node.enabled = enabled;
    gFrame.push_back(std::move(node));
}

void addTextField(std::string_view id, std::string_view label, std::string_view value, Rect frame,
                  bool enabled, bool focused, std::string_view help)
{
    Node node;
    node.id = canonicalId(id);
    node.parent = gGroups.empty() ? std::string() : gGroups.back();
    node.role = Role::TextField;
    node.label = std::string(label);
    node.value = std::string(value);
    node.help = std::string(help);
    node.frame = frame;
    node.enabled = enabled;
    node.focused = focused;
    node.editable = true;
    gFrame.push_back(std::move(node));
}

void addStaticText(std::string_view id, std::string_view value, Rect frame)
{
    Node node;
    node.id = canonicalId(id);
    node.parent = gGroups.empty() ? std::string() : gGroups.back();
    node.role = Role::StaticText;
    node.value = std::string(value);
    node.frame = frame;
    gFrame.push_back(std::move(node));
}

void addToast(std::string_view message, Rect frame)
{
    Node node;
    node.id = "toast";
    node.role = Role::StaticText;
    node.value = std::string(message);
    node.frame = frame;
    gFrame.push_back(std::move(node));
}

void requestPress(std::string id)
{
    std::lock_guard<std::mutex> lock(gPending.mutex);
    gPending.press = canonicalId(id);
}

bool consumePress(std::string_view id)
{
    const std::string key = canonicalId(id);
    std::lock_guard<std::mutex> lock(gPending.mutex);
    if (gPending.press.empty() || gPending.press != key)
        return false;
    gPending.press.clear();
    return true;
}

void requestValue(std::string id, std::string value)
{
    std::lock_guard<std::mutex> lock(gPending.mutex);
    gPending.value_id = canonicalId(id);
    gPending.value = std::move(value);
}

bool consumeValue(std::string_view id, std::string& out)
{
    const std::string key = canonicalId(id);
    std::lock_guard<std::mutex> lock(gPending.mutex);
    if (gPending.value_id.empty() || gPending.value_id != key)
        return false;
    out = gPending.value;
    gPending.value_id.clear();
    gPending.value.clear();
    return true;
}

} // namespace ui::a11y
