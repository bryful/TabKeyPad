// WSAAsyncSelectは非推奨だが動作は保証されている。メッセージループだけで完結し、スレッド間の排他が不要になる
#define _WINSOCK_DEPRECATED_NO_WARNINGS
#include "Server.h"
#include <ws2tcpip.h>
#include <algorithm>
#include <vector>

namespace
{
    constexpr size_t MAX_INPUT = 64 * 1024;
    constexpr size_t MAX_CLIENTS = 4;
}

Server::~Server()
{
    for (const Client& client : clients_)
    {
        closesocket(client.socket);
    }
    if (listener_ != INVALID_SOCKET)
    {
        closesocket(listener_);
    }
}

int Server::start(HWND window, UINT message, uint16_t port)
{
    window_ = window;
    message_ = message;
    listener_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener_ == INVALID_SOCKET)
    {
        return WSAGetLastError();
    }
    // 他のプロセスに同じポートを横取りさせない
    const BOOL isExclusive = TRUE;
    setsockopt(listener_, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&isExclusive), sizeof(isExclusive));
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(port);
    if (bind(listener_, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR
        || listen(listener_, SOMAXCONN) == SOCKET_ERROR
        || WSAAsyncSelect(listener_, window, message, FD_ACCEPT) == SOCKET_ERROR)
    {
        return WSAGetLastError();
    }
    return 0;
}

void Server::handleMessage(WPARAM wParam, LPARAM lParam)
{
    const SOCKET socket = static_cast<SOCKET>(wParam);
    if (socket == listener_)
    {
        acceptClient();
        return;
    }
    Client* const client = find(socket);
    if (client == nullptr)
    {
        return;
    }
    if (WSAGETSELECTERROR(lParam) != 0)
    {
        close(socket);
        return;
    }
    switch (WSAGETSELECTEVENT(lParam))
    {
    case FD_READ:
        receive(socket);
        break;
    case FD_WRITE:
        flush(*client);
        break;
    case FD_CLOSE:
        receive(socket);
        close(socket);
        break;
    }
}

void Server::send(std::string_view line)
{
    if (Client* const client = find(active_))
    {
        client->output.append(line);
        client->output.push_back('\n');
        flush(*client);
    }
}

void Server::closeIdle(uint64_t now, uint64_t limit)
{
    std::vector<SOCKET> idle;
    for (const Client& client : clients_)
    {
        if (now - client.lastReceived > limit)
        {
            idle.push_back(client.socket);
        }
    }
    for (const SOCKET socket : idle)
    {
        close(socket);
    }
}

void Server::acceptClient()
{
    const SOCKET socket = accept(listener_, nullptr, nullptr);
    if (socket == INVALID_SOCKET)
    {
        return;
    }
    const BOOL isNoDelay = TRUE;
    setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&isNoDelay), sizeof(isNoDelay));
    if (clients_.size() >= MAX_CLIENTS || WSAAsyncSelect(socket, window_, message_, FD_READ | FD_WRITE | FD_CLOSE) == SOCKET_ERROR)
    {
        closesocket(socket);
        return;
    }
    clients_.push_back({ socket, {}, {}, GetTickCount64() });
}

void Server::receive(SOCKET socket)
{
    char buffer[4096];
    const int size = recv(socket, buffer, sizeof(buffer), 0);
    if (size <= 0)
    {
        if (size == 0 || WSAGetLastError() != WSAEWOULDBLOCK)
        {
            close(socket);
        }
        return;
    }
    Client* client = find(socket);
    client->lastReceived = GetTickCount64();
    client->input.append(buffer, size);
    while (client != nullptr)
    {
        const size_t end = client->input.find('\n');
        if (end == std::string::npos)
        {
            if (client->input.size() > MAX_INPUT)
            {
                close(socket);
            }
            return;
        }
        const std::string line = client->input.substr(0, end);
        client->input.erase(0, end + 1);
        if (socket == active_)
        {
            onLine(line);
        }
        else if (onHello(line))
        {
            // 新しい接続を優先し、古い接続は閉じる
            close(active_);
            active_ = socket;
            onConnected();
        }
        else
        {
            close(socket);
        }
        client = find(socket);
    }
}

void Server::flush(Client& client)
{
    while (!client.output.empty())
    {
        const int size = ::send(client.socket, client.output.data(), static_cast<int>(client.output.size()), 0);
        if (size <= 0)
        {
            return; // 送れるようになるとFD_WRITE、切断ならFD_CLOSEが届く
        }
        client.output.erase(0, size);
    }
}

void Server::close(SOCKET socket)
{
    const auto client = std::find_if(clients_.begin(), clients_.end(), [socket](const Client& item) { return item.socket == socket; });
    if (client == clients_.end())
    {
        return;
    }
    clients_.erase(client);
    closesocket(socket);
    if (socket == active_)
    {
        active_ = INVALID_SOCKET;
        onDisconnected();
    }
}

Server::Client* Server::find(SOCKET socket)
{
    const auto client = std::find_if(clients_.begin(), clients_.end(), [socket](const Client& item) { return item.socket == socket; });
    return client == clients_.end() ? nullptr : &*client;
}
