#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace ui::a11y {

// 供 macOS Accessibility / 系统 UI tree 读取的语义快照。
// 坐标是 ImGui 视口点坐标（左上原点），原生桥接层负责换算成屏幕坐标。
enum class Role {
    Group,
    Button,
    TextField,
    StaticText,
    Link,
};

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

struct Node {
    std::string id;
    std::string parent;
    Role role = Role::Group;
    std::string label;
    std::string value;
    std::string help;
    Rect frame;
    bool enabled = true;
    bool selected = false;
    bool focused = false;
    bool editable = false;
};

// 每帧由 AppImpl::update 调用；期间 UI 组件登记语义节点。
void beginFrame();
void endFrame();
const std::vector<Node>& nodes();

// 分组栈：当前分组自动成为随后登记节点的 parent。
void pushGroup(std::string_view id, std::string label, Rect frame, bool modal = false);
void popGroup();

class GroupScope {
public:
    GroupScope(std::string_view id, std::string label, Rect frame, bool modal = false)
    {
        pushGroup(id, label, frame, modal);
    }
    ~GroupScope() { popGroup(); }
    GroupScope(const GroupScope&) = delete;
    GroupScope& operator=(const GroupScope&) = delete;
};

void addButton(std::string_view id, std::string_view label, Rect frame, bool enabled = true,
               bool selected = false, std::string_view help = {});
void addLink(std::string_view id, std::string_view label, std::string_view value, Rect frame,
             bool enabled = true);
void addTextField(std::string_view id, std::string_view label, std::string_view value, Rect frame,
                  bool enabled = true, bool focused = false, std::string_view help = {});
void addStaticText(std::string_view id, std::string_view value, Rect frame);
void addToast(std::string_view message, Rect frame);

// 原生 AXPress / AXSetValue 只排队；下一帧由对应控件消费，复用原有交互处理。
void requestPress(std::string id);
bool consumePress(std::string_view id);
void requestValue(std::string id, std::string value);
bool consumeValue(std::string_view id, std::string& out);

} // namespace ui::a11y
