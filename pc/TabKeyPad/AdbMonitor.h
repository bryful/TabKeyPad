#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <thread>

// USB接続を監視し、つながった端末でadb reverseの設定とアプリの起動を行う
class AdbMonitor
{
public:
    // reportは監視スレッドから呼ばれる
    AdbMonitor(std::filesystem::path adb, uint16_t port, std::wstring token, std::function<void(std::wstring)> report);

    // TabKeyPadの入ったタブレットがUSBでつながっているか
    bool isTabletFound() const;

    // スリープ中のタブレットの画面を点け、アプリを前面に出す。監視スレッドで行うため、すぐに戻る
    void wakeTablet();
    void sleepTablet();

private:
    enum class Request
    {
        None,
        Wake,
        Sleep
    };

    void run(std::stop_token stop);
    // knownは準備が済んだ端末。準備に失敗した端末があればtrueを返す
    bool track(std::set<std::string>& known, std::stop_token stop);
    void removeMissing(const std::set<std::string>& online);
    bool waitForData(uintptr_t socket, std::stop_token stop);
    bool setupDevice(const std::wstring& serial, std::stop_token stop);
    bool runAdb(const std::wstring& arguments, std::string& output) const;

    std::filesystem::path adb_;
    uint16_t port_;
    std::wstring token_;
    std::function<void(std::wstring)> report_;
    std::set<std::string> tablets_; // 監視スレッドだけが使う
    std::atomic<bool> isTabletFound_ = false;
    std::atomic<Request> request_ = Request::None;
    std::jthread thread_;
};

// SDKの標準の場所、環境変数、PATHの順に探す。見つからなければ空
std::filesystem::path findAdb();
