// license:GPLv3+
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace GMC {

struct BcpMessage
{
   static BcpMessage Parse(const std::string& line);
   std::string GetValue(const std::string& key) const;

   std::string command;
   std::string raw;
   std::map<std::string, std::string> params;
};

// BCP client for the media controller running inside Godot. Godot's GMC addon listens, this side connects, like MPF does.
// Binary bodies (rgb_dmd_frame) bypass the message queue and go to the frame sink, on the socket thread.
class BcpClient final
{
public:
   using FrameSink = std::function<void(const std::string& name, const uint8_t* data, size_t size)>;

   explicit BcpClient(FrameSink frameSink);
   ~BcpClient();

   void Connect(int port);
   void Disconnect();
   void Send(const std::string& line);
   bool Pop(BcpMessage& message);
   bool IsConnected() const { return m_connected; }
   std::string GetLastError() const;

private:
   void Run(int port);
   void SetError(const std::string& error);
   bool HandleLine(const std::string& line, size_t& binaryRemaining, std::string& binaryName);

   FrameSink m_frameSink;
   std::thread m_thread;
   std::atomic<bool> m_stop { false };
   std::atomic<bool> m_connected { false };
   mutable std::mutex m_mutex;
   std::deque<std::string> m_outgoing;
   std::deque<BcpMessage> m_incoming;
   std::string m_lastError;
};

}
