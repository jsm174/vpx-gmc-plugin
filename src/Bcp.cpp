// license:GPLv3+

#include "Bcp.h"
#include "GMCVersion.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using SocketHandle = SOCKET;
constexpr SocketHandle kNoSocket = INVALID_SOCKET;
#define CloseSocket closesocket
#define PollSockets WSAPoll
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
using SocketHandle = int;
constexpr SocketHandle kNoSocket = -1;
#define CloseSocket close
#define PollSockets poll
#endif

namespace GMC {

namespace {

constexpr size_t kMaxBody = 64 * 1024 * 1024;
constexpr size_t kMaxLine = 16 * 1024 * 1024;
constexpr size_t kMaxQueued = 65536;

std::string Lower(std::string s)
{
   std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
   return s;
}

int Hex(char c)
{
   if (c >= '0' && c <= '9')
      return c - '0';
   if (c >= 'a' && c <= 'f')
      return c - 'a' + 10;
   if (c >= 'A' && c <= 'F')
      return c - 'A' + 10;
   return -1;
}

std::string UrlDecode(const std::string& s)
{
   std::string out;
   out.reserve(s.size());
   for (size_t i = 0; i < s.size(); i++)
   {
      if (s[i] == '%' && i + 2 < s.size() && Hex(s[i + 1]) >= 0 && Hex(s[i + 2]) >= 0)
      {
         out += static_cast<char>(Hex(s[i + 1]) * 16 + Hex(s[i + 2]));
         i += 2;
      }
      else
         out += s[i] == '+' ? ' ' : s[i];
   }
   return out;
}

SocketHandle ConnectLoopback(int port)
{
   SocketHandle s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
   if (s == kNoSocket)
      return kNoSocket;
   sockaddr_in addr {};
   addr.sin_family = AF_INET;
   addr.sin_port = htons(static_cast<uint16_t>(port));
   addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
   if (connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0)
   {
      CloseSocket(s);
      return kNoSocket;
   }
   int one = 1;
   setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof(one));
#ifdef __APPLE__
   setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
   return s;
}

bool SendAll(SocketHandle s, const std::string& data)
{
   size_t sent = 0;
   while (sent < data.size())
   {
#ifdef MSG_NOSIGNAL
      const auto n = send(s, data.data() + sent, static_cast<int>(data.size() - sent), MSG_NOSIGNAL);
#else
      const auto n = send(s, data.data() + sent, static_cast<int>(data.size() - sent), 0);
#endif
      if (n <= 0)
         return false;
      sent += static_cast<size_t>(n);
   }
   return true;
}

}

BcpMessage BcpMessage::Parse(const std::string& line)
{
   BcpMessage m;
   m.raw = line;
   while (!m.raw.empty() && (m.raw.back() == '\r' || m.raw.back() == '\n'))
      m.raw.pop_back();
   const size_t query = m.raw.find('?');
   m.command = Lower(m.raw.substr(0, query));
   if (query == std::string::npos)
      return m;
   const std::string payload = m.raw.substr(query + 1);
   if (Lower(payload.substr(0, 5)) == "json=")
   {
      m.params["json"] = payload.substr(5);
      return m;
   }
   size_t pos = 0;
   while (pos <= payload.size())
   {
      const size_t end = payload.find('&', pos);
      const std::string pair = payload.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
      const size_t eq = pair.find('=');
      if (!pair.empty())
         m.params[Lower(UrlDecode(pair.substr(0, eq)))] = eq == std::string::npos ? std::string() : UrlDecode(pair.substr(eq + 1));
      if (end == std::string::npos)
         break;
      pos = end + 1;
   }
   return m;
}

std::string BcpMessage::GetValue(const std::string& key) const
{
   const std::string k = Lower(key);
   if (k == "rawmessage")
      return raw;
   const auto it = params.find(k);
   return it == params.end() ? std::string() : it->second;
}

BcpClient::BcpClient(FrameSink frameSink)
   : m_frameSink(std::move(frameSink))
{
#ifdef _WIN32
   WSADATA wsa;
   WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
}

BcpClient::~BcpClient() { Disconnect(); }

void BcpClient::Connect(int port)
{
   Disconnect();
   {
      std::lock_guard lock(m_mutex);
      m_lastError.clear();
   }
   m_stop = false;
   m_thread = std::thread([this, port] { Run(port); });
}

void BcpClient::Disconnect()
{
   m_stop = true;
   if (m_thread.joinable())
      m_thread.join();
   m_connected = false;
   std::lock_guard lock(m_mutex);
   m_outgoing.clear();
   m_incoming.clear();
}

void BcpClient::Send(const std::string& line)
{
   std::lock_guard lock(m_mutex);
   if (m_outgoing.size() < kMaxQueued)
      m_outgoing.push_back(line);
}

bool BcpClient::Pop(BcpMessage& message)
{
   std::lock_guard lock(m_mutex);
   if (m_incoming.empty())
      return false;
   message = std::move(m_incoming.front());
   m_incoming.pop_front();
   return true;
}

std::string BcpClient::GetLastError() const
{
   std::lock_guard lock(m_mutex);
   return m_lastError;
}

void BcpClient::SetError(const std::string& error)
{
   std::lock_guard lock(m_mutex);
   m_lastError = error;
}

bool BcpClient::HandleLine(const std::string& line, size_t& binaryRemaining, std::string& binaryName)
{
   if (line.empty())
      return true;
   BcpMessage message = BcpMessage::Parse(line);
   const std::string bytes = message.GetValue("bytes");
   if (!bytes.empty())
   {
      char* end = nullptr;
      const unsigned long long size = std::strtoull(bytes.c_str(), &end, 10);
      if (end == bytes.c_str() || size > kMaxBody)
      {
         SetError("Invalid binary BCP body length: " + bytes);
         return false;
      }
      binaryRemaining = static_cast<size_t>(size);
      binaryName = message.command == "rgb_dmd_frame" ? message.GetValue("name") : std::string();
      return true;
   }
   std::lock_guard lock(m_mutex);
   if (m_incoming.size() < kMaxQueued)
      m_incoming.push_back(std::move(message));
   return true;
}

void BcpClient::Run(int port)
{
   SocketHandle s = kNoSocket;
   const auto start = std::chrono::steady_clock::now();
   while (!m_stop)
   {
      s = ConnectLoopback(port);
      if (s != kNoSocket)
         break;
      if (std::chrono::steady_clock::now() - start > std::chrono::seconds(120))
      {
         SetError("Timed out connecting to the media controller on port " + std::to_string(port));
         return;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(250));
   }
   if (s == kNoSocket)
      return;

   if (!SendAll(s, "hello?version=1.1&controller_name=VPX&controller_version=" GMC_PLUGIN_VERSION "\n"))
   {
      SetError("Failed to send hello");
      CloseSocket(s);
      return;
   }
   m_connected = true;

   std::string lineBuffer;
   std::vector<uint8_t> body;
   std::string bodyName;
   size_t bodyRemaining = 0;
   std::vector<char> chunk(256 * 1024);

   while (!m_stop)
   {
      std::deque<std::string> outgoing;
      {
         std::lock_guard lock(m_mutex);
         outgoing.swap(m_outgoing);
      }
      for (const auto& line : outgoing)
      {
         if (!SendAll(s, line + '\n'))
         {
            SetError("Media controller connection lost while sending");
            m_stop = true;
            break;
         }
      }
      if (m_stop)
         break;

      pollfd pfd { s, POLLIN, 0 };
      const int ready = PollSockets(&pfd, 1, 5);
      if (ready < 0)
      {
         SetError("Socket poll failed");
         break;
      }
      if (ready == 0)
         continue;
      const auto n = recv(s, chunk.data(), static_cast<int>(chunk.size()), 0);
      if (n <= 0)
      {
         SetError("Media controller closed the connection");
         break;
      }

      size_t pos = 0;
      const size_t size = static_cast<size_t>(n);
      bool ok = true;
      while (pos < size && ok)
      {
         if (bodyRemaining > 0)
         {
            const size_t take = std::min(bodyRemaining, size - pos);
            if (!bodyName.empty())
               body.insert(body.end(), chunk.data() + pos, chunk.data() + pos + take);
            pos += take;
            bodyRemaining -= take;
            if (bodyRemaining == 0)
            {
               if (!bodyName.empty() && m_frameSink)
                  m_frameSink(bodyName, body.data(), body.size());
               body.clear();
               bodyName.clear();
            }
            continue;
         }
         const char* nl = static_cast<const char*>(std::memchr(chunk.data() + pos, '\n', size - pos));
         if (!nl)
         {
            lineBuffer.append(chunk.data() + pos, size - pos);
            if (lineBuffer.size() > kMaxLine)
            {
               SetError("BCP line too long");
               ok = false;
            }
            break;
         }
         lineBuffer.append(chunk.data() + pos, nl - (chunk.data() + pos));
         pos = static_cast<size_t>(nl - chunk.data()) + 1;
         ok = HandleLine(lineBuffer, bodyRemaining, bodyName);
         lineBuffer.clear();
         if (bodyRemaining > 0 && !bodyName.empty())
            body.reserve(bodyRemaining);
      }
      if (!ok)
         break;
   }

   if (m_connected)
      SendAll(s, "goodbye\n");
   m_connected = false;
   CloseSocket(s);
}

}
