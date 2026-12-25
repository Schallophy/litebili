#pragma once

#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

// 运行中实例的本地控制通道：Unix domain socket，一条命令一行，服务端回 ok。
// 只监听当前用户可访问的套接字（/tmp/litebili-<uid>.sock，权限 0600）。
class ControlServer {
public:
    explicit ControlServer(std::string socket_path);
    ~ControlServer();

    ControlServer(const ControlServer&) = delete;
    ControlServer& operator=(const ControlServer&) = delete;

    void start();
    bool tryPop(std::string& command);

private:
    void run();
    bool anotherInstanceListening() const;

    std::string socket_path_;
    int listen_fd_ = -1;
    bool owns_socket_ = false;
    std::atomic<bool> stopping_{false};
    std::thread thread_;

    std::mutex command_mutex_;
    std::deque<std::string> commands_;
};

std::string controlSocketPath();

// 供 CLI 客户端使用：连接运行中的实例，发送命令并等待响应。
bool sendControlCommand(const std::string& socket_path, const std::string& command,
                        std::string& response, std::string& error);
