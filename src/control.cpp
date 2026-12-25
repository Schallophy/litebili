#include "control.h"

#include "format.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

constexpr size_t kMaxCommandLength = 256;

bool fillAddress(const std::string& path, sockaddr_un& address)
{
    std::memset(&address, 0, sizeof(address));
    address.sun_family = AF_UNIX;
    if (path.empty() || path.size() >= sizeof(address.sun_path))
        return false;
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
    return true;
}

} // namespace

std::string controlSocketPath()
{
    return "/tmp/litebili-" + std::to_string(static_cast<unsigned long>(::getuid())) + ".sock";
}

ControlServer::ControlServer(std::string socket_path)
    : socket_path_(std::move(socket_path))
{
}

ControlServer::~ControlServer()
{
    stopping_.store(true);
    if (thread_.joinable())
        thread_.join();
    if (listen_fd_ >= 0)
        ::close(listen_fd_);
    if (owns_socket_)
        ::unlink(socket_path_.c_str());
}

bool ControlServer::anotherInstanceListening() const
{
    sockaddr_un address {};
    if (!fillAddress(socket_path_, address))
        return false;
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return false;
    const int result = ::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address));
    ::close(fd);
    return result == 0;
}

void ControlServer::start()
{
    if (anotherInstanceListening())
        return; // 已有一个实例在监听；当前实例不抢套接字。

    ::unlink(socket_path_.c_str());
    sockaddr_un address {};
    if (!fillAddress(socket_path_, address))
        return;

    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return;
    if (::bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        ::close(fd);
        return;
    }
    ::chmod(socket_path_.c_str(), S_IRUSR | S_IWUSR);
    if (::listen(fd, 4) != 0) {
        ::close(fd);
        ::unlink(socket_path_.c_str());
        return;
    }
    listen_fd_ = fd;
    owns_socket_ = true;
    thread_ = std::thread(&ControlServer::run, this);
}

bool ControlServer::tryPop(std::string& command)
{
    std::lock_guard<std::mutex> lock(command_mutex_);
    if (commands_.empty())
        return false;
    command = std::move(commands_.front());
    commands_.pop_front();
    return true;
}

void ControlServer::run()
{
    while (!stopping_.load()) {
        pollfd descriptor {};
        descriptor.fd = listen_fd_;
        descriptor.events = POLLIN;
        const int ready = ::poll(&descriptor, 1, 100);
        if (ready <= 0 || !(descriptor.revents & POLLIN))
            continue;

        const int client = ::accept(listen_fd_, nullptr, nullptr);
        if (client < 0)
            continue;

        timeval timeout {};
        timeout.tv_sec = 0;
        timeout.tv_usec = 250000;
        ::setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
        ::setsockopt(client, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

        char buffer[kMaxCommandLength] = {};
        const ssize_t received = ::recv(client, buffer, sizeof(buffer) - 1, 0);
        std::string command;
        if (received > 0) {
            command = trim(std::string(buffer, static_cast<size_t>(received)));
            if (command.size() > kMaxCommandLength - 16)
                command.clear();
        }

        bool accepted = false;
        if (command == "placeholders" || command == "placeholders on" || command == "placeholders off"
            || command == "placeholders toggle") {
            {
                std::lock_guard<std::mutex> lock(command_mutex_);
                commands_.push_back(command);
            }
            accepted = true;
        }

        const char* reply = accepted ? "ok\n" : "error: unknown command\n";
        (void)::send(client, reply, std::strlen(reply), 0);
        ::close(client);
    }
}

bool sendControlCommand(const std::string& socket_path, const std::string& command,
                        std::string& response, std::string& error)
{
    response.clear();
    error.clear();
    sockaddr_un address {};
    if (!fillAddress(socket_path, address)) {
        error = "控制通道地址无效";
        return false;
    }
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        error = std::strerror(errno);
        return false;
    }

    timeval timeout {};
    timeout.tv_sec = 1;
    timeout.tv_usec = 0;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    if (::connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        error = (errno == ENOENT || errno == ECONNREFUSED) ? "未找到运行中的实例" : std::strerror(errno);
        ::close(fd);
        return false;
    }

    const std::string line = command + "\n";
    if (::send(fd, line.data(), line.size(), 0) != static_cast<ssize_t>(line.size())) {
        error = "发送控制命令失败";
        ::close(fd);
        return false;
    }

    char buffer[128] = {};
    const ssize_t received = ::recv(fd, buffer, sizeof(buffer) - 1, 0);
    ::close(fd);
    if (received <= 0) {
        error = "没有收到实例响应";
        return false;
    }
    response = trim(std::string(buffer, static_cast<size_t>(received)));
    if (response != "ok") {
        error = response.empty() ? "实例返回了空响应" : response;
        return false;
    }
    return true;
}
