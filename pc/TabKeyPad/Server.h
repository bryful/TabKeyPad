#pragma once
#include <winsock2.h>
#include <windows.h>
#include <cstdint>
#include <functional>
#include <list>
#include <string>
#include <string_view>

// タブレットとの1行1JSONの通信。ウィンドウメッセージで動き、別スレッドは使わない
class Server
{
public:
    // 認証前の行はhelloに渡し、trueが返れば接続を確定する
    std::function<bool(std::string_view line)> onHello;
    std::function<void()> onConnected;
    std::function<void(std::string_view line)> onLine;
    std::function<void()> onDisconnected;

    Server() = default;
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // 127.0.0.1だけで待ち受ける。失敗時はWSAのエラーコードを返す
    int start(HWND window, UINT message, uint16_t port);
    void handleMessage(WPARAM wParam, LPARAM lParam);
    void send(std::string_view line);
    void closeIdle(uint64_t now, uint64_t limit);
    bool isConnected() const { return active_ != INVALID_SOCKET; }

private:
    struct Client
    {
        SOCKET socket = INVALID_SOCKET;
        std::string input;
        std::string output;
        uint64_t lastReceived = 0;
    };

    void acceptClient();
    void receive(SOCKET socket);
    void flush(Client& client);
    void close(SOCKET socket);
    Client* find(SOCKET socket);

    HWND window_ = nullptr;
    UINT message_ = 0;
    SOCKET listener_ = INVALID_SOCKET;
    SOCKET active_ = INVALID_SOCKET;
    std::list<Client> clients_;
};
